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
    double period=0;
    int extra=0;

    Plan next(int setting,double nowMs,double sourceIntervalMs,double refreshHz,
              double missed=0,double processingMs=0) {
        if (setting==1 || sourceIntervalMs<=0 || sourceIntervalMs>150 ||
            !std::isfinite(sourceIntervalMs) || (period>0 && sourceIntervalMs>std::max(50.,3*period))) {
            *this={};
            return {};
        }
        if (refreshHz<20 || refreshHz>1000 || !std::isfinite(refreshHz)) refreshHz=60;
        // A blocked flip can drop inputs. Do not mistake the longer stamp
        // interval for a slower producer and request even more output slots.
        const double base=std::min(sourceIntervalMs,std::max(sourceIntervalMs/(1+missed),processingMs));
        period=period ? std::lerp(period,base,.15) : base;
        if (!setting) {
            extra=controller.Update({nowMs,base,0.,refreshHz,refreshHz,0.,5,extra,1,0});
        } else extra=std::clamp(setting,1,6)-1;
        const double horizon=std::min({period,base,100.});
        const int slots=std::clamp(int(std::floor(horizon*refreshHz/1000.+.2)),1,6);
        const int frames=std::min(1+extra,slots);
        // Bound added delay even on a very slow source. Never queue another
        // batch. Each generated slot expires as soon as the next one is due.
        return {frames,horizon/frames};
    }
};
} // namespace lens
