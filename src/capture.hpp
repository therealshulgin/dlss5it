#pragma once

#include "gpu.hpp"
#include <memory>

namespace lens {

// Create, poll and destroy on a single MTA thread. Coordinates are physical
// screen pixels. Gpu and its direct queue must outlive the capture session.
class Capture {
public:
    Capture(Gpu& gpu, HMONITOR monitor);
    ~Capture();

    // True for a new frame or a new crop of a stationary desktop. Submit all
    // reads on gpu.queue(), returning the resource to COMMON before polling
    // again. The borrowed pointer is valid until the next poll or destruction.
    bool poll(RECT screenRect);
    ID3D12Resource* texture() const;
    int64_t time100ns() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lens
