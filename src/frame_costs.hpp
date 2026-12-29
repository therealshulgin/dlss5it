#pragma once
#include "adaptive_scale.hpp"
#include "studio.hpp"
#include <algorithm>
#include <array>

namespace lens {
// One observation per accepted real frame. A queued group has no final
// cost until the worker collects it. CPU intervals and GPU work can overlap.
class FrameCosts {
    std::array<double,240> window_{};
    size_t count_=0, next_=0;
public:
    void clear() { count_=next_=0; }

    void complete(Status& status, AdaptiveScale& scale, FrameSample& frame,
                  double outputMs, double scaleInterval, bool reset) {
        frame.gpuMs+=outputMs;
        if (reset) {
            clear();
            status.p95=status.gpuMs=status.frameMs=0;
        }
        if (!frame.presented || frame.interrupted) return;
        status.frameMs=frame.frameMs;
        status.gpuMs=frame.gpuMs;
        // Decoupled NR has its own diagnostic column. Charge it once
        // to the scale controller only on completion of a neural update.
        if (scaleInterval>0)
            scale.sample(frame.gpuMs+frame.neuralQueueMs,scaleInterval);
        window_[next_]=frame.gpuMs;
        next_=(next_+1)%window_.size();
        count_=std::min(count_+1,window_.size());
        auto sorted=window_;
        const auto rank=sorted.begin()+(count_*95-1)/100;
        std::nth_element(sorted.begin(),rank,sorted.begin()+count_);
        status.p95=*rank;
    }
};
}
