#include "nr.hpp"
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

void dimensions(Params& p, unsigned w, unsigned h) {
    p.Set(NVSDK_NGX_Parameter_Width, w);
    p.Set(NVSDK_NGX_Parameter_Height, h);
    p.Set(NVSDK_NGX_Parameter_CreationNodeMask, 1u);
    p.Set(NVSDK_NGX_Parameter_VisibilityNodeMask, 1u);
    p.Set(NVSDK_NGX_Parameter_PerfQualityValue, int(NVSDK_NGX_PerfQuality_Value_Balanced));
    for (const std::string prefix : {"DLSSNR.", "DLSSNR.Input", "DLSSNR.Output", "DLSSNR.Output."}) {
        p.Set((prefix + "Width").c_str(), w);
        p.Set((prefix + "Height").c_str(), h);
    }
    p.Set("DLSSNR.Hint.Render.Preset", 1);
    p.Set("DLSSNR.Upscaling", 0u);
    p.Set("DLSSNR.Scale", 1.f);
    p.Set("DLSSNR.ScalingRatio", 1.f);
    p.Set("DLSSNRComputeScalingRatioCallback", reinterpret_cast<void*>(&nativeScale));
}

void bindTexture(Params& p, const std::string& key, ID3D12Resource* tex) {
    const auto desc = tex->GetDesc();
    p.Set(key.c_str(), tex);
    p.Set((key + "SubrectBaseX").c_str(), 0u);
    p.Set((key + "SubrectBaseY").c_str(), 0u);
    p.Set((key + "SubrectWidth").c_str(), static_cast<unsigned>(desc.Width));
    p.Set((key + "SubrectHeight").c_str(), desc.Height);
}

// The driver supplies parameter storage. The feature DLL owns its feature handle.
// Never mix release functions between these two modules.
class Session {
    using Init = Result(NVSDK_CONV*)(unsigned long long, const wchar_t*, ID3D12Device*,
                                     NVSDK_NGX_Version, const Params*);
    using Create = Result(NVSDK_CONV*)(List*, NVSDK_NGX_Feature, const Params*, Handle**);
    Gpu& gpu;
    std::ostream& log;
    HMODULE module = nullptr;
    Params* params = nullptr;
    Handle* handle = nullptr;
    bool core = false, nr = false;
    decltype(&NVSDK_NGX_D3D12_Shutdown1) stop = nullptr;
    decltype(&NVSDK_NGX_D3D12_EvaluateFeature) evaluate = nullptr;
    decltype(&NVSDK_NGX_D3D12_ReleaseFeature) release = nullptr;
public:
    Session(Gpu& device, std::ostream& output) : gpu(device), log(output) {}
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session() { close(); }

    bool close() noexcept {
        bool ok = true;
        const auto report = [&](const char* label, Result code) {
            log << label << " -> 0x" << std::hex << unsigned(code) << std::dec << '\n';
            if (code != NVSDK_NGX_Result_Success) ok = false;
        };
        if (handle) report("nr.release", release(std::exchange(handle, nullptr)));
        if (nr) { report("nr.shutdown", stop(gpu.device())); nr = false; }
        if (module) FreeLibrary(std::exchange(module, nullptr));
        if (params) report("core.destroy", NVSDK_NGX_D3D12_DestroyParameters(std::exchange(params, nullptr)));
        if (core) { report("core.shutdown", NVSDK_NGX_D3D12_Shutdown1(gpu.device())); core = false; }
        return ok;
    }

    void open(const ModelFile& file, const fs::path& out, unsigned width, unsigned height) {
        log << "NGX API " << unsigned(NVSDK_NGX_Version_API) << ", feature 18, project " << project << '\n';
        check(log, "core.init", NVSDK_NGX_D3D12_Init_with_ProjectID(project, NVSDK_NGX_ENGINE_TYPE_CUSTOM,
              "dlss5it-0.1", out.c_str(), gpu.device()));
        core = true;
        check(log, "core.allocate", NVSDK_NGX_D3D12_AllocateParameters(&params));
        if (!params) throw std::runtime_error("NGX returned no parameters");
        log << "Loading explicitly selected NR runtime\n";
        module = LoadLibraryExW(file.path().c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) throw std::runtime_error(std::format("LoadLibraryExW: {}", GetLastError()));
        const auto init = symbol<Init>(module, "NVSDK_NGX_D3D12_Init_Ext");
        const auto create = symbol<Create>(module, "NVSDK_NGX_D3D12_CreateFeature");
        evaluate = symbol<decltype(evaluate)>(module, "NVSDK_NGX_D3D12_EvaluateFeature");
        release = symbol<decltype(release)>(module, "NVSDK_NGX_D3D12_ReleaseFeature");
        stop = symbol<decltype(stop)>(module, "NVSDK_NGX_D3D12_Shutdown1");
        check(log, "nr.init", init(0, out.c_str(), gpu.device(), NVSDK_NGX_Version_API, nullptr));
        nr = true;
        dimensions(*params, width, height);
        log << "Creating feature 18\n";
        auto* list = gpu.begin();
        Handle* created = nullptr;
        check(log, "nr.create", create(list, feature, params, &created));
        if (!created) throw std::runtime_error("Missing NR feature handle");
        handle = created;
        const auto ms = gpu.finish();
        log << "creation gpu_ms=" << ms << '\n';
    }

    double apply(ID3D12Resource* src, ID3D12Resource* dst, ID3D12Resource* mv, ID3D12Resource* depth) {
        bindTexture(*params, "DLSSNR.Color", src);
        bindTexture(*params, "DLSSNR.Output", dst);
        bindTexture(*params, "DLSSNR.MVec", mv);
        bindTexture(*params, "DLSSNR.Depth", depth);
        for (auto k : {"DLSSNR.Intensity", "DLSSNR.LocalStructureStrength", "DLSSNR.LocalToneStrength",
                       "DLSSNR.MVecScaleX", "DLSSNR.MVecScaleY"}) params->Set(k, 1.f);
        for (auto k : {"DLSSNR.Enabled", "DLSSNR.Reset", "DLSSNR.UseAutoMask", "DLSSNR.DepthInverted"})
            params->Set(k, 1);
        params->Set("DLSSNR.Style", 0);
        params->Set("DLSSNR.UICorrection", 0);
        auto* list = gpu.begin();
        for (auto* tex : {src, mv, depth}) transition(list, tex, idle, reading);
        transition(list, dst, idle, writing);
        check(log, "nr.evaluate", evaluate(list, handle, params, nullptr));
        transition(list, dst, writing, idle);
        for (auto* tex : {src, mv, depth}) transition(list, tex, reading, idle);
        return gpu.finish();
    }
};
} // namespace

void runModel(Gpu& gpu, const ModelFile& file, const fs::path& out,
              ID3D12Resource* source, const Frame& control, std::ostream& log) {
    const auto w = control.png.width;
    const auto h = control.png.height;
    const auto n = static_cast<size_t>(w) * h;
    auto motion = gpu.make(w, h, DXGI_FORMAT_R16G16_FLOAT);
    auto depth = gpu.make(w, h, DXGI_FORMAT_R32_FLOAT);
    auto output = gpu.make(w, h, colorFormat, true);
    gpu.upload(motion.Get(), std::vector<uint8_t>(n * 4, 0));
    std::vector<float> z(n, 0.5f);
    gpu.upload(depth.Get(), {reinterpret_cast<const uint8_t*>(z.data()), n * sizeof(float)});
    log << "style=0 mask=1 tone=1 structure=1 intensity=1 mv=0 depth=0.5 reset=1\n";
    log << "DXGI local bytes before NR=" << gpu.memoryUsed() << '\n';
    Session session(gpu, log);
    const auto start = Clock::now();
    session.open(file, out, w, h);
    log << "init+creation wall_ms=" << std::chrono::duration<double, std::milli>(Clock::now()-start).count()
        << " local bytes=" << gpu.memoryUsed() << '\n';

    Frame first;
    std::vector<uint8_t> sentinel(8*n, 0xff); // quiet NaNs catch untouched pixels
    std::array<double,5> timings{};
    double signal = 0, noise = 0;
    for (size_t t = 0; t <= timings.size(); ++t) {
        gpu.upload(output.Get(), sentinel);
        const auto ms = session.apply(source, output.Get(), motion.Get(), depth.Get());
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
