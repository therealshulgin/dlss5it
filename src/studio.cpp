#include "studio.hpp"
#include "capture.hpp"
#include "presenter.hpp"
#include "blend.hpp"
#include <roapi.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <fstream>
#include <stdexcept>
#include <sstream>
#include <utility>
#include <cmath>

namespace lens {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr auto rgba = DXGI_FORMAT_R8G8B8A8_UNORM;

void verify(HRESULT hr, const char* text) {
    if (FAILED(hr)) throw std::runtime_error(std::format("{} (0x{:08X})", text, unsigned(hr)));
}

std::string utf8(const fs::path& path) {
    const auto text = path.u8string();
    return {reinterpret_cast<const char*>(text.data()), text.size()};
}

bool different(const Settings& a, const Settings& b) {
    return a.model.intensity != b.model.intensity || a.model.structure != b.model.structure
        || a.model.tone != b.model.tone || a.model.style != b.model.style || a.model.mask != b.model.mask
        || a.temporal != b.temporal || a.feedback != b.feedback;
}

void resizeTexture(Gpu& gpu, Texture& t, unsigned w, unsigned h, DXGI_FORMAT fmt) {
    if (!t || t->GetDesc().Width != w || t->GetDesc().Height != h)
        t = gpu.make(w,h,fmt,true);
}

double ageMs(int64_t captured) {
    LARGE_INTEGER tick{}, freq{};
    QueryPerformanceCounter(&tick);
    QueryPerformanceFrequency(&freq);
    return std::max(0., 1000.*double(tick.QuadPart)/double(freq.QuadPart) - double(captured)/10000.);
}
} // namespace

// The worker owns the entire capture/compute graph. The UI sees immutable
// previews and sends commands. No window message handler waits for inference.
struct Studio::Worker {
    Studio& host;
    Status s;
    Settings config, used;
    Viewport port;
    Gpu gpu{false};
    Blend mixer{gpu};
    std::ofstream log;
    fs::path cache;
    std::unique_ptr<ModelFile> file;
    std::unique_ptr<Engine> nr;
    std::unique_ptr<Capture> grab;
    std::unique_ptr<Presenter> output;
    HMONITOR display = nullptr;
    RECT last{};
    Texture input, review, preview, monitor, still;
    Picture src;
    std::string srcName;
    struct Record { std::vector<uint8_t> pixels; double ms; };
    std::deque<Record> history;
    size_t maxHistory = 1;
    bool resetLive = true, redraw = false;
    int64_t lastTime = 0;
    Clock::time_point next{}, stats{}, mini{};
    unsigned sampled = 0;
    float labGain = 1.f;
    float prevScale = 1.f;

    explicit Worker(Studio& owner) : host(owner) {
        cache = host.root_ / "local" / "cache";
        fs::create_directories(cache);
        log.open(cache / std::format("studio-{}-{}.log", GetCurrentProcessId(), GetTickCount64()));
        log << std::unitbuf << gpu.info() << '\n';
        load(makeScene(512,512,2),"Canal");
    }

    void publish() {
        std::scoped_lock lock(host.mutex_);
        host.state_ = s;
    }

    void ensure(unsigned w, unsigned h) {
        if (!nr) {
            s.busy = true;
            s.message = "Initialisation du modèle…";
            publish();
            file = std::make_unique<ModelFile>(host.model_);
            log << file->info() << '\n';
            nr = std::make_unique<Engine>(gpu,mixer,*file,cache,log);
            s.busy = false;
        }
        nr->resize(w,h);
    }

    Picture pixels(ID3D12Resource* t) {
        const auto d = t->GetDesc();
        return std::make_shared<Image>(Image{unsigned(d.Width),d.Height,gpu.read(t)});
    }

    void load(Image image, std::string name) {
        if (image.width < 64 || image.height < 64 || std::max(image.width,image.height)>8192 ||
            uint64_t(image.width)*image.height > 16777216)
            throw std::runtime_error("Choisir une image de 64 à 8192 px par côté et de 16 mégapixels maximum.");
        auto texture = prepare(gpu,image,log);
        src = std::make_shared<Image>(std::move(image));
        srcName = std::move(name);
        input = std::move(texture);
        maxHistory = std::clamp<size_t>((384ull << 20) / (size_t(src->width)*src->height*8), 1, 100);
        rewind();
    }

    void rewind() {
        history.clear();
        s = Status{};
        s.original = s.image = src;
        s.width = src->width;
        s.height = src->height;
        s.source = srcName;
        s.message = "Original";
        labGain = config.gain;
        log << "reset " << s.width << "x" << s.height << '\n';
    }

    void inspect(int index) {
        if (index && (index < s.oldest || index > s.latest)) return;
        s.step = index;
        if (!index) {
            s.image = src;
            s.ms = 0;
            return;
        }
        const auto& r = history.at(size_t(index - s.oldest));
        resizeTexture(gpu,review,s.width,s.height,colorFormat);
        resizeTexture(gpu,preview,s.width,s.height,rgba);
        gpu.upload(review.Get(), r.pixels);
        if (config.gain == 1.f) {
            // Use the bench's half -> byte rounding for unmodified history.
            auto png = readFrame(gpu,review.Get()).png;
            for (size_t i = 3; i < png.rgba.size(); i += 4) png.rgba[i] = 255;
            s.image = std::make_shared<Image>(std::move(png));
        } else if (config.gain == 0.f) s.image = src;
        else {
            mixer.show(input.Get(),review.Get(),preview.Get(),config.gain,0.f);
            s.image = pixels(preview.Get());
        }
        s.ms = r.ms;
        labGain = config.gain;
    }

    void step() {
        if (!s.latest || different(used,config)) {
            const bool loop = s.loop;
            const int goal = s.goal;
            const bool run = s.running;
            rewind();
            s.running = run;
            s.loop = loop;
            s.goal = goal;
            used = config;
            log << std::format("series goal={} loop={} beta={} temporal={} gain={} intensity={} tone={} structure={} style={} mask={}\n",
                goal,loop,used.feedback,used.temporal,used.gain,used.model.intensity,used.model.tone,
                used.model.structure,used.model.style,used.model.mask);
        }
        ensure(s.width,s.height);
        // Initial model loading may have taken seconds. Prioritize a waiting
        // stop/reset request before submitting even the first evaluation.
        {
            std::scoped_lock lock(host.mutex_);
            if (host.quit_ || !host.requests_.empty()) return;
        }
        s.ms = nr->step(input.Get(), used.model, used.feedback, used.temporal, !s.latest);
        auto raw = readFrame(gpu,nr->output());
        if (history.size() >= maxHistory) history.pop_front();
        history.push_back({std::move(raw.half),s.ms});
        s.step = ++s.latest;
        s.oldest = s.latest - int(history.size()) + 1;
        if (config.gain == 1) {
            for (size_t i = 3; i < raw.png.rgba.size(); i += 4) raw.png.rgba[i] = 255;
            s.image = std::make_shared<Image>(std::move(raw.png));
            labGain = 1.f;
        } else inspect(s.step);
        s.vram = unsigned(gpu.memoryUsed() >> 20);
        s.message = s.loop ? "Boucle" : "Calcul";
        if (!s.loop && s.latest >= s.goal) {
            s.running = false;
            s.message = "Terminé";
            log << "completed steps=" << s.latest << '\n';
        }
        next = Clock::now() + std::chrono::milliseconds(1000 / std::clamp(config.hz,1,60));
    }

    void endLive() {
        if (s.live) log << "live end frames=" << s.frames << '\n';
        grab.reset();
        output.reset();
        display = nullptr;
        monitor.Reset();
        still.Reset();
        resetLive = true;
        lastTime = 0;
        if (s.live) rewind();
    }

    void freeze() {
        if (!grab || !grab->texture() || !lastTime) throw std::runtime_error("Aucune capture disponible.");
        auto* raw = grab->texture();
        const auto d = raw->GetDesc();
        resizeTexture(gpu,still,unsigned(d.Width),d.Height,rgba);
        mixer.show(raw,raw,still.Get(),0,0);
        auto frozen = *pixels(still.Get());
        endLive();
        load(std::move(frozen),"Capture");
        s.running = true;
        s.goal = 1;
        next = {};
    }

    void capture() {
        if (!port.window || !port.display || port.dragging) { resetLive = true; return; }
        if (display != port.display) {
            grab.reset();
            grab = std::make_unique<Capture>(gpu, port.display);
            display = port.display;
            resetLive = true;
            lastTime = 0;
        }
        const RECT box = port.rect;
        const auto w = unsigned(box.right - box.left), h = unsigned(box.bottom - box.top);
        if (!w || !h) return;
        const bool changed = !EqualRect(&box, &last);
        if (changed || config.scale != prevScale || different(config,used) || config.effect != used.effect)
            resetLive = true;
        const bool fresh = grab->poll(box);
        if (!fresh && (!lastTime || changed || !(redraw || resetLive))) return;
        auto* raw = grab->texture();
        if (!raw || raw->GetDesc().Width != w || raw->GetDesc().Height != h) return;
        const int64_t stamp = grab->time100ns();
        if (stamp - lastTime > 5000000) resetLive = true;
        lastTime = stamp;
        last = box;
        prevScale = config.scale;
        used = config;
        ID3D12Resource* result = raw;
        s.width = w;
        s.height = h;
        if (config.effect) {
            auto axis = [&](unsigned pixels) {
                return std::clamp(unsigned(std::lround(float(pixels)*config.scale)),64u,8192u);
            };
            s.width = axis(w);
            s.height = axis(h);
            ensure(s.width,s.height);
            s.ms = nr->step(raw,config.model,0.f,config.temporal,resetLive);
            result = nr->output();
        } else s.ms = 0;
        if (!output) output = std::make_unique<Presenter>(gpu, port.window);
        auto* target = output->target(w,h);
        mixer.show(raw,result,target,config.effect ? config.gain : 0.f,
                   config.compareLive ? config.split : 0.f,port.guide);
        s.age = ageMs(stamp);
        const bool updatePreview = resetLive || redraw;
        output->present();
        resetLive = redraw = false;
        s.firstFrame = true;
        s.message = config.effect ? "Direct · DLSS 5" : "Direct · Témoin";
        ++s.frames;
        if (fresh) ++sampled;
        const auto now = Clock::now();
        if (now - stats >= 500ms) {
            s.fps = sampled / std::chrono::duration<double>(now - stats).count();
            stats = now;
            sampled = 0;
            s.vram = unsigned(gpu.memoryUsed() >> 20);
        }
        if (port.guide && (now >= mini || updatePreview)) {
            const float scale = std::min({1.f, 640.f / float(w), 420.f / float(h)});
            resizeTexture(gpu,monitor,std::max(1u,unsigned(w*scale)),std::max(1u,unsigned(h*scale)),rgba);
            mixer.mix(target,target,monitor.Get(),0.f);
            s.image = pixels(monitor.Get());
            mini = now + 250ms;
        }
    }

    void command(const Request& r) {
        s.error.clear();
        if (s.live && r.task != Task::CloseLive && r.task != Task::Freeze &&
            r.task != Task::Refresh && r.task != Task::Live) return;
        switch (r.task) {
        case Task::Load:
            load(loadPng(r.file),utf8(r.file.filename()));
            break;
        case Task::Demo:
            load(makeScene(512,512,r.number),std::array{"Mire","Lac","Canal"}.at(r.number));
            break;
        case Task::Reset:
            rewind();
            break;
        case Task::Review:
            s.running = false;
            s.loop = false;
            inspect(r.number);
            s.message = "Inspection";
            break;
        case Task::Stop:
            s.running = s.loop = false;
            s.message = "En pause";
            log << "stopped steps=" << s.latest << '\n';
            break;
        case Task::Step:
        case Task::Loop:
        case Task::Restart:
        case Task::Run:
            if (r.task == Task::Restart || (r.task == Task::Run && s.latest >= config.count)
                || different(used,config)) rewind();
            s.running = true;
            s.loop = r.task == Task::Loop;
            s.goal = r.task == Task::Step ? s.latest+1 : config.count;
            next = {};
            break;
        case Task::Export:
            if (!s.image) throw std::runtime_error("Pas d’image à exporter.");
            savePng(*s.image,r.file);
            s.message = "PNG enregistré";
            log << "export step=" << s.step << " gain=" << labGain << '\n';
            break;
        case Task::Live:
            endLive();
            rewind();
            s = Status{};
            s.live = true;
            s.message = "Connexion à l’écran…";
            resetLive = true;
            redraw = true;
            stats = Clock::now();
            sampled = 0;
            mini = {};
            last = {};
            break;
        case Task::Freeze: freeze(); break;
        case Task::CloseLive: endLive(); break;
        case Task::Refresh: redraw = true; break;
        }
    }

    void loop() {
        publish();
        for (;;) {
            std::deque<Request> todo;
            {
                std::unique_lock lock(host.mutex_);
                auto ready = [&] { return host.quit_ || !host.requests_.empty()
                    || (!s.live && s.step && config.gain != host.settings_.gain); };
                if (s.live) host.changed_.wait_for(lock,1ms,ready);
                else if (s.running) host.changed_.wait_until(lock,next,ready);
                else host.changed_.wait(lock,ready);
                if (host.quit_) break;
                todo.swap(host.requests_);
                if (s.live && (config.gain != host.settings_.gain || config.split != host.settings_.split ||
                    config.compareLive != host.settings_.compareLive || port.guide != host.viewport_.guide))
                    redraw = true;
                config = host.settings_;
                port = host.viewport_;
            }
            bool saveOnly = false;
            try {
                for (const auto& r : todo) {
                    saveOnly = r.task == Task::Export;
                    command(r);
                    saveOnly = false;
                }
                if (s.live) {
                    const auto before = s.frames;
                    capture();
                    if (s.frames == before && todo.empty()) continue;
                } else if (s.running && Clock::now() >= next) step();
                else if (s.step && labGain != config.gain) inspect(s.step);
            } catch (const std::exception& e) {
                log << "error " << e.what() << '\n';
                endLive();
                s.busy = s.loop = s.running = false;
                s.error = e.what();
                s.message = "Arrêt";
                if (!saveOnly) {
                    nr.reset();
                    file.reset();
                }
            }
            publish();
        }
        endLive();
        log << "closed\n";
    }
};

Studio::Studio(fs::path root, fs::path model)
    : root_(std::move(root)), model_(std::move(model)), thread_(&Studio::execute,this) {}
Studio::~Studio() {
    shutdown();
    thread_.join();
}
void Studio::shutdown() {
    {
        std::scoped_lock lock(mutex_);
        quit_ = true;
    }
    changed_.notify_one();
}
void Studio::send(Request request) {
    {
        std::scoped_lock lock(mutex_);
        // Never allow a fast lab reset to cancel a pending capture shutdown.
        if (request.task == Task::Live) state_.error.clear();
        if (request.task == Task::Review && !requests_.empty() && requests_.back().task == Task::Review)
            requests_.back() = std::move(request);
        else if (request.task == Task::CloseLive || request.task == Task::Freeze) {
            requests_.clear();
            requests_.push_back(std::move(request));
        } else if (request.task == Task::Stop || request.task == Task::Reset) {
            std::erase_if(requests_,[](const Request& r) {
                return r.task != Task::CloseLive && r.task != Task::Freeze;
            });
            requests_.push_back(std::move(request));
        } else if (requests_.size() < 12) requests_.push_back(std::move(request));
    }
    changed_.notify_one();
}
void Studio::update(const Settings& settings, const Viewport& port) {
    std::scoped_lock lock(mutex_);
    settings_ = settings;
    viewport_ = port;
    changed_.notify_one();
}
Status Studio::state() {
    std::scoped_lock lock(mutex_);
    return state_;
}
void Studio::execute() {
    const HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    try {
        verify(hr,"WinRT");
        Worker(*this).loop();
    } catch (const std::exception& e) {
        std::scoped_lock lock(mutex_);
        state_ = {};
        state_.error = e.what();
    }
    if (SUCCEEDED(hr)) RoUninitialize();
    done_ = true;
}
} // namespace lens
