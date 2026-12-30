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
    // Mean absolute change of the strongest RGB channel per tap, [0,1].
    // Unlike the cut score, opposite changes inside a patch cannot cancel.
    float activity = 0;
    // True only after an opt-in comparison of every raw RGB pixel.
    bool unchanged = false;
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
    // Wide adds a verified outer search for local frame generation.
    // Sequential history, cut detection and the batched path are unchanged.
    MotionResult analyze(ID3D12Resource* raw, unsigned width, unsigned height,
                         bool reset, bool estimate, bool wide = false, bool compareExact = false);
    // Explicit, potentially non-adjacent captures. Neither endpoint is
    // retained. Returning to sequential analysis requires a fresh seed.
    MotionResult analyzePair(ID3D12Resource* anchor, ID3D12Resource* raw,
                             unsigned width, unsigned height);
    // For independent spatial rendering only. Append analysis to an existing
    // producer list, then consume the score after the same list retires.
    bool canAppend(ID3D12Resource* raw,unsigned width,unsigned height) const;
    ID3D12Resource* append(ID3D12GraphicsCommandList*,ID3D12Resource* raw);
    MotionResult resolve();
    void clear();
};
} // namespace lens
