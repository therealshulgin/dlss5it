#include "studio.hpp"
#include "capture.hpp"
#include "explorer.hpp"
#include "motion.hpp"
#include "stabilizer.hpp"
#ifdef LENS_OPTICAL
#include "optical.hpp"
#endif
#include "clip_counter.hpp"
#include <psapi.h>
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

bool liveChanged(const Settings& a, const Settings& b) {
    return different(a,b) || a.scale != b.scale || a.effect != b.effect || a.livePasses != b.livePasses
        || a.motion != b.motion || a.liveLoop != b.liveLoop || a.liveBeta != b.liveBeta
        || a.optical != b.optical || (a.optical && a.opticalQuality!=b.opticalQuality)
        || a.stabilize != b.stabilize || (a.stabilize && a.stability!=b.stability);
}

unsigned memoryMiB() {
    PROCESS_MEMORY_COUNTERS_EX c{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c),sizeof(c)))
        return 0;
    return unsigned(c.WorkingSetSize>>20);
}

void resizeTexture(Gpu& gpu, Texture& t, unsigned w, unsigned h, DXGI_FORMAT fmt) {
    if (!t || t->GetDesc().Width != w || t->GetDesc().Height != h)
        t = gpu.make(w,h,fmt,true);
}

double ageMs(int64_t captured) {
    LARGE_INTEGER tick{}, freq{};
    QueryPerformanceCounter(&tick);
    QueryPerformanceFrequency(&freq);
    // Keep the sign. On some WGC sources the presentation stamp can
    // already be later than our QPC reading at acquisition.
    return 1000.*double(tick.QuadPart)/double(freq.QuadPart) - double(captured)/10000.;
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
    Motion motion{gpu};
    Stabilizer stabilizer{gpu};
#ifdef LENS_OPTICAL
    OpticalFlow optical{gpu};
#endif
    ClipCounter clip;
    Clock::time_point retryAfter{}, nextLoop{};
    unsigned failures = 0;
    uint64_t discarded = 0;
    std::deque<double> costs;
    bool single = false;
    std::ofstream log;
    fs::path cache;
    std::unique_ptr<ModelFile> file;
    std::unique_ptr<Engine> nr;
    CaptureContext bridge{gpu};
    std::unique_ptr<Capture> grab;
    std::unique_ptr<Presenter> output;
    HMONITOR display = nullptr;
    HWND targetWindow = nullptr;
    bool preferDirect = true;
    uint64_t generation = 0;
    RECT last{};
    Texture input, review, preview, monitor, still;
    Picture src;
    std::string srcName;
    struct Record { std::vector<uint8_t> pixels; double ms; };
    std::deque<Record> history;
    size_t maxHistory = 1;
    bool resetLive = true, redraw = false, previewPending = false;
    int64_t lastTime = 0;
    Clock::time_point next{}, stats{}, mini{}, badgeUntil{};
    unsigned sampled = 0;
    float labGain = 1.f;


    explicit Worker(Studio& owner, Picture previous, std::string name) : host(owner) {
        cache = host.root_ / "local" / "cache";
        fs::create_directories(cache);
        log.open(cache / std::format("studio-{}-{}.log", GetCurrentProcessId(), GetTickCount64()));
        log << std::unitbuf << gpu.info() << '\n';
        if (previous) load(*previous,std::move(name));
        else load(makeScene(512,512,2),"Canal");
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
            try { file = std::make_unique<ModelFile>(host.model_); }
            catch (const std::exception& e) {
                throw std::runtime_error(std::string("Vérifier local/model/nvngx_dlssnr.dll. ") + e.what());
            }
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
            labGain = config.gain;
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

    void beginExplore(const Recipe& recipe) {
        if (!validStages(recipe.stages)) throw std::runtime_error("Jalons invalides.");
        rewind();
        s.exploring = s.running = true;
        s.stages = recipe.stages;
        s.gallery[0] = src;
        s.goal = s.stages.back();
        used = config;
        used.model = recipe.model;
        used.feedback = recipe.feedback;
        used.temporal = recipe.temporal;
        labGain = used.gain = 1.f;
        next = {};
        log << "explore goal=" << s.goal << " beta=" << used.feedback << " temporal=" << used.temporal << '\n';
    }

    void step() {
        if (!s.exploring && (!s.latest || different(used,config))) {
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
        if (s.exploring) {
            // Only selected passes leave the GPU. Keep feeding the unmodified
            // FP16 result forward, even at a checkpoint or during comparison.
            const auto stage = std::find(s.stages.begin(),s.stages.end(),++s.latest);
            if (stage!=s.stages.end()) {
                auto png = readFrame(gpu,nr->output()).png;
                for (size_t i=3;i<png.rgba.size();i+=4) png.rgba[i]=255;
                s.image = std::make_shared<Image>(std::move(png));
                s.gallery[1+(stage-s.stages.begin())] = s.image;
                s.step = s.latest;
                s.vram = unsigned(gpu.memoryUsed()>>20);
            }
            s.running = s.latest < s.goal;
            s.message = s.running ? "Calcul" : "Terminé";
            if (!s.running) log << "explored steps=" << s.latest << '\n';
            return;
        }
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
        motion.clear();
        stabilizer.clear();
#ifdef LENS_OPTICAL
        optical.clear();
#endif
        costs.clear();
        failures = 0;
        retryAfter = nextLoop = {};
        single = false;
        output.reset();
        display = nullptr;
        targetWindow = nullptr;
        generation = 0;
        monitor.Reset();
        still.Reset();
        resetLive = true;
        lastTime = 0;
        badgeUntil = {};
        previewPending = false;
#ifdef LENS_STUDIO_PROBES
        {
            std::scoped_lock lock(host.mutex_);
            host.sample_={};
            host.probe_.reset();
        }
#endif
        if (s.live) rewind();
    }

    void freeze(bool previewPass) {
        if (!grab || !grab->texture() || !lastTime) throw std::runtime_error("Aucune capture disponible.");
        auto* raw = grab->texture();
        const auto d = raw->GetDesc();
        resizeTexture(gpu,still,unsigned(d.Width),d.Height,rgba);
        mixer.show(raw,raw,still.Get(),0,0);
        auto frozen = *pixels(still.Get());
        endLive();
        load(std::move(frozen),"Capture");
        if (!previewPass) return;
        s.running = true;
        s.goal = 1;
        next = {};
    }

    bool interrupted() {
        std::scoped_lock lock(host.mutex_);
        const auto& pending = host.settings_;
        const auto& view = host.viewport_;
        return host.quit_ || view.dragging || view.window != port.window || view.display != port.display
            || view.target != port.target || view.paused || view.generation != port.generation
            || (port.target && view.preferDirect!=port.preferDirect)
            || (!port.target && !EqualRect(&view.rect,&port.rect)) || liveChanged(pending,config)
            || std::any_of(host.requests_.begin(),host.requests_.end(),[](const Request& r) {
                return r.task == Task::ResetLive || r.task == Task::CloseLive || r.task == Task::Freeze || r.task == Task::Live;
            });
    }

    void syncDropped() {
        const auto count=grab->dropped();
        s.dropped+=count-discarded;
        discarded=count;
    }

    // Keep the published crop immutable for the whole chain. A long chain
    // can fill the WGC pool before we present. Retain the newest pending
    // frame and return superseded surfaces to the producer between passes.
    bool evaluateFrame(ID3D12Resource* raw, int passes, ID3D12Resource* vectors,
                       ID3D12GraphicsCommandList*& finalBatch) {
        double total = 0;
        const auto start = Clock::now();
        auto report = start + 50ms;
        auto refresh = start + 8ms;
        for (int i=0; i<passes; ++i) {
            if (interrupted()) {
                resetLive = true;
                s.passesDone = s.passesTarget = 0;
                publish();
                return false;
            }
            // A multipass frame starts like T2/T4, never with the tail of
            // the previous frame. Single-pass temporal mode stays continuous.
            const bool dedicated=config.optical && passes>1 && !config.liveLoop;
            const bool restart = i == 0 && (resetLive || (passes > 1 && !config.liveLoop && !dedicated));
            const float beta = i ? 1.f : (config.liveLoop ? config.liveBeta : 0.f);
            const bool useHistory=config.temporal || (config.optical && !i);
            // The very last pass can share its submission with compositing
            // and the back-buffer copy unless stabilization needs the result.
            const bool combine=i+1==passes && !config.stabilize;
            total += nr->step(raw,config.model,beta,useHistory,restart,i ? nullptr : vectors,
                              dedicated && !i,dedicated && i==1,combine ? &finalBatch : nullptr);
            if (i+1 == passes) break;
            const auto now=Clock::now();
            if (now >= refresh) {
                try { grab->refreshPending(); }
                catch (const std::exception& e) {
                    s.passesDone = s.passesTarget = 0;
                    if (!recover(e)) throw;
                    return false;
                }
                syncDropped();
                refresh=now+8ms;
            }
            if (now >= report) {
                s.passesDone = i+1;
                s.passesTarget = passes;
                publish();
                report = now + 50ms;
            }
        }
        s.passesDone = s.passesTarget = 0;
        s.ms = total;
        return true;
    }

    void readPreview(unsigned w,unsigned h) {
        const float scale = std::min({1.f, 640.f / float(w), 420.f / float(h)});
        resizeTexture(gpu,monitor,std::max(1u,unsigned(w*scale)),std::max(1u,unsigned(h*scale)),rgba);
        auto* target=output->target(w,h);
        mixer.mix(target,target,monitor.Get(),0.f);
        s.image=pixels(monitor.Get());
        mini=Clock::now()+250ms;
        previewPending=false;
    }

    bool recover(const std::exception& e) {
        if (FAILED(gpu.device()->GetDeviceRemovedReason())) return false;
        // A destroyed HWND cannot be re-opened. Let the UI stop tracking
        // or reselect the underlay before tearing the session down, rather
        // than recycling the entire D3D11 bridge during window destruction.
        if (port.target && !IsWindow(port.target)) {
            s.firstFrame=false;
            s.image.reset();
            previewPending=false;
            retryAfter=Clock::now()+50ms;
            publish();
            return true;
        }
        if (++failures>3) {
            if (!port.streaming || !port.display || port.full) return false;
            // In floating mode the UI pauses this crop after the startup
            // timeout, while keeping the independent native window open.
            failures=4;
        }
        log << "capture retry " << failures << " " << e.what() << '\n';
        grab.reset();
        bridge.reset();
        resetLive=true;
        lastTime=0;
        s.firstFrame=false;
        s.image.reset();
        s.message="Reconnexion à la source…";
        retryAfter=Clock::now()+250ms*failures;
        publish();
        return true;
    }

#ifdef LENS_STUDIO_PROBES
#include "worker_checks.hpp"
#endif

    void capture() {
        if (!port.window || port.dragging) { resetLive = true; return; }
        if (port.paused) {
            if (!s.paused) {
                grab.reset();
                resetLive=true;
                lastTime=0;
                s.paused=true;
                s.directGpu=false;
                s.firstFrame=false;
                s.image.reset();
                s.fps=s.age=s.ms=s.postAcquireMs=0;
                s.livePasses=s.passesDone=s.passesTarget=0;
                s.message=port.streaming && port.display ? "En attente d’une fenêtre" : "Suivi en pause";
                log << "window capture paused\n";
                publish();
            }
            return;
        }
        // A shared overlay is visible to screen recorders. Never capture the
        // monitor (or ourselves) on this path, even during a source change.
        if (port.streaming) {
            DWORD pid=0;
            if (!port.target || !GetWindowThreadProcessId(port.target,&pid) || pid==GetCurrentProcessId())
                return;
        }
        if ((!port.target && !port.display) || Clock::now()<retryAfter) return;
        const bool changedInput=port.target && port.preferDirect!=preferDirect;
        if (!grab || display != port.display || targetWindow != port.target || generation != port.generation || changedInput) {
            const bool cropWindow=port.streaming && port.display;
            // A new crop on the same window can reuse its last GPU frame,
            // even if the application has stopped repainting (e.g. a photo).
            if (!cropWindow || !grab || display!=port.display || targetWindow!=port.target || changedInput) {
                grab.reset();
                preferDirect=port.preferDirect;
                try {
                    if (port.target) grab = std::make_unique<Capture>(bridge,port.target,cropWindow,preferDirect);
                    else grab = std::make_unique<Capture>(bridge,port.display);
                } catch (const std::exception& e) {
                    if (!recover(e)) throw;
                    return;
                }
            }
            display = port.display;
            targetWindow = port.target;
            generation = port.generation;
            s.paused = false;
            s.firstFrame = false;
            s.image.reset();
            s.fps = 0;
            stats = Clock::now();
            sampled = 0;
            discarded = grab->dropped();
            last = {};
            previewPending=false;
            resetLive = true;
            lastTime = 0;
            log << (targetWindow ? "window" : "monitor") << " capture " << port.rect.right-port.rect.left
                << 'x' << port.rect.bottom-port.rect.top << " generation=" << generation << '\n';
        }
        const RECT box = port.rect;
        const auto w = unsigned(box.right - box.left), h = unsigned(box.bottom - box.top);
        if (!w || !h) return;
        const bool changed = !EqualRect(&box, &last);
        const int passes = config.effect ? std::clamp(config.livePasses,1,maxLivePasses) : 0;
        const bool countChanged = passes != s.livePasses;
        if ((changed && !port.target) || countChanged || liveChanged(config,used)) resetLive = true;
        if (badgeUntil != Clock::time_point{} && (Clock::now() >= badgeUntil || port.preview || !passes)) {
            badgeUntil = {};
            redraw = true;
        }
        const bool loop = config.liveLoop && passes;
        if (!loop) s.loopPaused=single=false;
        const auto start=Clock::now();
        const bool advance=loop && (single || (!s.loopPaused && start>=nextLoop));
        // Keep both textures intact during pause. Continue draining the
        // WGC pool so a single step sees a new scene even after a long hold.
        const bool pollNow=!loop || advance || resetLive || changed;
        bool fresh=false;
        {
            DWORD affinity=0;
            if (!GetWindowDisplayAffinity(port.window,&affinity) ||
                affinity!=DWORD(port.streaming ? WDA_NONE : WDA_EXCLUDEFROMCAPTURE)) {
                // Never poll after exclusion ends. A queued freeze can still
                // consume the last valid crop before the session is closed.
                if (interrupted()) { resetLive=true; return; }
                throw std::runtime_error("Le mode de capture a changé. Capture arrêtée.");
            }
            try {
#ifdef LENS_STUDIO_PROBES
                if (host.interrupt_.exchange(false)) throw std::runtime_error("Simulated WGC interruption");
#endif
                if (pollNow) {
                    fresh = grab->poll(box);
                    // A gesture can end on exactly the previous crop. An
                    // idle photo viewer need not submit a replacement frame.
                    if (!lastTime && grab->texture()) fresh=true;
                } else grab->refreshPending();
            }
            catch (const std::exception& e) {
                if (!recover(e)) throw;
                return;
            }
            syncDropped();
            const bool switched=s.directGpu!=grab->directGpu();
            if (switched) {
                s.directGpu=grab->directGpu();
                resetLive=true;
                lastTime=0;
                s.fps=0;
                stats=Clock::now();
                sampled=0;
                log << "input=" << (s.directGpu ? "shared-gpu" : "windows") << '\n';
            }
            if ((switched || changedInput) && !fresh) {
                s.firstFrame=false;
                previewPending=false;
                s.image.reset();
                s.message="Reconnexion à la source…";
                publish();
            }
        }
        if (!fresh && (!lastTime || changed || !(redraw || resetLive || advance))) {
            if (previewPending && port.preview && !changed && !resetLive &&
                Clock::now()>=mini && output && s.firstFrame) {
                readPreview(w,h);
                publish();
            }
            if (start-stats>=1s && (s.fps || sampled)) {
                s.fps=sampled/std::chrono::duration<double>(start-stats).count();
                sampled=0;
                stats=start;
                publish();
            }
            return;
        }
        auto* raw = grab->texture();
        if (!raw || raw->GetDesc().Width != w || raw->GetDesc().Height != h) return;
        failures=0;
        const int64_t stamp = grab->time100ns();
        const bool distinct = stamp!=lastTime;
        // A new crop at the same DWM timestamp can contain different
        // pixels. Recompute it without inflating the timestamp-based FPS.
        const bool newInput = distinct || (fresh && port.streaming && port.display);
        const double acquired = ageMs(stamp);
        const auto acquiredAt=Clock::now();
        if (lastTime && distinct && (stamp<lastTime || (!loop && stamp-lastTime>5000000))) resetLive=true;
        const auto gpuStart=gpu.elapsedMs();
        last = box;
        if (!config.effect || !config.stabilize) stabilizer.clear();
#ifdef LENS_OPTICAL
        if (!config.effect || !config.optical) optical.clear();
#endif
        if (resetLive)
            log << "options optical=" << config.optical << " quality=" << config.opticalQuality
                << " stabilization=" << config.stabilize << " strength=" << config.stability
                << " hud=" << config.regions().size() << '\n';
        used = config;
        ID3D12Resource* result = raw;
        ID3D12GraphicsCommandList* finalBatch = nullptr;
        s.width = w;
        s.height = h;
        bool cut=false;
        s.motionMs=s.stabilityMs=0;
        s.hasVectors=s.stabilized=false;
        s.optical=config.optical && config.effect;
        if (config.effect) {
            auto axis = [&](unsigned pixels) {
                return std::clamp(unsigned(std::lround(float(pixels)*config.scale)),64u,8192u);
            };
            s.width = axis(w);
            s.height = axis(h);
            if (newInput || resetLive || advance) {
                ensure(s.width,s.height);
                MotionResult analysis;
                if ((loop || (passes==1 && config.temporal) || config.stabilize || config.optical) &&
                    (newInput || resetLive)) {
                    if (config.optical) {
#ifdef LENS_OPTICAL
                        analysis=optical.analyze(raw,s.width,s.height,resetLive,
                                                 config.stabilize && config.stability>0,config.opticalQuality);
#else
                        throw std::runtime_error("Optical Flow indisponible dans cette compilation. Désactiver l’option.");
#endif
                    } else {
                        analysis=motion.analyze(raw,s.width,s.height,resetLive,
                                                config.stabilize || (config.motion && config.temporal));
                    }
                    if (analysis.cut) {
                        cut=resetLive=true;
                        ++s.cuts;
                    }
                    s.motionMs=analysis.ms;
                    s.hasVectors=analysis.vectors!=nullptr;
                }
                if (!evaluateFrame(raw,passes,config.optical || config.motion ? analysis.vectors : nullptr,
                                   finalBatch)) return;
                if (config.stabilize) {
                    const auto before=gpu.elapsedMs();
                    stabilizer.resolve(raw,nr->output(),analysis.vectors,config.stability);
                    s.stabilityMs=gpu.elapsedMs()-before;
                    s.stabilized=s.hasVectors && config.stability>0;
                }
                if (loop) {
                    if (resetLive) s.iterations=0;
                    ++s.iterations;
                    single=false;
                    nextLoop=start+std::chrono::microseconds(1000000/std::clamp(config.hz,1,60));
                } else s.iterations=0;
            }
            result = config.stabilize ? stabilizer.output() : nr->output();
        } else { s.ms = 0; s.iterations=0; }
        if (countChanged) {
            log << "live passes=" << passes << " scale=" << config.scale << " temporal=" << config.temporal << '\n';
            stats = Clock::now();
            sampled = 0;
            s.fps = 0;
            if (passes && s.firstFrame && !port.preview) badgeUntil = Clock::now() + 1400ms;
        }
        if (interrupted()) {
            if (finalBatch) gpu.finish();
            resetLive=true;
            return;
        }
        if (!output) output = std::make_unique<Presenter>(gpu, port.window);
        auto* target = output->target(w,h);
        auto* batch = finalBatch ? finalBatch : gpu.begin();
        mixer.recordShow(batch,raw,result,target,config.effect ? config.gain : 0.f,
                         config.compareLive ? config.split : 0.f,
                         badgeUntil > Clock::now() ? unsigned(passes) : 0u,config.regions());
        const auto video=host.measureClip_.load();
        if (video) {
            POINT offset{};
            if (!port.target) {
                if (!ClientToScreen(video,&offset)) throw std::runtime_error("Video marker lost");
                offset.x-=box.left;
                offset.y-=box.top;
            }
            if (offset.x<0 || offset.y<0) throw std::runtime_error("Video marker outside lens");
            clip.record(gpu,batch,raw,UINT(offset.x),UINT(offset.y));
        }
        const auto beforeCopy=Clock::now();
        const auto timed=output->copy(batch);
        if (finalBatch) {
            s.ms+=timed;
            if (interrupted()) { resetLive=true; return; }
        }
        s.age = ageMs(stamp);
        s.postAcquireMs=s.age-acquired;
        const auto tick=GetTickCount64();
        LARGE_INTEGER qpc{};
        QueryPerformanceCounter(&qpc);
        const auto flipStart=Clock::now();
        output->flip();
        const auto flipped=Clock::now();
        s.gpuMs=gpu.elapsedMs()-gpuStart;
        s.frameMs=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        const bool updatePreview = resetLive || redraw;
        if (resetLive) costs.clear();
        resetLive = redraw = false;
        lastTime=stamp;
        s.firstFrame = true;
        s.presentedWidth=w;
        s.presentedHeight=h;
        s.generation = generation;
        s.livePasses = passes;
        s.message = config.effect ? "Direct · DLSS 5" : "Direct · Témoin";
        ++s.frames;
        if (distinct) { ++sampled; ++s.distinct; }
        if (costs.size()>=240) costs.pop_front();
        costs.push_back(s.gpuMs);
        const auto now = Clock::now();
        if (now - stats >= 500ms || !s.ram || updatePreview) {
            if (now - stats >= 500ms) {
                s.fps = sampled / std::chrono::duration<double>(now - stats).count();
                stats = now;
                sampled = 0;
            }
            s.vram = unsigned(gpu.memoryUsed() >> 20);
            s.ram = memoryMiB();
            auto sorted=costs;
            std::sort(sorted.begin(),sorted.end());
            s.p95=sorted[(sorted.size()*95-1)/100];
        }
        const int timecode=video ? clip.read() : -1;
        {
            std::scoped_lock lock(host.mutex_);
            if (host.measurements_.size()>=1024) host.measurements_.pop_front();
            host.measurements_.push_back({s.frames,s.dropped,tick,qpc.QuadPart,stamp,s.ms,s.motionMs,s.gpuMs,s.age,
                s.frameMs,acquired,timecode,s.vram,s.ram,s.width,s.height,passes,cut,
                std::chrono::duration<double,std::milli>(beforeCopy-acquiredAt).count(),
                std::chrono::duration<double,std::milli>(flipped-flipStart).count(),s.directGpu});
        }
#ifdef LENS_STUDIO_PROBES
        checkProbe(raw,target);
#endif
        previewPending=port.preview;
        if (previewPending && (now >= mini || updatePreview)) readPreview(w,h);
    }

    void exportStep(const fs::path& path) {
        const auto& cfg=s.step ? used : config;
        const auto& model=cfg.model;
        const auto text=std::format(
            "{{\n  \"format\": \"DLSS5IT-1\", \"width\": {}, \"height\": {}, \"pass\": {},\n"
            "  \"gain\": {}, \"feedback\": {}, \"temporal\": {}, \"hz\": {},\n"
            "  \"intensity\": {}, \"tone\": {}, \"structure\": {}, \"style\": {}, \"mask\": {},\n"
            "  \"depth\": 0.5, \"motion\": \"zero\", \"gpu_ms\": {}\n}}\n",
            s.width,s.height,s.step,labGain,cfg.feedback,cfg.temporal,cfg.hz,
            model.intensity,model.tone,model.structure,model.style,model.mask,s.ms);
        auto json=path;
        json+=L".json";
        if (fs::exists(json)) throw std::runtime_error("Fichier de réglages déjà présent.");
        savePng(*s.image,path);
        auto f=CreateFileW(json.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (f==INVALID_HANDLE_VALUE) throw std::runtime_error("PNG enregistré, création du JSON impossible.");
        DWORD written=0;
        bool ok=WriteFile(f,text.data(),DWORD(text.size()),&written,nullptr) && written==text.size();
        if (!CloseHandle(f) || !ok) throw std::runtime_error("PNG enregistré, JSON incomplet.");
    }

    void command(const Request& r) {
        s.error.clear();
        if (r.task==Task::PauseLive || r.task==Task::StepLive || r.task==Task::ResetLive) {
            if (s.live && config.liveLoop) {
                if (r.task==Task::ResetLive) {
                    resetLive=true;
                    s.iterations=0;
                } else {
                    single=r.task==Task::StepLive;
                    s.loopPaused=single || !s.loopPaused;
                    nextLoop={};
                }
            }
            return;
        }
        if (s.live && r.task != Task::CloseLive && r.task != Task::Freeze &&
            r.task != Task::Refresh && r.task != Task::Live) return;
        switch (r.task) {
        case Task::Reinitialize: break;
        case Task::PauseLive: case Task::StepLive: case Task::ResetLive: break;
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
            if (s.exploring) break;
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
            if (s.exploring || r.task == Task::Restart || (r.task == Task::Run && s.latest >= config.count)
                || different(used,config)) rewind();
            s.running = true;
            s.loop = r.task == Task::Loop;
            s.goal = r.task == Task::Step ? s.latest+1 : config.count;
            next = {};
            break;
        case Task::Explore:
            beginExplore({r.stages,config.model,config.feedback,config.temporal});
            break;
        case Task::Replay: {
            auto replay = loadGallery(r.file);
            load(std::move(replay.original),utf8(r.file.filename()));
            beginExplore(replay.recipe);
            s.replay = std::make_shared<Recipe>(replay.recipe);
            break;
        }
        case Task::ExportGallery:
            if (!s.exploring || !s.gallery.back()) throw std::runtime_error("Série incomplète.");
            exportGallery(r.file,s.gallery,{s.stages,used.model,used.feedback,used.temporal});
            s.message = "Planche et recette enregistrées";
            break;
        case Task::Export:
            if (!s.image) throw std::runtime_error("Pas d’image à exporter.");
            exportStep(r.file);
            s.message = "PNG et réglages enregistrés";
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
        case Task::Freeze: freeze(r.previewPass); break;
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
                    || (s.live && port.paused && !host.viewport_.paused)
                    || (!s.live && !s.exploring && s.step && config.gain != host.settings_.gain); };
                if (s.live && port.paused) host.changed_.wait(lock,ready);
                else if (s.live && grab && !port.dragging && !config.liveLoop) {
                    if (!ready()) {
                        lock.unlock();
                        grab->waitForFrame(8);
                        lock.lock();
                    }
                }
                else if (s.live) host.changed_.wait_for(lock,1ms,ready);
                else if (s.running) host.changed_.wait_until(lock,next,ready);
                else host.changed_.wait(lock,ready);
                if (host.quit_) break;
                todo.swap(host.requests_);
                if (s.live && (config.gain != host.settings_.gain || config.split != host.settings_.split ||
                    config.compareLive != host.settings_.compareLive || port.preview != host.viewport_.preview ||
                    config.protectHud!=host.settings_.protectHud || config.hudCount!=host.settings_.hudCount ||
                    config.hud!=host.settings_.hud))
                    redraw = true;
                config = host.settings_;
                port = host.viewport_;
            }
            bool saveOnly = false;
            HRESULT failure=S_OK;
            try {
#ifdef LENS_STUDIO_PROBES
                if (host.simulatedLoss_.exchange(false)) {
                    failure=DXGI_ERROR_DEVICE_REMOVED;
                    throw std::runtime_error("Simulated DXGI device removal");
                }
#endif
                for (const auto& r : todo) {
                    saveOnly = r.task == Task::Export || r.task == Task::ExportGallery;
                    command(r);
                    saveOnly = false;
                }
                if (s.live) {
                    const auto before = s.frames;
                    capture();
                    if (s.frames == before && todo.empty()) continue;
                } else if (s.running && Clock::now() >= next) step();
                else if (!s.exploring && s.step && labGain != config.gain) inspect(s.step);
            } catch (const std::exception& e) {
                log << "error " << e.what() << '\n';
                gpu.discard();
                endLive();
                s.busy = s.loop = s.running = false;
                s.error = e.what();
                s.message = "Arrêt";
                if (!saveOnly) {
                    nr.reset();
                    file.reset();
                }
                if (SUCCEEDED(failure)) failure=gpu.device()->GetDeviceRemovedReason();
                if (FAILED(failure)) {
                    s.deviceLost=true;
                    s.error=std::format("Périphérique graphique indisponible (0x{:08X}).",unsigned(failure));
                    publish();
                    log<<"closed after device loss\n";
                    return;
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
        if (state_.deviceLost && request.task!=Task::Reinitialize) return;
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
std::deque<FrameSample> Studio::takeMeasurements() {
    std::deque<FrameSample> result;
    std::scoped_lock lock(mutex_);
    result.swap(measurements_);
    return result;
}
#ifdef LENS_STUDIO_PROBES
void Studio::probe(RECT region, bool refresh) {
    {
        std::scoped_lock lock(mutex_);
        sample_=region;
        probe_.reset();
    }
    if (refresh) send(Task::Refresh);
}
std::shared_ptr<const TestProbe> Studio::probe() {
    std::scoped_lock lock(mutex_);
    return probe_;
}
#endif
void Studio::execute() {
    const HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    try {
        verify(hr,"WinRT");
        Picture previous;
        std::string name;
        for (;;) {
            try {
                Worker(*this,previous,name).loop();
            } catch (const std::exception& e) {
                std::scoped_lock lock(mutex_);
                state_={};
                state_.error=e.what();
                state_.deviceLost=true;
                state_.original=previous;
                state_.source=name;
            }
            std::unique_lock lock(mutex_);
            if (quit_ || !state_.deviceLost) break;
            previous=state_.original;
            name=state_.source;
            changed_.wait(lock,[&] { return quit_ ||
                std::any_of(requests_.begin(),requests_.end(),[](const auto& r) {
                    return r.task==Task::Reinitialize;
                }); });
            if (quit_) break;
            requests_.clear();
            measurements_.clear();
            state_={};
            state_.busy=true;
            state_.message="Réinitialisation du moteur…";
        }
    } catch (const std::exception& e) {
        std::scoped_lock lock(mutex_);
        state_ = {};
        state_.error = e.what();
    }
    if (SUCCEEDED(hr)) RoUninitialize();
    done_ = true;
}
} // namespace lens
