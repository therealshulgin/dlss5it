#pragma once
#include "adaptive_scale.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace lens {

// One controller per Live source. Times are completed GPU work, not the
// sum of CPU waits, presentation intervals and overlapping queue durations.
class NeuralPolicy {
    static constexpr double movingAgeMs=65., calmAgeMs=100.;
    bool adaptive_=false, calibrate_=false, scale_=false;
    int target_=60, stride_=1, candidate_=1, votes_=0;
    float ceiling_=1;
    double displayMs_=0, neuralMs_=0, elapsed_=0, idleMs_=0;
    unsigned frames_=0, updates_=0;
    int sinceSubmit_=0, motionHold_=0, movingHold_=0;
    bool deferred_=false;
    double motionGraceMs_=0, changingMs_=0;
    int expensiveVotes_=0;
    struct {
        int64_t first=0, previous=0;
        int requested=0, slot=0, limits[3]={};
    } late_;
    bool guardOnset() const {
        return changingMs_>0 && expensiveVotes_>=2 && updates_>=3;
    }
    static double smooth(double old,double sample) {
        return old>0 ? old+.18*(sample-old) : sample;
    }
public:
    static constexpr double validAgeMs=150.;
    void clearSuggestion() { late_={}; }

    // Both stamps belong to the capture source (100 ns), exactly as in
    // detachedResult. A redraw, cut, or accepted completion breaks the run.
    // Treat a chain spanning a gap as inconclusive, even if it finishes late.
    // This diagnostic never changes the cadence, scale or number of passes.
    int suggestPasses(int requested,int completed,int64_t stamp,int64_t source,
                      double gpuMs,bool continuous) {
        auto restart=[&] {
            clearSuggestion();
            late_.first=late_.previous=stamp;
            late_.requested=requested;
            return 0;
        };
        if (!continuous || requested<=0 || requested!=late_.requested ||
            late_.previous<=0 || stamp<=late_.previous) return restart();
        const double interval=double(stamp-late_.previous)/10000.;
        late_.previous=stamp;
        if (interval>75.) return restart();
        if (completed) {
            if (completed!=requested || source<late_.first || source>=stamp) return restart();
            const double age=double(stamp-source)/10000.;
            // Avoid attributing a capture or scheduling stall to the model.
            if (age<=validAgeMs || !std::isfinite(gpuMs) || gpuMs<age*.5) return restart();
            // Reserve at least one source interval and all measured time
            // outside the neural queue. Leave 20% slack before expiry.
            const double room=std::max(0.,.8*validAgeMs-std::max(interval,age-gpuMs));
            const int limit=std::max(1,int(room*requested/gpuMs));
            late_.limits[late_.slot]=limit;
            late_.slot=(late_.slot+1)%3;
            // The one-slot worker cannot start the next chain before this
            // result has been taken. Never count the same stale source twice.
            late_.first=stamp;
        }
        // A zero slot suppresses the warning until three consecutive misses.
        // At one pass the user can only lower the processing resolution.
        return std::min({late_.limits[0],late_.limits[1],late_.limits[2]});
    }

    static int displayTarget(double hz) {
        if (!std::isfinite(hz) || hz<20.) return 60;
        return int(std::lround(std::clamp(hz,30.,120.)));
    }

    // DXGI's local budget applies to this process. This heuristic bounds
    // allocations, not the vendor model's unknown VRAM requirements.
    static float memoryCeiling(unsigned w,unsigned h,float cap,uint64_t budget,uint64_t usage) {
        if (!budget || !w || !h) return cap;
        // Allow a quarter of the process budget for working surfaces.
        // 96 bytes/pixel includes FP16 processing, flow and reprojection.
        const double pixels=double(w)*h;
        float limit=cap;
        const double room=double(budget)*.25;
        while (limit>.25f && pixels*limit*limit*96.>room)
            limit=std::max(.25f,limit-.125f);
        if (usage>=budget-budget/10) limit=std::min(limit,.5f);
        return limit;
    }

    void reset(bool adaptive,bool calibrate,bool scale,int target,float ceiling) {
        *this={};
        adaptive_=adaptive;
        calibrate_=calibrate;
        scale_=scale || calibrate;
        target_=std::clamp(target,30,120);
        ceiling_=ceiling;
    }
    bool calibrating() const {
        return calibrate_ && (frames_<12 || updates_<3 || elapsed_<500.);
    }
    int target() const { return target_; }
    float ceiling() const { return ceiling_; }
    bool deferred() const { return deferred_; }
    void submitted() { sinceSubmit_=0; deferred_=false; }
    int stride() const {
        if (motionHold_) return 1;
        return movingHold_ || guardOnset() ? std::min(2,stride_) : stride_;
    }
    // Optional quality trade-off. Keep full passes on static sources, cuts
    // and still-image redraws, including the final frame after a rapid pan.
    int passBudget(int requested,bool priority,bool movingFrame) const {
        if (!adaptive_ || !priority || !movingFrame || requested<=1 ||
            (!motionHold_ && !guardOnset()) || updates_<3 || !(neuralMs_>0)) return requested;
        const double targetMs=1000./target_;
        // A new pan may begin just after a quiet-scene submission. Bound
        // that non-preemptible job as well as its replacement on busy GPUs.
        const double room=motionHold_ ? std::clamp(.85*targetMs-displayMs_,.35*targetMs,.75*targetMs)
                                       : movingAgeMs*.5;
        return std::max(1,int(std::min(double(requested),room*requested/neuralMs_)));
    }

    // Called even if the single NR slot is busy. A stride counts distinct
    // captures since the last accepted job, never idle polls or Present calls.
    bool due(bool distinct,bool force,double intervalMs,double correctionAge,
             float change,float activity,float drift=0,float driftActivity=0,bool priority=false) {
        if (!adaptive_) return true;
        if (distinct) {
            sinceSubmit_=std::min(sinceSubmit_+1,4);
            // A game may animate even with a stationary camera. Keep short
            // gaps between updates but let repeated identical images settle.
            if (!priority || !(intervalMs>0 && intervalMs<=75.)) changingMs_=0;
            else if (change>0 || activity>0) changingMs_=calmAgeMs;
            else changingMs_=std::max(0.,changingMs_-intervalMs);
            const bool rapid=change>=.04f || activity>=.085f;
            const bool moving=change>=.025f || activity>=.055f;
            // Drift compares the current input with the actual NR source.
            // A small per-frame pan can add up before the next scheduled job.
            const bool diverging=drift>=.04f || driftActivity>=.085f;
            // A jump can briefly stop at the apex. Starting a long chain
            // there would leave the next rapid segment without a fresh result.
            if (priority && (rapid || (moving && (diverging || neuralMs_>=1000./target_))))
                motionGraceMs_=600.;
            else if (!priority || !(intervalMs>0)) motionGraceMs_=0;
            else motionGraceMs_=std::max(0.,motionGraceMs_-intervalMs);
            if (rapid || (moving && diverging) || motionGraceMs_>0) motionHold_=3;
            else if (motionHold_) --motionHold_;
            if (moving || diverging) movingHold_=2;
            else if (movingHold_) --movingHold_;
        }
        // Keep the existing 150 ms anchor expiry as a last resort only.
        // Budget the cost of the new job too. Bound the forecast so a
        // single slow start cannot disable throttling on a quiet source.
        const double lead=std::min(40.,neuralMs_);
        const bool stale=correctionAge+intervalMs+lead>=(movingHold_ ? movingAgeMs : calmAgeMs) || intervalMs>75.;
        const bool request=force || stale || sinceSubmit_>=stride();
        deferred_=!request;
        return request;
    }

    // On slow media the job may complete on a redraw between two frames.
    // Charge it to the next distinct input. Redraws cannot advance the clock.
    void idleCompletion(double ms) {
        if (ms>0 && std::isfinite(ms)) idleMs_=ms;
    }

    // Called once after the final real presentation, including parallel FG.
    // Zero for nrMs means no completed job on this frame. Keep the last cost.
    void sample(double displayMs,double nrMs,double intervalMs,AdaptiveScale& scale) {
        if ((!calibrate_ && !adaptive_) || !(intervalMs>0 && intervalMs<=500.) ||
            !std::isfinite(displayMs) || !std::isfinite(nrMs) || displayMs<0 || nrMs<0) return;
        const bool warming=calibrating();
        displayMs_=smooth(displayMs_,displayMs);
        ++frames_;
        elapsed_+=intervalMs;
        if (nrMs==0) nrMs=idleMs_;
        idleMs_=0;
        if (nrMs>0) {
            neuralMs_=smooth(neuralMs_,nrMs);
            ++updates_;
            // Two consecutive costly full-chain estimates would exhaust
            // the quiet-scene horizon. Ignore a lone spike and require
            // some slack before restoring the original chain length.
            if (nrMs>=calmAgeMs*.5) expensiveVotes_=std::min(3,expensiveVotes_+1);
            else if (expensiveVotes_<2 || nrMs<calmAgeMs*.4) expensiveVotes_=std::max(0,expensiveVotes_-1);
        }
        if (updates_<3) return;
        const double targetMs=1000./target_;
        if (adaptive_ && nrMs>0) {
            // Reserve room for the foreground application and the display
            // queue. Short windows of slack cannot immediately undo a drop.
            const double room=std::clamp(.8*targetMs-displayMs_,.18*targetMs,.48*targetMs);
            int next=std::clamp(int(std::ceil(std::min(4.,neuralMs_/room))),1,4);
            if (next<stride_ && neuralMs_>.85*room*(stride_-1)) next=stride_;
            if (next!=candidate_) { candidate_=next; votes_=0; }
            if (next==stride_) votes_=0;
            else if (++votes_>=(next>stride_ ? 2 : 8)) {
                stride_=next;
                votes_=0;
            }
        }
        if (!scale_) return;
        // Amortize the update over the chosen stride but also bound peaks.
        const double cost=displayMs_+std::max(neuralMs_/stride(),neuralMs_*.5);
        if (warming) {
            if (!calibrating()) {
                // Initial estimate only. Later decisions use the usual
                // asymmetric Auto scale controller and its anti-bounce delay.
                float initial=ceiling_;
                while (initial>.5f && cost*initial*initial>targetMs*.8*ceiling_*ceiling_)
                    initial=std::max(.5f,initial-.125f);
                scale.reset(ceiling_,target_,initial);
            }
        } else scale.sample(cost,intervalMs);
    }
};
} // namespace lens
