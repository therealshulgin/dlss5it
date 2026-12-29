// CPU-only regression cases for the manual focus benchmark. No game,
// presentation, driver or private model is involved.
#include "native_fg_metrics.hpp"
#include <string_view>

namespace {
using lens::FrameSample;
using namespace lens::focus_probe;
using namespace std::literals;

FrameSample frame(unsigned index,bool pair=true) {
    FrameSample f{};
    f.frame=index;
    f.fresh=f.presented=f.nativeOnWorker=true;
    f.passes=f.evaluations=1;
    f.sourceChange=f.sourceActivity=0;
    f.afterAcquireMs=16;
    f.presentQpc=index;
    f.generated=pair?1:0;
    f.nativeFactor=1+f.generated;
    if (pair) {
        f.nativeFirstMs=f.nativeGapMs=8;
        f.fgMinDifference=0;
        f.nativeMidId=index*2-1;
    }
    f.nativeRealId=pair?index*2:index*2-1;
    return f;
}

constexpr unsigned perSlice=150,slices=6,baseline=perSlice,active=perSlice*(slices-1);
MotionEvidence trial(unsigned above,unsigned distinct,double difference=1.,bool generated=true) {
    MotionEvidence motion;
    for (unsigned slice=0;slice<slices;++slice) {
        const auto start=slice*perSlice;
        std::vector<FrameSample> samples;
        for (auto i=start+1;i<=start+perSlice;++i) {
            auto f=frame(i,generated);
            // The very last calibration group exceeds the old threshold.
            if (generated && (i==baseline || (i>baseline && i-baseline<=distinct)))
                f.fgMinDifference=i==baseline ? 2. : difference;
            if (i>baseline && i-baseline<=above) f.sourceChange=.02f;
            samples.push_back(f);
        }
        const Metrics m(samples,start,start+perSlice,2,1,generated,60);
        if (!slice && generated) require(m.substantial==1,"Missing calibration counterexample");
        motion.add(m,slice==0);
    }
    require(motion.frames==active && motion.aboveIdle==above && motion.different==distinct,
            "Calibration leaked into motion coverage");
    return motion;
}

void motionCases() {
    // All count checks are assumed to have succeeded. Neither calibration
    // differences nor motion alone can make a generated run conclusive.
    const auto still=trial(0,0), onlyMotion=trial(active,0), onlyPixels=trial(0,active);
    const auto partial=trial(active,active-1), weak=trial(active,active,.75);
    for (const auto* m:{&still,&onlyMotion,&onlyPixels,&partial,&weak}) {
        const auto v=verdict(true,false,false,false,m);
        require(!v.generated && v.name()=="INCONCLUSIVE"sv,"False positive in moving fixed trial");
    }
    require(!verdict(true,false,false,true,&onlyMotion).generated,"Adaptive used idle pixels");
    require(verdict(true,false,false,true,&partial).generated,"Adaptive rejected partial coverage");
    const auto control=trial(active,active);
    require(verdict(true,false,false,false,&control).generated,"Valid motion and lines rejected");
    require(!verdict(false,false,false,false,&control).generated,"Count mismatch accepted");
    require(verdict(true,false,false,false,nullptr).generated,"Non-moving trial altered");
    require(!trial(37,active).signal() && trial(38,active).signal(),"Unexpected p95 motion boundary");
    const auto one=trial(active,0,0,false), idleOne=trial(0,0,0,false);
    require(verdict(false,true,false,true,&one).one,"Intentional 1x needs no generated pixels");
    require(!verdict(false,true,false,true,&idleOne).one,"Idle control claimed motion");
    require(!verdict(true,false,false,true,&one).generated,"Calibration-only generation accepted");
    MotionEvidence missingReference;
    require(!missingReference.signal(),"Missing baseline accepted");
}

void observations(bool reset,bool conflict) {
    auto first=frame(1),second=frame(2),last=frame(3,!reset);
    last.cut=reset;
    last.nativeLateCapture=true;
    if (conflict) {
        first.nativeObservedBeforeReal=1;
        first.nativeRefreshBeforeReal=10;
        second.nativeObservedStart=2;
        second.nativeRefreshStart=11;
        last.nativeObservedBeforeReal=2;
        last.nativeRefreshBeforeReal=12;
    } else {
        last.nativeObservedStart=3;
        last.nativeRefreshStart=10;
        last.nativeObservedBeforeReal=4;
        last.nativeRefreshBeforeReal=11;
    }
    const Metrics m({first,second,last},0,3,2,1,true,60);
    require(m.x2ObservedIds==2 && m.x2ObservedPairs==1,"Missing observations from subsequent group");
    require(m.x2Adjacent==unsigned(!conflict),"Missed adjacency or conflicting DXGI association");
    require(m.x2First.size()==(reset?2u:3u) && m.exact==m.x2First.size(),"Re-prime counted as 2x");
    require(m.lateCaptures==unsigned(!reset),"Late 1x capture counted as late 2x");
    const Metrics before({first,second,last},0,2,2,1,true,60);
    require(before.x2Adjacent==unsigned(conflict),"Observations leaked across frame boundaries");
}
}

int main() try {
    motionCases();
    for (bool reset:{false,true}) for (bool conflict:{false,true}) observations(reset,conflict);
    std::cout<<"Focus benchmark motion and DXGI observations OK\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
