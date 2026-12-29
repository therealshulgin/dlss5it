// Real Studio worker and NGX. The only doubles are the capture, the
// DLSSNR effect (identity) and the swap chain. No desktop or game involved.
#include "review_doubles.hpp"
void exercise(const fs::path& root,bool parallel,bool change) {
    allowed=5;
    period=333333;
    flipCalls=0;
    inHold=false;
    holdAt=5;
    emptyReads=0;
    displayed.store({});
    Settings c;
    c.nativeMultiplier=2;
    c.nativeAdaptive=true;
    c.nativeParallel=parallel;
    c.protectHud=true;
    c.hud[0]={.125f,.25f,.625f,.5f};
    const auto v=viewport();
    Studio s(root,{});
    s.update(c,v);
    s.send(Task::Live);
    auto until=[&](auto predicate) {
        const auto limit=GetTickCount64()+30000;
        while (!predicate()) {
            const auto st=s.state();
            if (!st.error.empty() || !st.nativeError.empty())
                throw std::runtime_error(st.error+st.nativeError);
            require(GetTickCount64()<limit,"Timeout");
            Sleep(2);
        }
    };
    until([]{return inHold.load();});
    // The fifth attempt is the first non-seed intermediate. Change the
    // budget while this Present is in progress, then keep the source still.
    if (change) c.generationBudgetMs=20;
    s.update(c,v);
    holdAt=0;
    const auto initial=emptyReads.load();
    until([&]{return emptyReads.load()>=initial+45;});
    Sleep(100);
    const auto last=s.state();
    const auto shown=displayed.load();
    require(shown && last.distinct==5 && last.cuts==0,"Five inputs without a scene cut required");
    unsigned bad=0,foreign=0;
    const auto a=fixture(4),b=fixture(5);
    for (unsigned y=testHeight/4;y<testHeight/2;y++)
        for (unsigned x=testWidth/8;x<5*testWidth/8;x++) {
            const auto p=(y*testWidth+x)*4;
            const auto diff=[&](const Pixels& other){
                int d=0;
                for(unsigned k=0;k<3;k++) d=std::max(d,std::abs(int((*shown)[p+k])-int(other[p+k])));
                return d;
            };
            bad+=diff(b)>0;
            foreign+=diff(b)>=8 && diff(a)>=8;
        }
    if (!change) {
        const auto all=s.recentMeasurements();
        require(!all.empty(),"No completed frame");
        const auto& row=all.back();
        require(row.frame==last.frames && row.generated==1 && row.presented,"Frame mismatch");
        std::cout<<"timing parallel="<<parallel<<" frame="<<row.frame<<" status_gpu_ms="<<last.gpuMs
                 <<" sample_gpu_ms="<<row.gpuMs<<" synthesis_ms="<<row.synthesisMs<<'\n';
        require(row.synthesisMs>0 && std::abs(row.gpuMs-last.gpuMs-row.synthesisMs)<.0001,
                "Unaccounted cost changed");
    }
    const auto calls=flipCalls.load();
    std::cout<<"parallel="<<parallel<<" change="<<change<<" inputs="<<last.distinct
             <<" accepted="<<calls<<" generated="<<last.generated<<" native_complete="<<last.nativeFrames
             <<" after_45_empty_polls_bad_px="<<bad<<" neither_endpoint_px="<<foreign;
    s.send(Task::Refresh);
    until([&]{return flipCalls>calls;});
    const auto original=displayed.load();
    std::cout<<" refresh_equal_to_latest="<<(*original==b)<<'\n';
    require(*original==b,"Refresh must restore the latest image");
    require(change || (calls==6 && bad==0),"Control must finish the pair");
    require(change ? calls==5 && foreign && last.generated==1 : last.generated==1,
            "Budget cancellation not reproduced or unexpected priming");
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
    require(stall ? delayed && total==warm : total>warm+30,"Recovery result changed");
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
    const auto after=wait(s,[&](auto x){return x.inferences>before.inferences;});
    std::cout<<"paused="<<after.loopPaused<<" frozen="<<after.frozen<<" inputs="<<after.distinct
             <<" iterations="<<before.iterations<<"->"<<after.iterations<<" calls="
             <<before.inferences<<"->"<<after.inferences<<" generated="<<after.generated<<'\n';
    require(after.loopPaused && after.frozen && after.distinct==1 && after.iterations==1 &&
            after.inferences==12 && !after.generated,"Loop result changed");
}
} // namespace
int wmain(int argc,wchar_t** argv) try {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    require(argc==2,"pass root with local/streamline-2.14.16");
    std::cout<<std::unitbuf;
    for (bool parallel:{false,true})
        for (bool change:{false,true}) exercise(argv[1],parallel,change);
    for (int stall:{0,80}) recovery(argv[1],stall);
    loop(argv[1]);
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
