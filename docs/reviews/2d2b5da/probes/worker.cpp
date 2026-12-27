// Isolate the production worker. No window is created or captured. Synthetic
// source, identity effect and in-memory presentation replace those interfaces.
#include "studio.hpp"
#include "capture.hpp"
#include "presenter.hpp"
#include "clip_counter.hpp"
#include "motion.hpp"
#include "synthesis.hpp"
#include "stabilizer.hpp"
#include <iostream>
namespace lens {
constexpr unsigned testWidth=128,testHeight=96;
constexpr auto testFormat=DXGI_FORMAT_R8G8B8A8_UNORM;
std::atomic<bool> duplicate;
std::atomic<int> color;
std::atomic<int> second, allowed{2};
struct ProbeContext {
    Gpu& gpu;
    void reset() {}
};
struct ProbeInput {
    Gpu& gpu;
    Texture t;
    int number=0;
    template<class... T> ProbeInput(ProbeContext& c,T...) :gpu(c.gpu),t(gpu.make(testWidth,testHeight,testFormat)){}
    bool poll(RECT) {
        if (number>=allowed) return false;
        const unsigned value=++number==1 ? 64 : 192;
        gpu.upload(t.Get(),std::vector<uint8_t>(4*testWidth*testHeight,uint8_t(value)));
        return true;
    }
    ID3D12Resource* texture(){return t.Get();}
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
    Texture prior;
    template<class... A> ProbeEngine(Gpu& device,A&&...) : gpu(device),prior(gpu.make(testWidth,testHeight,testFormat)){}
    void resize(unsigned,unsigned){}
    void resizeWithin(unsigned,unsigned,unsigned,unsigned){}
    ID3D12Resource* output(){return prior.Get();}
    double step(ID3D12Resource* src,const Experiment&,float,bool,bool,ID3D12Resource*,bool,bool,ID3D12GraphicsCommandList** deferred){
        gpu.upload(prior.Get(),gpu.read(src));
        if (deferred) *deferred=gpu.begin();
        return 0.;
    }
};
struct ProbeSink {
    Gpu& gpu;
    Texture t;
    int count=0;
    ProbeSink(Gpu& g,HWND):gpu(g),t(gpu.make(testWidth,testHeight,testFormat,true)){}
    ID3D12Resource* target(unsigned,unsigned){return t.Get();}
    double copy(ID3D12GraphicsCommandList*,ID3D12Resource* =nullptr){
        auto ms=gpu.finish();
        color=gpu.read(t.Get())[0];
        return ms;
    }
    bool flip(){ if (++count==2) second=color.load(); return true;}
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
void stamp() {
    using namespace lens;
    for (bool same : {false,true}){
        duplicate=same; second=0;
        Studio s(fs::absolute("synthetic-stamp"),{});
        Viewport v{};
        v.rect={0,0,testWidth,testHeight}; v.window=reinterpret_cast<HWND>(1);
        v.target=reinterpret_cast<HWND>(2); v.preferDirect=false;
        s.update({},v);
        s.send(Task::Live);
        Status st;
        for(int i=0;i<500;++i){
            Sleep(10); st=s.state();
            if (!st.error.empty()) throw std::runtime_error(st.error);
            if (st.frames>=2) break;
        }
        std::cout<<"same_timestamp="<<same<<" frames="<<st.frames<<" distinct="<<st.distinct<<" inferences="<<st.inferences
                 <<" input1=64 input2=192 output2="<<second.load()<<'\n';
        if (st.frames<2) throw std::runtime_error("Worker stalled");
    }
}
#undef Engine
#undef ModelFile
#undef Capture
#undef Presenter
#undef CaptureContext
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
void pausedLoop(bool half, int mfg) {
    allowed=1;
    duplicate=false;
    Studio s(fs::absolute("synthetic-loop"),{});
    Settings c;
    c.liveLoop=true;
    c.livePasses=3;
    c.hz=1;
    c.halfRate=half;
    c.mfg=mfg;
    s.update(c,viewport());
    s.send(Task::Live);
    wait(s,[](auto x){return x.iterations==1;});
    s.send(Task::PauseLive);
    s.send(Task::Freeze);
    wait(s,[](auto x){return x.loopPaused && x.frozen;});
    for(int i=2;i<=3;i++) {
        s.send(Task::StepLive);
        wait(s,[i](auto x){return x.iterations==unsigned(i);});
    }
    auto prev=s.state();
    for (bool on:{true,false}) {
        c.compareLive=on;
        s.update(c,viewport());
        const auto now=wait(s,[&](auto x){return x.frames>prev.frames;});
        std::cout<<"B1 half="<<half<<" mfg="<<mfg<<" compare="<<on
                 <<" frozen="<<now.frozen<<" paused="<<now.loopPaused
                 <<" iterations="<<prev.iterations<<"->"<<now.iterations
                 <<" modelCalls="<<prev.inferences<<"->"<<now.inferences<<'\n';
        prev=now;
    }
}
void saveFailure() {
    allowed=1;
    duplicate=false;
    Studio s(fs::absolute("synthetic-save"),{});
    s.update({},viewport());
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame;});
    const auto missing=fs::absolute("no-such-folder")/"image.png";
    if(fs::exists(missing.parent_path())) throw std::runtime_error("Choose a fresh workspace");
    s.send({Task::SaveLive,0,missing});
    const auto first=wait(s,[](auto x){return !x.error.empty();});
    allowed=7;
    const auto last=wait(s,[](auto x){return x.distinct==7;});
    std::cout<<"B2 distinct="<<first.distinct<<"->"<<last.distinct<<" live="<<last.live
             <<" error="<<last.error<<" persistent="<<(last.error==first.error)<<'\n';
}
}
int main() try {
    stamp();
    pausedLoop(false,1);
    pausedLoop(true,1);
    pausedLoop(false,2);
    saveFailure();
} catch (const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1;}
