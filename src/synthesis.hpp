#pragma once

#include "blend.hpp"

namespace lens {

// All resources enter and leave in COMMON. Both dispatches wait for completion.
// The field is current -> previous, measured in pixels of the field itself.
// Never synthesize across a cut or use an interpolated result as history.
class Synthesis {
public:
    explicit Synthesis(Gpu&);
    ~Synthesis();

    // Create the device-local pipeline once, before acquiring the first frame.
    void prepare();

    // Transport the last full neural correction onto a fresh capture.
    // The full-resolution captures are RGBA8 or BGRA8, the model images FP16.
    void reuse(ID3D12Resource* prevRaw, ID3D12Resource* prevProcessed,
               ID3D12Resource* currentRaw, ID3D12Resource* vectors, ID3D12Resource* dst);

    // Intermediates between two completed RGBA8 presentations. The motion
    // grid may be smaller than the output. Protected regions retain the
    // first endpoint and cannot contribute to warped samples outside them.
    void interpolate(ID3D12Resource* prev, ID3D12Resource* current, ID3D12Resource* vectors,
                     ID3D12Resource* dst, float fraction, std::span<const HudRegion> hud = {});
private:
    struct Impl;
    Gpu& gpu_;
    std::unique_ptr<Impl> impl_;
};

} // namespace lens
