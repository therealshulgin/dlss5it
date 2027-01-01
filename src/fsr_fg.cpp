#include "fsr_fg.hpp"
#include "nr_size.hpp"
#include <stdexcept>
#ifdef LENS_FSR
#include "far_motion.hpp"
#include <ffx_api/ffx_api_loader.h>
#include <ffx_api/dx12/ffx_api_dx12.h>
#include <ffx_api/ffx_framegeneration.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <numbers>
#include <optional>
#include <utility>
#endif

namespace lens {
#ifdef LENS_FSR
namespace {
constexpr auto rgba8=DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr auto idle=D3D12_RESOURCE_STATE_COMMON;
constexpr auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

void checkFfx(ffxReturnCode_t code,const char* operation) {
    if (code!=FFX_API_RETURN_OK)
        throw std::runtime_error(std::format("FSR 3.1 FG {} failed (FidelityFX code {})",operation,code));
}

// Pinned AMD SDK v1.1.4 PrebuiltSignedDLL, included with the Windows build.
// Keep a read lock from verification through LoadLibrary. Do not select
// another runtime from PATH or a game installation.
HMODULE openRuntime(const std::filesystem::path& root) {
    const auto path=std::filesystem::absolute(root/"local/fsr/amd_fidelityfx_dx12.dll");
    HANDLE raw=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL,nullptr);
    if (raw==INVALID_HANDLE_VALUE) throw std::runtime_error("Missing or unreadable local/fsr/amd_fidelityfx_dx12.dll");
    std::unique_ptr<void,decltype(&CloseHandle)> file(raw,CloseHandle);
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(raw,&size) || size.QuadPart!=6675664)
        throw std::runtime_error("Unexpected AMD runtime size. Use FidelityFX SDK v1.1.4.");
    std::vector<unsigned char> data(size_t(size.QuadPart));
    std::array<unsigned char,32> hash{};
    DWORD count=0;
    if (!ReadFile(raw,data.data(),DWORD(data.size()),&count,nullptr) || count!=data.size() ||
        BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,data.data(),count,hash.data(),ULONG(hash.size()))<0)
        throw std::runtime_error("Could not verify the FSR 3.1 runtime");
    std::string hex;
    for (auto byte:hash) hex+=std::format("{:02X}",byte);
    if (hex!="12A5081257EC95B0B53AD51B4A87FB3C03F97FE0BBB59F9496968F8D50EF93A6")
        throw std::runtime_error("Unexpected AMD runtime. Use FidelityFX SDK v1.1.4.");
    auto module=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) throw std::runtime_error(std::format("FidelityFX load error {}",GetLastError()));
    return module;
}

void expectTexture(ID3D12Resource* texture,unsigned w,unsigned h,DXGI_FORMAT format) {
    if (!texture) throw std::invalid_argument("Missing FSR input");
    const auto d=texture->GetDesc();
    if (d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.Width!=w || d.Height!=h ||
        d.Format!=format || d.SampleDesc.Count!=1 || d.DepthOrArraySize!=1 || d.MipLevels!=1)
        throw std::invalid_argument("Unexpected FSR input dimensions or format");
}
}

struct FsrFg::Impl {
    Gpu& gpu;
    HMODULE library=nullptr;
    ffxFunctions api{};
    ffxContext context=nullptr;
    // Built with the runtime at startup: no frame waits for a pipeline.
    std::optional<FarMotion> motion;
    std::optional<OverlayGuard> guard;
    Texture midpoint;
    uint64_t frameID=0;
    unsigned width=0,height=0,rw=0,rh=0;
    bool primed=false;
    explicit Impl(Gpu& device):gpu(device) {}
    ~Impl() {
        if (context) api.DestroyContext(&context,nullptr);
        if (library) FreeLibrary(library);
    }
    void clear() {
        primed=false;
        frameID=0;
        midpoint.Reset();
        motion->clear();
        guard->clear();
        if (auto old=std::exchange(context,nullptr))
            checkFfx(api.DestroyContext(&old,nullptr),"destroy");
    }
    void configure(unsigned w,unsigned h,unsigned iw,unsigned ih) {
        if (context && width==w && height==h && rw==iw && rh==ih) return;
        clear();
        NrSize{iw,ih}.requireSupported();
        if (w<128 || h<128 || iw<64 || ih<64 || iw>w || ih>h)
            throw std::invalid_argument("FSR needs an output of at least 128 x 128 and a valid internal size");
        ffxCreateBackendDX12Desc backend{};
        backend.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
        backend.device=gpu.device();
        ffxCreateContextDescFrameGeneration desc{};
        desc.header={FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION,&backend.header};
        desc.displaySize={w,h};
        desc.maxRenderSize={iw,ih};
        desc.backBufferFormat=FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM;
        desc.flags=FFX_FRAMEGENERATION_ENABLE_DEPTH_INVERTED;
        auto out=gpu.make(w,h,rgba8,true);
        ffxContext next=nullptr;
        checkFfx(api.CreateContext(&next,&desc.header,nullptr),"create");
        context=next;
        midpoint=std::move(out);
        width=w; height=h; rw=iw; rh=ih;
    }

    void record(ID3D12GraphicsCommandList* list,ID3D12Resource* source,ID3D12Resource* vectors,
                ID3D12Resource* depth,float ms,bool reset) {
        ++frameID;
        ffxConfigureDescFrameGeneration config{};
        config.header.type=FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
        config.frameGenerationEnabled=true;
        config.flags=FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
        config.generationRect={0,0,int(width),int(height)};
        config.frameID=frameID;
        checkFfx(api.Configure(&context,&config.header),"configure");
        for (auto* t:{source,vectors,depth}) transition(list,t,idle,read);
        transition(list,midpoint.Get(),idle,write);
        // The game camera is unavailable. Use a fixed basis with no camera
        // delta or projection jitter, the same reversed depth convention as SR
        // and current-to-previous vectors already measured in render pixels.
        ffxDispatchDescFrameGenerationPrepareCameraInfo camera{};
        camera.header.type=FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_CAMERAINFO;
        camera.cameraRight[0]=camera.cameraUp[1]=camera.cameraForward[2]=1.f;
        ffxDispatchDescFrameGenerationPrepare prep{};
        prep.header={FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE,&camera.header};
        prep.commandList=list;
        prep.frameID=frameID;
        prep.renderSize={rw,rh};
        prep.motionVectorScale={1.f,1.f};
        prep.frameTimeDelta=ms;
        prep.cameraNear=.1f;
        prep.cameraFar=100.f;
        prep.cameraFovAngleVertical=std::numbers::pi_v<float>/3.f;
        prep.viewSpaceToMetersFactor=1.f;
        prep.depth=ffxApiGetResourceDX12(depth);
        prep.motionVectors=ffxApiGetResourceDX12(vectors);
        checkFfx(api.Dispatch(&context,&prep.header),"prepare");

        ffxDispatchDescFrameGeneration fg{};
        fg.header.type=FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
        fg.commandList=list;
        fg.frameID=frameID;
        fg.presentColor=ffxApiGetResourceDX12(source);
        fg.outputs[0]=ffxApiGetResourceDX12(midpoint.Get(),FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        fg.numGeneratedFrames=1;
        fg.generationRect=config.generationRect;
        fg.reset=reset;
        fg.backbufferTransferFunction=FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
        fg.minMaxLuminance[1]=100.f;
        checkFfx(api.Dispatch(&context,&fg.header),"interpolate");
        transition(list,midpoint.Get(),write,idle);
        for (auto* t:{source,vectors,depth}) transition(list,t,read,idle);
    }
};

FsrFg::FsrFg(Gpu& gpu,const std::filesystem::path& root):p(std::make_unique<Impl>(gpu)) {
    p->library=openRuntime(root);
    ffxLoadFunctions(&p->api,p->library);
    const auto& api=p->api;
    if (!api.CreateContext || !api.DestroyContext || !api.Dispatch || !api.Configure || !api.Query)
        throw std::runtime_error("Incomplete FidelityFX API");
    p->motion.emplace(gpu);
    p->guard.emplace(gpu);
}

void FsrFg::clear() { p->clear(); }
void FsrFg::invalidate() { p->primed=false; }

ID3D12Resource* FsrFg::interpolate(ID3D12Resource* previous,ID3D12Resource* current,
                                  CapturePair captures,ID3D12Resource* depth,
                                  double intervalMs,std::span<const HudRegion> regions,Blend* autoHud) {
    if (!current || !captures.previous || !captures.current || !depth || !(intervalMs>0 && intervalMs<=150.))
        throw std::invalid_argument("Invalid FSR pair");
    const auto image=current->GetDesc(), map=depth->GetDesc();
    const auto w=unsigned(image.Width),h=image.Height,rw=unsigned(map.Width),rh=map.Height;
    expectTexture(previous,w,h,rgba8);
    expectTexture(current,w,h,rgba8);
    expectTexture(depth,rw,rh,DXGI_FORMAT_R32_FLOAT);
    const float ms=float(intervalMs);
    try {
        p->configure(w,h,rw,rh);
        // No AMD work is submitted when no display slot is available.
        // Re-seed with the actual retained color after any skipped interval.
        auto* list=p->gpu.begin();
        auto* vectors=p->motion->record(list,captures.previous,captures.current,rw,rh);
        if (!p->primed) {
            p->record(list,previous,vectors,depth,ms,true);
            p->gpu.finish();
            list=p->gpu.begin();
        }
        p->record(list,current,vectors,depth,ms,false);
        auto* midpoint=p->midpoint.Get();
        // The two HUD options know more than one pair can tell. They come last.
        p->guard->record(list,captures,previous,current,vectors,midpoint);
        if (!regions.empty()) Blend::restoreHud(list,current,midpoint,regions);
        if (autoHud) autoHud->recordAutoHud(list,current,midpoint);
        p->gpu.finish();
        p->primed=true;
        return midpoint;
    } catch (...) {
        p->gpu.discard();
        p->motion->clear(); // It tracks states, and those barriers never ran.
        p->guard->forget();
        p->primed=false;
        throw;
    }
}
#else
struct FsrFg::Impl {};
FsrFg::FsrFg(Gpu&,const std::filesystem::path&) {
    throw std::runtime_error("This build does not include FSR 3.1 FG (LENS_FSR=OFF)");
}
void FsrFg::clear() {}
void FsrFg::invalidate() {}
ID3D12Resource* FsrFg::interpolate(ID3D12Resource*,ID3D12Resource*,CapturePair,ID3D12Resource*,
                                  double,std::span<const HudRegion>,Blend*) {
    throw std::logic_error("FSR 3.1 FG is not compiled");
}
#endif
FsrFg::~FsrFg()=default;
} // namespace lens
