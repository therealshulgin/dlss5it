#pragma once
#include "gpu.hpp"
#include <memory>

namespace lens {

// Motion between the two captures around a generated frame. Motion follows
// 7 model pixels, which suits history and stabilization. A camera turn goes
// much further. This coarse-to-fine block search reaches a twentieth to a
// tenth of the longer side: 64 pixels at 960 x 540, 128 at 1280 x 720 and
// 1920 x 1080, 256 at 3840 x 2160. No readback, session or memory of the
// pairs before.
class FarMotion {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    explicit FarMotion(Gpu&);
    ~FarMotion();
    // Record on the caller's list. Both captures share one size and may use
    // any SDR format. The field has width x height texels in R16G16_FLOAT. It
    // goes from current to previous in its own pixels, and may leave the image
    // at a border. Every texture stays in COMMON. One call per submission.
    // Borrowed until the next call or clear().
    ID3D12Resource* record(ID3D12GraphicsCommandList*, ID3D12Resource* previous, ID3D12Resource* current,
                           unsigned width, unsigned height);
    void clear(); // Drop the textures. The pipelines stay.
};

} // namespace lens
