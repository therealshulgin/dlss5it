#pragma once
#include "gpu.hpp"
#include <memory>

namespace lens {
struct MotionResult {
    // Borrowed until the next analysis or clear(). Null on reset, cuts and
    // when estimation is disabled. See Engine::step for the sign convention.
    ID3D12Resource* vectors = nullptr;
    bool cut = false;
    double ms = 0;
    float score = 0;
};

class Motion {
    struct Impl;
    Gpu& gpu_;
    std::unique_ptr<Impl> impl_;
public:
    explicit Motion(Gpu&);
    ~Motion();
    // Pass consecutive raw captures only, never the processed overlay or a
    // second pass of the same capture. reset seeds a new shot from raw.
    MotionResult analyze(ID3D12Resource* raw, unsigned width, unsigned height,
                         bool reset, bool estimate);
    // Explicit, potentially non-adjacent captures. Neither endpoint is
    // retained. Returning to sequential analysis requires a fresh seed.
    MotionResult analyzePair(ID3D12Resource* anchor, ID3D12Resource* raw,
                             unsigned width, unsigned height);
    void clear();
};
} // namespace lens
