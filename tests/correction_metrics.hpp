#pragma once
#include "native_fg_metrics.hpp"
#include <fstream>
#include <iomanip>

// The existing FG verdict requires a model evaluation on each real frame.
// Detached rendering has different semantics. Never treat a raw bypass as
// a zero-age correction or count a generated frame as a fresh capture.
namespace lens::focus_probe {
inline const char* inputName(const FrameSample& f) {
    return f.directGpu?"shared":f.desktopDuplication?"dxgi":"windows";
}

struct CorrectionMetrics {
    size_t fresh=0,real=0,chains=0,accepted=0,extras=0,aborted=0,cuts=0;
    size_t fast=0,fastExtras=0,fastChange=0,fastActivityOnly=0,observed=0;
    size_t idleRedraws=0,dxgi=0,calibrating=0,limited=0,pixelChecks=0,different=0;
    size_t x2Adjacent=0,x2AdjacentDistinct=0,x2AdjacentDistinctUnder20=0;
    uint64_t dropped=0;
    size_t completedPasses=0,reducedChains=0;
    int requestedPasses=0,minChain=0,maxChain=0;
    int maxStride=1;
    unsigned minWidth=0,maxWidth=0,lastWidth=0,lastHeight=0;
    std::vector<double> age,fastAge,timing,generatedTiming,change,activity;
    CorrectionMetrics(const std::vector<FrameSample>& rows,double startMs,double endMs) {
        RefreshEvidence refresh;
        std::vector<const FrameSample*> pairs;
        for (const auto& f:rows) {
            if (f.completedMs<startMs || f.completedMs>=endMs) continue;
            require(!f.directGpu && f.decoupled && !f.frozen && !f.loop,"Unexpected correction pipeline");
            require(f.generated>=0 && f.passes>0 && f.evaluations>=0 && f.evaluations<=f.passes,
                    "Invalid work counters");
            require(!requestedPasses || f.passes==requestedPasses,"Pass setting changed during trial");
            requestedPasses=f.passes;
            dropped+=f.lossDelta;
            // Count a finished model chain once, even on an idle redraw. A
            // reprojected correction without completion costs no new passes.
            if (f.evaluations) {
                ++chains;
                completedPasses+=f.evaluations;
                reducedChains+=f.evaluations<f.passes;
                minChain=minChain?std::min(minChain,f.evaluations):f.evaluations;
                maxChain=std::max(maxChain,f.evaluations);
            }
            extras+=f.generated;
            accepted+=f.generated+int(f.presented);
            aborted+=f.interrupted;
            if (f.generated && f.fgMinDifference>=0) {
                ++pixelChecks;
                different+=f.fgMinDifference>0;
            }
            if (!f.fresh) {
                idleRedraws+=f.presented;
                continue;
            }
            ++fresh;
            dxgi+=f.desktopDuplication;
            cuts+=f.cut;
            calibrating+=f.calibrating;
            limited+=f.memoryLimited;
            if (!f.presented || f.interrupted) continue;
            ++real;
            lastWidth=f.width;
            lastHeight=f.height;
            minWidth=minWidth?std::min(minWidth,f.width):f.width;
            maxWidth=std::max(maxWidth,f.width);
            maxStride=std::max(maxStride,f.neuralStride);
            require(f.presentQpc>0 && std::isfinite(f.afterAcquireMs) && f.afterAcquireMs>=0,
                    "Missing acquisition-to-Present timing");
            timing.push_back(f.afterAcquireMs);
            // A 1x group can observe either Present ID of an earlier pair.
            // Only completed groups with accepted intermediates are timed
            // separately, regardless of which IDs DXGI happened to report.
            refresh.observe(f);
            if (f.generated) generatedTiming.push_back(f.afterAcquireMs);
            if (f.generated==1) pairs.push_back(&f);
            if (f.corrected) {
                require(std::isfinite(f.correctionAgeMs) && f.correctionAgeMs>=0,"Invalid correction age");
                age.push_back(f.correctionAgeMs);
            }
            // Cuts, stale anchor rejections and warm-up frames remain in the
            // overall coverage denominator even without an adjacent score.
            if (f.cut || f.sourceChange<0 || f.sourceActivity<0) continue;
            ++observed;
            change.push_back(f.sourceChange);
            activity.push_back(f.sourceActivity);
            if (f.sourceChange>=.04f) ++fastChange;
            else if (f.sourceActivity>=.085f) ++fastActivityOnly;
            else continue;
            ++fast;
            fastExtras+=f.generated;
            if (f.corrected) fastAge.push_back(f.correctionAgeMs);
        }
        for (const auto* pair:pairs) {
            if (!refresh.claimAdjacent(*pair)) continue;
            ++x2Adjacent;
            if (std::isfinite(pair->fgMinDifference) && pair->fgMinDifference>0) {
                ++x2AdjacentDistinct;
                x2AdjacentDistinctUnder20+=pair->afterAcquireMs<20.;
            }
        }
        for (auto v:{&age,&fastAge,&timing,&generatedTiming,&change,&activity}) std::sort(v->begin(),v->end());
    }
    void print(double seconds) const {
        const auto pct=[](size_t n,size_t total){return total?100.*double(n)/double(total):-1.;};
        std::cout<<" active="<<(!fresh?"none":dxgi==fresh?"dxgi":dxgi?"mixed":"windows")
                 <<" final_size="<<lastWidth<<'x'<<lastHeight<<" width_range="<<minWidth<<'-'<<maxWidth
                 <<" max_stride="<<maxStride<<" calibrating="<<calibrating<<" memory_limited="<<limited
                 <<" fresh="<<fresh<<" real="<<real<<" fresh_hz="<<fresh/seconds<<" accepted_dxgi="<<accepted
                 <<" accepted_hz="<<accepted/seconds<<" extras="<<extras<<" extra_checks="<<pixelChecks
                 <<" different_sets="<<different<<" redraws="<<idleRedraws<<" interruptions="<<aborted
                 <<" dropped="<<dropped<<" cuts="<<cuts<<" nr_chains="<<chains<<" nr_hz="<<chains/seconds
                 <<" requested_passes="<<requestedPasses<<" completed_passes="<<completedPasses
                 <<" passes_hz="<<completedPasses/seconds<<" reduced_chains="<<reducedChains
                 <<" passes_per_chain="<<(chains?double(completedPasses)/double(chains):-1.)
                 <<" passes_range="<<minChain<<'-'<<maxChain
                 <<" corrected="<<age.size()<<" coverage_pct="<<pct(age.size(),real)
                 <<" age_p50_ms="<<percentile(age,50)<<" age_p95_ms="<<percentile(age,95)
                 <<" acquired_to_present_p50_ms="<<percentile(timing,50)
                 <<" acquired_to_present_p95_ms="<<percentile(timing,95)
                 <<" generated_groups_n="<<generatedTiming.size()
                 <<" generated_acquired_to_present_p50_ms="<<percentile(generatedTiming,50)
                 <<" generated_acquired_to_present_p95_ms="<<percentile(generatedTiming,95)
                 <<" x2_adjacent_refresh_n="<<x2Adjacent
                 <<" x2_adjacent_refresh_distinct_n="<<x2AdjacentDistinct
                 <<" x2_adjacent_refresh_under20_distinct_n="<<x2AdjacentDistinctUnder20
                 <<" scored="<<observed<<" change_p95="<<percentile(change,95)
                 <<" activity_p95="<<percentile(activity,95)<<" fast_n="<<fast
                 <<" fast_change="<<fastChange<<" fast_activity_only="<<fastActivityOnly
                 <<" fast_extras="<<fastExtras<<" fast_corrected="<<fastAge.size()
                 <<" fast_coverage_pct="<<pct(fastAge.size(),fast)
                 <<" fast_age_p50_ms="<<percentile(fastAge,50)<<" fast_age_p95_ms="<<percentile(fastAge,95);
    }
};

// Preserve the original 'passes' (requested) and 'evaluations' (completed,
// zero means no result) fields for comparison with pre-priority traces.
inline void correctionCsv(std::ostream& file,const std::vector<FrameSample>& rows,double beginMs,
                          double endMs,bool motionPriority) {
    file<<"elapsed_ms,slice,frame,stamp_100ns,present_qpc,input,width,height,passes,stride,target_fps,"
          "calibrating,memory_limited,fresh,presented,interrupted,cut,change,activity,corrected,reused,"
          "age_ms,evaluations,nr_queue_ms,display_gpu_ms,acquired_to_present_ms,generated,planned,"
          "worker,fg_min_difference,dropped,motion_priority,reduced_chain,fsr_requested,fsr_evaluated,"
          "fsr_ms,sr_active,sr_ms,stability_ms,cancelled_generated,mid_ms,mid_id,real_id,"
          "obs_start,refresh_start,obs_mid,refresh_mid,obs_real,refresh_real\n"<<std::setprecision(12);
    for (const auto& f:rows) {
        const double t=f.completedMs-beginMs;
        if (t<0 || f.completedMs>=endMs) continue;
        file<<t<<','<<1+int(t/5000.)<<','<<f.frame<<','<<f.stamp<<','<<f.presentQpc<<','<<inputName(f)
            <<','<<f.width<<','<<f.height<<','<<f.passes<<','<<f.neuralStride<<','<<f.calibratedFps
            <<','<<f.calibrating<<','<<f.memoryLimited<<','<<f.fresh<<','<<f.presented<<','<<f.interrupted
            <<','<<f.cut<<','<<f.sourceChange<<','<<f.sourceActivity<<','<<f.corrected<<','<<f.reused<<',';
        if (f.corrected) file<<f.correctionAgeMs;
        file<<','<<f.evaluations<<','<<f.neuralQueueMs<<','<<f.gpuMs<<','<<f.afterAcquireMs<<','
            <<f.generated<<','<<(f.fsrRequested ? unsigned(1+f.generated+f.cancelledGenerated) : f.nativeFactor)
            <<','<<f.nativeOnWorker<<','<<f.fgMinDifference<<','<<f.lossDelta
            <<','<<motionPriority<<','<<(f.evaluations>0 && f.evaluations<f.passes)
            <<','<<f.fsrRequested<<','<<f.fsrEvaluated<<','<<f.fsrMs<<','<<f.srActive<<','<<f.srMs
            <<','<<f.stabilityMs<<','<<f.cancelledGenerated<<','<<f.nativeFirstMs
            <<','<<f.nativeMidId<<','<<f.nativeRealId<<','<<f.nativeObservedStart<<','<<f.nativeRefreshStart
            <<','<<f.nativeObservedBeforeMid<<','<<f.nativeRefreshBeforeMid
            <<','<<f.nativeObservedBeforeReal<<','<<f.nativeRefreshBeforeReal<<'\n';
    }
}
}
