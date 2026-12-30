// CPU-only regression cases for the manual focus benchmark. No game,
// presentation, driver or private model is involved.
#include "native_fg_metrics.hpp"
#include "correction_metrics.hpp"
#include <sstream>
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

void correctionCases() {
    std::vector<FrameSample> rows;
    for (unsigned i=1;i<=9;++i) {
        auto f=frame(i,i==5);
        f.completedMs=1000.*i;
        f.decoupled=f.desktopDuplication=true;
        f.corrected=(i==3 || i==5 || i==6 || i==7);
        f.reused=(i==5 || i==6);
        f.correctionAgeMs=f.reused?i*10.:0.;
        f.evaluations=i==7?1:0;
        f.cut=(i==2);
        f.sourceActivity=i==3?.085f:0.f;
        f.sourceChange=(i==4 || i==5)?.04f:0.f;
        f.fresh=(i!=7);
        f.interrupted=(i==8);
        f.presented=!f.interrupted;
        rows.push_back(f);
    }
    // Exclude the two endpoints outside [2000,9000). The raw cut and raw
    // fast frame are coverage misses. A redraw still finishes one NR chain.
    const CorrectionMetrics m(rows,2000,9000);
    require(m.fresh==6 && m.real==5 && m.cuts==1 && m.observed==4 && m.age.size()==3 &&
            m.fast==3 && m.fastChange==2 && m.fastActivityOnly==1 && m.fastAge.size()==2 &&
            m.fastExtras==1 && m.extras==1 && m.different==0 && m.chains==1 && m.accepted==7 &&
            m.idleRedraws==1 && m.aborted==1 && m.dxgi==6,"Correction coverage or group boundaries");
    require(percentile(m.age,50)==50. && percentile(m.age,95)==60. &&
            percentile(m.fastAge,50)==0. && percentile(m.fastAge,95)==50.,"Correction age percentiles");
    const CorrectionMetrics raw(rows,2000,3000);
    require(raw.real==1 && raw.age.empty() && percentile(raw.age,95)<0,"Raw frame treated as exact");

    for (auto& f:rows) f.passes=5;
    rows[2].evaluations=5;
    rows[4].evaluations=2;
    const CorrectionMetrics priority(rows,2000,9000);
    require(priority.requestedPasses==5 && priority.chains==3 && priority.completedPasses==8 &&
            priority.reducedChains==2 && priority.minChain==1 && priority.maxChain==5 &&
            priority.age==m.age,"Requested passes confused with completed passes or correction age");
    std::ostringstream csv;
    correctionCsv(csv,rows,2000,9000,true);
    std::istringstream lines(csv.str());
    std::string line;
    require(bool(std::getline(lines,line)) && line.find(",motion_priority,reduced_chain,")!=std::string::npos &&
            line.ends_with("obs_start,refresh_start,obs_mid,refresh_mid,obs_real,refresh_real"),
            "Missing cadence context in correction export");
    for (size_t i=1;i<8;++i) {
        require(bool(std::getline(lines,line)),"Missing correction export row");
        std::istringstream fields(line);
        std::vector<std::string> values;
        std::string value;
        while (std::getline(fields,value,',')) values.push_back(value);
        const auto calls=rows[i].evaluations;
        require(values.size()==49 && values[8]=="5" && values[22]==std::to_string(calls) &&
                values[31]=="1" && values[32]==(calls>0 && calls<5?"1":"0"),
                "Correction CSV lost requested or completed passes");
    }
    rows[2].evaluations=6;
    bool rejected=false;
    try { (void)CorrectionMetrics(rows,2000,9000); }
    catch (const std::runtime_error&) { rejected=true; }
    require(rejected,"Model chain exceeded the requested pass count");
}

void correctionObservations() {
    auto first=frame(1),second=frame(2),last=frame(3,false);
    for (auto* f:{&first,&second,&last}) {
        f->decoupled=true;
        f->completedMs=double(f->frame);
        f->fgMinDifference=.5;
    }
    // The FSR path has no native multiplier. An extra was nevertheless
    // accepted, and the next 1x group can supply its missing observations.
    second.fsrRequested=second.fsrEvaluated=true;
    second.nativeFactor=0;
    second.nativeOnWorker=false;
    second.afterAcquireMs=20.;
    last.afterAcquireMs=1.;
    second.nativeObservedStart=1;
    second.nativeRefreshStart=10;
    second.nativeObservedBeforeMid=2;
    second.nativeRefreshBeforeMid=11;
    last.nativeObservedStart=3;
    last.nativeRefreshStart=12;
    last.nativeObservedBeforeReal=4;
    last.nativeRefreshBeforeReal=13;
    const CorrectionMetrics full({first,second,last},1,4);
    require(full.x2Adjacent==2 && full.x2AdjacentDistinct==2 && full.x2AdjacentDistinctUnder20==1 &&
            full.generatedTiming.size()==2 && percentile(full.generatedTiming,50)==16. &&
            percentile(full.generatedTiming,95)==20.,"Generated timing included 1x or miscounted 20 ms");
    const CorrectionMetrics truncated({first,second,last},1,3);
    require(truncated.x2Adjacent==1 && truncated.generatedTiming==full.generatedTiming,
            "Late observation outside interval affected adjacency or timing");
    for (double difference:{-1.,0.}) {
        auto unverified=first;
        unverified.fgMinDifference=difference;
        const CorrectionMetrics noPixels({unverified,second},1,3);
        require(noPixels.x2Adjacent==1 && !noPixels.x2AdjacentDistinct && !noPixels.x2AdjacentDistinctUnder20,
                "Missing or identical RGB line counted as distinct");
    }
    auto duplicate=first;
    duplicate.frame=4;
    duplicate.completedMs=4.;
    require(CorrectionMetrics({first,second,duplicate},1,5).x2Adjacent==1,
            "Two pairs claimed the same observations");
    auto interrupted=first;
    interrupted.interrupted=true;
    interrupted.presented=false;
    const CorrectionMetrics aborted({interrupted,last},1,4);
    require(aborted.generatedTiming.empty() && !aborted.x2Adjacent && percentile(aborted.generatedTiming,95)<0.,
            "Interrupted group included in generated latency");

    // One absent refresh, a gap, reverse order or conflicting associations
    // in either direction must not establish adjacency.
    for (unsigned refresh:{0u,9u,12u}) {
        auto incomplete=second;
        incomplete.nativeRefreshBeforeMid=refresh;
        require(!CorrectionMetrics({first,incomplete},1,3).x2Adjacent,"Invalid refresh sequence accepted");
    }
    for (bool sameId:{false,true}) {
        auto conflict=last;
        conflict.nativeObservedStart=sameId ? 2 : 9;
        conflict.nativeRefreshStart=sameId ? 12 : 11;
        conflict.nativeObservedBeforeReal=2;
        conflict.nativeRefreshBeforeReal=11;
        require(!CorrectionMetrics({first,second,conflict},1,4).x2Adjacent,
                "Subsequent repeated poll repaired ambiguous association");
    }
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
    correctionCases();
    correctionObservations();
    motionCases();
    for (bool reset:{false,true}) for (bool conflict:{false,true}) observations(reset,conflict);
    std::cout<<"Focus benchmark motion and DXGI observations OK\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
