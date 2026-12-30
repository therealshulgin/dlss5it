#pragma once
#include <algorithm>
#include <cmath>

namespace lens {
// A sample is a completed source frame, including all its passes and any
// interpolation. Never feed Present intervals or individual generated frames.
class AdaptiveScale {
    float ceiling_ = 1, scale_ = 1;
    double budget_ = 0, ms_ = 0, elapsed_ = 0, holdUp_ = 0, sinceRise_ = 0;
    unsigned n_ = 0, failed_ = 0;
    bool rose_ = false, limited_ = false;

    void clearWindow() { n_ = 0; ms_ = elapsed_ = 0; }
public:
    void reset(float ceiling, int target, float initial=1.f) {
        *this = {};
        ceiling_ = ceiling;
        scale_ = std::clamp(initial,std::min(.5f,ceiling),ceiling);
        // Leave headroom for capture, presentation and other GPU users.
        budget_ = 800. / std::clamp(target,30,120);
    }
    float scale() const { return scale_; }
    bool limited() const { return limited_; }
    void sample(double gpuMs, double intervalMs) {
        if (!(gpuMs>0 && intervalMs>0) || !std::isfinite(gpuMs) || !std::isfinite(intervalMs)) return;
        if (intervalMs>500) {
            // A long gap alone cannot distinguish an idle photo from a slow
            // chain of passes. Keep GPU-bound samples on either side of 500 ms.
            if (gpuMs<.8*intervalMs) return;
            intervalMs=500;
        }
        holdUp_ = std::max(0., holdUp_ - intervalMs);
        if (rose_ && (sinceRise_+=intervalMs)>12000) {
            failed_=0;
            rose_=false;
        }
        ms_+=gpuMs;
        elapsed_+=intervalMs;
        // An even window gives the two phases of Half Rate equal weight.
        ++n_;
        if (n_%2 || elapsed_<750 || (n_<12 && ms_/n_<500)) return;
        const double cost = ms_/n_;
        const float floor = std::min(.5f,ceiling_);
        const float next = std::min(ceiling_,scale_+.125f);
        const double predicted = cost*next*next/(scale_*scale_);
        if (cost > 1.05*budget_) {
            limited_ = scale_<=floor;
            if (!limited_) {
                if (rose_) {
                    // A failed probe often indicates a memory or contention cliff.
                    failed_=std::min(failed_+1,4u);
                    holdUp_=5000.*(1u<<failed_);
                    rose_=false;
                }
                scale_ = std::max(floor,scale_-.125f);
            }
        } else {
            limited_=false;
            if (next>scale_ && predicted < .85*budget_ && !holdUp_) {
                if (elapsed_<2500) return;
                scale_=next;
                rose_=true;
                sinceRise_=0;
            }
        }
        clearWindow();
    }
};
} // namespace lens
