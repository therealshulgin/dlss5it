#pragma once
#include <algorithm>
#include <cmath>

namespace lens {
// Align a fixed 2x capture to the midpoint of the WGC source refresh
// cycle. Only trust timestamps running at the output rate or a submultiple.
// Some WGC stamps are in the future, so compare phases modulo one tick.
inline double pairAdjustmentMs(double tick,double interval,double age) {
    if (!std::isfinite(tick) || tick<1 || tick>50 ||
        !std::isfinite(interval) || interval<tick*.9 || interval>tick*3.1 ||
        std::abs(std::remainder(interval,tick))>tick*.08 ||
        !std::isfinite(age) || std::abs(age)>tick*2) return 0.;
    const double error=std::remainder(tick*.5-age,tick);
    return std::clamp(error*.5,-tick/8,tick/8);
}

// Plan against the producer alone. The wait for the preceding output must
// never feed back into demand for more intermediate frames.
class NativeCadence {
    double period_=0,refresh_=0;
    unsigned level_=1, candidate_=1, streak_=0, recovery_=0;
    static constexpr double firstRetryMs=500.;
    double blockedMs_=0, retryMs_=firstRetryMs;
public:
    struct Plan { unsigned factor; double allowanceMs; bool expireCost=false; };
    Plan next(unsigned ceiling,double hz,double intervalMs,double missed,double workMs,
              double ageMs,double costMs,double change,int budgetMs,double activity=0.) {
        if (ceiling<2 || ceiling>6 || !std::isfinite(hz) || hz<20 || hz>1000 ||
            !std::isfinite(intervalMs) || intervalMs<=0 || intervalMs>250 ||
            !std::isfinite(workMs) || workMs<0 || !std::isfinite(ageMs) || ageMs<0 ||
            !std::isfinite(missed) || missed<0 || !std::isfinite(change) || change<0 || budgetMs<0 ||
            !std::isfinite(activity) || activity<0 || !std::isfinite(costMs) || costMs<0) {
            *this={};
            return {1,0};
        }
        if (refresh_!=hz) { *this={}; refresh_=hz; }
        const double tick=1000./hz;
        const double base=std::clamp(std::max(workMs,intervalMs/(1+missed)),1.,150.);
        period_=period_ ? std::lerp(period_,base,base<period_?.35:.14) : base;
        // Adapt to available refresh slots. A slow or overloaded generator
        // cannot gain capacity by starving real frames.
        const double slot=std::max(tick,costMs);
        const double span=std::min(period_,1.25*base);
        const unsigned target=std::clamp(unsigned(span/slot+.62),1u,ceiling);
        level_=std::min(level_,ceiling);
        if (candidate_!=target) { candidate_=target; streak_=0; }
        if (target!=level_ && ++streak_>=(target<level_?2u:3u)) { level_=target; streak_=0; }
        if (target==level_) streak_=0;

        // A fast pan is not a scene cut. Preserve real images while bounding
        // interpolation distance. This is a soft limit, not a scan-out SLA.
        const double allowance=budgetMs>0 ? std::clamp(budgetMs,8,100)*1.
            : std::min(95.,std::max(2.5*tick,period_+std::max(tick,period_*.55)));
        const double remaining=std::max(0.,allowance-ageMs);
        const unsigned byTime=1+unsigned(std::max(0.,remaining-.6)/slot);
        // The global cut detector averages each patch before differencing.
        // Fine textures moving in opposite directions can cancel in that
        // signal, so also check the absolute differences of the same taps.
        const bool rapid=change>=.04f || activity>=.085f;
        const bool moving=change>=.025f || activity>=.055f;
        if (rapid || (recovery_ && moving)) recovery_=2;
        const unsigned byMotion=recovery_ ? 1u : moving ? 2u : ceiling;
        if (recovery_ && !moving) --recovery_;
        const unsigned factor=std::min({level_,byTime,byMotion});
        // A 1x group measures no interpolation cost. If the last measurement
        // alone prevents 2x, briefly forget it and re-prime at 2x. Count only
        // eligible source time, with exponential backoff on repeated overload.
        if (factor==1 && costMs>tick && span/tick+.62>=2. &&
            remaining>=tick+.6 && byMotion>=2) {
            blockedMs_+=base;
            if (blockedMs_>=retryMs_) {
                blockedMs_=0;
                retryMs_=std::min(4000.,retryMs_*2);
                level_=candidate_=2;
                streak_=0;
                return {2,allowance,true};
            }
        } else {
            blockedMs_=0;
            if (factor>1 && target>1 && costMs>0) retryMs_=firstRetryMs;
        }
        return {factor,allowance};
    }
};
}
