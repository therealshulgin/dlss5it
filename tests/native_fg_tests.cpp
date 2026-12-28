// Opt-in hardware check. One real D3D12 swap chain, no captured desktop.
#include "native_fg.hpp"
#include "presenter.hpp"
#include <DirectXPackedVector.h>
#include <chrono>
#include <cmath>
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
void present(Gpu& gpu,NativeFg& fg,unsigned factor,bool active) {
    Window window(active);
    Presenter out(gpu,window.h,&fg);
    auto* surface=out.target(width,height);
    auto vectors=gpu.make(width,height,DXGI_FORMAT_R16G16_FLOAT);
    auto depth=gpu.make(width,height,DXGI_FORMAT_R32_FLOAT);
    std::vector<uint32_t> rgb(width*height),mv(width*height);
    std::vector<float> z(width*height);
    unsigned total=0,errors=0,extra=0;
    int previous=0;
    constexpr int warm=20,count=90;
    fg.enable(factor);
    auto start=Clock::now();
    for (int i=0;i<warm+count;i++) {
        const auto due=Clock::now()+std::chrono::microseconds(33333);
        window.pump();
        if ((GetForegroundWindow()==window.h)!=active) throw std::runtime_error("Unexpected foreground window");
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
            errors+=(!ok || data.status!=0);
            total+=data.presented;
            extra+=(data.presented>1);
        }
        std::this_thread::sleep_until(due);
    }
    auto elapsed=std::chrono::duration<double>(Clock::now()-start).count();
    fg.disable();
    gpu.begin(); gpu.finish();
    std::cout<<"source="<<count<<" reported="<<total<<" extra_samples="<<extra<<" errors="<<errors
             <<" seconds="<<elapsed<<" ratio="<<double(total)/count<<'\n';
    if (errors || (active ? (!extra || total<=count) : (extra || total!=count)))
        throw std::runtime_error("Unexpected native presentation count or status");
}
}
int wmain(int argc, wchar_t** argv) try {
    if (argc<2 || argc>3) {
        std::cerr<<"native-fg-tests <Streamline bin/x64> [--foreground|--background]\n";
        return 2;
    }
    std::cout<<std::unitbuf;
    NativeFg fg(argv[1]);
    Gpu gpu(false,[&](ID3D12Device* device){ return fg.attach(device); });
    std::cout<<gpu.info()<<'\n';
    std::cout<<"max="<<fg.maximum()<<" dynamic="<<fg.dynamic()<<" min="<<fg.minimumDimension()<<'\n';
    if (argc==3) {
        const bool active=std::wstring_view(argv[2])==L"--foreground";
        if (!active && std::wstring_view(argv[2])!=L"--background") return 2;
        for (unsigned mult=2;mult<=fg.maximum();++mult) present(gpu,fg,mult,active);
        if (fg.maximum()<2) throw std::runtime_error("No native mode available");
    }
    return 0;
} catch(const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1; }
