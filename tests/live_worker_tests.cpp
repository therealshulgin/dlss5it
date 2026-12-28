// Isolate the production worker. No window is created or captured. Synthetic
// source, identity effect and in-memory presentation replace those interfaces.
#include "studio.hpp"
#include "live_controls.hpp"
#include "capture.hpp"
#include "presenter.hpp"
#include "clip_counter.hpp"
#include "motion.hpp"
#include "depth.hpp"
#include "synthesis.hpp"
#include "stabilizer.hpp"
#include <iostream>
namespace lens {
constexpr unsigned testWidth=128,testHeight=96;
constexpr auto testFormat=DXGI_FORMAT_R8G8B8A8_UNORM;
std::atomic<bool> duplicate;
std::atomic<int> color;
using Pixels=std::vector<uint8_t>;
std::atomic<std::shared_ptr<const Pixels>> displayed;
std::atomic<int> allowed{1}, engines{0}, restarts{0};
std::atomic<int> depthFrames{0}, submissions{0};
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
    template<class... T> ProbeInput(ProbeContext& c,T...) :gpu(c.gpu),t(gpu.make(testWidth,testHeight,testFormat)){}
    bool poll(RECT rect) {
        const bool moved=!EqualRect(&last,&rect);
        last=rect;
        if (number>=allowed) return moved;
        const unsigned value=++number==1 ? 64 : 192;
        gpu.upload(t.Get(),std::vector<uint8_t>(4*testWidth*testHeight,uint8_t(value)));
        return true;
    }
    ID3D12Resource* texture(){return t.Get();}
    uint64_t contentSerial() const { return number; }
    int64_t time100ns(){return duplicate ? 10000000 : 10000000 + (number-1)*166667;}
    uint64_t dropped(){return 0;}
    bool directGpu(){return false;}
    void waitForFrame(DWORD ms){Sleep(ms);}
    void refreshPending(){}
};
struct ProbeFile {
    ProbeFile(const fs::path&){}
    const char* info(){return "identity";}
};
struct ProbeEngine {
    Gpu& gpu;
    Blend& mixer;
    Texture prior;
    ID3D12Resource* boundDepth=nullptr;
    template<class... A> ProbeEngine(Gpu& device,Blend& blend,A&&...) : gpu(device),mixer(blend){ ++engines; }
    void resize(unsigned w,unsigned h){ resizeWithin(w,h,w,h); }
    void resizeWithin(unsigned w,unsigned h,unsigned capacityW,unsigned capacityH){
        if ((w==64 && h==64) || (capacityW==64 && capacityH==64))
            throw std::runtime_error("Worker submitted quarantined NR dimensions");
        if (!prior || prior->GetDesc().Width!=w || prior->GetDesc().Height!=h)
            prior=gpu.make(w,h,colorFormat,true);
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
        if (restart) ++restarts;
        auto* list=gpu.begin();
        if (estimator) {
            estimator->record(list,src,boundDepth);
            gpu.endPreparation();
        }
        mixer.recordMix(list,src,src,prior.Get(),0.f);
        if (deferred) *deferred=list;
        else gpu.finish();
        return 0.;
    }
};
struct ProbeSink {
    Gpu& gpu;
    Texture t;
    ProbeSink(Gpu& g,HWND):gpu(g),t(gpu.make(testWidth,testHeight,testFormat,true)){}
    ID3D12Resource* target(unsigned,unsigned){return t.Get();}
    Gpu::Submission submit(ID3D12GraphicsCommandList*) {
        ++submissions;
        return gpu.submit();
    }
    double copy(ID3D12GraphicsCommandList*,ID3D12Resource* =nullptr){return gpu.finish();}
    bool flip(){
        if (gpu.pending()) throw std::runtime_error("Present before fence");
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
