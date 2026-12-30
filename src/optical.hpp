#pragma once
#include "motion.hpp"

namespace lens {

// One worker thread, one D3D12 device. Loading the CUDA and Optical Flow
// driver entry points is deferred until the first request.
class OpticalFlow {
public:
    // Prime records the unscaled RGB history without suppressing a redraw.
    // Compare skips the hardware pass only for an exact, adjacent repeat.
    enum class History { Off, Prime, Compare };
    explicit OpticalFlow(Gpu&);
    ~OpticalFlow();

    // Same reset, cut and borrowed RG16F field contract as Motion. ms is
    // wall time across D3D12, CUDA and the hardware optical flow engine.
    // quality=false requests MEDIUM and 4x4 blocks, true SLOW and 1x1.
    // Either mode outputs a field at full model resolution in model pixels.
    MotionResult analyze(ID3D12Resource* raw, unsigned width, unsigned height,
                         bool reset, bool stabilize, bool quality = false, History history = History::Off);
    // Match independent endpoints without carrying history across pairs.
    MotionResult analyzePair(ID3D12Resource* anchor, ID3D12Resource* raw,
                             unsigned width, unsigned height, bool quality);
    void clear();

private:
    struct Impl;
    Gpu& gpu_;
    std::unique_ptr<Impl> impl_;
    MotionResult evaluate(ID3D12Resource* raw, unsigned width, unsigned height, bool reset,
                          bool stabilize, bool quality, ID3D12Resource* anchor, History history);
};

} // namespace lens
