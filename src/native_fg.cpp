#include "native_fg.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <format>
#include <stdexcept>
#include <string>
#include <DirectXMath.h>
#include <setupapi.h>
#include <devguid.h>
#include <sl.h>
#include <sl_helpers.h>
#include <sl_security.h>

namespace lens {
namespace {
bool needsCommunityExtension(const DXGI_ADAPTER_DESC1* adapter) {
    // Explicit, per-launch opt-in on Ada. A stock install has no loader.
    auto optedIn=[](const wchar_t* name) {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(name,value,2)==1 && value[0]==L'1';
    };
    bool allowAda=optedIn(L"DLSS5IT_SM86_ADA");
#ifdef LENS_FG_PROBES
    allowAda |= optedIn(L"DLSS5IT_TEST_SM86_ADA");
#endif
    if (adapter) return fg::requestsCommunity(adapter->VendorId,
        (adapter->Flags & DXGI_ADAPTER_FLAG_SOFTWARE)!=0,adapter->Description,allowAda);

    // slInit must precede DXGI for the Streamline diagnostic only.
    struct Displays {
        HDEVINFO devices=SetupDiGetClassDevsW(&GUID_DEVCLASS_DISPLAY,nullptr,nullptr,DIGCF_PRESENT);
        ~Displays() { if (devices!=INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(devices); }
    } displays;
    if (displays.devices==INVALID_HANDLE_VALUE) throw NativeFg::Error("Cannot enumerate display devices");
    fg::StreamlineInventory inventory;
    SP_DEVINFO_DATA info{};
    info.cbSize=sizeof(info);
    for (DWORD i=0;SetupDiEnumDeviceInfo(displays.devices,i,&info);++i) {
        wchar_t id[2048]{},name[512]{};
        auto read=[&](DWORD key,auto& buffer) {
            return SetupDiGetDeviceRegistryPropertyW(displays.devices,&info,key,nullptr,
                reinterpret_cast<BYTE*>(buffer),DWORD(sizeof(buffer)-sizeof(wchar_t)),nullptr);
        };
        constexpr std::wstring_view nvidia=L"PCI\\VEN_10DE&";
        if (!read(SPDRP_HARDWAREID,id) || _wcsnicmp(id,nvidia.data(),nvidia.size())!=0 ||
            !read(SPDRP_DEVICEDESC,name)) continue;
        inventory.add(name,allowAda);
    }
    if (GetLastError()!=ERROR_NO_MORE_ITEMS) throw NativeFg::Error("Incomplete display device inventory");
    if (inventory.ambiguous())
        std::fprintf(stderr,"Streamline: mixed adapter inventory before DXGI. Skipping SM86.\n");
    return inventory.requested();
}

void require(sl::Result result, const char* stage) {
    using enum sl::Result;
    fg::Issue issue=fg::Issue::other;
    switch (result) {
    case eOk: return;
    case eErrorOSDisabledHWS: issue=fg::Issue::scheduler; break;
    case eErrorDriverOutOfDate: issue=fg::Issue::driver; break;
    case eErrorOSOutOfDate: issue=fg::Issue::windows; break;
    case eErrorNoSupportedAdapterFound:
    case eErrorAdapterNotSupported:
    case eErrorFeatureNotSupported: issue=fg::Issue::gpu; break;
    case eErrorNoPlugins:
    case eErrorFeatureMissing:
    case eErrorFeatureMissingDependency: issue=fg::Issue::runtime; break;
    default: break;
    }
    throw NativeFg::Error(std::format("{}: {} ({})",stage,sl::getResultAsStr(result),int(result)),issue);
}
template<class F> F* symbol(HMODULE mod,const char* name) {
    auto entry=GetProcAddress(mod,name);
    if (!entry) throw std::runtime_error(std::string("Missing Streamline API: ")+name);
    F* fn{};
    static_assert(sizeof(entry)==sizeof(fn));
    std::memcpy(&fn,&entry,sizeof(fn));
    return fn;
}
sl::float4x4 matrix(DirectX::FXMMATRIX m) {
    DirectX::XMFLOAT4X4 data;
    DirectX::XMStoreFloat4x4(&data,m);
    sl::float4x4 out;
    for (unsigned i=0;i<4;i++) out[i]={data.m[i][0],data.m[i][1],data.m[i][2],data.m[i][3]};
    return out;
}
void logMessage(sl::LogType level,const char* text) {
    static const bool verbose=GetEnvironmentVariableW(L"DLSS5IT_SL_LOG",nullptr,0)>0;
    if (level!=sl::LogType::eInfo || verbose) std::fprintf(stderr,"Streamline: %s\n",text);
}
}
struct NativeFg::Impl {
    HMODULE mod=nullptr;
    Microsoft::WRL::ComPtr<ID3D12Device> nativeDevice,proxy;
    bool started=false, enabled=false, tagged=false;
    const sl::ViewportHandle view{0};
    std::wstring folder;
    const wchar_t* pluginPath=nullptr;
    sl::FrameToken* token=nullptr;
    uint32_t index=0;
    sl::DLSSGState caps{};
    fg::Community community{};
    PFun_slShutdown* shutdown=nullptr;
    PFun_slGetFeatureFunction* getFeature=nullptr;
    PFun_slSetD3DDevice* setDevice=nullptr;
    PFun_slIsFeatureSupported* supported=nullptr;
    PFun_slUpgradeInterface* upgrade=nullptr;
    PFun_slGetNewFrameToken* getFrame=nullptr;
    PFun_slSetTagForFrame* setTag=nullptr;
    PFun_slSetConstants* setConstants=nullptr;
    PFun_slDLSSGSetOptions* configure=nullptr;
    PFun_slDLSSGGetState* state=nullptr;
    PFun_slReflexSetOptions* reflex=nullptr;
    PFun_slReflexSleep* sleep=nullptr;
    PFun_slPCLSetMarker* marker=nullptr;
    template<class F> F* api(sl::Feature id,const char* name) {
        void* fn=nullptr;
        require(getFeature(id,name,fn),name);
        if (!fn) throw std::runtime_error(name);
        return reinterpret_cast<F*>(fn);
    }
    void mark(sl::PCLMarker step) {
        require(marker(step,*token),"slPCLSetMarker");
    }
    void untag() {
        if (!tagged) return;
        sl::ResourceTag tags[]={{nullptr,sl::kBufferTypeHUDLessColor,sl::eValidUntilPresent},
                                {nullptr,sl::kBufferTypeMotionVectors,sl::eValidUntilPresent},
                                {nullptr,sl::kBufferTypeDepth,sl::eValidUntilPresent}};
        require(setTag(*token,view,tags,unsigned(std::size(tags)),nullptr),"slSetTagForFrame (clear)");
        tagged=false;
    }
    ~Impl() {
        if (enabled) configure(view,sl::DLSSGOptions{});
        proxy.Reset();
        if (started) shutdown();
        if (mod) FreeLibrary(mod);
    }
};
std::filesystem::path NativeFg::directory() {
    wchar_t file[32768]{};
    const DWORD n=GetModuleFileNameW(nullptr,file,DWORD(std::size(file)));
    if (!n || n>=std::size(file)) throw Error("Cannot locate executable");
    return std::filesystem::path(file).parent_path();
}
bool NativeFg::communityLoaded() {
    return GetModuleHandleW(L"sm86_backend.dll")!=nullptr;
}

fg::Community NativeFg::prepareRuntime(const std::filesystem::path& path,const DXGI_ADAPTER_DESC1* adapter) {
    const auto model=path/L"nvngx_dlssg.dll";
    WINTRUST_FILE_INFO file{};
    file.cbStruct=sizeof(file);
    file.pcwszFilePath=model.c_str();
    WINTRUST_DATA trust{};
    trust.cbStruct=sizeof(trust);
    trust.dwUIChoice=WTD_UI_NONE;
    trust.dwUnionChoice=WTD_CHOICE_FILE;
    trust.pFile=&file;
    trust.dwProvFlags=WTD_CACHE_ONLY_URL_RETRIEVAL;
    GUID action=WINTRUST_ACTION_GENERIC_VERIFY_V2;
    if (WinVerifyTrust(nullptr,&action,&trust)!=ERROR_SUCCESS)
        throw Error("Missing or invalid Authenticode signature on nvngx_dlssg.dll",fg::Issue::library);

    // Optional community integrations are installed by the owner in a separate
    // app folder. Never search a game, the working directory or the system PATH.
    const auto here=directory();
    const bool resident=communityLoaded();
    const auto community=fg::settings(here,resident,[&]{return needsCommunityExtension(adapter);});
    if (!community.valid) throw Error("Invalid SM86 configuration",fg::Issue::configuration);
    if (community.configured && !resident) {
        for (const auto* required : {L"version.dll",L"dlssg_sm86/backend/sm86_backend.dll",
                                     L"dlssg_sm86/kernels/fg_kernels.dll",L"dlssg_sm86/runtime/nvngx_dlssg.dll"}) {
            if (!std::filesystem::is_regular_file(here/required))
                throw Error("Incomplete SM86 installation: "+std::filesystem::path(required).filename().string());
        }
        // Keep the user-supplied extension resident for the process lifetime.
        // No unload/reload while D3D12, Streamline or NGX objects still exist.
        const auto loader=here/L"version.dll";
        static const auto extension=LoadLibraryExW(loader.c_str(),nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!extension) throw Error(std::format("SM86 extension could not load ({})",GetLastError()));
        if (GetModuleHandleW(loader.c_str())!=extension)
            throw Error("SM86 loader does not match the application folder");
    }
    return community;
}

NativeFg::NativeFg(const std::filesystem::path& plugins) : p_(std::make_unique<Impl>()) {
    auto& p=*p_;
    const auto path=std::filesystem::absolute(plugins);
    // The secondary Streamline signature is specific to sl.* modules.
    for (auto file:{L"sl.interposer.dll",L"sl.common.dll",L"sl.reflex.dll",L"sl.pcl.dll",L"sl.dlss_g.dll"}) {
        const auto dll=path/file;
        if (!std::filesystem::is_regular_file(dll) || !sl::security::verifyEmbeddedSignature(dll.c_str()))
            throw Error("Missing or unsigned NVIDIA Streamline component: "+dll.filename().string(),fg::Issue::runtime);
    }
    p.community=prepareRuntime(path);
    p.folder=path.wstring();
    p.pluginPath=p.folder.c_str();
    p.mod=LoadLibraryExW((path/L"sl.interposer.dll").c_str(),nullptr,
                         LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!p.mod) throw std::runtime_error(std::format("Cannot load Streamline ({})",GetLastError()));
    p.shutdown=symbol<PFun_slShutdown>(p.mod,"slShutdown");
    p.getFeature=symbol<PFun_slGetFeatureFunction>(p.mod,"slGetFeatureFunction");
    p.setDevice=symbol<PFun_slSetD3DDevice>(p.mod,"slSetD3DDevice");
    p.supported=symbol<PFun_slIsFeatureSupported>(p.mod,"slIsFeatureSupported");
    p.upgrade=symbol<PFun_slUpgradeInterface>(p.mod,"slUpgradeInterface");
    p.getFrame=symbol<PFun_slGetNewFrameToken>(p.mod,"slGetNewFrameToken");
    p.setTag=symbol<PFun_slSetTagForFrame>(p.mod,"slSetTagForFrame");
    p.setConstants=symbol<PFun_slSetConstants>(p.mod,"slSetConstants");
    static constexpr sl::Feature features[]{sl::kFeatureDLSS_G,sl::kFeatureReflex,sl::kFeaturePCL};
    sl::Preferences pref{};
    pref.flags=sl::PreferenceFlags::eDisableCLStateTracking|sl::PreferenceFlags::eUseManualHooking|
               sl::PreferenceFlags::eUseDXGIFactoryProxy|sl::PreferenceFlags::eUseFrameBasedResourceTagging;
    pref.pathsToPlugins=&p.pluginPath;
    pref.numPathsToPlugins=1;
    pref.featuresToLoad=features;
    pref.numFeaturesToLoad=unsigned(std::size(features));
    pref.engine=sl::EngineType::eCustom;
    pref.engineVersion="dlss5it-" DLSS5IT_VERSION;
    pref.projectId="6146f5c2-6180-4b79-9c46-a10897749730";
    pref.renderAPI=sl::RenderAPI::eD3D12;
    pref.logMessageCallback=logMessage;
    require(symbol<PFun_slInit>(p.mod,"slInit")(pref,sl::kSDKVersion),"slInit");
    p.started=true;
}
NativeFg::~NativeFg()=default;
ID3D12Device* NativeFg::attach(ID3D12Device* device) {
    auto& p=*p_;
    // Resolve hardware support before creating a proxy. An unsupported laptop
    // keeps the original queue, device and swap chain for local interpolation.
    auto luid=device->GetAdapterLuid();
    sl::AdapterInfo gpu{};
    gpu.deviceLUID=reinterpret_cast<uint8_t*>(&luid);
    gpu.deviceLUIDSizeInBytes=sizeof(luid);
    require(p.supported(sl::kFeatureDLSS_G,gpu),"DLSS-G support");
    require(p.supported(sl::kFeatureReflex,gpu),"Reflex support");
    require(p.supported(sl::kFeaturePCL,gpu),"PCL support");
    p.nativeDevice=device;
    p.proxy=device;
    require(p.upgrade(reinterpret_cast<void**>(p.proxy.GetAddressOf())),"slUpgradeInterface (D3D12)");
    require(p.setDevice(device),"slSetD3DDevice");
    p.state=p.api<PFun_slDLSSGGetState>(sl::kFeatureDLSS_G,"slDLSSGGetState");
    p.configure=p.api<PFun_slDLSSGSetOptions>(sl::kFeatureDLSS_G,"slDLSSGSetOptions");
    p.reflex=p.api<PFun_slReflexSetOptions>(sl::kFeatureReflex,"slReflexSetOptions");
    p.sleep=p.api<PFun_slReflexSleep>(sl::kFeatureReflex,"slReflexSleep");
    p.marker=p.api<PFun_slPCLSetMarker>(sl::kFeaturePCL,"slPCLSetMarker");
    require(p.state(p.view,p.caps,nullptr),"slDLSSGGetState (capabilities)");
    if (maximum()<2) throw Error("DLSS-G reports no intermediate frames",fg::Issue::gpu);
    return p.proxy.Get();
}
unsigned NativeFg::reportedExtraLimit() const { return p_->caps.numFramesToGenerateMax; }
fg::Community NativeFg::communitySettings() const { return p_->community; }
unsigned NativeFg::maximum() const { return fg::maximum(reportedExtraLimit(),p_->community); }
unsigned NativeFg::minimumDimension() const { return p_->caps.minWidthOrHeight; }
bool NativeFg::dynamic() const { return p_->caps.bIsDynamicMFGSupported==sl::eTrue; }
std::string NativeFg::diagnostics() const {
    // Additional observations only. Never replace the result of the device
    // support check, even when the SDK cannot return its feature requirements.
    sl::FeatureRequirements req{};
    const auto result=symbol<PFun_slGetFeatureRequirements>(p_->mod,"slGetFeatureRequirements")(sl::kFeatureDLSS_G,req);
    auto info=std::format("requirements={}",sl::getResultAsStr(result));
    if (result==sl::Result::eOk)
        info+=std::format(" os={} os_min={} driver={} driver_min={} hags_required={}",
            req.osVersionDetected.toStr(),req.osVersionRequired.toStr(),req.driverVersionDetected.toStr(),
            req.driverVersionRequired.toStr(),
            (unsigned(req.flags)&unsigned(sl::FeatureRequirementFlags::eHardwareSchedulingRequired))!=0);
    return info;
}
void NativeFg::upgrade(IDXGIFactory4** factory) {
    require(p_->upgrade(reinterpret_cast<void**>(factory)),"slUpgradeInterface (DXGI)");
}
void NativeFg::enable(unsigned multiplier,bool autoScale) {
    if (multiplier<2 || multiplier>maximum()) throw std::invalid_argument("DLSS-G multiplier unavailable");
    // The counter also includes frames presented on a disabled proxy chain.
    sl::DLSSGState discarded{};
    require(p_->state(p_->view,discarded,nullptr),"slDLSSGGetState (reset)");
    sl::ReflexOptions reflex{};
    reflex.mode=sl::ReflexMode::eLowLatency;
    require(p_->reflex(reflex),"slReflexSetOptions");
    sl::DLSSGOptions options{};
    options.mode=sl::DLSSGMode::eOn;
    options.numFramesToGenerate=multiplier-1;
    // Zero dynamic dimensions select the fixed SDK default (half output).
    if (autoScale) options.flags=sl::DLSSGFlags::eDynamicResolutionEnabled;
    const auto result=p_->configure(p_->view,options);
    if (result!=sl::Result::eOk) {
        p_->reflex(sl::ReflexOptions{});
        require(result,"slDLSSGSetOptions");
    }
    p_->enabled=true;
}
void NativeFg::disable() {
    p_->untag();
    if (!p_->enabled) return;
    require(p_->configure(p_->view,sl::DLSSGOptions{}),"slDLSSGSetOptions (off)");
    p_->enabled=false;
    require(p_->reflex(sl::ReflexOptions{}),"slReflexSetOptions (off)");
}
void NativeFg::begin() {
    auto& p=*p_;
    const auto i=++p.index;
    require(p.getFrame(p.token,&i),"slGetNewFrameToken");
    require(p.sleep(*p.token),"slReflexSleep");
    p.mark(sl::PCLMarker::eSimulationStart);
}
void NativeFg::tag(ID3D12GraphicsCommandList* list,ID3D12Resource* color,
                   ID3D12Resource* motion,ID3D12Resource* depth,bool reset) {
    auto& p=*p_;
    p.mark(sl::PCLMarker::eSimulationEnd);
    p.mark(sl::PCLMarker::eRenderSubmitStart);
    const auto c=color->GetDesc(),v=motion->GetDesc();
    sl::Constants k{};
    k.cameraAspectRatio=float(c.Width)/float(c.Height);
    k.cameraFOV=DirectX::XM_PI/3.f;
    k.cameraNear=.1f;
    k.cameraFar=100.f;
    const auto proj=DirectX::XMMatrixPerspectiveFovLH(k.cameraFOV,k.cameraAspectRatio,k.cameraFar,k.cameraNear);
    k.cameraViewToClip=matrix(proj);
    k.clipToCameraView=matrix(DirectX::XMMatrixInverse(nullptr,proj));
    k.clipToLensClip=k.clipToPrevClip=k.prevClipToClip=matrix(DirectX::XMMatrixIdentity());
    k.cameraPos={0,0,0}; k.cameraUp={0,1,0}; k.cameraRight={1,0,0}; k.cameraFwd={0,0,1};
    k.cameraPinholeOffset={0,0}; k.jitterOffset={0,0};
    k.mvecScale={1.f/float(v.Width),1.f/float(v.Height)};
    k.depthInverted=sl::eTrue;
    k.cameraMotionIncluded=sl::eTrue;
    k.motionVectors3D=sl::eFalse;
    k.reset=reset ? sl::eTrue : sl::eFalse;
    require(p.setConstants(k,*p.token,p.view),"slSetConstants");
    sl::Resource rgb{sl::ResourceType::eTex2d,color,D3D12_RESOURCE_STATE_COMMON};
    sl::Resource mv{sl::ResourceType::eTex2d,motion,D3D12_RESOURCE_STATE_COMMON};
    sl::Resource z{sl::ResourceType::eTex2d,depth,D3D12_RESOURCE_STATE_COMMON};
    const sl::Extent full{0,0,unsigned(c.Width),c.Height}, inputs{0,0,unsigned(v.Width),v.Height};
    sl::ResourceTag tags[]={{&rgb,sl::kBufferTypeHUDLessColor,sl::eValidUntilPresent,&full},
                            {&mv,sl::kBufferTypeMotionVectors,sl::eValidUntilPresent,&inputs},
                            {&z,sl::kBufferTypeDepth,sl::eValidUntilPresent,&inputs},
                            {nullptr,sl::kBufferTypeBackbuffer,sl::eValidUntilPresent,&full}};
    p.tagged=true;
    require(p.setTag(*p.token,p.view,tags,unsigned(std::size(tags)),list),"slSetTagForFrame");
}
void NativeFg::beforePresent() {
    p_->mark(sl::PCLMarker::eRenderSubmitEnd);
    p_->mark(sl::PCLMarker::ePresentStart);
}
NativeFg::State NativeFg::afterPresent() {
    auto& p=*p_;
    p.mark(sl::PCLMarker::ePresentEnd);
    sl::DLSSGState s{};
    require(p.state(p.view,s,nullptr),"slDLSSGGetState");
    p.untag();
    return {s.numFramesActuallyPresented,unsigned(s.status)};
}
}
