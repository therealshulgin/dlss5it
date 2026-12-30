#include "texture_fg.hpp"
#include "native_fg.hpp"
#include "ngx_session.hpp"
#include <nvsdk_ngx_helpers_dlssg_d3d.h>
#include <DirectXMath.h>
#include <algorithm>
#include <cstring>
#include <format>
#include <stdexcept>
#include <utility>

namespace lens {
namespace {
void check(NVSDK_NGX_Result result,const char* op) {
    if (NVSDK_NGX_FAILED(result)) throw NativeFg::Error(std::format("NGX DLSS-G {} (0x{:08X})",op,unsigned(result)));
}
constexpr auto rgba=DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr auto common=D3D12_RESOURCE_STATE_COMMON;
constexpr auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
void matrix(float (&dst)[4][4],DirectX::FXMMATRIX m) {
    DirectX::XMFLOAT4X4 values;
    DirectX::XMStoreFloat4x4(&values,m);
    std::memcpy(dst,&values,sizeof(values));
}
}
struct TextureFg::Impl {
    Gpu& gpu;
    NgxSession session;
    NVSDK_NGX_Parameter* params{};
    NVSDK_NGX_Handle* handle{};
    unsigned maxFactor=1,reported=0,w=0,h=0,rw=0,rh=0;
    Texture frame,real;
    HudRestore hudRestore;
    explicit Impl(Gpu& g):gpu(g){}
    ~Impl() {
        const auto lock=NgxSession::lockApi();
        if (handle) NVSDK_NGX_D3D12_ReleaseFeature(handle);
        if (params) NVSDK_NGX_D3D12_DestroyParameters(params);
    }
};
TextureFg::TextureFg(Gpu& gpu,const std::filesystem::path& plugins,const std::filesystem::path& cache,unsigned limit)
    :p(std::make_unique<Impl>(gpu)) {
    check(p->session.acquire(gpu,plugins,cache),"init");
    const auto lock=NgxSession::lockApi();
    check(NVSDK_NGX_D3D12_GetCapabilityParameters(&p->params),"capabilities");
    int available=0;
    auto& params=*p->params;
    const auto result=params.Get(NVSDK_NGX_Parameter_FrameGeneration_Available,&available);
    if (NVSDK_NGX_FAILED(result) || !available) {
        int reason=0;
        params.Get(NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult,&reason);
        throw NativeFg::Error(std::format("NGX DLSS-G unavailable (0x{:08X}, 0x{:08X})",unsigned(result),unsigned(reason)));
    }
    unsigned count=1;
    params.Get(NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax,&count);
    p->reported=count;
    p->maxFactor=1+std::min({count,limit,5u});
}
TextureFg::~TextureFg()=default;
unsigned TextureFg::maximum() const { return p->maxFactor; }
unsigned TextureFg::reportedExtraLimit() const { return p->reported; }

bool TextureFg::configured() const { return bool(p->frame); }
void TextureFg::clear() {
    const auto lock=NgxSession::lockApi();
    const auto result=p->handle ? NVSDK_NGX_D3D12_ReleaseFeature(std::exchange(p->handle,nullptr))
                                : NVSDK_NGX_Result_Success;
    p->frame.Reset();
    p->real.Reset();
    check(result,"release");
}
bool TextureFg::matches(unsigned w,unsigned h,unsigned rw,unsigned rh) const {
    return p->handle && w==p->w && h==p->h && rw==p->rw && rh==p->rh;
}
void TextureFg::configure(unsigned w,unsigned h,unsigned rw,unsigned rh) {
    if (matches(w,h,rw,rh)) return;
    clear();
    auto& gpu=p->gpu;
    NVSDK_NGX_DLSSG_Create_Params c{w,h,rgba,rw,rh,false};
    p->frame=gpu.make(w,h,rgba,true);
    p->real=gpu.make(w,h,rgba,true);
    auto* list=gpu.begin();
    auto lock=NgxSession::lockApi();
    const auto result=NGX_D3D12_CREATE_DLSSG(list,1,1,&p->handle,p->params,&c);
    lock.unlock();
    if (NVSDK_NGX_FAILED(result)) {gpu.discard();check(result,"create");}
    gpu.finish();
    p->w=w;p->h=h;p->rw=rw;p->rh=rh;
}
ID3D12Resource* TextureFg::interpolate(ID3D12Resource* color,ID3D12Resource* vectors,ID3D12Resource* depth,
                                       unsigned factor,unsigned index,bool reset,Gpu* context,
                                       ID3D12GraphicsCommandList** deferred,
                                       std::span<const HudRegion> regions,ID3D12Resource* autoHud) {
    if (!p->handle || factor<2 || factor>maximum() || !index || index>=factor)
        throw NativeFg::Error("Invalid NGX DLSS-G input");
    NVSDK_NGX_D3D12_DLSSG_Eval_Params tex{};
    tex.pBackbuffer=tex.pHudless=color;
    tex.pDepth=depth;
    tex.pMVecs=vectors;
    tex.pOutputInterpFrame=p->frame.Get();
    tex.pOutputRealFrame=p->real.Get();
    NVSDK_NGX_DLSSG_Opt_Eval_Params opt{};
    opt.multiFrameCount=factor-1;
    opt.multiFrameIndex=index;
    opt.reset=reset;
    opt.cameraAspectRatio=float(p->w)/float(p->h);
    opt.cameraFOV=DirectX::XM_PI/3;
    opt.cameraNear=.1f;
    opt.cameraFar=100.f;
    opt.cameraRight[0]=opt.cameraUp[1]=opt.cameraFwd[2]=1.f;
    opt.depthInverted=opt.cameraMotionIncluded=true;
    opt.mvecScale[0]=1.f/float(p->rw);
    opt.mvecScale[1]=1.f/float(p->rh);
    opt.mvecsSubrectSize=opt.depthSubrectSize={p->rw,p->rh};
    opt.backbufferSubrectSize=opt.outputInterpSubrectSize=opt.outputRealSubrectSize=opt.hudLessSubrectSize={p->w,p->h};
    const auto proj=DirectX::XMMatrixPerspectiveFovLH(opt.cameraFOV,opt.cameraAspectRatio,opt.cameraFar,opt.cameraNear);
    matrix(opt.cameraViewToClip,proj);
    matrix(opt.clipToCameraView,DirectX::XMMatrixInverse(nullptr,proj));
    matrix(opt.clipToLensClip,DirectX::XMMatrixIdentity());
    matrix(opt.clipToPrevClip,DirectX::XMMatrixIdentity());
    matrix(opt.prevClipToClip,DirectX::XMMatrixIdentity());
    auto& gpu=context ? *context : p->gpu;
    if (gpu.device()!=p->gpu.device()) throw NativeFg::Error("DLSS-G requires the same adapter and device");
    auto* list=gpu.begin();
    for (auto* t:{color,vectors,depth}) transition(list,t,common,read);
    for (auto* t:{tex.pOutputInterpFrame,tex.pOutputRealFrame}) transition(list,t,common,write);
    auto lock=NgxSession::lockApi();
    const auto result=NGX_D3D12_EVALUATE_DLSSG(list,p->handle,p->params,&tex,&opt);
    lock.unlock();
    if (NVSDK_NGX_FAILED(result)) {gpu.discard();check(result,"evaluate");}
    for (auto* t:{tex.pOutputInterpFrame,tex.pOutputRealFrame}) transition(list,t,write,common);
    for (auto* t:{color,vectors,depth}) transition(list,t,read,common);
    // NGX interpolates the entire color surface, including protected UI.
    // Patch only the generated output, before diagnostics or presentation.
    if (!reset && !regions.empty())
        Blend::restoreHud(list,color,tex.pOutputInterpFrame,regions);
    if (!reset && autoHud)
        p->hudRestore.record(gpu,list,color,tex.pOutputInterpFrame,autoHud);
    if (deferred) *deferred=list;
    else gpu.finish();
    return tex.pOutputInterpFrame;
}
}
