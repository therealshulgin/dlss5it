#include "doubles.inc"
// Opened in doubles.inc inside namespace lens::red.
struct AppSlice {
    WorkerSlice& w;
    Settings settings;
    struct Lens { Viewport view() { return {}; } } lens;
    struct Studio {
        WorkerSlice& w;
        void update(Settings s,Viewport) {
            std::scoped_lock lock(w.host.mutex_);
            w.host.settings_=s;
        }
    } studio{w};
    bool editingHud() const { return false; }
    #include "app.inc"
};

void hold(std::string option) {
    WorkerSlice w;
    AppSlice app{w};
    auto& a=app.settings;
    a.liveLoop=true;
    a.livePasses=w.s.livePasses=3;
    a.nativeMultiplier=2;
    a.nativeAdaptive=true;
    a.mfg=4;
    app.updateWorker();
    w.config=w.used=w.host.settings_;
    check(w.config.mfg==1 && w.config.nativeAdaptive);
    w.s.frozen=w.s.loopPaused=true;
    w.s.iterations=3;
    w.s.inferences=9;
    if (option=="local") a.nativeMultiplier=1;
    if (option=="up") a.nativeMultiplier=3;
    if (option=="budget") a.generationBudgetMs=20;
    app.updateWorker();
    w.idleCapture();
    const bool reset=option!="budget";
    std::cout<<"R1 option="<<option<<" native="<<w.config.nativeMultiplier
             <<" local="<<w.config.mfg<<" steps="<<w.s.iterations<<" nr="<<w.s.inferences
             <<" paused="<<w.s.loopPaused<<'\n';
    check(w.s.loopPaused && w.s.iterations==(reset?1:3) && w.s.inferences==(reset?12:9));
}

void submitCase(bool parallel,unsigned factor,unsigned after,unsigned fail=0,bool reject=false) {
    WorkerSlice w;
    AppSlice app{w};
    Presenter out;
    TextureFg fg;
    NativeOutput stage(w.gpu);
    auto& a=app.settings;
    a.nativeAdaptive=true;
    a.nativeParallel=parallel;
    a.nativeMultiplier=w.nativeMode=factor;
    a.generationBudgetMs=100;
    app.updateWorker();
    w.config=w.used=w.host.settings_;
    w.output=&out;
    w.stage=&stage;
    w.textures=&fg;
    for (int i=0;i<5;++i) {
        out.accepted.clear();
        w.submit();
        w.collectOutput();
    }
    check(out.accepted==(factor==2?"IR":"IIIR"));
    w.s.nativePresented=w.s.generated=w.sent=w.records=0;
    out.accepted.clear();
    fg.fail=fail;
    out.reject=reject;
    if (factor==2) out.changed=[&] {
        if (out.accepted.size()==after) {
            a.generationBudgetMs=0;
            app.updateWorker();
        }
    };
    bool threw=false;
    try {
        w.submit();
        w.collectOutput();
    } catch (const NativeFg::Error&) {threw=true;}
    check(!stage.pending() && threw==(fail>0));
    if (factor==2) {
        for (int i=0;i<100;++i) w.idleCapture();
        check(!w.continued && w.retryPresentAt==Clock::time_point{});
        check(w.config.generationBudgetMs==0 && out.accepted==(after==1?"I":"IR"));
        std::cout<<"R2 budget=100->0 after_flip="<<after<<" idle_resume="<<w.continued;
    } else {
        const auto expected=fail?fail-1:reject?2:4;
        check(out.accepted.size()==expected);
        check(w.s.nativePresented==(threw?0:expected) && w.sent==w.s.nativePresented);
        std::cout<<"R3 factor=4 fail_index="<<fail<<" reject_third="<<reject;
    }
    std::cout<<" parallel="<<parallel<<" flips="<<(out.accepted.empty()?"none":out.accepted)
             <<" counted="<<w.s.nativePresented<<" log="<<w.sent<<" samples="<<w.records<<'\n';
}
}
int main() try {
    using namespace lens::red;
    for (const char* option:{"up","local","budget"}) hold(option);
    for (bool parallel:{false,true}) {
        for (unsigned n:{1u,2u}) submitCase(parallel,2,n);
        for (unsigned n:{0u,1u,3u}) submitCase(parallel,4,0,n);
        submitCase(parallel,4,0,0,true);
    }
    return 0;
} catch(const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1; }
