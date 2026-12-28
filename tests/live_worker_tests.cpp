// Isolate the production worker. No window is created or captured. Synthetic
// source, identity effect and in-memory presentation replace those interfaces.
#include "studio.hpp"
#include "diagnostics.hpp"
#include "live_controls.hpp"
#include "capture.hpp"
#include "presenter.hpp"
#include "clip_counter.hpp"
#include "motion.hpp"
#include "depth.hpp"
#include "synthesis.hpp"
#include "stabilizer.hpp"
#include <iostream>
#include <utility>
namespace lens {
constexpr unsigned testWidth=128,testHeight=96;
constexpr auto testFormat=DXGI_FORMAT_R8G8B8A8_UNORM;
std::atomic<bool> duplicate;
std::atomic<int> color;
using Pixels=std::vector<uint8_t>;
std::atomic<std::shared_ptr<const Pixels>> displayed;
std::atomic<int> allowed{1}, engines{0}, restarts{0};
std::atomic<int> depthFrames{0}, submissions{0};
std::atomic<int> started{0}, permitted{0};
std::atomic<bool> controlled{false};
std::atomic<int> failAt{0}, period{166667};
std::atomic<bool> pairedStamps{false};
std::atomic<int> emptyReads{}, rejectedFlips{}, flipCalls{}, acceptedFlips{}, intermediateCount{};
std::atomic<int> holdAt{};
std::atomic<bool> inHold{};
struct ProbeContext {
    Gpu& gpu;
    bool managedReads;
    void reset() {}
};
struct ProbeInput {
    Gpu& gpu;
    Texture t;
    int number=0;
    RECT last{};
    template<class... T> ProbeInput(ProbeContext& c,T...) :gpu(c.gpu){}
    bool poll(RECT rect) {
        if (!number && !allowed) { ++emptyReads; return false; }
        if (!t) t=gpu.make(testWidth,testHeight,testFormat);
        const bool moved=!EqualRect(&last,&rect);
        last=rect;
        if (number>=allowed) return moved;
        ++number;
        const unsigned value=controlled ? 63+number : number==1 ? 64 : 192;
        gpu.upload(t.Get(),std::vector<uint8_t>(4*testWidth*testHeight,uint8_t(value)));
        return true;
    }
    ID3D12Resource* texture(){return t.Get();}
    uint64_t contentSerial() const { return number; }
    int64_t time100ns(){
        const auto index=(number-1)/(pairedStamps ? 2 : 1);
        return duplicate ? 10000000 : 10000000+index*period;
    }
    uint64_t dropped(){return 0;}
    bool directGpu(){return false;}
    void waitForFrame(DWORD ms){Sleep(ms);}
    bool framePending(){return number<allowed;}
    void refreshPending(){}
};
struct ProbeFile {
    ProbeFile(const fs::path&){}
    const char* info(){return "identity";}
};
struct ProbeEngine {
    Gpu* context;
    Blend* blend_;
    Texture prior;
    Texture corrected;
    ID3D12Resource* boundDepth=nullptr;
    template<class... A> ProbeEngine(Gpu& device,Blend& blend,A&&...) : context(&device),blend_(&blend){ ++engines; }
    void bindQueue(Gpu& next,Blend& nextBlend) {
        if (context->device()!=next.device() || !context->retired() || !next.retired())
            throw std::runtime_error("Invalid model handoff");
        context=&next;
        blend_=&nextBlend;
        boundDepth=nullptr;
    }
    void resize(unsigned w,unsigned h){ resizeWithin(w,h,w,h); }
    void resizeWithin(unsigned w,unsigned h,unsigned capacityW,unsigned capacityH){
        if ((w==64 && h==64) || (capacityW==64 && capacityH==64))
            throw std::runtime_error("Worker submitted quarantined NR dimensions");
        if (!prior || prior->GetDesc().Width!=w || prior->GetDesc().Height!=h)
            prior=context->make(w,h,colorFormat,true);
    }
    ID3D12Resource* output(){return prior.Get();}
    void setDepth(ID3D12Resource* map) {
        boundDepth=map;
        if (!map) return;
        const auto d=map->GetDesc(), dst=prior->GetDesc();
        if (d.Format!=DXGI_FORMAT_R32_FLOAT || d.Width!=dst.Width || d.Height!=dst.Height)
            throw std::runtime_error("Mismatched depth map");
        ++depthFrames;
    }
    double step(ID3D12Resource* src,const Experiment&,float,bool,bool restart,ID3D12Resource*,bool,bool,
                ID3D12GraphicsCommandList** deferred,DepthEstimator* estimator){
        auto& gpu=*context;
        if (restart) ++restarts;
        if (controlled) {
            const int ticket=++started;
            const auto deadline=GetTickCount64()+6000;
            while (ticket>permitted && GetTickCount64()<deadline) Sleep(1);
            if (ticket>permitted) throw std::runtime_error("Neural gate timeout");
            if (ticket==failAt) throw std::runtime_error("Injected neural failure");
            corrected=gpu.make(testWidth,testHeight,testFormat);
            gpu.upload(corrected.Get(),Pixels(4*testWidth*testHeight,uint8_t(90+ticket)));
        }
        auto* list=gpu.begin();
        if (estimator) {
            estimator->record(list,src,boundDepth);
            gpu.endPreparation();
        }
        auto* input=controlled ? corrected.Get() : src;
        blend_->recordMix(list,input,input,prior.Get(),0.f);
        if (deferred) *deferred=list;
        else gpu.finish();
        return 0.;
    }
};
struct ProbeSink {
    Gpu& gpu;
    Texture t;
    bool between=false;
    ProbeSink(Gpu& g,HWND):gpu(g),t(gpu.make(testWidth,testHeight,testFormat,true)){}
    ID3D12Resource* target(unsigned,unsigned){return t.Get();}
    Gpu::Submission submit(ID3D12GraphicsCommandList*) {
        between=false;
        ++submissions;
        return gpu.submit();
    }
    double copy(ID3D12GraphicsCommandList*,ID3D12Resource* frame=nullptr){
        between=frame!=nullptr;
        return gpu.finish();
    }
    HRESULT lastStatus() const { return S_FALSE; }
    bool flip(){
        if (gpu.pending()) throw std::runtime_error("Present before fence");
        ++flipCalls;
        if (rejectedFlips>0) { --rejectedFlips; return false; }
        ++acceptedFlips;
        if (std::exchange(between,false)) {
            if (++intermediateCount==holdAt) {
                inHold=true;
                const auto deadline=GetTickCount64()+4000;
                while (holdAt && GetTickCount64()<deadline) Sleep(1);
                inHold=false;
                if (holdAt) throw std::runtime_error("Intermediate hold timeout");
            }
            return true;
        }
        const auto frame=std::make_shared<const Pixels>(gpu.read(t.Get()));
        color=frame->front();
        displayed.store(frame);
        return true;
    }
};
BOOL fakeAffinity(HWND,DWORD* affinity){*affinity=WDA_EXCLUDEFROMCAPTURE;return TRUE;}
}
#define Capture ProbeInput
#define CaptureContext ProbeContext
#define Presenter ProbeSink
#define ModelFile ProbeFile
#define Engine ProbeEngine
#define GetWindowDisplayAffinity fakeAffinity
#include "studio.cpp"
#undef Engine
#undef ModelFile
#undef Capture
#undef Presenter
#undef CaptureContext
#undef Presenter
#undef GetWindowDisplayAffinity

namespace {
using namespace lens;
Status wait(Studio& studio,auto ready) {
    for(int i=0;i<500;i++){
        auto s=studio.state();
        if (ready(s)) return s;
        if (s.deviceLost || (!s.live && !s.error.empty())) throw std::runtime_error(s.error);
        Sleep(10);
    }
    throw std::runtime_error("Worker timeout");
}
Viewport viewport() {
    Viewport v{};
    v.rect={0,0,testWidth,testHeight}; v.window=reinterpret_cast<HWND>(1);
    v.target=reinterpret_cast<HWND>(2); v.preferDirect=false;
    return v;
}
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
void publications(const fs::path& root,bool same) {
    duplicate=same;
    allowed=1;
    restarts=0;
    Studio s(root,{});
    auto v=viewport();
    Settings config;
    config.halfRate=same;
    config.mfg=same ? 2 : 1;
    s.update(config,v);
    s.send(Task::Live);
    const auto first=wait(s,[](auto x){return x.firstFrame;});
    require(color==64 && first.inferences==1,"First input");
    OffsetRect(&v.rect,7,5);
    s.update(config,v);
    const auto moved=wait(s,[&](auto x){return x.frames>first.frames;});
    require(moved.distinct==1 && moved.inferences==1 && color==64,"Translation reran the model");
    allowed=2;
    const auto next=wait(s,[&](auto x){return x.frames>moved.frames;});
    require(next.distinct==(same ? 1u : 2u) && next.inferences==2 && color==192,
            "Replacement did not reach the output exactly once");
    require(!next.reused && !next.generated && (!same || restarts==2),
            "Motion or frame generation spanned equal timestamps");
    std::cout<<"R1 same_time="<<same<<" output="<<color<<" stamps="<<next.distinct
             <<" evaluations="<<next.inferences<<" translation kept first frame\n";
}
void pausedLoop(const fs::path& root,bool half,int mfg,int ref) {
    duplicate=false;
    allowed=1;
    Studio s(root,{});
    Settings c;
    c.liveLoop=true;
    c.livePasses=3;
    c.hz=1;
    c.halfRate=half;
    c.mfg=mfg;
    c.compareLive=ref!=0;
    c.referencePass=ref;
    // Pause before a frame can arrive, even on a slow or suspended runner.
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
    for(unsigned i=2;i<=3;i++) {
        s.send(Task::StepLive);
        wait(s,[i](auto x){return x.iterations==i;});
    }
    auto prev=s.state();
    const auto held=displayed.load();
    for (int i=0;i<2;++i) {
        c.compareLive=!c.compareLive;
        s.update(c,viewport());
        const auto now=wait(s,[&](auto x){return x.frames>prev.frames;});
        require(now.frozen && now.loopPaused && now.iterations==3 && now.inferences==9 &&
                now.distinct==1,"Compare advanced the held loop");
        if (i==1) require(*displayed.load()==*held,"Compare round trip changed the held frame");
        prev=now;
    }
    c.referencePass=2;
    c.compareLive=true;
    s.update(c,viewport());
    const auto missing=wait(s,[&](auto x){return x.frames>prev.frames;});
    require(missing.inferences==12 && missing.loopPaused,"Missing reference was not computed");
    c.scale=.125f;
    s.update(c,viewport());
    const auto blocked=wait(s,[](auto x){return x.sizeBlocked;});
    require(blocked.loopPaused && blocked.frozen,"Fallback changed the user's pause");
    c.scale=1;
    s.update(c,viewport());
    const auto resumed=wait(s,[](auto x){return !x.sizeBlocked;});
    require(resumed.loopPaused && resumed.frozen && resumed.iterations==1 && resumed.inferences==15,
            "Recovery unexpectedly resumed the loop");
    std::cout<<"B1 half="<<half<<" mfg="<<mfg<<" ref="<<ref<<" iterations=3 calls=9 both ways\n";
}
void experiments(const fs::path& root) {
    allowed=1;
    duplicate=false;
    submissions=depthFrames=0;
    Studio s(root,{});
    Settings c;
    auto v=viewport();
    c.livePasses=3;
    s.update(c,v);
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame;});
    const auto flat=displayed.load();
    require(!submissions && !depthFrames,"Experiments enabled by default");
    // ProbeSink::flip() reads the pixels back with one extra list that
    // the real DXGI presenter does not submit. Compare like for like.
    const auto flatLists=s.recentMeasurements().back().submissions;
    require(flatLists==uint64_t(c.livePasses)+1,"Unexpected pass or probe readback count");
    c.asyncGpu=c.estimatedDepth=true;
    s.update(c,v);
    wait(s,[](auto x){return x.inferences==6;});
    require(depthFrames==1 && submissions==1 && *displayed.load()==*flat,"One map per evaluation chain");
    const auto active=s.recentMeasurements();
    require(active.size()==1 && active.front().asyncGpu && active.front().estimatedDepth &&
            active.front().submissions==flatLists && active.front().depthMs>0,"Depth required an extra submission");
    allowed=7;
    wait(s,[](auto x){return x.distinct==7;});
    auto samples=s.recentMeasurements();
    require(samples.size()==7 && s.recentMeasurements().size()==7 &&
            depthFrames==7 && submissions==7,"Diagnostic snapshot consumed frames");
    for (const auto& f:samples)
        require(f.presented && f.submissions==flatLists && f.depthMs>0 && f.depthMs<=f.gpuMs &&
                f.fenceMs>=0 && f.overlapMs>=0 && f.copyMs<=f.afterAcquireMs &&
                std::abs(f.captureMs+f.afterAcquireMs+f.flipMs-f.frameMs)<.00001,"Worker clock partition");
    s.send(Task::Freeze);
    const auto frozen=wait(s,[](auto x){return x.frozen;});
    require(!s.recentMeasurements().back().asyncGpu,"Frozen frame should use the synchronous path");
    c.asyncGpu=c.estimatedDepth=false;
    s.update(c,v);
    wait(s,[&](auto x){return x.frames>frozen.frames && x.inferences==frozen.inferences+3;});
    require(depthFrames==7 && submissions==7 && !s.recentMeasurements().back().estimatedDepth,
            "Could not return to the baseline");
    s.send(Task::CloseLive);
    wait(s,[](auto x){return !x.live;});
    require(!s.recentMeasurements().empty(),"Closing capture should keep the last run");
    auto other=viewport();
    other.paused=true;
    s.update(c,other);
    s.send(Task::Live);
    wait(s,[](auto x){return x.live && x.paused;});
    require(s.recentMeasurements().empty() && !s.takeMeasurements().empty(),
            "Waiting for a new target leaked or consumed the previous session");
    std::cout<<"Async and depth Live switches, three passes, frozen baseline, diagnostic series OK\n";
}
void detachedFrames(const fs::path& root) {
    allowed=1;
    duplicate=false;
    controlled=true;
    started=permitted=0;
    Studio s(root,{});
    struct Release { ~Release(){permitted=1000;} } release;
    Settings c;
    c.decoupled=c.halfRate=c.estimatedDepth=c.asyncGpu=true;
    auto v=viewport();
    s.update(c,v);
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame && started==1;});
    allowed=4;
    auto raw=wait(s,[](auto x){return x.distinct==4;});
    require(raw.decoupled && !raw.corrected && !raw.inferences && color==67 && started==1,
            "Display blocked behind a held inference or queued old captures");
    permitted=1;
    auto warped=wait(s,[](auto x){return x.corrected && started==2;});
    require(warped.reused && warped.inferences==1 && warped.correctionAgeMs>49 &&
            warped.correctionAgeMs<51 && color==94,"Wrong raw/NR pair or correction age");
    allowed=14;
    auto stale=wait(s,[](auto x){return x.distinct==14;});
    require(!stale.corrected && !stale.reused && color==77 && started==2,
            "Stale correction survived the age limit");
    // Discard the second result after a source switch. Even if serial
    // and stamp repeat, the old image must never become the new anchor.
    ++v.generation;
    allowed=1;
    s.update(c,v);
    wait(s,[&](auto x){return x.generation==v.generation && x.firstFrame && !x.corrected;});
    failAt=2;
    permitted=2;
    wait(s,[](auto){return started==3;});
    failAt=0;
    require(color==64 && s.state().inferences==1,"Old NR result crossed sources");
    permitted=3;
    auto still=wait(s,[](auto x){return x.corrected;});
    require(!still.reused && still.inferences==2 && color==93 && still.correctionAgeMs==0,
            "Still image never received its exact result");
    const auto f=s.recentMeasurements().back();
    require(f.decoupled && f.corrected && !f.fresh && f.depthMs>0 && f.evaluations==1,
            "Incorrect idle completion or missing depth");
    c.livePasses=100;
    s.update(c,v);
    wait(s,[](auto x){return started==4 && !x.corrected;});
    c.effect=false;
    s.update(c,v);
    auto off=wait(s,[](auto x){return x.livePasses==0;});
    require(!off.decoupled && !off.corrected && color==64,"Bypass waited for the held chain");
    permitted=1000;
    c.effect=true;
    c.livePasses=2;
    s.update(c,v);
    auto on=wait(s,[](auto x){return x.corrected;});
    require(on.inferences==4 && started==6 && color==96,"Cancelled passes leaked or stale state on resume");
    const int warmEngines=engines;
    s.send(Task::Freeze);
    auto frozen=wait(s,[](auto x){return x.frozen && !x.decoupled && !x.busy;});
    require(frozen.inferences==6 && color==98 && engines==warmEngines,"Freeze lost the exact source or reloaded NR");
    s.send(Task::Freeze);
    wait(s,[](auto x){return !x.frozen && x.decoupled && x.corrected;});
    require(engines==warmEngines && color==100,"Resume failed to reuse the warm session");
    s.send(Task::CloseLive);
    wait(s,[](auto x){return !x.live;});
    controlled=false;
    std::cout<<"Decoupled delayed model, raw progress, 50 ms pixel correction, expiry, generation, "
                "idle, 100-pass cancel, depth and freeze OK\n";
}
void detachedReplacements(const fs::path& root) {
    allowed=1;
    controlled=pairedStamps=true;
    started=permitted=0;
    Studio s(root,{});
    struct Release { ~Release(){permitted=1000;} } release;
    Settings c;
    c.decoupled=true;
    s.update(c,viewport());
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame && started==1;});
    allowed=6;
    wait(s,[](auto x){return x.frames==6;});
    permitted=1;
    // The second job starts before the display worker publishes the
    // correction. Observe the completed presentation, not just the gate.
    auto active=wait(s,[](auto x){return x.frames>6 && started==2;});
    require(active.corrected && active.reused && active.inferences==1 && active.distinct==3,
            "Repeated stamps starved a valid correction");
    failAt=2;
    permitted=2;
    wait(s,[](auto x){return !x.live && x.error=="Injected neural failure";});
    failAt=0;
    controlled=pairedStamps=false;
    std::cout<<"Repeated stamps across a held pass and propagation of active model errors OK\n";
}
void preemptGeneration(const fs::path& root) {
    allowed=4;
    period=666667;
    controlled=true;
    started=0;
    permitted=1000;
    Studio s(root,{});
    Settings c;
    c.mfg=6;
    c.generationBudgetMs=60;
    s.update(c,viewport());
    s.send(Task::Live);
    auto active=wait(s,[](auto x){return x.distinct==4;});
    auto samples=s.recentMeasurements();
    for (auto& f:samples)
        std::cout<<"preempt "<<f.frame<<" generated="<<f.generated<<" cancelled="<<f.cancelledGenerated
                 <<" after="<<f.afterAcquireMs<<" ms\n";
    require(samples.size()==4 && samples[1].cancelledGenerated && !samples[1].generated &&
            samples[2].cancelledGenerated && !samples[2].generated &&
            active.cancelledGenerated==uint64_t(samples[1].cancelledGenerated+samples[2].cancelledGenerated+
                                                 samples[3].cancelledGenerated) && color==94,
            "Pending input did not preempt interpolation or real endpoint lost");
    // Pending captures cancelled the first two pairs. The very first
    // unopposed pair must already have a usable synthesis pipeline.
    require(samples[3].generated>0,"First unopposed interpolation missed every slot");
    allowed=5;
    wait(s,[](auto x){return x.distinct==5;});
    require(s.recentMeasurements().back().generated && color==95,"No warm interpolation after preemption");
    s.send(Task::CloseLive);
    wait(s,[](auto x){return !x.live;});
    period=166667;
    controlled=false;
    std::cout<<"New captures cancel planned interpolations and preserve real endpoints OK\n";
}
void silentTarget(const fs::path& root,bool decoupled) {
    allowed=1;
    started=emptyReads=0;
    permitted=1000;
    controlled=true;
    Studio s(root,{});
    auto v=viewport();
    v.preview=true;
    Settings c;
    c.decoupled=decoupled;
    c.asyncGpu=true;
    s.update(c,v);
    s.send(Task::Live);
    auto first=wait(s,[&](auto x){return x.firstFrame && x.image && (!decoupled || x.corrected);});
    require(color==91 && first.livePasses==1,"Missing initial preview");
    allowed=0;
    v.target=reinterpret_cast<HWND>(3);
    ++v.generation;
    s.update(c,v);
    const auto pending=wait(s,[](auto){return emptyReads>=20;});
    require(pending.generation==v.generation && pending.live && !pending.firstFrame &&
            !pending.image && !pending.corrected && !pending.reused && !pending.livePasses &&
            !pending.width && !pending.presentedWidth && !pending.fps && !pending.ms &&
            s.recentMeasurements().empty(),"Silent target retained earlier output");
    allowed=1;
    wait(s,[&](auto x){return x.firstFrame && x.image && x.generation==v.generation &&
                             (!decoupled || x.corrected);});
    require(color==92 && started==2,"New target did not recover independently");
    controlled=false;
    std::cout<<"Silent target publishes waiting state and resumes, decoupled="<<decoupled<<" OK\n";
}

void retryStill(const fs::path& root,bool persistent) {
    controlled=true;
    allowed=1;
    started=permitted=flipCalls=acceptedFlips=rejectedFlips=0;
    Studio s(root,{});
    struct Release { ~Release(){permitted=1000; rejectedFlips=0;} } release;
    auto v=viewport();
    v.preview=true;
    Settings c;
    c.decoupled=true;
    c.asyncGpu=persistent;
    s.update(c,v);
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame && started==1;});
    require(acceptedFlips==1 && color==64,"Missing original endpoint");
    rejectedFlips=persistent ? 100 : 1;
    permitted=1;
    if (persistent) {
        wait(s,[](auto x){return x.presentRejected && x.frames>=5;});
        Sleep(260);
        require(flipCalls==5 && acceptedFlips==1 && color==64,"Persistent refusal was not bounded");
        s.send({Task::SaveLive,0,root/"unpresented.png"});
        wait(s,[](auto x){return !x.exportError.empty();});
        require(!fs::exists(root/"unpresented.png"),"Saved a refused endpoint");
        rejectedFlips=0;
        s.send(Task::Refresh);
    }
    const auto resumed=wait(s,[](auto x){return x.corrected && !x.presentRejected && color==91;});
    const auto samples=s.recentMeasurements();
    require(acceptedFlips==2 && started==1 && resumed.distinct==1 && resumed.inferences==1 &&
            samples.size()==(persistent ? 6u : 3u) && !samples[1].presented &&
            samples.back().presented && !samples.back().fresh && !samples.back().evaluations,
            "Refused still missed its retry, duplicated NR or advanced the source");
    if (persistent) {
        s.send({Task::SaveLive,0,root/"retried.png"});
        wait(s,[](auto x){return x.savedAt!=0;});
        require(fs::file_size(root/"retried.png")>0,"Export still blocked after retry");
    }
    controlled=false;
    std::cout<<"Rejected still persistent="<<persistent<<" passes=1 accepted=2 PNG guard OK\n";
}

void interruptedPair(const fs::path& root,bool freeze) {
    allowed=1;
    period=1000000;
    controlled=true;
    started=acceptedFlips=intermediateCount=holdAt=0;
    permitted=1000;
    Studio s(root,{});
    struct Release { ~Release(){holdAt=0; period=166667; controlled=false;} } release;
    Settings c;
    c.livePasses=3;
    c.mfg=4;
    c.generationBudgetMs=100;
    const auto v=viewport();
    s.update(c,v);
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame;});
    allowed=2;
    wait(s,[](auto x){return x.distinct==2;});
    const auto series=s.recentMeasurements().back().series;
    const int acceptedBefore=intermediateCount;
    const int at=freeze ? 1 : 2;
    holdAt=acceptedBefore+at;
    allowed=3;
    wait(s,[](auto){return inHold.load();});
    if (freeze) s.send(Task::Freeze);
    else {
        c.generationBudgetMs=8;
        s.update(c,v);
    }
    holdAt=0;
    const auto end=wait(s,[&](auto x){return x.distinct==3 && x.frozen==freeze;});
    std::vector<FrameSample> earlier;
    const auto current=s.recentMeasurements(&earlier);
    require(current.size()==1 && !current.back().interrupted && earlier.size()==1 &&
            earlier.front().series==series && earlier.front().generated==at,"Lost interrupted pair at export");
    const auto name=timing::save(root,current,earlier);
    const auto folder=root/"local"/"diagnostics";
    require(fs::file_size(folder/name)>0 &&
            fs::file_size(folder/(name.stem().string()+"-interruptions.csv"))>0,
            "Missing diagnostic companion file");
    auto other=v;
    ++other.generation;
    other.target=reinterpret_cast<HWND>(3);
    allowed=0;
    s.update(c,other);
    wait(s,[&](auto x){return x.generation==other.generation && !x.firstFrame;});
    require(s.recentMeasurements(&earlier).empty() && earlier.empty(),
            "Prior interruption leaked to another target");
    auto timeline=s.takeMeasurements();
    std::vector<FrameSample> all(timeline.begin(),timeline.end());
    const timing::Report report(all);
    int evaluations=0,cancelled=0;
    for (const auto& f:all) {
        evaluations+=f.evaluations;
        cancelled+=f.cancelledGenerated;
        if (f.interrupted)
            require(f.series==series && f.generated==at && !f.presented && !f.fresh &&
                    !f.presentQpc && f.evaluations==3,"Incorrect interrupted event");
    }
    require(report.interrupted==1 && report.n==3 && report.accepted==size_t(acceptedFlips.load()) &&
            report.generated==end.generated && report.generated==size_t(intermediateCount.load()) &&
            evaluations==started && cancelled==end.cancelledGenerated && end.distinct==3 &&
            all.back().series!=series,"Interrupted work lost or counted twice");
    std::cout<<"Interrupted MFG freeze="<<freeze<<" after="<<at<<" sends="<<report.accepted
             <<" cancelled="<<cancelled<<" passes="<<evaluations<<" OK\n";
}
void saveFailure(const fs::path& root) {
    allowed=1;
    duplicate=false;
    Studio s(root,{});
    s.update({},viewport());
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame;});
    s.send({Task::SaveLive,0,root/"absent/image.png"});
    wait(s,[](auto x){return !x.exportError.empty();});
    allowed=7;
    const auto last=wait(s,[](auto x){return x.distinct==7;});
    require(last.live && last.firstFrame && last.error.empty() && !last.exportError.empty() &&
            !last.savedAt && showIndicators(last,true,true,false),"Export failure hid indicators or stopped capture");
    require(last.showExportError(last.exportErrorAt+5999) && !last.showExportError(last.exportErrorAt+6000),
            "Export notice should expire while the error remains available");
    s.send({Task::SaveLive,0,root/"saved.png"});
    const auto recovered=wait(s,[](auto x){return x.savedAt!=0;});
    require(recovered.exportError.empty() && fs::file_size(root/"saved.png")>0,"Export retry failed");
    std::cout<<"B2 indicators available through frame 7, PNG retry OK\n";
}
void quarantine(const fs::path& root) {
    duplicate=false;
    allowed=1;
    engines=0;
    restarts=0;
    Studio s(root,{});
    Settings c;
    c.scale=.125f;
    c.livePasses=3;
    c.compareLive=true;
    c.comparison.view=CompareView::Difference;
    c.referencePass=1;
    c.halfRate=true;
    c.mfg=6;
    c.autoScale=true;
    s.update(c,viewport());
    s.send(Task::Live);
    const auto first=wait(s,[](auto x){return x.firstFrame;});
    require(first.live && first.sizeBlocked && !first.inferences && !first.livePasses && !engines &&
            !first.generated && color==64,"A1 blocked size did not bypass the engine");
    allowed=2;
    wait(s,[](auto x){return x.distinct==2;});
    require(!engines && color==192,"Blocked size did not update raw pixels");
    for (unsigned i=1;i<=2;++i) {
        c.scale=1;
        s.update(c,viewport());
        const auto active=wait(s,[](auto x){return !x.sizeBlocked && x.livePasses==3;});
        require(active.inferences==3*i && restarts==int(i),"A1 resume did not restart from raw");
        c.scale=.125f;
        s.update(c,viewport());
        const auto raw=wait(s,[](auto x){return x.sizeBlocked;});
        require(!raw.livePasses && raw.inferences==3*i && color==192,"A1 leaked history or comparison");
    }
    std::cout<<"A1 raw bypass, cadence bypass and two clean resumes OK\n";
}
} // namespace
int main() try {
    using namespace lens;
    const auto root=fs::canonical(fs::current_path())/
        std::format("live-test-{}-{}",GetCurrentProcessId(),GetTickCount64());
    require(fs::create_directory(root),"Test directory exists");
    quarantine(root);
    experiments(root);
    detachedFrames(root);
    detachedReplacements(root);
    preemptGeneration(root);
    for (bool variant : {false,true}) {
        silentTarget(root,variant);
        retryStill(root,variant);
        interruptedPair(root,variant);
    }
    publications(root,false);
    publications(root,true);
    pausedLoop(root,false,1,0);
    pausedLoop(root,true,1,0);
    pausedLoop(root,false,2,0);
    pausedLoop(root,true,2,1);
    saveFailure(root);
    require(fs::canonical(root)==root,"Unexpected test directory");
    fs::remove_all(root);
} catch (const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1;}
