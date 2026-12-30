// Optional, headless. Production worker with NGX and the GPU, with memory
// endpoints in place of Windows capture, the NR effect and the swap chain.
#include "texture_fg.hpp"
#include "native_fg.hpp"
#include <atomic>

namespace lens {
// Keep the real NGX calls up to the selected index. The test stops just
// before invoking that evaluation, without provoking a driver failure.
struct ProbeTextures : TextureFg {
    using TextureFg::TextureFg;
    inline static unsigned failAtIndex=0;
    inline static std::atomic<unsigned> directMasks{}, stagedMasks{}, noMasks{};
    ID3D12Resource* interpolate(ID3D12Resource* color,ID3D12Resource* vectors,ID3D12Resource* depth,
                               unsigned factor,unsigned index,bool seed,Gpu* context,
                               ID3D12GraphicsCommandList** deferred,std::span<const HudRegion> regions,
                               ID3D12Resource* autoHud) {
        if (!seed && index==failAtIndex) throw NativeFg::Error("Injected evaluation error");
        if (autoHud) {
            const auto d=autoHud->GetDesc(), view=color->GetDesc();
            const bool writable=(d.Flags&D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)!=0;
            if (d.Format!=DXGI_FORMAT_R32_UINT || d.Width!=view.Width || d.Height!=view.Height ||
                writable==bool(context))
                throw NativeFg::Error("Wrong automatic HUD surface or borrowed producer UAV");
            if (!seed) ++(context ? stagedMasks : directMasks);
        } else if (!seed) ++noMasks;
        return TextureFg::interpolate(color,vectors,depth,factor,index,seed,context,deferred,regions,autoHud);
    }
};
}
#define TextureFg ProbeTextures
#include "live_worker_fixture.hpp"
#undef TextureFg
namespace {
// Wait for one real endpoint after each switch before measuring a stable
// interval. The output worker must never see a mask from a recycled slot.
void automaticHud(const fs::path& root,bool parallel) {
    allowed=holdAt=spikeMs=flipCalls=0;
    period=333333;
    Settings c;
    c.nativeMultiplier=2;
    c.nativeParallel=parallel;
    c.autoHud=true;
    Studio studio(root,{});
    const auto view=viewport();
    studio.update(c,view);
    studio.send(Task::Live);
    auto advance=[&](int n) {
        const auto expected=fixture(n);
        allowed=n;
        auto result=wait(studio,[&](const Status& s) {
            const auto screen=displayed.load();
            return !s.nativeError.empty() ||
                   (s.distinct>=uint64_t(n) && screen && *screen==expected);
        });
        require(result.nativeError.empty(),"Native automatic HUD failed");
    };
    int number=0;
    for (bool enabled:{true,false,true}) {
        c.autoHud=enabled;
        studio.update(c,view);
        advance(number+=2);
        auto& masked=parallel ? ProbeTextures::stagedMasks : ProbeTextures::directMasks;
        const auto before=masked.load(), unmasked=ProbeTextures::noMasks.load();
        advance(number+=5);
        const auto active=masked.load()-before, inactive=ProbeTextures::noMasks.load()-unmasked;
        std::cout<<"worker_auto_hud parallel="<<parallel<<" enabled="<<enabled
                 <<" masked="<<active<<" unmasked="<<inactive<<'\n';
        require(enabled ? active>0 && !inactive : inactive>0 && !active,
                "Missing, stale or misrouted automatic HUD mask");
    }
}

// At 15 Hz a neural result may arrive between captures. An early redraw
// must not reset the generator before the next pair can be presented.
void slowAdaptive(const fs::path& root) {
    Settings c;
    c.adaptiveCadence=c.autoCalibrate=true;
    c.nativeMultiplier=2;
    c.nativeParallel=true;
    c.protectHud=true;
    allowed=1;
    holdAt=spikeMs=0;
    period=666667;
    Studio studio(root,{});
    studio.update(c,viewport());
    studio.send(Task::Live);
    for (int i=1;i<=22;i++) {
        allowed=i;
        auto frame=wait(studio,[&](auto s){return s.distinct==uint64_t(i) || !s.nativeError.empty();});
        require(frame.nativeError.empty(),"Native generation unavailable");
        Sleep(60);
    }
    const auto last=wait(studio,[](auto s){return s.corrected && !s.reused && !s.calibrating;});
    std::cout<<"slow_adaptive_inputs="<<last.distinct<<" generated="<<last.generated
             <<" calibrated_fps="<<last.calibratedFps<<'\n';
    require(last.distinct==22 && last.generated>=12 && last.calibratedFps>0,
            "Slow adaptive input repeatedly reset native interpolation");
    bool prior=false;
    int transitions=0,real=0;
    for (const auto& f:studio.takeMeasurements()) {
        require(!f.interrupted && f.presented,"Lost a real frame on the output queue");
        if (!f.fresh) continue;
        if (real && prior!=f.corrected) {
            require(!f.generated,"Interpolated between raw and corrected frames");
            ++transitions;
        }
        prior=f.corrected;
        ++real;
    }
    require(real==22 && transitions,"Incomplete raw-to-corrected sequence");
}
void finishPair(const fs::path& root,bool parallel,bool change,bool redraw=false) {
    allowed=5;
    period=333333;
    flipCalls=spikeMs=emptyReads=0;
    inHold=false;
    holdAt=5;
    fifth.store({});
    Settings c;
    c.nativeMultiplier=2;
    c.nativeAdaptive=true;
    c.nativeParallel=parallel;
    c.protectHud=true;
    c.hud[0]={.125f,.25f,.625f,.5f};
    const auto v=viewport();
    Studio s(root,{});
    struct Release { ~Release(){ holdAt=0; } } release;
    s.update(c,v);
    s.send(Task::Live);
    // At 30 Hz input and 60 Hz output the first four flips are reals.
    wait(s,[](auto x){return inHold.load() || !x.nativeError.empty();});
    require(inHold,"NGX unavailable");
    if (change) c.generationBudgetMs=20;
    if (redraw) c.gain=.8f;
    s.update(c,v);
    const auto start=emptyReads.load();
    // While an intermediate owns the output queue, request a repaint of
    // the same capture. It must not cancel the original real endpoint.
    if (redraw) {
        wait(s,[&](auto){return emptyReads>start;});
        Sleep(100);
    }
    holdAt=0;
    const auto last=wait(s,[&](auto){return emptyReads>=start+45;});
    if (redraw) {
        const auto rows=s.takeMeasurements();
        std::cout<<"redraw samples="<<rows.size()<<" flips="<<flipCalls<<" generated="<<last.generated<<'\n';
        require(rows.size()==6 && rows[4].presented && !rows[4].interrupted && rows[4].generated==1 &&
                rows[5].presented && !rows[5].fresh && !rows[5].generated && flipCalls==7,
                "Repaint cancelled the real frame of an in-flight pair");
        return;
    }
    const auto real=fixture(5);
    require(!last.cuts && last.distinct==5 && last.inferences==5 && last.generated==1 &&
            flipCalls==6 && *displayed.load()==real,"Lost real endpoint or repeated inference");
    require(last.activeGenerator==FrameGenerator::Nvidia && last.activeMultiplier==2,
            "Last DLSS-G group not reported as NVIDIA 2x");
    const auto mid=fifth.load();
    require(bool(mid),"No intermediate");
    for (unsigned y=testHeight/4;y<testHeight/2;y++)
        for (unsigned x=testWidth/8;x<5*testWidth/8;x++)
            for (unsigned k=0;k<3;k++) {
                const auto p=(y*testWidth+x)*4+k;
                require((*mid)[p]==real[p],"Generated HUD not protected");
            }
    const auto all=s.takeMeasurements();
    require(all.size()==5 && all.back().frame==last.frames && all.back().generated==1,
            "Missing presentation sample");
    const auto& row=all.back();
    require(last.frameMs==row.frameMs && row.synthesisMs>0 &&
            row.gpuMs>row.synthesisMs && last.gpuMs==row.gpuMs,
            "Display GPU excludes interpolation");
    std::vector<double> costs;
    for (const auto& item:all) {
        require(item.presented && !item.interrupted,"Interrupted group");
        costs.push_back(item.gpuMs);
    }
    std::sort(costs.begin(),costs.end());
    require(last.p95==costs[(costs.size()*95-1)/100],"Incomplete GPU percentile");
    std::cout<<"parallel="<<parallel<<" change="<<change<<" inputs="<<last.distinct
             <<" accepted="<<flipCalls<<" generated="<<last.generated<<" native_complete="<<last.nativeFrames
             <<" gpu_ms="<<last.gpuMs<<" sample_gpu_ms="<<row.gpuMs<<" p95="<<last.p95
             <<" last_real_ok=1 hud_ok=1\n";
}

// Fixed input timestamps at 30 Hz, auto budget, adaptive ceiling 2x.
// An injected delay is a stress case, not a measured cost of DLSS-G.
void recovery(const fs::path& root,int stall) {
    Settings c;
    c.nativeMultiplier=2;
    c.nativeAdaptive=true;
    c.nativeParallel=false;
    spikeMs=stall;
    delayed=0;
    allowed=10;
    period=333333;
    flipCalls=0;
    holdAt=0;
    emptyReads=0;
    Studio s(root,{});
    s.update(c,viewport());
    s.send(Task::Live);
    auto through=[&](int n) {
        const auto limit=GetTickCount64()+30000;
        const auto start=emptyReads.load();
        allowed=n;
        for (;;) {
            auto st=s.state();
            if (!st.error.empty() || !st.nativeError.empty())
                throw std::runtime_error(st.error+st.nativeError);
            require(GetTickCount64()<limit,"Timeout");
            if (st.distinct==n && emptyReads>=start+6) {
                require(!st.cuts && !st.dropped,"Expected continuous source");
                return st.generated;
            }
            Sleep(2);
        }
    };
    const auto warm=through(10);
    const auto total=through(50);
    std::cout<<"serial_auto_2x stall_ms="<<stall<<" delays="<<delayed.load()
             <<" inputs=50 cuts=0 gen_first10="<<warm<<" gen_next40="<<total-warm
             <<" flips="<<flipCalls.load()<<'\n';
    if (stall) {
        const auto all=s.takeMeasurements();
        require(delayed && all.size()==50 && all[4].copyMs>=stall-2 && all[4].synthesisMs>0 &&
                warm<=1 && total>=warm+15,"Missing interpolation delay or failure to recover");
    } else require(total>warm+30,"Slow control run");
}

void partial(const fs::path& root,bool parallel) {
    allowed=3;
    period=666667;
    flipCalls=holdAt=spikeMs=emptyReads=0;
    ProbeTextures::failAtIndex=3;
    Settings c;
    c.nativeMultiplier=4;
    c.nativeParallel=parallel;
    Studio s(root,{});
    s.update(c,viewport());
    s.send(Task::Live);
    // Initial real, NGX seed, two intermediates and a simulated failure.
    const auto end=wait(s,[](auto x){return !x.nativeError.empty() ||
                                           (x.nativeReady && x.nativeMax<4);});
    require(end.nativeError=="Injected evaluation error","Requires NGX 4x support");
    require(end.live && !end.presentRejected && end.nativeFrames==1 && end.generated==2 &&
            end.nativePresented==3 && end.nativeInvalid==1,"Lost or double-counted accepted sends");
    // Wait for the ordinary non-NGX recovery and inspect all series.
    wait(s,[](auto){return flipCalls>=5 && emptyReads>=10;});
    unsigned events=0;
    for (const auto& f:s.takeMeasurements()) if (f.interrupted) {
        require(!f.presented && f.generated==2 && f.cancelledGenerated==1,"Invalid partial outcome");
        ++events;
    }
    require(events==1,"Missing or duplicate interruption");
    std::cout<<"injected_index=3 parallel="<<parallel<<" accepted_intermediates=2"
             <<" interrupted=1 fallback=1\n";
}

void loop(const fs::path& root) {
    allowed=1;
    spikeMs=holdAt=0;
    flipCalls=0;
    Settings c;
    c.liveLoop=true;
    c.livePasses=3;
    c.hz=1;
    Studio s(root,{});
    auto starting=viewport();
    starting.paused=true;
    s.update(c,starting);
    s.send(Task::Live);
    wait(s,[](auto x){return x.live && x.paused;});
    s.send(Task::PauseLive);
    wait(s,[](auto x){return x.loopPaused;});
    s.update(c,viewport());
    wait(s,[](auto x){return x.firstFrame && x.iterations==1;});
    s.send(Task::Freeze);
    wait(s,[](auto x){return x.loopPaused && x.frozen;});
    for (unsigned i=2;i<=3;i++) {
        s.send(Task::StepLive);
        wait(s,[i](auto x){return x.iterations==i;});
    }
    const auto before=s.state();
    require(before.nativeMax>=2 && before.inferences==9,"Need 2x available and 3 iterations");
    c.nativeMultiplier=2;
    s.update(c,viewport());
    auto check=[&] {
        const auto frame=s.state().frames;
        s.send(Task::Refresh);
        const auto after=wait(s,[&](auto x){return x.frames>frame;});
        require(after.loopPaused && after.frozen && after.distinct==1 && after.iterations==3 &&
                after.inferences==9 && !after.generated,"Dormant cadence changed the paused loop");
    };
    check();
    c.nativeAdaptive=true;
    s.update(c,viewport());
    check();
    c.nativeParallel=true;
    s.update(c,viewport());
    check();
    c.nativeMultiplier=1;
    s.update(c,viewport());
    check();
    s.send(Task::StepLive);
    const auto end=wait(s,[](auto x){return x.iterations==4;});
    require(end.inferences==12 && end.loopPaused,"Explicit step failed");
    std::cout<<"paused=1 iterations=3 calls=9 explicit_step=4 calls_after=12\n";
}
} // namespace
int wmain(int argc,wchar_t** argv) try {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    require(argc==2 || (argc==3 && (std::wstring_view(argv[2])==L"--failures" ||
            std::wstring_view(argv[2])==L"--redraw" || std::wstring_view(argv[2])==L"--automatic")),
            "pass root with local/streamline-2.14.16 [--failures|--redraw|--automatic]");
    std::cout<<std::unitbuf;
    if (argc==3 && std::wstring_view(argv[2])==L"--redraw") {
        finishPair(argv[1],true,false,true);
        return 0;
    }
    if (argc==3 && std::wstring_view(argv[2])==L"--automatic") {
        for (bool parallel:{false,true}) automaticHud(argv[1],parallel);
        return 0;
    }
    if (argc==3) {
        for (bool parallel:{false,true}) partial(argv[1],parallel);
        return 0;
    }
    for (bool parallel:{false,true})
        for (bool change:{false,true}) finishPair(argv[1],parallel,change);
    finishPair(argv[1],true,false,true);
    for (int stall:{0,80}) recovery(argv[1],stall);
    loop(argv[1]);
    slowAdaptive(argv[1]);
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
