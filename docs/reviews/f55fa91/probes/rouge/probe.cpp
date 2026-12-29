// CPU only. Exécuter replay.ps1 dans un arbre f55fa91.
#include "studio.hpp"
#include "native_fg.hpp"
#include "native_cadence.hpp"
#include <chrono>
#include <future>
#include <iostream>
#include <utility>

namespace lens::red {
using Clock=std::chrono::steady_clock;
using namespace std::chrono_literals;
void check(bool value) { if (!value) throw std::runtime_error("unexpected probe result"); }

struct Texture { ID3D12Resource* Get() {return nullptr;} };
struct Gpu {
    struct SeparateQueue {};
    Gpu()=default;
    Gpu(const Gpu&,SeparateQueue) {}
    double elapsedMs() const {return 0;}
    double waitMs() const {return 0;}
    uint64_t submissions() const {return 0;}
    void discard() {}
    ID3D12GraphicsCommandList* begin() {return nullptr;}
};
struct SlotTimer {
    void waitUntil(Clock::time_point deadline) {std::this_thread::sleep_until(deadline);}
};
struct Presenter {
    bool reject=false,mid=false;
    std::function<void()> changed;
    std::string accepted;
    void copy(ID3D12GraphicsCommandList*,ID3D12Resource* r) {mid=r!=nullptr;}
    bool flip(bool) {
        if (mid && reject && accepted.size()==1) return false;
        accepted+=mid ? 'I' : 'R';
        if (mid && changed) changed();
        return true;
    }
    UINT observedId(UINT* =nullptr) const {return 0;}
    UINT lastPresentId() const {return UINT(accepted.size());}
};
struct TextureFg {
    bool fail=false;
    ID3D12Resource* interpolate(ID3D12Resource*,ID3D12Resource*,ID3D12Resource*,unsigned,
                              unsigned index,bool seed,Gpu*,ID3D12GraphicsCommandList**) {
        if (fail && !seed && index==2) throw NativeFg::Error("injected NGX evaluation failure");
        return reinterpret_cast<ID3D12Resource*>(this); // Sentinelle non déréférencée.
    }
};
#include "native.inc"
#include "policy.inc"

struct WorkerSlice {
    struct {
        std::mutex mutex_;
        bool quit_=false;
        Settings settings_;
        Viewport viewport_;
        std::deque<Request> requests_;
    } host;
    Settings config,used;
    Status s;
    Viewport port;
    Gpu gpu;
    Presenter* output=nullptr;
    TextureFg* textures=nullptr;
    NativeOutput* stage=nullptr;
    NativeOutput::Surfaces available;
    struct {
        FrameSample sample{};
        bool changed;
        Clock::time_point acquired,start;
    } pendingOutput;
    unsigned nativeMode=2,records=0,sent=0,continued=0;
    bool resetLive=false,redraw=false,single=false,previewPending=false;
    Clock::time_point retryPresentAt{},nextLoop{},mini{},stats{};
    int sampled=0,sampledPresents=0,cachedPass=0;
    void submitted(bool,Clock::time_point) {++sent;}
    void record(FrameSample&,bool) {++records;}
    void publish() {}
    void readPreview(unsigned,unsigned) {check(false);}
    void publishRates(Clock::time_point) {}
    void sync() {
        std::scoped_lock lock(host.mutex_);
#include "sync.inc"
    }
#include "collector.inc"
    struct Model {
        unsigned restarts=0;
        double step(ID3D12Resource*,Experiment,float,bool,bool restart,ID3D12Resource*,
                    bool,bool,ID3D12GraphicsCommandList**,int*) {
            restarts+=restart;
            return 0;
        }
    } model,*nr=&model;
    int depth=0,reference=0;
    void resizeTexture(Gpu&,int,unsigned,unsigned,DXGI_FORMAT) {check(false);}
    // Sans comparaison, ni copie de référence. Les temporisations de progression
    // et de vidage du pool WGC entre deux passes ne sont pas exécutées.
#include "evaluate.inc"
    void idleCapture() {
        sync();
        const unsigned w=1920,h=1080;
        const bool changed=false,blocked=false,completion=false;
        const int64_t lastContent=10,content=10,lastTime=77,stamp=77;
        // Aucune capture fraîche, aucune correction asynchrone disponible.
#include "idle.inc"
        ++continued;
#include "resume.inc"
        if (!effect) return;
        const bool neuralInput=false;
        const double intervalMs=0;
        struct { ID3D12Resource* vectors=nullptr; } analysis;
        bool evaluated=false;
        ID3D12Resource* raw=nullptr;
        ID3D12GraphicsCommandList* finalBatch=nullptr;
        if (detached) { check(false);
#include "decision.inc"
            check(!reuse && !config.stabilize && !config.estimatedDepth);
#include "steps.inc"
    }
    void submit() {
        NativeOutput::Input handoff;
        handoff.pollStart=handoff.acquired=handoff.ready=Clock::now();
        handoff.hz=100;
        handoff.interval=10*nativeMode;
        handoff.ceiling=nativeMode;
        handoff.adaptive=config.nativeAdaptive;
        handoff.budget=config.generationBudgetMs;
        handoff.reset=!s.nativeLast;
        FrameSample sample{};
        const bool changedSeries=false;
        auto acquiredAt=handoff.acquired,start=acquiredAt;
#include "submit.inc"
    }
    WorkerSlice() {
        s.live=s.firstFrame=true;
        s.presentedWidth=1920;
        s.presentedHeight=1080;
        s.livePasses=1;
    }
};

void paused(std::string option) {
    WorkerSlice w;
    auto& a=w.host.settings_;
    a.liveLoop=true;
    a.livePasses=w.s.livePasses=3;
    if (option=="parallel" || option=="adaptive") a.nativeMultiplier=2;
    w.config=w.used=a;
    w.s.frozen=w.s.loopPaused=true;
    w.s.iterations=3;
    w.s.inferences=9;
    if (option=="local") a.mfg=2;
    if (option=="native") a.nativeMultiplier=2;
    if (option=="parallel") a.nativeParallel=true;
    if (option=="adaptive") a.nativeAdaptive=true;
    w.idleCapture();
    std::cout<<"R1 "<<option<<" paused="<<w.s.loopPaused<<" steps=3->"<<w.s.iterations
             <<" calls=9->"<<w.s.inferences<<" restarts="<<w.model.restarts<<"\n";
    const bool reset=option!="local" && option!="same";
    check(w.s.loopPaused && w.s.iterations==(reset?1:3) && w.s.inferences==(reset?12:9)
          && w.model.restarts==unsigned(reset));
    check(!liveChanged(a,w.used));
}

void group(std::string option, bool parallel) {
    WorkerSlice w;
    Presenter out;
    TextureFg fg;
    NativeOutput stage(w.gpu);
    const bool pair=option=="budget" || option=="steady";
    auto& a=w.host.settings_;
    a.nativeAdaptive=true;
    a.nativeParallel=parallel;
    a.nativeMultiplier=w.nativeMode=pair ? 2 : 3;
    a.generationBudgetMs=100;
    w.config=w.used=a;
    w.output=&out;
    w.stage=&stage;
    w.textures=&fg;
    for (int i=0;i<5;++i) {
        out.accepted.clear();
        w.submit();
        w.collectOutput();
    }
    check(out.accepted==(pair?"IR":"IIR"));
    w.s.nativePresented=w.s.generated=w.sent=w.records=0;
    out.accepted.clear();
    fg.fail=option=="throw";
    out.reject=option=="reject";
    if (option=="budget") out.changed=[&] {
        std::scoped_lock lock(w.host.mutex_);
        a.generationBudgetMs=20;
    };
    bool threw=false;
    try {
        w.submit();
        if (parallel) {
            const auto deadline=Clock::now()+2s;
            while (!stage.ready() && Clock::now()<deadline) std::this_thread::sleep_for(1ms);
            check(stage.ready());
            w.idleCapture(); // La collecte a lieu dans le chemin sans nouvelle image.
        }
    } catch (const NativeFg::Error&) {threw=true;}
    check(!stage.pending() && threw==(option=="throw"));
    std::cout<<(pair?"R2 ":"R3 ")<<option<<" parallel="<<parallel<<" flips="<<out.accepted
             <<" counted="<<w.s.nativePresented<<" log="<<w.sent<<" samples="<<w.records;
    if (pair) {
        for (int i=0;i<100;++i) w.idleCapture();
        std::cout<<" idle_resume="<<w.continued<<"/100 retry="<<(w.retryPresentAt!=Clock::time_point{});
        check(!w.continued && w.retryPresentAt==Clock::time_point{});
        a.gain=.8f;
        w.idleCapture();
        std::cout<<" gain_resume="<<w.continued;
        check(w.continued==1 && out.accepted==(option=="budget"?"I":"IR"));
    } else {
        check(out.accepted==(option=="clean"?"IIR":"I"));
        check(w.s.nativePresented==(threw?0:out.accepted.size()) && w.sent==w.s.nativePresented);
        check(w.records==unsigned(!threw));
    }
    std::cout<<"\n";
}
}

int main() try {
    using namespace lens::red;
    for (auto v:{"same","local","native","parallel","adaptive"}) paused(v);
    for (auto v:{"steady","budget","clean","reject","throw"})
        for (bool parallel:{false,true}) group(v,parallel);
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<"\n";
    return 1;
}
