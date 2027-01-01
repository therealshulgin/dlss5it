// The images that the Live worker really sends between two captures, with AMD's
// runtime, against the exact ones. The effect copies its input.
#define LENS_CAMERA 1
#include "pan_scene.hpp"
#include <windows.h>
namespace {
// The plan must not depend on the monitor of the machine that runs the test.
BOOL fakeMonitor(HMONITOR,LPMONITORINFO) { return TRUE; }
BOOL fakeDisplay(LPCWSTR,DWORD,DEVMODEW* mode) { mode->dmDisplayFrequency=60; return TRUE; }
}
#undef GetMonitorInfoW
#define GetMonitorInfoW fakeMonitor
#undef EnumDisplaySettingsW
#define EnumDisplaySettingsW fakeDisplay
#include "live_worker_fixture.hpp"
#include <format>

namespace {
struct Midpoint { double psnr; int lost; };
struct Run {
    static constexpr int captures=24;
    Pan pan;
    std::mutex lock;
    std::vector<Midpoint> images;
    uint64_t frames=1;
    std::optional<Studio> studio;
    Run(const fs::path& root,int step,float scale):pan(testWidth,testHeight,step,0,captures) {
        pan.overlay();
        allowed=1;
        camera=[this](int n) { return pan.at(2*n-2); };
        // Only one capture is ever pending: this one precedes capture `allowed`.
        between=[this](Pixels image) {
            const auto truth=pan.at(2*allowed-3);
            Midpoint m{pan.psnr(image,truth),0};
            for (auto i:pan.ink) for (int c=0;c<3;++c) if (std::abs(image[i+c]-truth[i+c])>8) { ++m.lost; break; }
            std::lock_guard guard(lock);
            images.push_back(m);
        };
        Settings config;
        config.fsr=true;
        config.scale=scale;
        studio.emplace(root,fs::path{});
        studio->update(config,viewport());
        studio->send(Task::Live);
        const auto first=wait(*studio,[](const auto& s) { return s.firstFrame; });
        require(first.fsrAvailable,"AMD's runtime did not load");
    }
    // One more capture. The row of its pair, and what was sent in between.
    std::pair<FrameSample,std::vector<Midpoint>> next() {
        { std::lock_guard guard(lock); images.clear(); }
        ++allowed;
        ++frames;
        wait(*studio,[&](const auto& s) { return s.distinct>=frames; });
        std::lock_guard guard(lock);
        return {studio->recentMeasurements().back(),images};
    }
};

void quality(const fs::path& root,int step,float scale) {
    period=333333;
    Run run(root,step,scale);
    double worst=99,slowest=0;
    int lost=0,seen=0;
    for (int i=1;i<Run::captures;++i) {
        const auto [row,images]=run.next();
        require(images.size()<=1 && row.fsrEvaluated==!images.empty(),"A midpoint without its measure");
        for (const auto& m:images) {
            worst=std::min(worst,m.psnr);
            lost+=m.lost;
            ++seen;
        }
        slowest=std::max(slowest,row.fsrMs);
    }
    std::cout<<std::format("{} px per capture at {:.0f} %: {} midpoints of {}, worst {:.2f} dB, {} crosshair pixels lost, {:.2f} ms at most\n",
                           step,scale*100,seen,Run::captures-1,worst,lost,slowest);
    require(seen>=Run::captures-4,"Too few midpoints");
    require(worst>34 && lost*100<=seen*int(run.pan.ink.size()),"The worker sends a double image");
}

// A display that already shows every capture leaves no room for a midpoint.
void nothingWithoutMidpoint(const fs::path& root) {
    period=166667;
    Run run(root,16,1);
    for (int i=1;i<Run::captures;++i) {
        const auto [row,images]=run.next();
        require(images.empty() && !row.fsrEvaluated && !row.fsrMs,"FSR works without a planned midpoint");
    }
    std::cout<<"60 captures per second at 60 Hz: no midpoint and no FSR work\n";
}
} // namespace
int wmain(int argc,wchar_t** argv) try {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    std::cout<<std::unitbuf;
    require(argc==2,"Pass a root that holds local/fsr");
    // The worker writes logs and loads whatever it finds. Only give it AMD's DLL.
    const fs::path runtime="local/fsr/amd_fidelityfx_dx12.dll";
    const auto root=fs::canonical(fs::current_path())/std::format("fsr-worker-{}-{}",GetCurrentProcessId(),GetTickCount64());
    fs::create_directories((root/runtime).parent_path());
    fs::copy_file(fs::absolute(argv[1])/runtime,root/runtime);
    for (int step:{6,16,40}) for (float scale:{1.f,.5f}) quality(root,step,scale);
    nothingWithoutMidpoint(root);
    fs::remove_all(root);
    std::cout<<"PASS\n";
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
