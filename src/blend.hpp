#pragma once

#include "gpu.hpp"
#include <memory>

namespace lens {

// Synchronous D3D12 operations. The two sources may be the same texture.
// The separate destination needs UAV support. All textures enter and leave
// in COMMON, and carry SDR code values, even in float16 storage.
class Blend {
public:
    explicit Blend(Gpu& gpu);
    ~Blend();
    Blend(const Blend&) = delete;
    Blend& operator=(const Blend&) = delete;

    // Weight of b in a linear-light mix. Endpoints bypass conversion.
    void mix(ID3D12Resource* a, ID3D12Resource* b, ID3D12Resource* dst, float weight);

    // Keep an original fraction on the left, apply gain to the rest.
    // The alpha of the presentation texture is always one. Badge 1..100
    // draws a pass count on this frame only. Zero hides it.
    void show(ID3D12Resource* original, ID3D12Resource* result, ID3D12Resource* dst,
              float gain, float split, bool guide = false, unsigned badge = 0);

    // Record presentation and copy in one submission. Caller must finish
    // the list before reusing this Blend's descriptors.
    void recordShow(ID3D12GraphicsCommandList*, ID3D12Resource* original,
                    ID3D12Resource* result, ID3D12Resource* dst,
                    float gain, float split, bool guide, unsigned badge);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lens
