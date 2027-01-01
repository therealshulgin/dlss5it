#pragma once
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
#include <functional>
#include <iostream>
#include <utility>
namespace lens {
#if defined(LENS_DLSSG) || defined(LENS_REAL_ENGINE) || defined(LENS_CAMERA)
constexpr unsigned testWidth=960,testHeight=540;
#else
constexpr unsigned testWidth=128,testHeight=96;
#endif
constexpr auto testFormat=DXGI_FORMAT_R8G8B8A8_UNORM;
std::atomic<bool> duplicate;
std::atomic<int> color;
std::atomic<unsigned> modelCapacityWidth;
using Pixels=std::vector<uint8_t>;
std::atomic<std::shared_ptr<const Pixels>> displayed;
std::atomic<int> allowed{1}, engines{0}, restarts{0};
std::atomic<int> depthFrames{0}, submissions{0};
std::atomic<int> started{0}, permitted{0};
std::atomic<bool> controlled{false};
std::atomic<int> failAt{0}, period{166667};
std::atomic<bool> pairedStamps{false}, panFixture{false}, repeatedPixels{false}, detailed{false};
std::atomic<int> emptyReads{}, rejectedFlips{}, flipCalls{}, acceptedFlips{}, intermediateCount{};
std::atomic<int> holdAt{};
std::atomic<bool> inHold{};
#ifdef LENS_CAMERA
// The picture of each capture, and every image sent between two captures.
std::function<Pixels(int)> camera;
std::function<void(Pixels)> between;
#endif
#ifdef LENS_DLSSG
Pixels fixture(int number) {
    Pixels p(testWidth*testHeight*4,255);
    for (unsigned y=0;y<testHeight;y++) for(unsigned x=0;x<testWidth;x++) {
        const int center=200+number*16;
        const int offset=int(x)-center;
        const bool bar=std::abs(offset)<40 && y>=158 && y<248;
        unsigned value=bar ? ((offset+80)%16<6 ? 176 : 242) : (x%80 && y%40 ? 24 : 38);
        for(unsigned k=0;k<3;k++)p[4*(y*testWidth+x)+k]=uint8_t(value);
    }
    return p;
}
#endif
// One-pixel strokes over saturated columns, slightly brighter on each capture.
Pixels strokes(int number) {
    Pixels p(testWidth*testHeight*4,255);
    for (unsigned y=0;y<testHeight;++y) for (unsigned x=0;x<testWidth;++x) for (unsigned k=0;k<3;++k)
        p[4*(y*testWidth+x)+k]=uint8_t(x%7==3 || y%11==5 ? 250 : ((x^y/9)>>k&1 ? 200 : 20)+number);
    return p;
}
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
        if (number>=allowed) {
#ifdef LENS_DLSSG
            ++emptyReads;
#endif
            return moved;
        }
        ++number;
#ifdef LENS_CAMERA
        gpu.upload(t.Get(),camera(number));
#else
        if (detailed) {
            gpu.upload(t.Get(),strokes(number));
            return true;
        }
#ifdef LENS_DLSSG
        gpu.upload(t.Get(),fixture(number));
#else
        // Adjacent steps above the rapid threshold but below the cut threshold.
        const unsigned value=repeatedPixels ? 64+(number-1)/2 :
                             panFixture ? 64+20*(number%2) : controlled ? 63+number : number==1 ? 64 : 192;
        gpu.upload(t.Get(),std::vector<uint8_t>(4*testWidth*testHeight,uint8_t(value)));
#endif
#endif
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
    bool desktopDuplication() const { return false; }
    void waitForFrame(DWORD ms){Sleep(ms);}
    bool framePending(){return number<allowed;}
    void refreshPending(){}
};
std::atomic<bool> offered{true}, refused{false}, builtFast{false};
std::atomic<int> features{0};
struct ProbeFile {
    static bool offersFast(const fs::path&) { return offered; }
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
    bool requested=false, active=false;
    unsigned builtWidth=0;
    bool fast() const { return active; }
    void resize(unsigned w,unsigned h,bool f=false){ resizeWithin(w,h,w,h,f); }
    void resizeWithin(unsigned w,unsigned h,unsigned capacityW,unsigned capacityH,bool f=false){
        modelCapacityWidth=capacityW;
        // One feature for each network or capacity, like the real adapter.
        f=f && offered;
        if (f!=requested || capacityW!=builtWidth) {
            ++features;
            requested=f;
            builtWidth=capacityW;
            builtFast=active=f && !refused;
        }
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
            gpu.upload(corrected.Get(),detailed ? gpu.read(src) : Pixels(4*testWidth*testHeight,uint8_t(90+ticket)));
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
#ifdef LENS_DLSSG
std::atomic<int> spikeMs{}, delayed{};
std::atomic<std::shared_ptr<const Pixels>> fifth;
struct ProbeSink {
    Gpu& gpu;
    Texture t;
    std::shared_ptr<Pixels> prepared;
    ProbeSink(Gpu& g,HWND,NativeFg*):gpu(g),t(gpu.make(testWidth,testHeight,testFormat,true)){}
    ID3D12Resource* target(unsigned,unsigned){return t.Get();}
    Gpu::Submission submit(ID3D12GraphicsCommandList*) {throw std::runtime_error("unexpected async");}
    double copy(ID3D12GraphicsCommandList*,ID3D12Resource* frame=nullptr) {
        const auto ms=gpu.finish();
        prepared=std::make_shared<Pixels>(gpu.read(frame ? frame : t.Get()));
        // Include exactly one stall in the measured interpolation + copy cost.
        if (flipCalls==4 && spikeMs && !delayed.exchange(1)) {
            if (*prepared==fixture(5)) throw std::runtime_error("Stall would hit real frame");
            Sleep(spikeMs.load());
        }
        return ms;
    }
    HRESULT lastStatus() const {return S_OK;}
    UINT lastPresentId() const { return 0; }
    UINT observedId(UINT* =nullptr) const { return 0; }
    bool flip(bool=false) {
        if (!prepared) throw std::runtime_error("no image");
        displayed.store(prepared);
        if (flipCalls==4) fifth.store(prepared);
        if (++flipCalls==holdAt) {
            inHold=true;
            const auto deadline=GetTickCount64()+4000;
            while (holdAt && GetTickCount64()<deadline) Sleep(1);
            inHold=false;
            if (holdAt) throw std::runtime_error("hold timeout");
        }
        return true;
    }
};
#else
struct ProbeSink {
    Gpu& gpu;
    Texture t;
    bool generated=false;
    ProbeSink(Gpu& g,HWND):gpu(g),t(gpu.make(testWidth,testHeight,testFormat,true)){}
    ID3D12Resource* target(unsigned,unsigned){return t.Get();}
    Gpu::Submission submit(ID3D12GraphicsCommandList*) {
        generated=false;
        ++submissions;
        return gpu.submit();
    }
    double copy(ID3D12GraphicsCommandList*,ID3D12Resource* frame=nullptr){
        generated=frame!=nullptr;
        const auto ms=gpu.finish();
#ifdef LENS_CAMERA
        if (frame) between(gpu.read(frame));
#endif
        return ms;
    }
    HRESULT lastStatus() const { return S_FALSE; }
    bool flip(){
        if (gpu.pending()) throw std::runtime_error("Present before fence");
        ++flipCalls;
        if (rejectedFlips>0) { --rejectedFlips; return false; }
        ++acceptedFlips;
        if (std::exchange(generated,false)) {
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
#endif
BOOL fakeAffinity(HWND,DWORD* affinity){*affinity=WDA_EXCLUDEFROMCAPTURE;return TRUE;}
}
#define Capture ProbeInput
#define CaptureContext ProbeContext
#define Presenter ProbeSink
#ifndef LENS_REAL_ENGINE
#define ModelFile ProbeFile
#define Engine ProbeEngine
#endif
#define GetWindowDisplayAffinity fakeAffinity
#include "studio.cpp"
#undef Engine
#undef ModelFile
#undef Capture
#undef Presenter
#undef CaptureContext
#undef GetWindowDisplayAffinity

namespace {
using namespace lens;
Status wait(Studio& studio,auto ready) {
    for(int i=0;i<3000;i++){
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
} // namespace
