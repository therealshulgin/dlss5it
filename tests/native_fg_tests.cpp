// Opt-in hardware check. One real D3D12 swap chain, no captured desktop.
#include "native_fg.hpp"
#include "presenter.hpp"
#include <DirectXPackedVector.h>
#include <winternl.h>
#include <d3dkmthk.h>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <string_view>
#include <thread>

using namespace lens;
namespace {
constexpr unsigned width=960, height=540;
using Clock=std::chrono::steady_clock;
struct Window {
    HWND h{};
    explicit Window(bool active) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        h=CreateWindowExW(active?0:WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"DLSS5IT / DLSS-G",
                           WS_POPUP,40,40,width,height,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if (!h) throw std::runtime_error("Cannot open DLSS-G test window");
        ShowWindow(h,active?SW_SHOW:SW_SHOWNOACTIVATE);
        if (active) SetForegroundWindow(h);
    }
    ~Window() { DestroyWindow(h); }
    void pump() const {
        MSG m;
        while (PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (!IsWindow(h)) throw std::runtime_error("Window closed");
    }
};

template<class T> void upload(Gpu& gpu,ID3D12Resource* tex,const std::vector<T>& data) {
    gpu.upload(tex,{reinterpret_cast<const uint8_t*>(data.data()),data.size()*sizeof(T)});
}
bool present(Gpu& gpu,NativeFg& fg,Window& window,Presenter& out,unsigned factor,bool active,std::ostream& outLog) {
    auto* surface=out.target(width,height);
    auto vectors=gpu.make(width,height,DXGI_FORMAT_R16G16_FLOAT);
    auto depth=gpu.make(width,height,DXGI_FORMAT_R32_FLOAT);
    std::vector<uint32_t> rgb(width*height),mv(width*height);
    std::vector<float> z(width*height);
    uint64_t total=0;
    unsigned errors=0,extra=0,exact=0;
    int previous=0;
    constexpr int warm=20,count=90;
    fg.enable(factor);
    auto start=Clock::now();
    for (int i=0;i<warm+count;i++) {
        const auto due=Clock::now()+std::chrono::microseconds(33333);
        window.pump();
        if ((GetForegroundWindow()==window.h)!=active)
            throw std::runtime_error("Focus perdu. Relancer et laisser la mire au premier plan.");
        fg.begin();
        if (i==warm) start=Clock::now();
        const int center=int(width/2)+int(std::sin(i*.055)*width*.34);
        const unsigned delta=DirectX::PackedVector::XMConvertFloatToHalf(i?float(previous-center):0.f);
        previous=center;
        for (int y=0;y<int(height);y++) for (int x=0;x<int(width);x++) {
            const unsigned j=y*width+x;
            const bool object=std::abs(x-center)<74 && std::abs(y-int(height/2))<86;
            const bool line=!(x%40) || !(y%40);
            rgb[j]=object ? ((x-center+80)%24<8 ? 0xffd675ffu : 0xfffaeb76u)
                          : (line ? 0xff452e28u : 0xff201510u);
            mv[j]=object ? delta : 0;
            z[j]=object ? .6f : .03f;
        }
        upload(gpu,surface,rgb);
        upload(gpu,vectors.Get(),mv);
        upload(gpu,depth.Get(),z);
        auto* list=gpu.begin();
        fg.tag(list,surface,vectors.Get(),depth.Get(),!i);
        out.copy(list);
        fg.beforePresent();
        const bool ok=out.flip();
        auto data=fg.afterPresent();
        if (i<warm || !ok || data.status || data.presented!=(active ? factor : 1))
            std::cout<<"frame="<<i<<" focused="<<(GetForegroundWindow()==window.h)<<" accepted="<<ok<<" reported="<<data.presented<<" status="<<data.status<<'\n';
        if (i>=warm) {
            errors+=(!ok || data.status!=0 || !data.presented || data.presented>factor);
            total+=data.presented;
            extra+=(data.presented>1);
            exact+=(data.presented==factor);
        }
        std::this_thread::sleep_until(due);
    }
    auto elapsed=std::chrono::duration<double>(Clock::now()-start).count();
    fg.disable();
    gpu.begin(); gpu.finish();
    const bool ok=active ? fg::confirmed(count,total,exact,errors,factor) : (!errors && !extra && total==count);
    outLog<<"source="<<count<<" reported="<<total<<" extra_samples="<<extra<<" errors="<<errors
          <<" seconds="<<elapsed<<" ratio="<<double(total)/count<<" requested="<<factor
          <<" exact_samples="<<exact<<" verdict="<<(!ok?"INCONCLUSIVE":active?"CONFIRMED":"BACKGROUND_OK")<<'\n';
    return ok;
}

// Read the scheduler for the actual D3D12 device, not a registry preference
// that might belong to the integrated GPU or require a reboot.
std::string_view hardwareScheduling(LUID luid) {
    D3DKMT_OPENADAPTERFROMLUID open{};
    open.AdapterLuid=luid;
    if (D3DKMTOpenAdapterFromLuid(&open)<0) return "unknown";
    D3DKMT_WDDM_2_7_CAPS caps{};
    D3DKMT_QUERYADAPTERINFO query{};
    query.hAdapter=open.hAdapter;
    query.Type=KMTQAITYPE_WDDM_2_7_CAPS;
    query.pPrivateDriverData=&caps;
    query.PrivateDriverDataSize=sizeof(caps);
    const auto status=D3DKMTQueryAdapterInfo(&query);
    D3DKMT_CLOSEADAPTER close{open.hAdapter};
    D3DKMTCloseAdapter(&close);
    if (status<0) return "unknown";
    if (!caps.HwSchSupported) return "unsupported";
    return caps.HwSchEnabled ? "on" : "off";
}

struct Result {
    int code;
    std::string message;
};

Result run(const std::filesystem::path& here,const std::filesystem::path& plugins,
           bool portable,std::wstring_view flag,std::ostream& report) {
    const auto community=fg::settings(here);
    report<<"sm86_config="<<community.configured;
    if (community.configured) report<<" extra_limit="<<community.generatedLimit;
    report<<'\n';
    std::unique_ptr<NativeFg> native;
    std::string_view hags="unknown";
    std::string adapter;
    Result result{0,{}};
    unsigned testing=0,best=0;
    std::string confirmed;
    try {
        native=std::make_unique<NativeFg>(plugins);
        const auto effective=native->communitySettings();
        report<<"sm86_applied="<<effective.configured<<'\n';
        adapter=Gpu::adapterInfo();
        report<<adapter<<'\n';
        Gpu gpu(false,[&](ID3D12Device* device) {
            hags=hardwareScheduling(device->GetAdapterLuid());
            report<<"hags="<<hags<<'\n';
            return native->attach(device);
        });
        const unsigned last=native->maximum();
        const unsigned reportedLimit=native->reportedExtraLimit();
        report<<"max="<<last<<" dynamic="<<native->dynamic()
              <<" min="<<native->minimumDimension()<<" runtime_extra_max="<<reportedLimit<<'\n';
        if (portable || !flag.empty()) {
            const bool active=flag!=L"--background";
            Window window(active);
            Presenter out(gpu,window.h,native.get());
            for (unsigned mult=2;mult<=last;++mult) {
                testing=mult;
                report<<"testing="<<mult<<'\n';
                if (!present(gpu,*native,window,out,mult,active,report)) {
                    // Finish the remaining modes if the SDK is still usable.
                    result={1,"Un ou plusieurs facteurs n’ont pas été confirmés."};
                } else if (active) {
                    best=mult;
                    if (!confirmed.empty()) confirmed+=", ";
                    confirmed+=std::to_string(mult)+"×";
                }
                testing=0;
            }
            if (portable && last<6) {
                for (unsigned mult=last+1;mult<=6;++mult)
                    report<<"requested="<<mult<<" verdict=SKIPPED reason="
                          <<(reportedLimit<mult-1?"runtime_limit":"sm86_limit")<<'\n';
                result.message+="\nPlafond de cet essai "+std::to_string(last)+"×";
                result.message+=reportedLimit<=effective.generatedLimit ?
                    " (limite signalée par Streamline)." : " (limite configurée dans SM86).";
            }
        }
    } catch (const NativeFg::Error& e) {
        result={testing?1:3,std::string(fg::explanation(e.issue,false))+"\n"+e.what()};
    } catch (const std::exception& e) {
        result={1,std::string("Test non concluant.\n")+e.what()};
    }
    if (testing) {
        report<<"requested="<<testing<<" verdict=INCONCLUSIVE reason=interrupted\n";
        result.message="Essai interrompu à "+std::to_string(testing)+"×.\n"+result.message;
    }
    if (portable) {
        report<<"best_confirmed="<<best<<'\n';
        if (best) {
            result.message="Facteurs confirmés par Streamline · "+confirmed+"\n"+result.message+
                           "\nLe compteur ne mesure ni les images visibles ni la latence.";
        }
    }
    // A failed slInit or file check should still identify the detected card.
    if (!native) {
        try { adapter=Gpu::adapterInfo(); }
        catch (const std::exception&) { adapter="GPU inconnu"; }
        report<<adapter<<'\n';
    }
    // Snapshot while the SDK is still alive, also on a refused adapter.
    const bool loader=GetModuleHandleW((here/L"version.dll").c_str())!=nullptr;
    const bool backend=NativeFg::communityLoaded();
    report<<"sm86_loader="<<loader<<"\nsm86_backend="<<backend<<'\n';
    if (native && portable) {
        report<<"sl_dlssg_module="<<(GetModuleHandleW(L"sl.dlss_g.dll")!=nullptr)<<'\n';
        try { report<<native->diagnostics()<<'\n'; }
        catch (const std::exception&) { report<<"sl_diagnostics=unknown\n"; }
    }
    native.reset();
    if (hags=="off" && result.code!=0)
        result.message+="\nLa planification GPU accélérée est désactivée sur cette carte.";
    if (community.configured) {
        std::error_code ec;
        const auto size=std::filesystem::file_size(here/L"dlssg_sm86/logs/dlssg_sm86.log",ec);
        const auto log=ec ? (ec==std::errc::no_such_file_or_directory ? "missing" : "unknown") :
                            (size ? "present" : "empty");
        report<<"sm86_log="<<log<<'\n';
        result.message+=loader ? "\n\nSM86 · Chargeur local détecté." : "\n\nSM86 · Chargeur local non détecté.";
        result.message+=backend ? " Module détecté." : " Module non détecté au relevé.";
        if (!result.code && (loader || backend)) result.message+="\nVérifier le moteur dans le journal SM86.";
    }
    if (portable || result.code)
        report<<"RESULT="<<(result.code==0?"EXTRA_PRESENTS":result.code==3?"UNAVAILABLE":"INCONCLUSIVE")
              <<'\n'<<result.message<<'\n';
    if (!adapter.empty()) result.message=adapter.substr(0,adapter.find(" | "))+"\n\n"+result.message;
    return result;
}

void showResult(const Result& result,const std::filesystem::path& path) {
    wchar_t text[2048]{};
    if (!MultiByteToWideChar(CP_UTF8,0,result.message.c_str(),-1,text,int(std::size(text))))
        wcscpy_s(text,L"Consulter les détails dans la console.");
    std::wstring body=text;
    if (!path.empty()) body+=L"\n\nRapport enregistré dans\n"+path.wstring();
    MessageBoxW(nullptr,body.c_str(),L"DLSS5IT · Diagnostic DLSS-G",
                MB_OK | MB_SETFOREGROUND | (result.code ? MB_ICONWARNING : MB_ICONINFORMATION));
}
}

int wmain(int argc, wchar_t** argv) try {
    const bool interactive=argc==1;
    const auto first=argc>=2 ? std::wstring_view(argv[1]) : std::wstring_view{};
    const bool suite=first==L"--suite-report";
    const bool portable=interactive || suite || first==L"--report-only";
    const auto flag=argc==3 ? std::wstring_view(argv[2]) : std::wstring_view{};
    if (argc>3 || (argc==3 && (portable || (flag!=L"--foreground" && flag!=L"--background")))) {
        std::cerr<<"native-fg-tests [--report-only | --suite-report | <Streamline bin/x64> [--foreground|--background]]\n";
        return 2;
    }
    const auto here=NativeFg::directory();
    if (!portable) return run(here,argv[1],false,flag,std::cout).code;
    const auto filename=suite?"diagnostic-mire-6x.txt":"diagnostic-dlssg.txt";
    const auto path=here/filename;
    std::ofstream file(path,std::ios::binary);
    if (!file) throw std::runtime_error(std::string("Impossible de créer ")+filename+
                                        ". Extraire le kit dans un dossier accessible en écriture.");
    file.exceptions(std::ios::badbit|std::ios::failbit);
    file<<std::unitbuf<<"\xEF\xBB\xBF" "DLSS5IT / DLSS-G / Streamline 2.14.16 / D3D12 / diagnostic 3\n";
    std::cout<<"DLSS5IT - Laisser la mire au premier plan. Rapport dans "<<filename<<'\n';
    const auto result=run(here,here/L"local/streamline-2.14.16/bin/x64",true,flag,file);
    file.close();
    if (interactive) showResult(result,path);
    return result.code;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    if (argc==1) showResult({1,e.what()},{});
    return 1;
}
