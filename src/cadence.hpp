#pragma once
#include "../third_party/MFG-Unlocker/xefg_dynamic_count.h"
#include <algorithm>
#include <cmath>

namespace lens {
// MFG-Unlocker's count policy uses real-frame intervals. Our producer is an
// external capture, so the game never waits for our sleep or for our Present.
struct Cadence {
    struct Plan {
        int frames=1;
        double spacingMs=0;
    };
    XeFG_DynamicCount controller;
    double period=0, displayHz=0;
    // Round the cumulative slot budget to nearest. Apply the half-slot
    // bias only once at the beginning of a sequence.
    double fraction=.5;
    int extra=0;

    // A positive budget includes processingMs and the wait before submitting
    // the real frame. Zero leaves only the producer and refresh limits.
    Plan next(int setting,double nowMs,double sourceIntervalMs,double refreshHz,
              double missed=0,double processingMs=0,double latencyBudgetMs=0) {
        if (setting==1 || sourceIntervalMs<=0 || sourceIntervalMs>150 ||
            !std::isfinite(sourceIntervalMs) || !std::isfinite(nowMs) ||
            !std::isfinite(missed) || missed<0 || !std::isfinite(processingMs) || processingMs<0 ||
            !std::isfinite(latencyBudgetMs) || latencyBudgetMs<0 ||
            (period>0 && sourceIntervalMs>std::max(50.,3*period))) {
            *this={};
            return {};
        }
        if (refreshHz<20 || refreshHz>1000 || !std::isfinite(refreshHz)) refreshHz=60;
        if (displayHz!=refreshHz) {
            *this={};
            displayHz=refreshHz;
        }
        // A blocked flip can drop inputs. Do not mistake the longer stamp
        // interval for a slower producer and request even more output slots.
        const double base=std::min(sourceIntervalMs,std::max(sourceIntervalMs/(1+missed),processingMs));
        period=period ? std::lerp(period,base,.15) : base;
        if (!setting) {
            extra=controller.Update({nowMs,base,0.,refreshHz,refreshHz,0.,5,extra,1,0});
        } else extra=std::clamp(setting,1,6)-1;
        const double horizon=std::min({period,base,100.});
        const double tick=1000./refreshHz;
        // A real frame always has priority. Keep only the fractional part
        // of the extra capacity, even if Auto or a fixed cap used less.
        // Near half refresh a late timestamp is often followed by an early
        // one. Clamping only the longer sample to the moving average leaks
        // a fraction of a slot every pair. Let fixed 2x account for both
        // sides of that jitter. Deadlines below still use the shorter horizon.
        const bool pair=setting==2 && !missed && std::abs(base/tick-2.)<=.25 &&
                        std::abs(period/tick-2.)<=.25;
        const double capacity=std::max(0.,(pair ? base : horizon)/tick-1.);
        const double budget=capacity+fraction;
        const int slots=int(std::floor(budget+1e-9));
        // Never save a whole unused slot (a later burst). At most a half
        // refresh of positive phase error is useful at the 2x ceiling.
        fraction=std::clamp(budget-(pair ? std::min(slots,1) : slots),0.,pair ? .999999 : 1.);
        // A carried fraction must not cause a burst on a faster source.
        // Reserve at least half a refresh for the next input, and account
        // for the estimated GPU work before pacing the intermediate frames.
        // Drop whole slots that no longer fit. Banking them would turn a
        // transient GPU stall into a burst on a later pair.
        const double deadline=latencyBudgetMs>0 ? std::min(base,latencyBudgetMs) : base;
        const double room=std::max(0.,std::min(horizon-.5*tick,deadline-processingMs));
        const int generated=std::min({extra,slots,int(std::floor(room/tick+1e-9))});
        if (!generated) return {};
        const int frames=1+generated;
        return {frames,std::max(tick,std::min(horizon/frames,room/generated))};
    }
};
} // namespace lens
