#pragma once
#include "studio.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace lens::focus_probe {
inline void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}

inline double percentile(const std::vector<double>& sorted,size_t p) {
    return sorted.empty() ? -1. : sorted[(sorted.size()*p-1)/100];
}

// Gather all polls in one measurement interval before claiming any pair.
// Later polls can fill a gap or invalidate an earlier observation. Even an
// unambiguous DXGI association is not a measurement of physical scanout.
class RefreshEvidence {
    std::unordered_set<uint32_t> observed,used;
    std::unordered_map<uint32_t,uint32_t> refreshById,idByRefresh;
    void observe(uint32_t id,uint32_t refresh) {
        if (!id) return;
        observed.insert(id);
        if (!refresh) return;
        // A conflict stays invalid even if a later poll repeats one side.
        auto [byId,newId]=refreshById.emplace(id,refresh);
        if (!newId && byId->second!=refresh) byId->second=0;
        auto [byRefresh,newRefresh]=idByRefresh.emplace(refresh,id);
        if (!newRefresh && byRefresh->second!=id) byRefresh->second=0;
    }
    uint32_t refreshOf(uint32_t id) const {
        const auto it=refreshById.find(id);
        if (it==refreshById.end() || !it->second || idByRefresh.at(it->second)!=id) return 0;
        return it->second;
    }
public:
    void observe(const FrameSample& f) {
        observe(f.nativeObservedStart,f.nativeRefreshStart);
        observe(f.nativeObservedBeforeMid,f.nativeRefreshBeforeMid);
        observe(f.nativeObservedBeforeReal,f.nativeRefreshBeforeReal);
    }
    size_t count() const { return observed.size(); }
    bool contains(uint32_t id) const { return observed.contains(id); }
    bool claimAdjacent(const FrameSample& f) {
        const auto mid=f.nativeMidId,real=f.nativeRealId;
        if (!mid || real<=mid || used.contains(mid) || used.contains(real)) return false;
        const auto a=refreshOf(mid),b=refreshOf(real);
        if (!a || b<=a || b-a!=1) return false;
        used.insert(mid);
        used.insert(real);
        return true;
    }
};

// Only completed real frames belong in the latency distribution. For texture
// generation, afterAcquireMs includes the earlier intermediate presentations.
struct Metrics {
    std::vector<double> timings,scene,overlaps;
    std::vector<double> oneX,interpolated,acquire,stampToPresent,capture,beforeCopy,copy,flip;
    std::vector<double> motion,renderBatch,gpu,fence;
    std::vector<double> x2First,x2Gap,x2Fast,x2Return,x2LagMid,x2LagReal;
    double halfRefreshMs;
    uint64_t x2Under20=0,x2SpacedUnder20=0,x2DistinctSpacedUnder20=0,x2FastUnder20=0;
    size_t x2ObservedIds=0,x2ObservedMid=0,x2ObservedReal=0,x2ObservedPairs=0,x2ObservedDistinctUnder20=0;
    size_t x2Adjacent=0,x2AdjacentDistinctUnder20=0,x2AdjacentDistinctReturnUnder20=0;
    std::array<uint64_t,7> planned{},sent{};
    uint64_t extras=0,exact=0,pixelChecks=0,different=0,substantial=0;
    uint64_t groups=0,trimmed=0,workerGroups=0,lateCaptures=0;
    uint64_t fast=0,fastInterpolated=0,fastExtras=0;
    uint64_t textureFast=0,textureInterpolated=0,batched=0;
    Metrics(const std::vector<FrameSample>& samples,uint64_t from,uint64_t to,unsigned factor,int passes,
            bool measurePairs,DWORD hz) : halfRefreshMs(hz>1 ? 500./hz : -1.) {
        std::vector<const FrameSample*> pairs;
        RefreshEvidence observed;
        uint64_t last=from;
        for (const auto& f:samples) {
            if (f.frame<=from || f.frame>to || !f.fresh || !f.presented ||
                f.evaluations!=passes || f.passes!=passes || f.interrupted || f.reused || f.loop || f.decoupled) continue;
            require(f.frame>last,"Duplicate or out-of-order presentation sample");
            last=f.frame;
            require(f.generated>=0 && unsigned(f.generated)<factor,"Invalid intermediate frame count");
            require(std::isfinite(f.afterAcquireMs) && f.afterAcquireMs>=0. && f.presentQpc>0,
                    "Missing acquisition-to-Present timing");
            // A re-prime at 1x can still observe both IDs of the preceding
            // pair, or contradict an earlier poll. Count only 2x pairs below.
            if (measurePairs) observed.observe(f);
            if (measurePairs && f.generated==1) {
                // Both intervals end at the start of an accepted Present.
                // With exactly one intermediate they partition afterAcquireMs.
                require(f.nativeFactor==2 && std::isfinite(f.nativeFirstMs) && f.nativeFirstMs>=0. &&
                        std::isfinite(f.nativeGapMs) && f.nativeGapMs>0. &&
                        std::abs(f.nativeFirstMs+f.nativeGapMs-f.afterAcquireMs)<.001,
                        "Missing or inconsistent parallel 2x Present timestamps");
                x2First.push_back(f.nativeFirstMs);
                x2Gap.push_back(f.nativeGapMs);
                x2Return.push_back(f.afterAcquireMs+f.flipMs);
                pairs.push_back(&f);
                // Skip missing IDs, wrap and non-forward counts. This distance
                // from the last observed ID is not a measured queue depth.
                if (f.nativeObservedBeforeMid && f.nativeMidId>f.nativeObservedBeforeMid)
                    x2LagMid.push_back(f.nativeMidId-1-f.nativeObservedBeforeMid);
                if (f.nativeObservedBeforeReal && f.nativeRealId>f.nativeObservedBeforeReal)
                    x2LagReal.push_back(f.nativeRealId-1-f.nativeObservedBeforeReal);
                if (f.afterAcquireMs<20.) {
                    ++x2Under20;
                    // A spacing diagnostic only. DXGI acceptance cannot establish scanout.
                    if (halfRefreshMs>0. && f.nativeGapMs>=halfRefreshMs) {
                        ++x2SpacedUnder20;
                        x2DistinctSpacedUnder20+=f.fgMinDifference>0;
                    }
                }
            }
            timings.push_back(f.afterAcquireMs);
            // Classify by accepted intermediates. Priming and fully trimmed
            // groups both present only a real image, even at a high ceiling.
            (f.generated ? interpolated : oneX).push_back(f.afterAcquireMs);
            // Keep signed WGC stamp offsets. Sum per frame before computing
            // percentiles. GPU times and fence waits overlap the wall times.
            acquire.push_back(f.acquireMs);
            stampToPresent.push_back(f.acquireMs+f.afterAcquireMs);
            capture.push_back(f.captureMs);
            beforeCopy.push_back(f.beforeCopyMs);
            copy.push_back(f.copyMs);
            flip.push_back(f.flipMs);
            motion.push_back(f.motionMs);
            renderBatch.push_back(f.ms);
            gpu.push_back(f.gpuMs);
            fence.push_back(f.fenceMs);
            extras+=f.generated;
            exact+=(unsigned(f.generated)==factor-1);
            require(!f.nativeOnWorker || f.nativeFactor,"Output worker sample without an NGX group");
            // The producer waits before it knows whether the incoming frame
            // crosses a cut. A reset on the worker primes the new scene at 1x.
            // It is still excluded from x2_n and fails the steady-series gate.
            require(!f.nativeLateCapture || (measurePairs && f.nativeOnWorker &&
                    (f.nativeFactor==2 || (f.cut && f.nativeFactor==1 && !f.generated))),
                    "Late capture outside a fixed parallel 2x group");
            if (f.nativeFactor) {
                const auto actual=1+unsigned(f.generated);
                require(actual<=f.nativeFactor && f.nativeFactor<=factor,"NGX count exceeds requested ceiling");
                ++groups;
                workerGroups+=f.nativeOnWorker;
                lateCaptures+=f.nativeLateCapture && f.nativeFactor==2;
                ++planned[f.nativeFactor];
                ++sent[actual];
                trimmed+=f.nativeFactor-actual;
                require(std::isfinite(f.nativeOverlapMs) && f.nativeOverlapMs>=0.,"Invalid NGX overlap duration");
                if (f.nativeOverlapMs>0.) overlaps.push_back(f.nativeOverlapMs);
            }
            if (f.sourceChange>=0 && !f.cut) {
                scene.push_back(f.sourceChange);
                batched+=f.batchedMotion;
                if (f.sourceChange<.04f && f.sourceActivity>=.085f) {
                    ++textureFast;
                    textureInterpolated+=f.generated>0;
                }
                // Keep this threshold fixed for comparisons across revisions.
                if (f.sourceChange>=.04f) {
                    ++fast;
                    fastInterpolated+=f.generated>0;
                    fastExtras+=f.generated;
                    if (measurePairs && f.generated==1) {
                        x2Fast.push_back(f.afterAcquireMs);
                        x2FastUnder20+=f.afterAcquireMs<20.;
                    }
                }
            }
            if (f.generated && f.fgMinDifference>=0) {
                ++pixelChecks;
                different+=f.fgMinDifference>0;
                substantial+=f.fgMinDifference>=1.;
            }
        }
        // A later poll in this interval can observe an earlier Present ID.
        // Statistics can miss refreshes. Neither matches nor gaps prove scanout.
        x2ObservedIds=observed.count();
        if (!pairs.empty()) {
            std::unordered_set<uint32_t> mids,reals;
            for (const auto* pair:pairs) {
                const bool mid=observed.contains(pair->nativeMidId);
                const bool real=observed.contains(pair->nativeRealId);
                if (mid) mids.insert(pair->nativeMidId);
                if (real) reals.insert(pair->nativeRealId);
                if (mid && real && pair->nativeMidId!=pair->nativeRealId) {
                    ++x2ObservedPairs;
                    x2ObservedDistinctUnder20+=pair->afterAcquireMs<20. && pair->fgMinDifference>0;
                    if (!observed.claimAdjacent(*pair)) continue;
                    ++x2Adjacent;
                    if (pair->fgMinDifference>0) {
                        x2AdjacentDistinctUnder20+=pair->afterAcquireMs<20.;
                        x2AdjacentDistinctReturnUnder20+=pair->afterAcquireMs+pair->flipMs<20.;
                    }
                }
            }
            x2ObservedMid=mids.size();
            x2ObservedReal=reals.size();
        }
        for (auto* values:{&timings,&scene,&overlaps,&oneX,&interpolated,&acquire,&stampToPresent,
                          &capture,&beforeCopy,&copy,&flip,&motion,&renderBatch,&gpu,&fence,
                          &x2First,&x2Gap,&x2Fast,&x2Return,&x2LagMid,&x2LagReal}) {
            require(std::all_of(values->begin(),values->end(),[](double v){return std::isfinite(v);}),
                    "Non-finite measurement");
            std::sort(values->begin(),values->end());
        }
    }
    void print() const {
        std::cout<<" timed="<<timings.size()<<" after_p50="<<percentile(timings,50)
                 <<" after_p95="<<percentile(timings,95)<<" generated="<<extras
                 <<" sampled_linesets="<<pixelChecks<<" distinct_sets="<<different<<" min_diff_ge_1="<<substantial
                 <<" change_n="<<scene.size()<<" change_p50="<<percentile(scene,50)
                 <<" change_p95="<<percentile(scene,95)<<" change_max="<<percentile(scene,100);
        if (groups) {
            std::cout<<" ngx_groups="<<groups<<" trimmed="<<trimmed
                     <<" worker_n="<<workerGroups<<" late_capture_n="<<lateCaptures
                     <<" overlap_n="<<overlaps.size()<<" overlap_p50_ms="<<percentile(overlaps,50)
                     <<" overlap_p95_ms="<<percentile(overlaps,95);
            for (unsigned n=1;n<=6;++n)
                std::cout<<" plan_"<<n<<"x="<<planned[n]<<" sent_"<<n<<"x="<<sent[n];
        }
        const auto under20=std::lower_bound(timings.begin(),timings.end(),20.)-timings.begin();
        std::cout<<" fast_n="<<fast<<" fast_interpolated="<<fastInterpolated<<" fast_extras="<<fastExtras
                 <<" texture_fast_n="<<textureFast<<" texture_interpolated="<<textureInterpolated
                 <<" motion_batched="<<batched
                 <<" under20_n="<<under20<<" under20_pct="<<(timings.empty()?-1.:100.*under20/timings.size())
                 <<" one_x_n="<<oneX.size()<<" interpolated_n="<<interpolated.size();
        auto stage=[](const char* name,const std::vector<double>& sorted) {
            std::cout<<' '<<name<<"_p50_ms="<<percentile(sorted,50)
                     <<' '<<name<<"_p95_ms="<<percentile(sorted,95);
        };
        stage("after_1x",oneX);
        stage("after_interpolated",interpolated);
        if (!x2First.empty()) {
            std::cout<<" x2_n="<<x2First.size()<<" x2_under20_n="<<x2Under20
                     <<" x2_observed_ids_n="<<x2ObservedIds<<" x2_observed_mid_n="<<x2ObservedMid
                     <<" x2_observed_real_n="<<x2ObservedReal<<" x2_observed_pairs_n="<<x2ObservedPairs
                     <<" x2_observed_under20_distinct_n="<<x2ObservedDistinctUnder20
                     <<" x2_adjacent_refresh_n="<<x2Adjacent
                     <<" x2_adjacent_refresh_under20_distinct_n="<<x2AdjacentDistinctUnder20
                     <<" x2_adjacent_refresh_return_under20_distinct_n="<<x2AdjacentDistinctReturnUnder20
                     <<" x2_gap_p05_ms="<<percentile(x2Gap,5);
            stage("x2_first",x2First);
            stage("x2_gap",x2Gap);
            stage("x2_return",x2Return);
            std::cout<<" x2_return_under20_n="<<std::lower_bound(x2Return.begin(),x2Return.end(),20.)-x2Return.begin();
            auto lag=[](const char* name,const std::vector<double>& sorted) {
                std::cout<<' '<<name<<"_n="<<sorted.size()<<" "<<name<<"_p50="<<percentile(sorted,50)
                         <<' '<<name<<"_p95="<<percentile(sorted,95);
            };
            lag("x2_lag_mid_ids",x2LagMid);
            lag("x2_lag_real_ids",x2LagReal);
            if (halfRefreshMs>0.) {
                std::cout<<" x2_spacing_floor_ms="<<halfRefreshMs<<" x2_under20_spaced_n="<<x2SpacedUnder20;
                if (pixelChecks==x2First.size())
                    std::cout<<" x2_under20_spaced_distinct_n="<<x2DistinctSpacedUnder20;
            }
            std::cout<<" x2_fast_n="<<x2Fast.size()<<" x2_fast_under20_n="<<x2FastUnder20;
            stage("x2_fast_after",x2Fast);
        }
        stage("acquire",acquire);
        stage("stamp_to_present",stampToPresent);
        stage("capture",capture);
        stage("before_copy",beforeCopy);
        stage("copy",copy);
        stage("flip",flip);
        stage("motion_gpu",motion);
        stage("render_batch",renderBatch);
        stage("gpu",gpu);
        stage("fence",fence);
    }
};

// The first slice is a reference. Its pixel differences never qualify the
// requested motion interval. Keep the two signals separate: fast motion can
// legitimately force 1x while quieter groups still demonstrate interpolation.
struct MotionEvidence {
    static constexpr size_t motionPercentile=95;
    double idle95=-1;
    bool idleComplete=false;
    size_t idleSamples=0,sceneSamples=0,aboveIdle=0;
    uint64_t frames=0,interpolated=0,pixelChecks=0,different=0,substantial=0;

    // Return the same per-slice diagnostic for the reference as for later
    // slices. Only post-calibration groups enter the acceptance criteria.
    int64_t add(const Metrics& m,bool baseline) {
        if (baseline) {
            idle95=percentile(m.scene,motionPercentile);
            idleComplete=m.pixelChecks==m.timings.size();
            idleSamples=m.scene.size();
        }
        const auto above=m.scene.end()-std::upper_bound(m.scene.begin(),m.scene.end(),idle95);
        if (!baseline) {
            frames+=m.timings.size();
            sceneSamples+=m.scene.size();
            if (idleSamples) aboveIdle+=size_t(above);
            interpolated+=m.interpolated.size();
            pixelChecks+=m.pixelChecks;
            different+=m.different;
            substantial+=m.substantial;
        }
        return idleSamples ? above : -1;
    }
    bool signal() const {
        // Nearest-rank p95 of all post-calibration groups must exceed idle
        // p95. A few isolated outliers in a long idle trial do not qualify.
        return idleSamples && sceneSamples==frames &&
               aboveIdle>sceneSamples*(100-motionPercentile)/100;
    }
    bool pixels(bool adaptive) const {
        // Fixed-factor claims cover every post-calibration group. Adaptive
        // runs can have 1x decisions and partial groups with no valid lines.
        return substantial && (adaptive || (idleComplete && pixelChecks==frames && different==frames));
    }
    void print(bool adaptive) const {
        std::cout<<" idle_change_n="<<idleSamples<<" idle_change_p95="<<idle95
                 <<" post_frames="<<frames<<" post_change_n="<<sceneSamples
                 <<" post_above_idle_p95="<<aboveIdle<<" motion_ok="<<signal()
                 <<" post_interpolated="<<interpolated<<" post_sampled_linesets="<<pixelChecks
                 <<" post_distinct_sets="<<different<<" post_min_diff_ge_1="<<substantial
                 <<" pixels_ok="<<pixels(adaptive);
    }
};

struct Verdict {
    bool generated,one,paused;
    const char* name() const {
        return generated?"GENERATED":one?"ONE_TO_ONE":paused?"APP_PAUSED":"INCONCLUSIVE";
    }
};

// A deliberate adaptive 1x control requires a motion signal when requested,
// but has no intermediate pixels to compare. Non-moving probes are unchanged.
inline Verdict verdict(bool generatedCounts,bool one,bool paused,bool adaptive,const MotionEvidence* motion) {
    if (motion && !motion->signal()) return {};
    return {generatedCounts && (!motion || motion->pixels(adaptive)),one,paused};
}
}
