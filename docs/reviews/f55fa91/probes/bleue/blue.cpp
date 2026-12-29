#define LENS_DLSSG
#define LENS_STUDIO_PROBES
#include "studio.hpp"
#undef LENS_STUDIO_PROBES
#include "native_cadence.hpp"
#include <chrono>
#include <future>
#include <iostream>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <stdexcept>

void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}

namespace simulation {
using lens::NativeCadence;
using namespace std::chrono_literals;
struct TestClock {
    using duration=std::chrono::nanoseconds;
    using rep=duration::rep;
    using period=duration::period;
    using time_point=std::chrono::time_point<TestClock>;
    static constexpr bool is_steady=true;
    inline static time_point t{};
    static time_point now() noexcept { return t; }
};
struct SlotTimer {
    void waitUntil(TestClock::time_point until) { TestClock::t=std::max(TestClock::t,until); }
};
struct Texture { ID3D12Resource* Get() { return nullptr; } };
struct Gpu {
    struct SeparateQueue {};
    Gpu()=default;
    Gpu(const Gpu&,SeparateQueue) {}
    double elapsedMs() const { return 0.; }
    double waitMs() const { return 0.; }
    uint64_t submissions() const { return 0; }
    void discard() {}
    ID3D12GraphicsCommandList* begin() { return nullptr; }
};
struct Presenter {
    UINT lastPresentId() const { return 0; }
    UINT observedId(UINT* =nullptr) const { return 0; }
    void copy(ID3D12GraphicsCommandList*,ID3D12Resource*) {}
    bool flip(bool) { return true; }
};
struct TextureFg {
    unsigned extras=0,spike=0;
    std::chrono::milliseconds slow;
    ID3D12Resource* interpolate(ID3D12Resource*,ID3D12Resource*,ID3D12Resource*,
                               unsigned,unsigned,bool seed,Gpu*,ID3D12GraphicsCommandList**) {
        if (!seed) TestClock::t+=(++extras==spike ? slow : 1ms);
        return nullptr;
    }
};
#include "stage.inc"

unsigned cadence(unsigned spike,bool reset,bool automatic=false) {
    TestClock::t={};
    Gpu owner;
    NativeOutput stage(owner);
    TextureFg fg{0,spike,automatic ? 48ms : 12ms};
    Presenter output;
    unsigned generated=0,probeCount=0;
    for (unsigned i=1;i<=610;++i) {
        NativeOutput::Input in{};
        in.hz=automatic ? 60 : 144;
        in.interval=i==1 ? 0. : 1000./(automatic ? 30 : 60);
        in.adaptive=true;
        in.ceiling=2;
        in.budget=automatic ? 0 : 20;
        in.reset=i==1 || (reset && i==11);
        const auto source=TestClock::time_point{}+16666667ns*i*(automatic ? 2 : 1);
        in.pollStart=in.acquired=std::max(TestClock::now(),source);
        TestClock::t=in.ready=in.acquired+8ms;
        stage.submit(fg,output,std::move(in),false,[]{return false;});
        const auto r=stage.take();
        require(r.presented && !r.cancelled,"real frame dropped");
        if (i==10) probeCount=fg.extras;
        if (i>10) generated+=r.generated;
    }
    std::cout<<"B1 auto="<<automatic<<" slow_call="<<spike<<" reset11="<<reset<<" real=610 calls_1_10="<<probeCount
             <<" calls_11_610="<<fg.extras-probeCount<<" interpolated_11_610="<<generated<<'\n';
    return generated;
}
}

namespace bench {
using namespace lens;
#include "metrics.inc"

FrameSample pair(uint64_t index) {
    FrameSample f{};
    f.frame=index;
    f.fresh=f.presented=f.nativeOnWorker=f.nativeLateCapture=true;
    f.passes=f.evaluations=f.generated=1;
    f.nativeFactor=2;
    f.nativeFirstMs=8;
    f.nativeGapMs=8;
    f.afterAcquireMs=16;
    f.presentQpc=index;
    f.sourceChange=f.sourceActivity=0;
    f.fgMinDifference=0;
    f.nativeMidId=unsigned(index*2-1);
    f.nativeRealId=unsigned(index*2);
    return f;
}

bool movingTrial(bool motion,unsigned nonzero) {
    Policy policy{};
    policy.parallel=true;
    constexpr bool textures=true,peer=true,moving=true,control=false,measurePairs=true;
    constexpr unsigned factor=2,count=900,idle=count/6;
    DEVMODEW mode{};
    mode.dmDisplayFrequency=60;
    std::vector<FrameSample> samples;
    for (unsigned i=1;i<=count;++i) {
        auto f=pair(i);
        if (i<=nonzero) f.fgMinDifference=2.;
        if (i==1) f.sourceChange=f.sourceActivity=.01f;
        if (motion && i>idle) f.sourceChange=f.sourceActivity=.05f;
        samples.push_back(f);
    }
    Status before{},after{};
    before.nativeParallel=after.nativeParallel=true;
    before.nativeActive=after.nativeActive=factor;
    after.nativeFrames=after.nativeExact=after.nativePeerFrames=after.distinct=after.inferences=
        after.generated=after.nativeCompletedFrame=after.frames=count;
    after.nativePresented=factor*count;
    #include "boundary.inc"
    #include "verdict.inc"
    #include "accept.inc"
    const Metrics baseline(samples,0,idle,factor,1,true,60),run(samples,idle,count,factor,1,true,60);
    const auto above=run.scene.end()-std::upper_bound(run.scene.begin(),run.scene.end(),percentile(baseline.scene,95));
    std::cout<<"B2 groups="<<m.groups<<" above_idle_25s="<<above<<" distinct_30s="<<m.different
             <<" distinct_25s="<<run.different<<" result="<<result<<" accepted="<<valid<<'\n';
    return valid;
}

size_t observed(bool reset,bool conflict) {
    auto first=pair(1),second=pair(2),next=pair(3);
    first.fgMinDifference=2.;
    if (reset) {
        next.cut=true;
        next.nativeFactor=1;
        next.generated=0;
        next.nativeMidId=0;
        next.nativeRealId=5;
        next.fgMinDifference=next.nativeFirstMs=next.nativeGapMs=-1.;
    }
    if (conflict) {
        first.nativeObservedBeforeReal=1;
        first.nativeRefreshBeforeReal=10;
        // Already observed the real ID on refresh 11, then a different
        // refresh for the same ID in the next group.
        second.nativeObservedStart=2;
        second.nativeRefreshStart=11;
        next.nativeObservedBeforeReal=2;
        next.nativeRefreshBeforeReal=12;
    } else {
        next.nativeObservedStart=3;
        next.nativeRefreshStart=10;
        next.nativeObservedBeforeReal=4;
        next.nativeRefreshBeforeReal=11;
    }
    const Metrics m({first,second,next},0,3,2,1,true,60);
    std::cout<<"B3 reset="<<reset<<" conflict="<<conflict<<" x2_n="<<m.x2First.size()
             <<" observed_ids="<<m.x2ObservedIds<<" adjacent="<<m.x2Adjacent<<'\n';
    return m.x2Adjacent;
}
}

int main() try {
    using simulation::cadence;
    using bench::movingTrial;
    using bench::observed;
    for (bool automatic:{false,true}) {
        require(cadence(0,false,automatic)==600,"B1 reference");
        require(cadence(1,false,automatic)==0,"B1 lock");
        require(cadence(1,true,automatic)>590,"B1 reset");
        require(cadence(4,false,automatic)>590,"B1 warm");
    }
    require(!movingTrial(false,0),"B2 no difference");
    require(movingTrial(false,1),"B2 idle");
    require(movingTrial(true,1),"B2 one line");
    require(movingTrial(true,900),"B2 reference");
    require(observed(false,false)==1 && observed(true,false)==0,"B3 observations");
    require(observed(false,true)==0 && observed(true,true)==1,"B3 conflict");
    return 0;
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
