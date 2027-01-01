// What the Live worker hands to FSR: both raw captures, in order, and never the
// same picture twice. A probe takes the place of the generator, without AMD.
#define LENS_CAMERA 1
#include "pan_scene.hpp"
#include <windows.h>
namespace {
BOOL fakeMonitor(HMONITOR,LPMONITORINFO) { return TRUE; }
BOOL fakeDisplay(LPCWSTR,DWORD,DEVMODEW* mode) { mode->dmDisplayFrequency=60; return TRUE; }
}
#undef GetMonitorInfoW
#define GetMonitorInfoW fakeMonitor
#undef EnumDisplaySettingsW
#define EnumDisplaySettingsW fakeDisplay
#include "fsr_fg.hpp"
#include <functional>
namespace lens {
struct Handed { Pixels previous,current,from,to; };
inline std::function<void(Handed)> handed;
struct ProbeFsr {
    Gpu& gpu;
    Texture out;
    ProbeFsr(Gpu& g,const std::filesystem::path&):gpu(g) {}
    void clear() {}
    void invalidate() {}
    ID3D12Resource* interpolate(ID3D12Resource* previous,ID3D12Resource* current,CapturePair c,ID3D12Resource*,double,
                                std::span<const HudRegion> ={},Blend* =nullptr) {
        handed({gpu.read(previous),gpu.read(current),gpu.read(c.previous),gpu.read(c.current)});
        const auto d=current->GetDesc();
        if (!out) out=gpu.make(UINT(d.Width),d.Height,DXGI_FORMAT_R8G8B8A8_UNORM,true);
        return out.Get();
    }
};
}
#define FsrFg ProbeFsr
#include "live_worker_fixture.hpp"
#undef FsrFg
#include <format>

int main() try {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    std::cout<<std::unitbuf;
    const auto root=fs::current_path()/std::format("fsr-inputs-{}",GetCurrentProcessId());
    fs::create_directories(root);
    constexpr int captures=60;
    const Pan pan(testWidth,testHeight,8,0,captures);
    std::mutex lock;
    std::vector<Handed> pairs;
    handed=[&](Handed h) { std::lock_guard guard(lock); pairs.push_back(std::move(h)); };
    between=[](Pixels) {};
    period=333333;
    controlled=true;      // The effect replaces every picture by a flat grey.
    permitted=1000000;
    for (float scale:{1.f,.5f}) {
        started=0;
        camera=[&](int n) { return pan.at(2*std::min(n,captures)-2); };
        allowed=1;
        Studio studio(root,fs::path{});
        Settings c;
        c.fsr=true;
        c.scale=scale;
        studio.update(c,viewport());
        studio.send(Task::Live);
        wait(studio,[](const auto& s) { return s.firstFrame; });
        int seen=0;
        for (int n=2;n<=10;++n) {
            { std::lock_guard guard(lock); pairs.clear(); }
            allowed=n;
            wait(studio,[&](const auto& s) { return s.distinct>=uint64_t(n); });
            std::lock_guard guard(lock);
            for (const auto& p:pairs) {
                ++seen;
                if (p.to!=pan.at(2*n-2) || p.from!=pan.at(2*n-4))
                    throw std::runtime_error(std::format("FSR did not get the two raw captures of pair {} at {}",n,scale));
                require(p.current!=p.to && p.previous!=p.from,"The fixture effect left the picture alone");
            }
        }
        require(seen>=7,"Too few pairs");
        std::cout<<std::format("scale {}: {} pairs, both raw captures in order\n",scale,seen);
    }
    {
        // A desktop that publishes every picture twice, with a new timestamp.
        started=0;
        camera=[&](int n) { return pan.at(2*std::min((n-1)/2,captures/2)); };
        allowed=1;
        Studio studio(root,fs::path{});
        Settings c;
        c.fsr=true;
        studio.update(c,viewport());
        studio.send(Task::Live);
        wait(studio,[](const auto& s) { return s.firstFrame; });
        { std::lock_guard guard(lock); pairs.clear(); }
        for (int n=2;n<=12;++n) { allowed=n; Sleep(120); }
        std::lock_guard guard(lock);
        int same=0;
        for (const auto& p:pairs) same+=p.from==p.to;
        std::cout<<std::format("doubled captures: {} pairs, {} without any change\n",pairs.size(),same);
        require(!pairs.empty() && !same,"FSR drew an image between two identical captures");
    }
    fs::remove_all(root);
    std::cout<<"PASS\n";
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
