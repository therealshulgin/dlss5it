#include "frame_costs.hpp"
#include "neural_policy.hpp"
#include "nr_size.hpp"
#include "cadence.hpp"
#include "native_cadence.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
void check(bool good,const char* why) {
    if (!good) throw std::runtime_error(why);
}
void checkNeuralPolicy() {
    using namespace lens;
    constexpr uint64_t gib=1024ull*1024*1024;
    check(NeuralPolicy::displayTarget(0)==60 && NeuralPolicy::displayTarget(59.94)==60 &&
          NeuralPolicy::displayTarget(75)==75 && NeuralPolicy::displayTarget(240)==120 &&
          NeuralPolicy::displayTarget(std::numeric_limits<double>::quiet_NaN())==60,"refresh range");
    for (float cap:{.125f,.33f,.5f,.875f,1.f}) {
        for (auto budget:{0ull,2ull,4ull,8ull,24ull}) {
            const auto limited=NeuralPolicy::memoryCeiling(3840,2160,cap,budget*gib,0);
            check(limited<=cap && limited>=.125f,"memory exceeded user ceiling");
            if (!budget || budget>=4) check(limited==cap,"spurious capacity limit");
        }
    }
    check(NeuralPolicy::memoryCeiling(3840,2160,1,2*gib,0)<1,"small budget ignored");
    check(NeuralPolicy::memoryCeiling(1280,720,1,8*gib,8*gib)==.5f,"pressure ignored");
    const auto safe=safeAutoScale(100,100,.5f,1.f);
    check(!workingSize(100,100,safe).blocked() && safe<=1,"unsafe memory limit");

    NeuralPolicy p;
    AdaptiveScale scale;
    p.reset(true,false,false,60,1);
    scale.reset(1,60);
    for (int i=0;i<80;i++) p.sample(2.,21.,16.67,scale);
    check(p.stride()==3 && !p.calibrating() && scale.scale()==1,"cadence-only controller");
    p.submitted();
    check(!p.due(true,false,16,16,0,0) && p.deferred(),"first skip");
    check(!p.due(false,false,16,16,0,0),"redraw counted as a capture");
    check(!p.due(true,false,16,32,0,0) && p.due(true,false,16,48,0,0),"third input");
    p.submitted();
    check(p.due(true,false,16,16,0,.1f) && p.stride()==1,"fast pan should refresh");
    check(p.passBudget(10,true,true)==5 && p.passBudget(1,true,true)==1 &&
          p.passBudget(10,true,false)==10 && p.passBudget(10,false,true)==10,"pan budget");
    for (int i=0;i<3;i++) p.due(true,false,16,16,0,0);
    check(p.stride()==3 && p.passBudget(10,true,true)==10,"slow scene did not resume");
    p.submitted();
    check(!p.due(true,false,16,16,.028f,.01f) && p.stride()==2,"moderate pan");
    p.submitted();
    check(p.due(true,false,16,16,.028f,.01f,.05f,0) && p.stride()==1,"anchor drift ignored");
    for (int i=0;i<3;i++) p.due(true,false,16,16,0,0);
    p.submitted();
    check(p.due(true,false,16,64,0,0),"next chain did not anticipate age");
    p.due(true,false,20,20,.05f,0,0,0,true);
    for(int i=0;i<20;++i) p.due(true,false,20,20,0,0,0,0,true);
    check(p.passBudget(10,true,true)<10,"resumed during jump apex");
    for(int i=0;i<15;++i) p.due(true,false,20,20,0,0,0,0,true);
    check(p.passBudget(10,true,true)==10,"held partial passes after landing");
    p.submitted();
    check(p.due(true,false,40,65,0,0),"age protection");
    check(p.due(false,true,0,0,0,0) && !p.deferred(),"force a still image or cut");
    for (int i=0;i<4;i++) p.sample(1.,1.,16.,scale);
    check(p.stride()==3,"premature cadence recovery");
    for (int i=0;i<60;i++) p.sample(1.,1.,16.,scale);
    check(p.stride()==1,"latched cadence");

    for (int hz:{30,60,90,120}) {
        const double period=1000./hz;
        p.reset(false,true,true,hz,.875f);
        scale.reset(.875f,hz);
        for (int i=0;i<100;i++) {
            p.sample(1.,0.,period,scale);
            p.sample(1.,100.,1000.,scale);
            p.sample(1.,std::numeric_limits<double>::infinity(),period,scale);
        }
        check(p.calibrating() && scale.scale()==.875f,"idle or invalid sample ended calibration");
        for (int i=0;i<4;i++) p.sample(period*.2,period*1.1,period,scale);
        check(!p.calibrating() && p.stride()==1 && scale.scale()<.875f,"calibration-only controller");
        for (int i=0;i<hz*15;i++) p.sample(.3,.4,period,scale);
        check(scale.scale()==.875f,"scale should climb back");
        p.reset(true,true,true,hz,1.f);
        scale.reset(1,hz);
        for (int i=0;i<hz*2;i++) p.sample(period*.1,i%4==0 ? period*1.6 : 0.,period,scale);
        check(!p.calibrating() && p.stride()==4 && scale.scale()<1,"joint policy overload");
    }
}
void checkMotionOnset() {
    using namespace lens;
    constexpr double dt=1000./60;
    AdaptiveScale scale;
    scale.reset(1,60);
    // One slot, one period of dispatch overhead, no cancellation. Sweep the
    // start of motion across the in-flight job rather than aligning it with
    // a completion. Costs approximate the recorded five- and ten-pass loads.
    for (auto [passes,full]:{std::pair{5,63.},std::pair{10,135.}}) {
        int missing=0, oldest=0, latest=0;
        for (int onset=90;onset<102;++onset) {
            NeuralPolicy p;
            p.reset(true,false,false,60,1);
            int scheduled=-1,ready=-1,anchor=-1;
            for (int i=0;i<onset+20;++i) {
                const bool completed=ready==i;
                if (completed) anchor=scheduled;
                const bool valid=anchor>=0 && dt*(i-anchor)<=150.;
                if (i>=onset && anchor>=onset) break;
                if (i>=onset) {
                    if (valid) oldest=std::max(oldest,i-anchor);
                    else ++missing;
                    latest=std::max(latest,i-onset+1);
                }
                const bool due=p.due(true,!valid,dt,valid ? dt*(i-anchor) : 0.,
                                     i<onset ? .001f : .05f,0,0,0,true);
                if (due && i>=ready) {
                    const int job=p.passBudget(passes,true,true);
                    scheduled=i;
                    ready=i+1+int(std::ceil(full*job/passes/dt));
                    p.submitted();
                }
                p.sample(.3,completed ? full : 0.,dt,scale);
            }
        }
        std::cout<<"onset_model passes="<<passes<<" missing="<<missing
                 <<" oldest_frames="<<oldest<<" latest_frames="<<latest<<'\n';
        check(!missing && oldest<=6 && latest<=4,"long chain blocked the first motion correction");
    }
    NeuralPolicy p;
    p.reset(true,false,false,60,1);
    auto tick=[&](double cost,float change,bool priority=true) {
        p.sample(.3,cost,dt,scale);
        p.due(true,false,dt,dt,change,0,0,0,priority);
        return p.passBudget(5,priority,true);
    };
    for(int i=0;i<8;++i) check(tick(21.,.001f)==5,"light chain needlessly shortened");
    check(tick(120.,.001f)==5,"one spike shortened passes");
    check(tick(21.,.001f)==5,"isolated spike persisted");
    for(int i=0;i<12;++i) tick(63.,.001f);
    check(p.passBudget(5,true,true)==2 && p.stride()<=2,"slow changing stream not protected");
    check(p.passBudget(5,true,false)==5 && p.passBudget(5,false,true)==5,"still or manual passes lost");
    check(tick(63.,.001f,false)==5 && p.stride()==4,"priority disabled");
    check(tick(63.,.001f)==2,"guard lost on reactivation");
    for(int i=0;i<12;++i) tick(63.,0.f);
    check(p.passBudget(5,true,true)==5 && p.stride()==4,"identical republications lost full quality");
    check(tick(63.,.001f)==2,"motion after stationary frames");
    p.due(false,true,0,0,0,0,0,0,true);
    check(p.passBudget(5,true,false)==5,"final stopped frame was capped");
    p.due(true,false,200.,0,.001f,0,0,0,true);
    check(p.passBudget(5,true,true)==5,"slow still-image sequence was capped");
    p.due(true,false,dt,dt,0,.001f,0,0,true);
    check(p.passBudget(5,true,true)==2,"local activity missed during restart");
    for(int i=0;i<12;++i) tick(26.,.001f);
    check(p.passBudget(5,true,true)==5,"quality did not recover when load fell");
    for(int i=0;i<12;++i) tick(63.,0.f);
    p.submitted();
    check(p.due(true,false,750.,0,.05f,0,0,0,true) && p.passBudget(5,true,true)==1,
          "rapid restart after pause did not use the tight budget");
    check(p.passBudget(5,true,false)==5,"redraw after rapid restart was capped");
    p.reset(true,false,false,60,1);
    check(tick(80.,.001f)==5 && tick(80.,.001f)==5,"warm-up shortened");
    p.reset(false,true,true,60,1);
    for(int i=0;i<24;++i) check(tick(80.,.05f)==5,"calibration-only passes shortened");
}
void checkLateCorrections() {
    using namespace lens;
    NeuralPolicy p;
    // The diagnostic must work in fixed-pass mode, independently of
    // calibration. Deliberately use a large capture stamp, not CPU time.
    p.reset(false,false,false,60,1);
    int64_t stamp=7'000'000'000'000;
    int requested=10;
    auto chain=[&](int count,double gpuMs,int ticks=1'600'000,bool continuous=true) {
        const auto source=stamp;
        // A new input every 10 ms while one chain occupies the only slot.
        // No completion on these inputs, even if an old anchor expires.
        while (ticks>100'000) {
            stamp+=100'000;
            p.suggestPasses(requested,0,stamp,0,0,true);
            ticks-=100'000;
        }
        stamp+=ticks;
        return p.suggestPasses(requested,count,stamp,source,gpuMs,continuous);
    };
    p.suggestPasses(requested,0,stamp,0,0,false);
    // 160 ms age, of which 125 ms in the GPU queue. Allow 85 ms of GPU
    // time at a 120 ms target, hence 6 of the 10 requested passes.
    check(!chain(10,125) && !chain(10,125) && chain(10,125)==6,"late full-chain threshold");
    check(p.suggestPasses(10,0,stamp+=100'000,0,0,true)==6,"missing status between completions");
    check(p.passBudget(10,true,true)==10 && p.stride()==1,"diagnostic changed fixed passes");
    check(chain(10,135,1'800'000)==5,"slowest recent completion ignored");
    check(chain(10,125)==5 && chain(10,125)==5 && chain(10,125)==6,"old miss never retired");
    check(!chain(10,125,1'500'000),"valid 150 ms completion counted as late");
    check(!chain(10,125) && !chain(10,125) && !chain(5,125),"partial result counted");
    check(!chain(10,125) && !chain(10,125) && !chain(10,125,1'600'000,false),"cut or accepted result");
    check(!chain(10,125) && !chain(10,125) && !chain(10,12),"non-GPU delay blamed on passes");
    check(!chain(10,125) && !chain(10,125) && !chain(10,std::numeric_limits<double>::quiet_NaN()),
          "invalid GPU timing counted");
    const auto old=stamp;
    check(!p.suggestPasses(10,0,stamp+=900'000,0,0,true),"source gap");
    for (int i=0;i<7;++i) p.suggestPasses(10,0,stamp+=100'000,0,0,true);
    check(!p.suggestPasses(10,10,stamp+=100'000,old,125,true) && !chain(10,125) && !chain(10,125),
          "completion across a pause counted");
    check(chain(10,125)==6 && !p.suggestPasses(10,10,stamp,stamp-1'600'000,125,true),
          "repeated stamp preserved the warning");
    check(!chain(10,125) && !chain(10,125) && !p.suggestPasses(10,0,stamp-=100'000,0,0,true),
          "clock reversal preserved the warning");
    check(!chain(10,125) && !chain(10,125),"clock reversal kept earlier misses");
    const auto duplicate=stamp-1'600'000;
    check(!p.suggestPasses(10,10,stamp+=100'000,duplicate,125,true),"counted duplicate late source");
    check(!chain(10,125) && !chain(10,125) && chain(10,125)==6,"warning did not resume");
    requested=1;
    check(!p.suggestPasses(requested,0,stamp+=100'000,0,0,true),"new count inherited old advice");
    check(!chain(1,125) && !chain(1,125) && chain(1,125)==1,"one-pass resolution advice");
    p.clearSuggestion();
    check(!chain(1,125),"source reset kept stale warning");
}
void checkFrameCosts() {
    // At 60 fps the adaptation threshold is 14 ms. Splitting work across
    // queues must not turn a costly group into an apparently cheap one.
    for (double producer:{10.,14.,14.25,15.,18.}) {
        lens::FrameCosts costs;
        lens::AdaptiveScale scale;
        scale.reset(1.f,60);
        lens::Status status{};
        for (int i=0;i<30;i++) {
            lens::FrameSample f{};
            f.presented=true;
            f.frameMs=25;
            f.gpuMs=producer;
            costs.complete(status,scale,f,18.-producer,1000./30,i==0);
            check(f.gpuMs==18 && status.gpuMs==18 && status.p95==18 && status.frameMs==25,
                  "missing or duplicated output cost");
        }
        check(scale.scale()==.875f,"split GPU work did not lower scale");
        lens::FrameSample bad{};
        bad.gpuMs=101;
        for (int i=0;i<30;i++) {
            bad.interrupted=i%2==0;
            bad.presented=bad.interrupted;
            costs.complete(status,scale,bad,0,1000./30,false);
        }
        check(status.p95==18 && status.gpuMs==18 && scale.scale()==.875f,
              "rejected or interrupted presentation counted");
        for (int i=1;i<=270;i++) {
            lens::FrameSample f{};
            f.gpuMs=i;
            f.presented=true;
            costs.complete(status,scale,f,0,0,i==1);
            if (i==1) check(status.p95==1,"old source in cost window");
        }
        check(status.p95==258 && scale.scale()==.875f,"rolling window or ineligible group");
        scale.reset(1.f,60);
        for (int i=0;i<30;i++) {
            lens::FrameSample f{};
            f.presented=true;
            f.gpuMs=5;
            f.neuralQueueMs=8;
            costs.complete(status,scale,f,5,1000./30,i==0);
        }
        check(status.gpuMs==10 && status.p95==10 && scale.scale()==.875f,
              "detached work should affect scale and retain a separate column");
    }
}
void checkScale() {
    lens::AdaptiveScale a;
    auto hold=[&](int seconds,double ms) {
        for (int i=0;i<60*seconds;i++) a.sample(ms,1000./60);
    };
    a.reset(1.f,60);
    for (int i=0;i<10;i++) a.sample(200.,1000./60);
    check(a.scale()==1.f,"isolated overload");
    hold(6,25);
    check(a.scale()==.5f && a.limited(),"persistent GPU pressure at floor");
    hold(1,4);
    check(a.scale()==.5f,"premature upgrade");
    hold(15,4);
    check(a.scale()==1.f && !a.limited(),"recovery");
    a.reset(.91f,120);
    hold(4,9);
    check(a.scale()==.5f,"120 Hz target");
    hold(16,1);
    check(a.scale()==.91f,"never overshoot custom ceiling");
    a.reset(.333f,30);
    hold(3,50);
    check(a.limited() && a.scale()==.333f,"manual ceiling below floor");
    a.reset(.75f,60);
    for (int i=0;i<240;i++) {
        a.sample(std::numeric_limits<double>::quiet_NaN(),10);
        a.sample(40,1000);
        a.sample(i%2 ? 19 : 1,16);
    }
    check(a.scale()==.75f,"half-rate and invalid samples");
    a.reset(1.f,60);
    hold(1,24);
    hold(4,1);
    check(a.scale()==1.f,"first upgrade");
    hold(2,20);
    auto lower=a.scale();
    hold(6,1);
    check(lower<1.f && a.scale()<=lower,"failed upgrade cooldown");
    a.reset(1.f,60);
    for (int i=0;i<20;i++) a.sample(15.,2000.);
    check(a.scale()==1.f,"idle photo treated as overload");
    a.sample(760.,812.);
    a.sample(755.,807.);
    check(a.scale()==.875f,"persistent multi-pass overload");

    // At roughly two captures per second a single millisecond of overhead
    // used to turn sustained GPU pressure into an apparently idle source.
    for (auto [gpu,dt] : {std::pair{480.,500.},{480.,501.},{475.,516.},{495.,516.},{499.,550.},{500.,550.}}) {
        a.reset(1.f,60);
        for (int i=0;i<120;++i) a.sample(gpu,dt);
        check(a.scale()==.5f && a.limited(),"slow GPU-bound capture ignored");
        hold(16,3.);
        check(a.scale()==1.f && !a.limited(),"recovery after slow capture");
    }
    a.reset(1.f,60);
    for (int i=0;i<120;++i) {
        a.sample(15.,2000.);
        a.sample(500.,5000.);
    }
    check(a.scale()==1.f && !a.limited(),"idle source changed the scale");
}

void checkSlotBudget(int setting,double interval,double hz,double cost) {
    lens::Cadence c;
    constexpr int start=800, count=1000;
    int total=0;
    for (int i=0;i<start+count;++i) {
        const auto p=c.next(setting,i*interval,interval,hz,0,cost);
        check(p.frames>=1 && p.frames<=(setting ? setting : 6),"invalid frame count");
        if (p.frames>1) {
            check(p.spacingMs>=1000./hz,"intermediates spaced above refresh");
            check((p.frames-1)*p.spacingMs+cost<=interval+1e-8,"interpolation displaced a source frame");
        }
        if (i<start) continue;
        total+=p.frames;
        check(total<=(i-start+1)*std::max(1.,interval*hz/1000.)+1.000001,
              "cumulative presentation budget exceeded");
    }
    // Check useful throughput as well as the bound. Auto may periodically
    // probe a lower count at exact multiples of the source frequency.
    if ((hz==60 && interval>=29.9 && interval<32) || (hz==59.94 && interval==1000./30 && setting!=0))
        check(total>=int(count*interval*hz/1000.)-1,"lost fractional refresh opportunities");
    if (setting==6 && interval==100 && hz==60)
        check(total==6*count,"10 fps no longer fills a 60 Hz display");
    if (setting!=0 && interval==1000./30 && hz==60)
        check(total==2*count,"30 fps no longer fills a 60 Hz display");
    if (interval<=1000./hz) check(total==count,"oversubscribed source produced extra frames");
}
void checkLatencyBudget() {
    // At 40 fps on a 240 Hz display, five intermediate slots fit at most.
    // A 14 ms ceiling with 4 ms of work leaves only two slots.
    for (int setting : {0,2,3,4,5,6}) {
        lens::Cadence c;
        const int cap=setting ? setting : 6;
        int peak=1;
        for (int i=0;i<1200;++i) {
            const auto plan=c.next(setting,i*25.,25.,240.,0.,4.,14.);
            check(plan.frames>=1 && plan.frames<=std::min(cap,3),"latency cap ignored");
            if (plan.frames>1) {
                check(plan.spacingMs>=1000./240.,"latency cap compressed a refresh");
                check(4.+(plan.frames-1)*plan.spacingMs<=14.+1e-8,"real frame missed its deadline");
            }
            peak=std::max(peak,plan.frames);
        }
        check(peak==std::min(cap,3),"latency cap left available slots unused");
        for (double cost : {9.9,14.,19.}) {
            const auto plan=c.next(setting,30000.+cost,25.,240.,0.,cost,14.);
            check(plan.frames==1 && plan.spacingMs==0,"insufficient budget delayed a real frame");
        }
        const auto recovered=c.next(setting,30050.,25.,240.,0.,4.,0.);
        check(recovered.frames==cap,"disabled ceiling did not restore throughput");
    }
    lens::Cadence c;
    check(c.next(6,0.,50.,200.,0.,5.,10.).frames==2,"exact final slot dropped");
    check(c.next(6,50.,50.,200.,0.,5.,9.99).frames==1,"overdue final slot retained");
    for (double invalid : {-1.,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()}) {
        check(c.next(6,100.,50.,200.,0.,5.,invalid).frames==1 && c.period==0,"invalid latency cap");
    }
}
void checkNativeCadence() {
    using lens::NativeCadence;
    using lens::pairAdjustmentMs;
    check(pairAdjustmentMs(16,32,8)==0 && pairAdjustmentMs(16,16,-8)==0,
          "fixed pair stays centered with signed WGC stamps");
    check(pairAdjustmentMs(16,16,1)==2 && pairAdjustmentMs(16,48,-1)==-2 &&
          pairAdjustmentMs(16,32,7)==.5 && pairAdjustmentMs(16,32,-7)==-.5,
          "fixed pair bounded phase correction");
    for (double interval : {0.,10.,20.,40.,64.,std::numeric_limits<double>::quiet_NaN()})
        check(pairAdjustmentMs(16,interval,4)==0,"ignore unrelated capture cadence");
    check(pairAdjustmentMs(16,16,-35)==0 && pairAdjustmentMs(16,16,35)==0 &&
          pairAdjustmentMs(16,16,std::numeric_limits<double>::infinity())==0 &&
          pairAdjustmentMs(0,16,1)==0,"ignore invalid timing on fixed pairs");
    // At 100 Hz each slot is 10 ms. Demand a stable producer before ramping up.
    NativeCadence c;
    auto plan=[&](double cost=2.,double change=0.,double age=0.,int budget=0,unsigned cap=6) {
        return c.next(cap,100.,60.,0.,5.,age,cost,change,budget);
    };
    for (unsigned level=1;level<=6;++level) {
        c={};
        auto step=[&] { return c.next(6,100.,10.*level,0.,5.,5.,2.,0.,0).factor; };
        check(step()==1 && step()==1 && step()==level,"native ramp or steady factor");
        for (unsigned cap=6;cap>=2;--cap)
            check(c.next(cap,100.,10.*level,0.,5.,5.,2.,0.,0).factor==std::min(level,cap),
                  "native ceiling reduction delayed");
    }

    c={};
    check(plan().factor==1 && plan().factor==1 && plan().factor==6,"native initial ramp");
    check(plan(13.).factor==6 && plan().factor==6,"native isolated overload changed factor");
    check(plan(13.).factor==6 && plan(13.).factor==5,"native persistent overload ignored");
    check(plan().factor==5 && plan().factor==5 && plan().factor==6,"native premature recovery");
    check(plan(2.,.024f).factor==6 && plan(2.,.025f).factor==2 && plan(2.,.039f).factor==2 &&
          plan(2.,.04f).factor==1 && plan(2.,.11f).factor==1,"native rapid motion bypass");
    check(plan().factor==1 && plan(2.,.035f).factor==1 && plan().factor==1 &&
          plan().factor==1 && plan().factor==6,"native rapid motion recovery");
    auto texture=[&](double activity){ return c.next(6,100.,60.,0.,5.,0.,2.,0.,0,activity); };
    check(texture(.055f).factor==2 && texture(.085f).factor==1 && texture(.06).factor==1 &&
          texture(0.).factor==1 && texture(0.).factor==1 && texture(.001).factor==6,
          "native fine texture cancellation or recovery");
    const auto automatic=plan();
    check(automatic.allowanceMs>50. && automatic.allowanceMs<=95.,"native automatic budget");
    check(plan(2.,0.,0.,2).allowanceMs==8. && plan(2.,0.,0.,250).allowanceMs==100.,
          "native explicit budget range");
    check(plan(2.,0.,4.,25).factor==3 && plan(2.,0.,5.,25).factor==2 &&
          plan(2.,0.,25.,25).factor==1 && plan().factor==6,"native deadline reserved no copy time");
    check(plan(40.,0.,5.,30).factor==1,"native generation cost exceeded deadline");

    // Use one controller across display changes. Each switch must clear history.
    for (auto [hz,expected] : {std::pair{20.,1u},{59.94,3u},{120.,6u},{60.,3u},{1000.,6u}}) {
        auto step=[&] { return c.next(6,hz,50.,0.,5.,5.,2.,0.,0).factor; };
        check(step()==1 && step()==1 && step()==expected,"native cadence retained a previous refresh");
    }
    // Six elapsed slots with five missing captures still describe a fast source.
    c={};
    for (int i=0;i<30;++i)
        check(c.next(6,100.,60.,5.,5.,5.,2.,0.,0).factor==1,"native dropped captures fed back into demand");
    for (int i=0;i<80;++i) c.next(6,100.,60.,5.,30.,30.,2.,0.,60);
    check(c.next(6,100.,60.,5.,30.,30.,2.,0.,60).factor==3,"native producer cost ignored");
    check(c.next(6,100.,60.,5.,30.,30.,2.,0.,0).factor==2,"native automatic budget ignored producer age");

    // Bad observations must bypass and erase both the level and the pending ramp.
    auto invalid=[&](NativeCadence::Plan bad) {
        check(bad.factor==1 && bad.allowanceMs==0.,"native invalid sample accepted");
        check(plan().factor==1 && plan().factor==1 && plan().factor==6,"native reset kept history");
    };
    for (unsigned cap : {0u,1u,7u}) invalid(plan(2.,0.,0.,0,cap));
    invalid(plan(2.,0.,0.,-1));
    for (double hz : {19.,1001.}) invalid(c.next(6,hz,60.,0.,5.,5.,2.,0.,0));
    for (double dt : {0.,251.}) invalid(c.next(6,100.,dt,0.,5.,5.,2.,0.,0));
    for (double bad : {std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity(),-1.}) {
        invalid(c.next(6,bad,60.,0.,5.,5.,2.,0.,0));
        invalid(c.next(6,100.,bad,0.,5.,5.,2.,0.,0));
        invalid(c.next(6,100.,60.,bad,5.,5.,2.,0.,0));
        invalid(c.next(6,100.,60.,0.,bad,5.,2.,0.,0));
        invalid(plan(2.,0.,bad));
        invalid(plan(bad));
        invalid(plan(2.,bad));
        invalid(texture(bad));
    }
}

void checkNativeRetryLimits() {
    // At 100 Hz with a 10 ms age a 21 ms budget leaves room for 2x.
    // An expired 35 ms cost may not override any other limit.
    lens::NativeCadence cadence;
    auto plan=[&](double dt,int budget,double change,double activity) {
        return cadence.next(6,100.,dt,0.,10.,10.,35.,change,budget,activity);
    };
    auto blocked=[&](double dt,int budget,double change,double activity) {
        cadence={};
        for (int i=0;i<600;++i) {
            const auto p=plan(dt,budget,change,activity);
            check(p.factor==1 && !p.expireCost,"adaptive retry bypassed a hard limit");
        }
    };
    blocked(10.,21,0.,0.); // source already fills this display
    blocked(30.,20,0.,0.); // no slot after the copy guard
    blocked(30.,21,.05,0.);
    blocked(30.,21,0.,.09);
    for (int i=0;i<2;++i)
        check(plan(30.,21,0.,0.).factor==1,"retry during rapid motion recovery");
    for (int i=0;i<16;++i)
        check(plan(30.,21,0.,0.).factor==1,"retry before 500 ms of eligible input");
    const auto probe=plan(30.,21,0.,0.);
    check(probe.factor==2 && probe.expireCost,"retry did not start at 2x");
    // Ignore the old cost on the first measured frame after re-priming,
    // including when the ceiling would normally allow more than 2x.
    const auto fresh=cadence.next(6,100.,30.,0.,10.,10.,0.,0.,60);
    check(fresh.factor==2 && !fresh.expireCost,"premature ramp after a retry");
}

void checkCadence() {
    lens::Cadence cadence;
    for (double hz : {60.,120.,144.,240.}) {
        const double tick=1000./hz;
        for (double sign : {-1.,1.}) {
            double elapsed=0;
            int generated=0;
            cadence={};
            for (int i=0;i<600;++i) {
                // Exactly half refresh on average with alternating +/-10% jitter.
                double dt=(2.+((i%2) ? sign : -sign)*.2)*tick;
                elapsed+=dt;
                auto p=cadence.next(2,elapsed,dt,hz,0,tick*.4);
                generated+=p.frames-1;
                check(p.frames<=2 && p.spacingMs+tick*.4<=dt,"jitter displaced real frame");
                check(i+1+generated<=elapsed/tick+1.,"jitter exceeded total refresh count");
            }
            check(generated==600,"jitter lost half-rate interpolation slots");
            check(cadence.next(2,elapsed+tick,tick,hz).frames==1,"jitter leaked a burst at full rate");
        }
    }
    cadence={};
    for (int n=1;n<=6;++n) {
        const auto p=cadence.next(n,0,20,300);
        check(p.frames==n && (n==1 || std::abs(n*p.spacingMs-20)<.001),"fixed spacing");
    }
    check(cadence.next(6,0,80,60).frames==1,"hitch");
    check(cadence.next(6,0,0,60).frames==1,"duplicate");
    check(cadence.next(6,0,170,60).frames==1,"stale input");
    check(cadence.next(6,0,100,60).frames==6,"10 fps on 60 Hz");
    check(cadence.next(6,0,16.67,60).frames==1,"10 to 60 fps without a burst");
    cadence={};
    check(cadence.next(6,0,150,40).frames==4,"slots limited by pacing horizon");
    cadence={};
    check(cadence.next(6,0,50,60,2,4).frames==1,"flip pressure won't lower source rate");
    cadence={};
    check(cadence.next(6,0,33.3,60).frames==2,"respect 60 Hz");
    cadence={};
    check(cadence.next(6,0,140,60).spacingMs*5<84,"delay bound");
    for (int n=1;n<=6;++n) {
        cadence={};
        for (int i=0;i<1200;i++) {
            const auto plan=cadence.next(0,i*25.,25.,40.*n);
            check(plan.frames>=1 && plan.frames<=6,"automatic range");
        }
        check(cadence.extra==n-1,"automatic refresh matching");
    }
    for (int setting : {0,2,6}) {
        for (double interval : {29.99,30.,30.01,31.25,1000./30,100.,1000./60,8.})
            checkSlotBudget(setting,interval,60.,12.);
        checkSlotBudget(setting,1000./30,59.94,5.);
        checkSlotBudget(setting,1000./24,59.94,5.);
        checkSlotBudget(setting,1000./60,144.,6.);
        cadence={};
        double now=0;
        int frames=0;
        for (int i=0;i<1000;++i) {
            const double interval=i%3==0 ? 50. : (i%2 ? 31.25 : 17.);
            now+=interval;
            const auto plan=cadence.next(setting,now,interval,60.);
            frames+=plan.frames;
            check(frames<=1.+now*.06,"burst after rate transition");
            check(plan.frames==1 || plan.spacingMs>=1000./60,"transition compressed an interval");
        }
    }
    cadence={};
    check(cadence.next(6,0,31.25,60,0,20).frames==1,"insufficient time after GPU work");
    check(cadence.next(6,0,50,60,2,35).frames==1,"missed inputs inflated the GPU budget");
    check(cadence.next(6,0,50,60,0,std::numeric_limits<double>::quiet_NaN()).frames==1,
          "invalid GPU timing");
    check(cadence.next(6,0,30,60).frames==2,"first fractional decision");
    check(cadence.next(6,30,30,60).frames==2,"second fractional decision");
    check(cadence.next(6,60,30,60).frames==1,"per-frame rounding returned");
    check(cadence.next(6,80,20,60).frames==1,"fraction burst after acceleration");
    check(cadence.next(6,100,20,150).frames==3,"refresh change kept an old phase");
    check(cadence.next(6,120,20,60).frames==1,"slower display exceeded its budget");
    check(cadence.next(6,320,200,60).frames==1 && cadence.period==0,"gap kept an old phase");
    check(cadence.next(6,350,30,60).frames==2,"fractional phase did not reset");
    check(cadence.next(6,380,30,60).frames==2,"fractional phase did not progress");
    check(cadence.next(6,410,30,60).frames==1,"fractional phase advanced too early");
    check(cadence.next(6,440,30,110).frames==3,"refresh change did not reset fractional phase");
}
}
int main() try {
    checkNeuralPolicy();
    checkMotionOnset();
    checkLateCorrections();
    checkFrameCosts();
    checkScale();
    checkCadence();
    checkLatencyBudget();
    checkNativeCadence();
    checkNativeRetryLimits();
    std::cout << "Live performance policies OK\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
