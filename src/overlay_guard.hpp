#pragma once
#include "gpu.hpp"

namespace lens {

// The two captures around a generated frame, before the model and before any
// overlay of this app. Both have the size of the output, in any SDR format.
struct CapturePair {
    ID3D12Resource *previous=nullptr, *current=nullptr;
};

// Interpolation carries the fixed interface along with the picture behind it:
// a crosshair turns into two pale copies, half a vector to each side, and large
// digits break up. What keeps its colour while the picture around it moves is
// overlay. Two captures prove most of it, so the first pair after a pause is
// protected too. The rest builds up: a pixel keeps its proof as long as it
// keeps its colour, even when a pair is skipped.
class OverlayGuard {
    enum Pass { Flow, Survey, Mark, Grow, Restore, passes };
    Gpu& gpu_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> views_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> state_[passes];
    Texture marks_, flows_, around_, sure_;
    unsigned turn_=0;
    bool fresh_=true;
public:
    explicit OverlayGuard(Gpu&);
    // Put the current pixel back where the overlay is, and take the background
    // from the clean endpoint where its two copies are. The midpoint was made
    // from both real endpoints. The vectors go from current to previous, in
    // their own pixels. Records on the caller's list, once per submission.
    // Every texture stays in COMMON.
    void record(ID3D12GraphicsCommandList*, CapturePair, ID3D12Resource* previousReal,
                ID3D12Resource* currentReal, ID3D12Resource* vectors, ID3D12Resource* midpoint);
    void forget() { fresh_=true; } // Start over, for a list that never ran.
    void clear() { marks_.Reset(); flows_.Reset(); around_.Reset(); sure_.Reset(); } // Drop the textures. The pipelines stay.
};

} // namespace lens
