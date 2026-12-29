#include "preferences.hpp"
#include <iostream>
#include <format>

void require(bool ok) {
    if (!ok) throw std::runtime_error("Unexpected probe result");
}

#ifdef LENS_DLSSG
#include "native_fg.hpp"
#include "adaptive_scale.hpp"
#include "adapter_selection.hpp"
namespace stats {
using namespace lens;
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
struct Probe {
    Status s{};
    AdaptiveScale adaptive;
    struct {
        FrameSample sample{};
        bool changed=false;
        Clock::time_point acquired{},start{};
    } pendingOutput;
    unsigned nativeMode=2;
    int available=0;
    bool resetLive=false;
    Clock::time_point retryPresentAt{};
    void submitted(bool,Clock::time_point){}
    FrameSample captured{};
    void record(FrameSample f,bool){ captured=f; }
    struct Stage {
        bool pending(){return true;}
        struct Result {
            int spare=0;
            unsigned generated=1,factor=2;
            std::array<Clock::time_point,5> intermediateEnds{};
            uint64_t submissions=1,tick=1;
            int64_t qpc=1;
            double copyMs=0,gpuMs=0,waitMs=0;
            bool presented=true,cancelled=false;
            Clock::time_point ended{},flip{};
        } r;
        Result take(){return r;}
    } mock;
    Stage* stage=&mock;
    std::deque<double> costs;
#include "collect.inc"
    void frame(double producer, double output) {
        struct {double t; double elapsedMs()const{return t;}} gpu{producer};
        const double gpuStart=0,intervalMs=1000./30;
        const bool autoScale=true, distinct=true,setup=false,cut=false,detached=false,evaluated=true;
        struct {double gpuMs=0;} anchor;
#include "sample.inc"
#include "push.inc"
#include "p95.inc"
        // FrameSample.gpuMs is initialized from s.gpuMs at studio.cpp:1545.
        pendingOutput.sample={};
        pendingOutput.sample.gpuMs=s.gpuMs;
        mock.r.gpuMs=output;
        collectOutput();
    }
};
void scenario(double producer,double output,float expected) {
    Probe p;
    p.adaptive.reset(1.f,60);
    for (unsigned i=0;i<30;++i) p.frame(producer,output);
    std::cout << "producer=" << producer << " output=" << output
              << " accepted=" << p.s.nativeFrames << " frameSample=" << p.captured.gpuMs
              << " status=" << p.s.gpuMs << " p95=" << p.s.p95 << " scale=" << p.adaptive.scale() << '\n';
    require(p.captured.gpuMs==producer+output && p.s.gpuMs==producer &&
            p.s.nativeFrames==30 && p.s.p95==producer && p.adaptive.scale()==expected);
}
}

namespace inventory {
using namespace lens;
constexpr auto ada=L"NVIDIA GeForce RTX 4090", newer=L"NVIDIA GeForce RTX 5090";
std::vector<const wchar_t*> pnp;
bool optIn=false;
struct SP_DEVINFO_DATA {DWORD cbSize,index;};
using HDEVINFO=void*;
constexpr DWORD GUID_DEVCLASS_DISPLAY=0,DIGCF_PRESENT=0,SPDRP_HARDWAREID=0,SPDRP_DEVICEDESC=1;
HDEVINFO SetupDiGetClassDevsW(...){return nullptr;}
void SetupDiDestroyDeviceInfoList(HDEVINFO){}
BOOL SetupDiEnumDeviceInfo(HDEVINFO,DWORD i,SP_DEVINFO_DATA* info){
    if(i>=pnp.size()){SetLastError(ERROR_NO_MORE_ITEMS);return FALSE;}
    info->index=i;return TRUE;
}
BOOL SetupDiGetDeviceRegistryPropertyW(HDEVINFO,SP_DEVINFO_DATA* info,DWORD key,DWORD*,BYTE* out,DWORD size,DWORD*) {
    wcscpy_s(reinterpret_cast<wchar_t*>(out), size/sizeof(wchar_t),
             key==SPDRP_DEVICEDESC?pnp[info->index]:L"PCI\\VEN_10DE&DEV_0000");
    return TRUE;
}
DWORD GetEnvironmentVariableW(const wchar_t* name,wchar_t* out,DWORD) {
    require(std::wstring_view(name)==L"DLSS5IT_SM86_ADA");
    out[0]=L'1'; return optIn ? 1 : 0;
}
#include "decision.inc"
template<class T> struct ComPtr {
    T* p=nullptr;
    T* operator->(){return p;}
    explicit operator bool() const {return p!=nullptr;}
    T** operator&(){return &p;}
};
struct IDXGIAdapter3 {
    const wchar_t* name;
    HRESULT GetDesc1(DXGI_ADAPTER_DESC1* d) {
        d->VendorId=0x10de;
        wcscpy_s(d->Description,name);
        return S_OK;
    }
};
std::array<IDXGIAdapter3,2> ordered;
struct IDXGIFactory6 {
    HRESULT EnumAdapterByGpuPreference(UINT i,DXGI_GPU_PREFERENCE,IDXGIAdapter3** p) {
        if(i>=ordered.size()) return DXGI_ERROR_NOT_FOUND;
        *p=&ordered[i];return S_OK;
    }
};
HRESULT CreateDXGIFactory2(UINT,IDXGIFactory6** out) {
    static IDXGIFactory6 fake;
    *out=&fake; return S_OK;
}
#undef IID_PPV_ARGS
#define IID_PPV_ARGS(pp) pp
#include "select.inc"
void checkOrder(bool pnpAda,bool dxgiAda,bool enabled,bool expected){
    pnp={pnpAda?ada:newer,pnpAda?newer:ada};
    ordered[0].name=dxgiAda?ada:newer;
    ordered[1].name=dxgiAda?newer:ada;
    optIn=enabled;
    const auto request=needsCommunityExtension();
    const auto actual=selectAdapter()->name;
    std::cout << "optIn=" << optIn << " firstPnP=" << (pnpAda?4090:5090)
              << " selectedDXGI=" << (actual==ada?4090:5090) << " requestSM86=" << request << '\n';
    require(request==expected && actual==ordered[0].name);
}
using Error=NativeFg::Error;
bool communityLoaded(){ return false; }
HMODULE LoadLibraryExW(LPCWSTR,HANDLE,DWORD){throw std::logic_error("Unexpected load");}
HMODULE GetModuleHandleW(LPCWSTR){throw std::logic_error("Unexpected module query");}
fg::Community policy(const fs::path& here){
#include "prepare.inc"
}
void ini(const char* label,int enabled,int cap,unsigned expected) {
    pnp={newer}; optIn=false;
    require(!needsCommunityExtension());
    const auto here=fs::current_path()/label;
    fs::create_directories(here);
    if(enabled>=0) {
        std::ofstream out(here/"dlssg_sm86.ini");
        out << "[General]\nEnabled=" << enabled << "\n[FrameGeneration]\nEngine=DLSS\nMaxGeneratedFrames=" << cap << '\n';
        require(out.good());
    }
    std::cout << "PnP=5090 SM86=inactive extraReported=3 ini=" << label;
    try {
        unsigned limit=policy(here).generatedLimit;
        unsigned count=3;
        struct { unsigned maxFactor=1; } result,*p=&result;
#include "limit.inc"
        std::cout << " maxFactor=" << p->maxFactor << '\n';
        require(p->maxFactor==expected);
    } catch (const Error& e) {
        std::cout << " error=" << e.what() << '\n';
        require(!expected && e.issue==fg::Issue::configuration);
    }
}
}
#endif

int main() {
    lens::Preferences pref;
    auto& settings=pref.current.settings;
    settings.mfg=4; settings.generationBudgetMs=20;
#ifdef LENS_DLSSG
    settings.nativeMultiplier=6;
    settings.nativeAdaptive=settings.nativeParallel=true;
    constexpr auto filename="on.txt";
#else
    constexpr auto filename="off.txt";
#endif
    const auto payload=pref.encode();
    const auto restored=lens::Preferences::decode(payload).current.settings;
    require(restored.mfg==4 && restored.generationBudgetMs==20);
    std::ofstream(filename,std::ios::binary) << payload;
    std::cout << filename << " localMFG=" << restored.mfg << " budget=" << restored.generationBudgetMs << '\n';
#ifdef LENS_DLSSG
    require(restored.nativeMultiplier==1 && !restored.nativeAdaptive && !restored.nativeParallel);
    std::cout << "Native settings reset on decode\n";
    stats::scenario(18,0,.875f);
    stats::scenario(10,8,1.f);
    stats::scenario(10,2,1.f);
    stats::scenario(15,3,.875f);
    inventory::checkOrder(true,true,true,true);
    inventory::checkOrder(false,true,true,false);
    inventory::checkOrder(false,false,true,false);
    inventory::checkOrder(true,false,true,true);
    inventory::checkOrder(true,true,false,false);
    inventory::ini("absent",-1,0,4);
    inventory::ini("disabled",0,1,4);
    inventory::ini("cap1",1,1,2);
    inventory::ini("invalid",1,0,0);
#endif
}
