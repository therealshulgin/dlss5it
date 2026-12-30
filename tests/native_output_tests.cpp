// Production output loop with a deterministic clock and no GPU or window.
#include "blend.hpp"
#include "texture_fg.hpp"
#include "presenter.hpp"
#include "slot_timer.hpp"
#include "native_fg.hpp"
#include <iostream>

namespace lens {
using namespace std::chrono_literals;
struct TestClock {
    using duration=std::chrono::nanoseconds;
    using rep=duration::rep;
    using period=duration::period;
    using time_point=std::chrono::time_point<TestClock>;
    static constexpr bool is_steady=true;
    inline static time_point time{};
    static time_point now() noexcept { return time; }
};
struct TestTimer {
    using Clock=TestClock;
    void waitUntil(Clock::time_point deadline) { Clock::time=std::max(deadline,Clock::time); }
};
struct TestGpu {
    struct SeparateQueue {};
    TestGpu()=default;
    TestGpu(const TestGpu&,SeparateQueue) {}
    unsigned lists=0,discards=0;
    double elapsedMs() const { return lists*.5; }
    double waitMs() const { return lists*.25; }
    uint64_t submissions() const { return lists; }
    void discard() noexcept { ++discards; }
    ID3D12GraphicsCommandList* begin() { return nullptr; }
};
struct TestPresenter {
    unsigned accepted=0,reject=0;
    UINT lastPresentId() const { return accepted; }
    UINT observedId(UINT* =nullptr) const { return 0; }
    void copy(ID3D12GraphicsCommandList*,ID3D12Resource*) {}
    bool flip(bool) {
        if (accepted+1==reject) return false;
        ++accepted;
        return true;
    }
};
constexpr HudRegion mask{.1f,.2f,.7f,.8f};
struct TestFg {
    unsigned failAt=0,calls=0,seeds=0;
    std::chrono::milliseconds firstCost{1};
    bool overload=false;
    ID3D12Resource* interpolate(ID3D12Resource*,ID3D12Resource*,ID3D12Resource*,
                               unsigned,unsigned index,bool seed,TestGpu* gpu,
                               ID3D12GraphicsCommandList**,std::span<const HudRegion> hud,ID3D12Resource* autoHud) {
        if (autoHud) throw std::runtime_error("Unexpected automatic HUD");
        if (hud.size()!=1 || hud.front()!=mask) throw std::runtime_error("HUD snapshot changed");
        if (seed) { ++seeds; return nullptr; }
        if (index==failAt) throw NativeFg::Error("injected");
        ++gpu->lists;
        TestClock::time+=(++calls==1 || overload ? firstCost : 1ms);
        return nullptr;
    }
};
}

#define Gpu TestGpu
#define SlotTimer TestTimer
#define TextureFg TestFg
#define Presenter TestPresenter
#include "native_output.hpp"
#undef Presenter
#undef TextureFg
#undef SlotTimer
#undef Gpu

namespace {
using namespace lens;
void check(bool good,const char* why) {
    if (!good) throw std::runtime_error(why);
}

struct Harness {
    TestGpu owner;
    NativeOutput stage{owner};
    TestFg fg;
    TestPresenter sink;
    NativeOutput::Input in{};
    Harness() {
        TestClock::time={};
        in.hud[0]=mask;
        in.hudCount=1;
    }
    NativeOutput::Result group(bool parallel) {
        in.pollStart=in.acquired=TestClock::now();
        TestClock::time+=8ms;
        in.ready=TestClock::now();
        stage.submit(fg,sink,in,parallel,[]{return false;});
        auto result=stage.take();
        check(!stage.pending(),"duplicate collection");
        return result;
    }
};

// Reproduce the two closed-loop lockouts from the f55fa91 review. Neither
// the clock nor the test hands the controller a new low cost at 1x.
void recovery(bool automatic,bool stall,bool overload) {
    Harness h;
    h.in.adaptive=true;
    h.in.hz=automatic ? 60 : 144;
    h.in.budget=automatic ? 0 : 20;
    h.fg.firstCost=stall ? (automatic ? 48ms : 12ms) : 1ms;
    h.fg.overload=overload;
    unsigned generated=0;
    for (unsigned i=1;i<=610;++i) {
        const auto period=16666667ns*(automatic ? 2 : 1);
        h.in.reset=i==1;
        h.in.interval=i==1 ? 0. : 1000./(automatic ? 30 : 60);
        TestClock::time=std::max(TestClock::now(),TestClock::time_point{}+period*i);
        const auto r=h.group(false);
        check(!r.failure && r.presented && !r.cancelled,"adaptive real frame lost");
        if (i>10) generated+=r.generated;
    }
    check(h.sink.accepted>=610,"missing real frame");
    if (overload)
        check(h.fg.calls>=3 && h.fg.calls<=10,"persistent overload retry frequency");
    else if (stall)
        check(generated>=560 && h.fg.seeds==2,"failed to prime and resume 2x after a spike");
    else check(generated==600 && h.fg.seeds==1,"steady 2x regression");
    std::cout<<"auto="<<automatic<<" spike="<<stall<<" sustained="<<overload
             <<" calls="<<h.fg.calls<<" groups_11_610_x2="<<generated<<'\n';
}

void partial(bool parallel,unsigned error,unsigned reject) {
    Harness h;
    h.in.ceiling=4;
    const auto primed=h.group(parallel);
    check(!primed.failure && primed.presented && !primed.generated,"initial seed");
    h.fg.failAt=error;
    h.sink.reject=reject;
    const auto r=h.group(parallel);
    const auto expected=error ? error-1 : reject ? reject-2 : 3;
    check(r.generated==expected && r.presented==(!error && !reject) && !r.cancelled,
          "partial group counted an unaccepted image");
    check(h.sink.accepted==1+r.generated+unsigned(r.presented),"accepted prefix lost");
    check(bool(r.failure)==bool(error) && h.stage.gpu.discards==unsigned(error!=0),
          "ordinary rejection confused with exception");
    for (unsigned i=0;i<r.generated;++i)
        check(r.intermediateEnds[i]>(i ? r.intermediateEnds[i-1] : r.started),"missing end timestamp");
    if (error) {
        check(r.gpuMs==expected*.5 && r.waitMs==expected*.25 && r.submissions==expected,
              "partial costs lost");
        try { std::rethrow_exception(r.failure); }
        catch (const NativeFg::Error& e) { check(std::string_view(e.what())=="injected","wrong error"); }
        h.fg.failAt=0;
        const auto next=h.group(parallel);
        check(!next.failure && next.presented && !next.generated,"failure retained NGX history");
    }
}
}
int main() try {
    for (bool automatic:{false,true}) {
        recovery(automatic,false,false);
        recovery(automatic,true,false);
        recovery(automatic,true,true);
    }
    for (bool parallel:{false,true}) {
        partial(parallel,0,0);
        partial(parallel,0,4); // after seed and two accepted intermediates
        for (unsigned i=1;i<=3;++i) partial(parallel,i,0);
    }
    std::cout<<"Native output recovery and partial results OK\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
