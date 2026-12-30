#include "super_resolution.hpp"
#include "ngx_session.hpp"
#include "frames.hpp"
#include "nr_size.hpp"
#include <nvsdk_ngx_helpers_d3d.h>
#include <wintrust.h>
#include <softpub.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>
#include <utility>
#include <vector>

namespace lens {
namespace {
constexpr auto common=D3D12_RESOURCE_STATE_COMMON;
constexpr auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

void check(NVSDK_NGX_Result result,const char* operation) {
    if (NVSDK_NGX_FAILED(result))
        throw std::runtime_error(std::format("NGX DLSS SR {} (0x{:08X})",operation,unsigned(result)));
}

void verifyLibrary(const std::filesystem::path& plugins) {
    const auto path=plugins/L"nvngx_dlss.dll";
    if (!std::filesystem::is_regular_file(path)) throw std::runtime_error("Missing nvngx_dlss.dll");
    WINTRUST_FILE_INFO file{};
    file.cbStruct=sizeof(file);
    file.pcwszFilePath=path.c_str();
    WINTRUST_DATA trust{};
    trust.cbStruct=sizeof(trust);
    trust.dwUIChoice=WTD_UI_NONE;
    trust.dwUnionChoice=WTD_CHOICE_FILE;
    trust.pFile=&file;
    trust.dwProvFlags=WTD_CACHE_ONLY_URL_RETRIEVAL;
    GUID action=WINTRUST_ACTION_GENERIC_VERIFY_V2;
    if (WinVerifyTrust(nullptr,&action,&trust)!=ERROR_SUCCESS)
        throw std::runtime_error("Invalid Authenticode signature on nvngx_dlss.dll");
}

struct Size {
    unsigned iw,ih,ow,oh;
    bool operator==(const Size&) const = default;
    NVSDK_NGX_PerfQuality_Value quality() const {
        // Use the nearest SR mode for the continuous scale slider.
        const auto scale=double(iw)/ow;
        if (scale<(1./3+.50)/2) return NVSDK_NGX_PerfQuality_Value_UltraPerformance;
        if (scale<(.50+.58)/2) return NVSDK_NGX_PerfQuality_Value_MaxPerf;
        if (scale<(.58+2./3)/2) return NVSDK_NGX_PerfQuality_Value_Balanced;
        return NVSDK_NGX_PerfQuality_Value_MaxQuality;
    }
    bool supported(NVSDK_NGX_Parameter& caps) const {
        if (iw<64 || ih<64 || NrSize{iw,ih}.blocked() || iw>=ow || ih>=oh ||
            std::max(ow,oh)>D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION) return false;
        // Query the runtime's render bounds for this output and mode. Never
        // silently substitute dimensions different from the NR result.
        const auto lock=NgxSession::lockApi();
        void* callback=nullptr;
        check(caps.Get(NVSDK_NGX_Parameter_DLSSOptimalSettingsCallback,&callback),"settings callback");
        if (!callback) throw std::runtime_error("NGX DLSS SR settings callback unavailable");
        caps.Set(NVSDK_NGX_Parameter_Width,ow);
        caps.Set(NVSDK_NGX_Parameter_Height,oh);
        caps.Set(NVSDK_NGX_Parameter_PerfQualityValue,int(quality()));
        caps.Set(NVSDK_NGX_Parameter_RTXValue,0);
        const auto query=reinterpret_cast<PFN_NVSDK_NGX_DLSS_GetOptimalSettingsCallback>(callback);
        const auto result=query(&caps);
        if (result==NVSDK_NGX_Result_FAIL_InvalidParameter ||
            result==NVSDK_NGX_Result_FAIL_UnsupportedParameter) return false;
        check(result,"settings");
        unsigned optimalW=0,optimalH=0;
        check(caps.Get(NVSDK_NGX_Parameter_OutWidth,&optimalW),"render width");
        check(caps.Get(NVSDK_NGX_Parameter_OutHeight,&optimalH),"render height");
        if (!optimalW || !optimalH) return false;
        if (iw==optimalW && ih==optimalH) return true;
        unsigned minW=optimalW,maxW=optimalW,minH=optimalH,maxH=optimalH;
        caps.Get(NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Min_Render_Width,&minW);
        caps.Get(NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Min_Render_Height,&minH);
        caps.Get(NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Max_Render_Width,&maxW);
        caps.Get(NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Max_Render_Height,&maxH);
        return minW && minH && minW<=iw && iw<=maxW && minH<=ih && ih<=maxH;
    }
};
}

struct SuperResolution::Impl {
    Gpu& gpu;
    NgxSession session;
    NVSDK_NGX_Parameter *caps=nullptr,*params=nullptr;
    NVSDK_NGX_Handle* handle=nullptr;
    Texture output,zero;
    Size size{};
    bool first=true;
    explicit Impl(Gpu& g):gpu(g) {}
    ~Impl() {
        const auto lock=NgxSession::lockApi();
        if (handle) NVSDK_NGX_D3D12_ReleaseFeature(handle);
        if (params) NVSDK_NGX_D3D12_DestroyParameters(params);
        if (caps) NVSDK_NGX_D3D12_DestroyParameters(caps);
    }
};

SuperResolution::SuperResolution(Gpu& gpu,const std::filesystem::path& plugins,
                                 const std::filesystem::path& cache):p(std::make_unique<Impl>(gpu)) {
    verifyLibrary(plugins);
    check(p->session.acquire(gpu,plugins,cache),"init");
    const auto lock=NgxSession::lockApi();
    check(NVSDK_NGX_D3D12_GetCapabilityParameters(&p->caps),"capabilities");
    int available=0;
    const auto code=p->caps->Get(NVSDK_NGX_Parameter_SuperSampling_Available,&available);
    if (NVSDK_NGX_FAILED(code) || !available) {
        int reason=0;
        p->caps->Get(NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult,&reason);
        throw std::runtime_error(std::format("NGX DLSS SR unavailable (0x{:08X}, 0x{:08X})",
                                             unsigned(code),unsigned(reason)));
    }
    check(NVSDK_NGX_D3D12_AllocateParameters(&p->params),"parameters");
}
SuperResolution::~SuperResolution()=default;

void SuperResolution::clear() {
    const auto lock=NgxSession::lockApi();
    const auto status=p->handle ? NVSDK_NGX_D3D12_ReleaseFeature(std::exchange(p->handle,nullptr))
                                : NVSDK_NGX_Result_Success;
    p->params->Reset();
    p->size={};
    p->first=true;
    p->output.Reset();
    p->zero.Reset();
    check(status,"release");
}

bool SuperResolution::configure(unsigned iw,unsigned ih,unsigned ow,unsigned oh) {
    const Size size{iw,ih,ow,oh};
    if (size==p->size) return p->handle!=nullptr;
    clear();
    if (!size.supported(*p->caps)) {
        p->size=size;
        return false;
    }
    auto& gpu=p->gpu;
    p->output=gpu.make(ow,oh,colorFormat,true);
    NVSDK_NGX_DLSS_Create_Params params{};
    params.Feature={iw,ih,ow,oh,size.quality()};
    params.InFeatureCreateFlags=NVSDK_NGX_DLSS_Feature_Flags_MVLowRes |
                                NVSDK_NGX_DLSS_Feature_Flags_DepthInverted |
                                NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
    auto* list=gpu.begin();
    auto lock=NgxSession::lockApi();
    const auto code=NGX_D3D12_CREATE_DLSS_EXT(list,1,1,&p->handle,p->params,&params);
    lock.unlock();
    if (NVSDK_NGX_FAILED(code)) {
        gpu.discard();
        clear();
        if (code==NVSDK_NGX_Result_FAIL_InvalidParameter || code==NVSDK_NGX_Result_FAIL_UnsupportedParameter) {
            p->size=size;
            return false;
        }
        check(code,"create");
    }
    gpu.finish();
    p->size=size;
    return true;
}

ID3D12Resource* SuperResolution::evaluate(ID3D12Resource* color,ID3D12Resource* vectors,
                                          ID3D12Resource* depth,bool reset,float elapsedMs) {
    if (!p->handle) throw std::logic_error("DLSS SR is not configured");
    const auto& size=p->size;
    const auto matches=[&](ID3D12Resource* t,DXGI_FORMAT format) {
        if (!t) return false;
        const auto d=t->GetDesc();
        return d.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.Format==format &&
               d.Width==size.iw && d.Height==size.ih && d.SampleDesc.Count==1 &&
               d.DepthOrArraySize==1 && d.MipLevels==1;
    };
    if (!matches(color,colorFormat) || !matches(depth,DXGI_FORMAT_R32_FLOAT) ||
        (vectors && !matches(vectors,DXGI_FORMAT_R16G16_FLOAT)))
        throw std::invalid_argument("DLSS SR input size or format mismatch");
    auto& gpu=p->gpu;
    if (!vectors) {
        if (!p->zero) {
            auto zero=gpu.make(size.iw,size.ih,DXGI_FORMAT_R16G16_FLOAT);
            gpu.upload(zero.Get(),std::vector<uint8_t>(size_t(size.iw)*size.ih*4));
            p->zero=std::move(zero);
        }
        reset=true;
        vectors=p->zero.Get();
    }
    NVSDK_NGX_D3D12_DLSS_Eval_Params params{};
    params.Feature.pInColor=color;
    params.Feature.pInOutput=p->output.Get();
    params.pInDepth=depth;
    params.pInMotionVectors=vectors;
    params.InRenderSubrectDimensions={size.iw,size.ih};
    params.InReset=p->first || reset;
    // Both motion estimators return current-to-previous offsets in input
    // pixels. Captures carry no projection jitter or engine exposure.
    params.InMVScaleX=params.InMVScaleY=1.f;
    params.InFrameTimeDeltaInMsec=std::isfinite(elapsedMs) ? std::max(0.f,elapsedMs) : 0.f;
    auto* list=gpu.begin();
    for (auto* t:{color,depth,vectors}) transition(list,t,common,read);
    transition(list,p->output.Get(),common,write);
    auto lock=NgxSession::lockApi();
    const auto result=NGX_D3D12_EVALUATE_DLSS_EXT(list,p->handle,p->params,&params);
    lock.unlock();
    if (NVSDK_NGX_FAILED(result)) {
        gpu.discard();
        p->first=true;
        check(result,"evaluate");
    }
    transition(list,p->output.Get(),write,common);
    for (auto* t:{color,depth,vectors}) transition(list,t,read,common);
    gpu.finish();
    p->first=false;
    return p->output.Get();
}
} // namespace lens
