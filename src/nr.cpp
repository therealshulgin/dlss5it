#include "nr.hpp"
#include "nr_size.hpp"
#include "blend.hpp"
#include "depth.hpp"
#include <nvsdk_ngx.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <utility>
#include <chrono>
#include <format>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>

namespace lens {
namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using Result = NVSDK_NGX_Result;
using Params = NVSDK_NGX_Parameter;
using Handle = NVSDK_NGX_Handle;
using List = ID3D12GraphicsCommandList;
constexpr auto feature = NVSDK_NGX_Feature_Reserved18;
constexpr auto project = "6146f5c2-6180-4b79-9c46-a10897749730";
constexpr auto idle = D3D12_RESOURCE_STATE_COMMON;
constexpr auto reading = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto writing = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

void check(std::ostream& log, const char* stage, Result code) {
    const auto line = std::format("{} -> 0x{:08X}", stage, static_cast<unsigned>(code));
    log << line << '\n';
    if (code != NVSDK_NGX_Result_Success) throw std::runtime_error(line);
}

template<typename Fn>
Fn symbol(HMODULE module, const char* name) {
    auto entry = GetProcAddress(module, name);
    if (!entry) throw std::runtime_error(std::string("Missing export: ") + name);
    static_assert(sizeof(Fn) == sizeof(entry));
    Fn fn;
    std::memcpy(&fn, &entry, sizeof(fn));
    return fn;
}

Result NVSDK_CONV nativeScale(Params* params) {
    if (!params) return NVSDK_NGX_Result_FAIL_InvalidParameter;
    params->Set("DLSSNR.ScalingRatio", 1.0f);
    return NVSDK_NGX_Result_Success;
}

void dimensions(Params& p, unsigned w, unsigned h, bool fast) {
    p.Set(NVSDK_NGX_Parameter_Width, w);
    p.Set(NVSDK_NGX_Parameter_Height, h);
    p.Set(NVSDK_NGX_Parameter_CreationNodeMask, 1u);
    p.Set(NVSDK_NGX_Parameter_VisibilityNodeMask, 1u);
    p.Set(NVSDK_NGX_Parameter_PerfQualityValue, int(NVSDK_NGX_PerfQuality_Value_Balanced));
    for (const std::string prefix : {"DLSSNR.", "DLSSNR.Input", "DLSSNR.Output", "DLSSNR.Output."}) {
        p.Set((prefix + "Width").c_str(), w);
        p.Set((prefix + "Height").c_str(), h);
    }
    // Never 0. That default is the full network in 310.8 and the small one in 310.9.
    p.Set("DLSSNR.Hint.Render.Preset", fast ? 2 : 1);
    p.Set("DLSSNR.Upscaling", 0u);
    p.Set("DLSSNR.Scale", 1.f);
    p.Set("DLSSNR.ScalingRatio", 1.f);
    p.Set("DLSSNRComputeScalingRatioCallback", reinterpret_cast<void*>(&nativeScale));
}

void bindTexture(Params& p, const std::string& key, ID3D12Resource* tex) {
    const auto desc = tex->GetDesc();
    NrSize{unsigned(desc.Width),desc.Height}.requireSupported();
    p.Set(key.c_str(), tex);
    p.Set((key + "SubrectBaseX").c_str(), 0u);
    p.Set((key + "SubrectBaseY").c_str(), 0u);
    p.Set((key + "SubrectWidth").c_str(), static_cast<unsigned>(desc.Width));
    p.Set((key + "SubrectHeight").c_str(), desc.Height);
}

struct InputMix {
    Blend* mixer = nullptr;
    ID3D12Resource* source = nullptr;
    ID3D12Resource* previous = nullptr;
    float feedback = 0.f;
    DepthEstimator* preparedDepth = nullptr;
};

// The driver supplies parameter storage. The feature DLL owns its feature handle.
// Never mix release functions between these two modules.
class Session {
    using Init = Result(NVSDK_CONV*)(unsigned long long, const wchar_t*, ID3D12Device*,
                                     NVSDK_NGX_Version, const Params*);
    using Create = Result(NVSDK_CONV*)(List*, NVSDK_NGX_Feature, const Params*, Handle**);
    Gpu* context_;
    std::ostream& log;
    std::mutex* hostCore; // Null when this session shuts the core down.
    HMODULE module = nullptr;
    Params* params = nullptr;
    Handle* handle = nullptr;
    Handle* guided = nullptr;
    unsigned capacityW=0,capacityH=0;
    bool fast_ = false; // Network of both handles, after any fallback.
    bool core = false, nr = false;
    Create create = nullptr;
    decltype(&NVSDK_NGX_D3D12_Shutdown1) stop = nullptr;
    decltype(&NVSDK_NGX_D3D12_EvaluateFeature) evaluate = nullptr;
    decltype(&NVSDK_NGX_D3D12_ReleaseFeature) release = nullptr;
public:
#ifdef LENS_NR_PROBES
    ID3D12Resource* expectedDepth=nullptr;
#endif
    Session(Gpu& device, std::ostream& output, std::mutex* host = nullptr)
        : context_(&device), log(output), hostCore(host) {}
    Gpu& context() const { return *context_; }
    bool fast() const { return fast_; }
    void bindQueue(Gpu& next) {
        if (context_->device()!=next.device() || !context_->retired() || !next.retired())
            throw std::logic_error("Model queue transfer requires two retired queues on the same device");
        context_=&next;
    }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session() { close(); }
    // The SDK is not thread safe, and the host records on another thread.
    std::unique_lock<std::mutex> lockCore() const {
        return hostCore ? std::unique_lock(*hostCore) : std::unique_lock<std::mutex>{};
    }

    bool close() noexcept {
        auto& gpu=context();
        bool ok = true;
        const auto report = [&](const char* label, Result code) {
            log << label << " -> 0x" << std::hex << unsigned(code) << std::dec << '\n';
            if (code != NVSDK_NGX_Result_Success) ok = false;
        };
        if (guided) report("nr.release.guided", release(std::exchange(guided,nullptr)));
        if (handle) report("nr.release", release(std::exchange(handle, nullptr)));
        if (nr) { report("nr.shutdown", stop(gpu.device())); nr = false; }
        if (module) FreeLibrary(std::exchange(module, nullptr));
        const auto lock = lockCore();
        if (params) report("core.destroy", NVSDK_NGX_D3D12_DestroyParameters(std::exchange(params, nullptr)));
        // Shutdown1 also ends the features and parameter maps that the
        // executable created on this device through its own copy of the SDK.
        if (std::exchange(core, false) && !hostCore)
            report("core.shutdown", NVSDK_NGX_D3D12_Shutdown1(gpu.device()));
        return ok;
    }

    void start(const ModelFile& file, const fs::path& out) {
        auto& gpu=context();
        log << "NGX API " << unsigned(NVSDK_NGX_Version_API) << ", feature 18, project " << project << '\n';
        auto lock = lockCore();
        check(log, "core.init", NVSDK_NGX_D3D12_Init_with_ProjectID(project, NVSDK_NGX_ENGINE_TYPE_CUSTOM,
              "dlss5it-" DLSS5IT_VERSION, out.c_str(), gpu.device()));
        core = true;
        check(log, "core.allocate", NVSDK_NGX_D3D12_AllocateParameters(&params));
        if (lock) lock.unlock();
        if (!params) throw std::runtime_error("NGX returned no parameters");
        log << "Loading explicitly selected NR runtime\n";
        const DWORD previous = GetThreadErrorMode();
        SetThreadErrorMode(previous | SEM_FAILCRITICALERRORS, nullptr);
        module = LoadLibraryExW(file.path().c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const DWORD loadError = GetLastError();
        SetThreadErrorMode(previous, nullptr);
        if (!module) throw std::runtime_error(std::format("Cannot load model DLL (Win32 {})", loadError));
        const auto init = symbol<Init>(module, "NVSDK_NGX_D3D12_Init_Ext");
        evaluate = symbol<decltype(evaluate)>(module, "NVSDK_NGX_D3D12_EvaluateFeature");
        release = symbol<decltype(release)>(module, "NVSDK_NGX_D3D12_ReleaseFeature");
        stop = symbol<decltype(stop)>(module, "NVSDK_NGX_D3D12_Shutdown1");
        create = symbol<Create>(module, "NVSDK_NGX_D3D12_CreateFeature");
        check(log, "nr.init", init(0, out.c_str(), gpu.device(), NVSDK_NGX_Version_API, nullptr));
        nr = true;
    }

    void configure(unsigned width, unsigned height, bool fast) {
        auto& gpu=context();
        NrSize{width,height}.requireSupported();
        log << "nr.configure " << width << 'x' << height << std::endl;
        capacityW=width;
        capacityH=height;
        if (guided) check(log,"nr.release.guided",release(std::exchange(guided,nullptr)));
        if (handle) {
            check(log, "nr.release", release(std::exchange(handle, nullptr)));
            params->Reset();
        }
        fast_=fast;
        dimensions(*params, width, height, fast);
        log << "Creating feature 18" << (fast ? ", fast network" : "") << '\n';
        auto* list = gpu.begin();
        Handle* created = nullptr;
        auto code = create(list, feature, params, &created);
        if (fast && (code!=NVSDK_NGX_Result_Success || !created)) {
            // Every known file holds the full network. Drop the refused
            // recording and keep the effect on. fast() reports the change.
            log << std::format("nr.create.fast -> 0x{:08X}, using the full network\n",unsigned(code));
            gpu.discard();
            fast_=false;
            created=nullptr;
            params->Reset();
            dimensions(*params, width, height, false);
            list=gpu.begin();
            code=create(list, feature, params, &created);
        }
        check(log, "nr.create", code);
        if (!created) throw std::runtime_error("Missing NR feature handle");
        handle = created;
        const auto ms = gpu.finish();
        log << "creation gpu_ms=" << ms << std::endl;
    }

    double apply(ID3D12Resource* src, ID3D12Resource* dst, ID3D12Resource* mv, ID3D12Resource* depth,
                 const Experiment& e, bool reset, bool verbose = true, bool separateFirst = false,
                 InputMix mix = {}, List** deferred = nullptr) {
        auto& gpu=context();
        // Keep the first pass of a guided chain temporally adjacent to the
        // *first* pass of the previous capture, never the final feedback pass.
        if (separateFirst && !guided) {
            params->Reset();
            dimensions(*params,capacityW,capacityH,fast_);
            auto* createList=gpu.begin();
            Handle* other=nullptr;
            check(log,"nr.create.guided",create(createList,feature,params,&other));
            if (!other || other==handle) throw std::runtime_error("Historique séparé indisponible.");
            guided=other;
            gpu.finish();
            reset=true;
        }
        bindTexture(*params, "DLSSNR.Color", src);
        bindTexture(*params, "DLSSNR.Output", dst);
        bindTexture(*params, "DLSSNR.MVec", mv);
        bindTexture(*params, "DLSSNR.Depth", depth);
        params->Set("DLSSNR.MVecScaleX", 1.f);
        params->Set("DLSSNR.MVecScaleY", 1.f);
        params->Set("DLSSNR.Intensity", e.intensity);
        params->Set("DLSSNR.LocalStructureStrength", e.structure);
        params->Set("DLSSNR.LocalToneStrength", e.tone);
        params->Set("DLSSNR.Enabled", 1);
        params->Set("DLSSNR.DepthInverted", 1);
        params->Set("DLSSNR.Reset", int(reset));
        params->Set("DLSSNR.UseAutoMask", e.mask);
        params->Set("DLSSNR.Style", e.style);
        params->Set("DLSSNR.UICorrection", 0);
#ifdef LENS_NR_PROBES
        if (auto* expected=std::exchange(expectedDepth,nullptr)) {
            ID3D12Resource* bound=nullptr;
            int inverted=0;
            if (params->Get("DLSSNR.Depth",&bound)!=NVSDK_NGX_Result_Success || bound!=expected ||
                params->Get("DLSSNR.DepthInverted",&inverted)!=NVSDK_NGX_Result_Success || inverted!=1)
                throw std::runtime_error("Mismatched NGX depth binding");
        }
#endif
        auto* list = gpu.begin();
        if (mix.preparedDepth) {
            mix.preparedDepth->record(list,mix.source,depth);
            gpu.endPreparation();
        }
        if (mix.mixer) {
            // Guided feature creation above needs its own list. Prepare the
            // input only now, then time just NR as in the direct-feedback path.
            mix.mixer->recordMix(list, mix.source, mix.previous, src, mix.feedback);
        }
        if (mix.mixer || deferred || mix.preparedDepth) gpu.beginTimedRange();
        for (auto* tex : {src, mv, depth}) transition(list, tex, idle, reading);
        transition(list, dst, idle, writing);
        auto code = evaluate(list, separateFirst ? guided : handle, params, nullptr);
        if (verbose || code != NVSDK_NGX_Result_Success) check(log, "nr.evaluate", code);
        transition(list, dst, writing, idle);
        for (auto* tex : {src, mv, depth}) transition(list, tex, reading, idle);
        if (deferred) {
            gpu.endTimedRange();
            *deferred = list;
            return 0;
        }
        return gpu.finish();
    }
};
} // namespace

struct Engine::Impl {
    Blend* mixer;
    std::ostream& trace;
    unsigned w = 0, h = 0;
    unsigned capacityW=0,capacityH=0;
    bool offersFast = false;
    bool fast = false; // As requested. A refusal is not retried until the capacity changes.
    Texture motion, depth, estimatedDepth, input, result;
    bool fresh = true;
    Session session;
    Impl(Gpu& g, Blend& b, std::ostream& log, std::mutex* hostCore)
        : mixer(&b), trace(log), session(g, log, hostCore) {}
};

Engine::Engine(Gpu& g, Blend& b, const ModelFile& file, const fs::path& cache, std::ostream& log,
               std::mutex* hostCore, AdapterV4)
    : impl_(std::make_unique<Impl>(g, b, log, hostCore)) {
    impl_->session.start(file, cache);
    impl_->offersFast=ModelFile::offersFast(file.path());
}
Engine::~Engine() = default;

void Engine::bindQueue(Gpu& next,Blend& blend) {
    auto& p=*impl_;
    p.session.bindQueue(next);
    p.mixer=&blend;
    p.estimatedDepth.Reset();
    p.fresh=true;
}

void Engine::resize(unsigned w, unsigned h, bool fast) {
    resizeWithin(w,h,w,h,fast);
}

bool Engine::fast() const { return impl_->session.fast(); }

void Engine::resizeWithin(unsigned w,unsigned h,unsigned capacityW,unsigned capacityH,bool fast) {
    auto& p = *impl_;
    NrSize{w,h}.requireSupported();
    NrSize{capacityW,capacityH}.requireSupported();
    fast=fast && p.offersFast;
    const bool rebuild=capacityW!=p.capacityW || capacityH!=p.capacityH || fast!=p.fast;
    if (w==p.w && h==p.h && !rebuild) return;
    if (!w || !h || w>capacityW || h>capacityH || capacityW>8192 || capacityH>8192)
        throw std::invalid_argument("Invalid working dimensions");
    p.trace << std::format("nr.resize {}x{} capacity={}x{}",w,h,capacityW,capacityH) << std::endl;
    // bindTexture supplies Color/Output/MVec/Depth subrect extents for every
    // evaluation. Recreating the feature on each step can stall for hundreds
    // of milliseconds. Preserve the allocation but always restart history.
    if (rebuild) {
        p.session.configure(capacityW,capacityH,fast);
        p.capacityW=capacityW;
        p.capacityH=capacityH;
        p.fast=fast;
    }
    p.estimatedDepth.Reset();
    auto& gpu=p.session.context();
    p.motion = gpu.make(w,h,DXGI_FORMAT_R16G16_FLOAT);
    p.depth = gpu.make(w,h,DXGI_FORMAT_R32_FLOAT);
    p.input = gpu.make(w,h,colorFormat,true);
    p.result = gpu.make(w,h,colorFormat,true);
    const size_t n = size_t(w) * h;
    p.trace << "nr.upload.motion" << std::endl;
    gpu.upload(p.motion.Get(), std::vector<uint8_t>(4*n,0));
    std::vector<float> z(n,0.5f);
    p.trace << "nr.upload.depth" << std::endl;
    gpu.upload(p.depth.Get(), {reinterpret_cast<const uint8_t*>(z.data()), 4*n});
    p.trace << "nr.upload.done" << std::endl;
    p.w = w;
    p.h = h;
    p.fresh = true;
}

void Engine::setDepth(ID3D12Resource* map) {
    auto& p = *impl_;
    if (map==p.estimatedDepth.Get()) return;
    if (map) {
        const auto d=map->GetDesc();
        Microsoft::WRL::ComPtr<ID3D12Device> owner;
        if (!p.w || d.Width!=p.w || d.Height!=p.h || d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
            d.DepthOrArraySize!=1 || d.MipLevels!=1 || d.SampleDesc.Count!=1 || d.Format!=DXGI_FORMAT_R32_FLOAT ||
            (d.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ||
            FAILED(map->GetDevice(IID_PPV_ARGS(&owner))) || owner.Get()!=p.session.context().device())
            throw std::invalid_argument("Depth must be readable R32F at model resolution on the same GPU device");
    }
    if (!map || !p.estimatedDepth) p.fresh=true;
    p.estimatedDepth=map;
}

#ifdef LENS_NR_PROBES
void Engine::expectDepthForTest(ID3D12Resource* map) {
    auto& p=*impl_;
    if (!p.depth || p.session.expectedDepth) throw std::logic_error("Invalid depth probe sequence");
    p.session.expectedDepth=map ? map : p.depth.Get();
}
#endif

double Engine::step(ID3D12Resource* source, const Experiment& e, float feedback,
                    bool temporal, bool restart, ID3D12Resource* vectors,
                    bool separateFirst, bool resetHistoryOnly, List** deferred,DepthEstimator* preparedDepth) {
    auto& p = *impl_;
    if (!p.w || !source) throw std::logic_error("Engine has no input");
    restart |= p.fresh;
    if (vectors && temporal && !restart) {
        const auto d = vectors->GetDesc();
        if (d.Width != p.w || d.Height != p.h || d.Format != DXGI_FORMAT_R16G16_FLOAT)
            throw std::invalid_argument("Motion must be RG16F at model resolution");
    } else vectors = p.motion.Get();
    // At full feedback, both textures are already FP16 at model resolution.
    // Rebind the previous output directly, without a conversion or a copy.
    InputMix mix;
    if (!restart && feedback == 1.f) p.input.Swap(p.result);
    else mix = {p.mixer, source, restart ? source : p.result.Get(), restart ? 0.f : feedback};
    mix.source=source;
    mix.preparedDepth=preparedDepth;
    if (p.fresh) p.trace << "nr.first.evaluate" << std::endl;
    auto* depth=p.estimatedDepth ? p.estimatedDepth.Get() : p.depth.Get();
    const double ms = p.session.apply(p.input.Get(), p.result.Get(), vectors,
                                      depth, e, restart || !temporal || resetHistoryOnly,
                                      false, separateFirst, mix, deferred);
    if (p.fresh) p.trace << (deferred ? "nr.first.recorded" : "nr.first.complete") << std::endl;
    p.fresh = false;
    return ms;
}

ID3D12Resource* Engine::output() const { return impl_->result.Get(); }

void runModel(Gpu& gpu, const ModelFile& file, const fs::path& out,
              ID3D12Resource* source, const Frame& control, std::ostream& log, const Experiment& e, AdapterV4) {
    const auto w = control.png.width;
    const auto h = control.png.height;
    NrSize{w,h}.requireSupported();
    const auto n = static_cast<size_t>(w) * h;
    auto motion = gpu.make(w, h, DXGI_FORMAT_R16G16_FLOAT);
    auto depth = gpu.make(w, h, DXGI_FORMAT_R32_FLOAT);
    auto output = gpu.make(w, h, colorFormat, true);
    gpu.upload(motion.Get(), std::vector<uint8_t>(n * 4, 0));
    std::vector<float> z(n, 0.5f);
    gpu.upload(depth.Get(), {reinterpret_cast<const uint8_t*>(z.data()), n * sizeof(float)});
    log << std::format("style={} mask={} tone={} structure={} intensity={} fast={} mv=0 depth=0.5 passes={} series={}\n",
                       e.style, e.mask, e.tone, e.structure, e.intensity, int(e.fast), e.passes, e.series);
    log << "DXGI local bytes before NR=" << gpu.memoryUsed() << '\n';
    Session session(gpu, log);
    const auto start = Clock::now();
    session.start(file, out);
    session.configure(w, h, e.fast);
    // Never file times and pictures of one network under the name of the other.
    if (e.fast && !session.fast()) throw std::runtime_error("The model refused its fast network");
    log << "init+creation wall_ms=" << std::chrono::duration<double, std::milli>(Clock::now()-start).count()
        << " local bytes=" << gpu.memoryUsed() << '\n';

    Frame first;
    std::vector<uint8_t> sentinel(8*n, 0xff); // quiet NaNs catch untouched pixels
    if (e.passes) {
        auto other = gpu.make(w, h, colorFormat, true);
        std::ofstream csv(out / "mesures.csv");
        csv.exceptions(std::ios::badbit | std::ios::failbit);
        csv << "series,pass,gpu_ms,mae_source,mae_previous,clipped_fraction,reset,local_bytes\n";
        for (int id = 1; id <= 4; ++id) {
            if (e.series && e.series != id) continue;
            const auto tag = std::format("T{}", id);
            const auto dir = out / tag;
            if (!fs::create_directory(dir)) throw std::runtime_error("Series directory already exists");
            savePng(control.png, dir / "pass-000.png");
            const bool recursive = id == 2 || id == 4;
            const bool temporal = id >= 3;
            Frame previous;
            auto* input = source;
            auto* target = output.Get();
            for (unsigned k = 1; k <= e.passes; ++k) {
                const bool reset = k == 1 || !temporal;
                gpu.upload(target, sentinel);
                const auto ms = session.apply(input, target, motion.Get(), depth.Get(), e, reset);
                Frame current = readFrame(gpu, target);
                const auto fromBase = compare(current, control).mae;
                const auto fromLast = k == 1 ? fromBase : compare(current, previous).mae;
                if (k == 1) {
                    if (first.half.empty()) first = current;
                    else if (compare(first, current).mae > 1e-6)
                        throw std::runtime_error("First pass differs between series after history reset");
                }
                savePng(current.png, dir / std::format("pass-{:03}.png", k));
                csv << std::format("{},{},{},{},{},{},{},{}\n", tag, k, ms, fromBase, fromLast,
                                   current.clipped, int(reset), gpu.memoryUsed()) << std::flush;
                log << std::format("{} {}/{} gpu_ms={:.4f} mae={:.6f}\n", tag, k, e.passes, ms, fromBase);
                previous = std::move(current);
                // Keep the original and both recursion buffers on the GPU. PNG
                // quantization is confined to the observation branch.
                if (recursive) input = target;
                target = target == output.Get() ? other.Get() : output.Get();
            }
        }
        csv.close();
        if (!session.close()) throw std::runtime_error("NGX cleanup failed");
        return;
    }
    std::array<double,5> timings{};
    double signal = 0, noise = 0;
    for (size_t t = 0; t <= timings.size(); ++t) {
        gpu.upload(output.Get(), sentinel);
        const auto ms = session.apply(source, output.Get(), motion.Get(), depth.Get(), e, true);
        log << "iteration=" << t << " gpu_ms=" << ms << " local bytes=" << gpu.memoryUsed() << '\n';
        auto result = readFrame(gpu, output.Get());
        if (!t) {
            first = std::move(result);
            const auto delta = compare(first, control);
            signal = delta.mae;
            savePng(first.png, out / "nr.png");
            savePng(delta.heatmap, out / "delta-x8.png");
            log << "mean_absolute_rgb=" << signal << " maximum=" << delta.maximum
                << " changed_8bit_pixels=" << delta.changedPixels << '/' << n << '\n';
            bool varied = false;
            for (size_t i = 4; i < first.png.rgba.size(); i += 4)
                if (std::memcmp(&first.png.rgba[i], &first.png.rgba[0], 3)) { varied = true; break; }
            if (!varied || !delta.changedPixels) throw std::runtime_error("Flat or unchanged output");
        } else {
            timings[t-1] = ms;
            noise = std::max(noise, compare(first, result).mae);
        }
    }
    std::sort(timings.begin(), timings.end());
    log << "median_gpu_ms=" << timings[2] << " worst_repeat_mae=" << noise << '\n';
    if (!session.close()) throw std::runtime_error("NGX cleanup failed");
    if (signal <= noise) throw std::runtime_error("Difference within observed repetition noise");
}
} // namespace lens
