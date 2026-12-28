#pragma once
#include "motion.hpp"
#ifdef LENS_OPTICAL
#include "optical.hpp"
#endif

namespace lens {
// Match the exact raw input of the latest completed neural result. It can
// span several captures, so the adjacent frame's field is not interchangeable.
class AnchorMotion {
    Motion blocks_;
#ifdef LENS_OPTICAL
    OpticalFlow optical_;
#endif
public:
    explicit AnchorMotion(Gpu& gpu) : blocks_(gpu)
#ifdef LENS_OPTICAL
        , optical_(gpu)
#endif
    {}

    // Both endpoints enter and leave in COMMON. The field maps current
    // pixels to anchor pixels in the model grid, as required by reuse().
    MotionResult analyze(ID3D12Resource* anchor, ID3D12Resource* current,
                         unsigned width, unsigned height, bool useOptical, bool quality) {
#ifdef LENS_OPTICAL
        // Release the inactive backend's full-size allocations on a switch.
        if (useOptical) {
            blocks_.clear();
            return optical_.analyzePair(anchor,current,width,height,quality);
        }
        optical_.clear();
#else
        (void)useOptical;
        (void)quality;
#endif
        return blocks_.analyzePair(anchor,current,width,height);
    }

    void clear() {
        blocks_.clear();
#ifdef LENS_OPTICAL
        optical_.clear();
#endif
    }
};
} // namespace lens
