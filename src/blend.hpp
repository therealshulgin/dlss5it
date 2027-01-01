#pragma once

#include "gpu.hpp"
#include <cstddef>
#include <memory>
#include <span>

namespace lens {

inline constexpr std::size_t maxHudRegions = 4;

enum class CompareView : unsigned { Wipe, Pair, Difference };

// Screen-space history for high-contrast, opaque strokes over a moving
// background. Reset on a new stream or cut. Repaints must use Hold.
enum class AutoHud : unsigned { Off, Reset, Update, Hold };

// Each generator owns a separate descriptor table. A parallel consumer
// borrows the producer's immutable R32_UINT snapshot, never its live UAV.
class HudRestore {
public:
    void record(Gpu&, ID3D12GraphicsCommandList*, ID3D12Resource* real,
                ID3D12Resource* generated, ID3D12Resource* mask);
private:
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> views_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> state_;
};

// Presentation only. The same normalized point and zoom apply to both images.
struct Comparison {
    CompareView view = CompareView::Wipe;
    float amplify = 4.f, zoom = 1.f, centerX = .5f, centerY = .5f;
    bool operator==(const Comparison&) const = default;
};

// Relative to the full presentation surface, independent of model scale.
// The right and bottom edges are exclusive, as in a Win32 RECT.
struct HudRegion {
    float x0{}, y0{}, x1{}, y1{};
    bool operator==(const HudRegion&) const = default;
    constexpr bool valid() const {
        return 0.f <= x0 && x0 < x1 && x1 <= 1.f &&
               0.f <= y0 && y0 < y1 && y1 <= 1.f;
    }
};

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

    // Keep a reference fraction on the left, apply gain to the rest.
    // The optional reference replaces the original for comparison only.
    // Gain and HUD protection always use the unmodified original.
    // Pair and Difference ignore split. Difference shows the absolute
    // change of each displayed RGB8 channel, scaled by amplify.
    // The alpha of the presentation texture is always one. Badge 1..100
    // draws a pass count on this frame only. Zero hides it. Protected
    // regions show the raw input and never change either source texture.
    // With detail, a result below the size of the original brings only the
    // change made by the model. The fine detail of the original stays, and an
    // identity model shows the exact original. The reference pass, gain and
    // difference then use this composite. Nothing changes at equal sizes.
    void show(ID3D12Resource* original, ID3D12Resource* result, ID3D12Resource* dst,
              float gain, float split, unsigned badge = 0,
              std::span<const HudRegion> protectedRegions = {}, Comparison comparison = {},
              ID3D12Resource* reference = nullptr, bool detail = false);

    // Restore the protected pixels after frame generation. Both full-size
    // textures enter and leave in COMMON. No shader, descriptor or extra fence.
    static void restoreHud(ID3D12GraphicsCommandList*, ID3D12Resource* real,
                           ID3D12Resource* generated, std::span<const HudRegion> regions);

    // Restore confirmed strokes from the current real frame, on the same
    // queue as recordShow. The mask is valid until the next presentation.
    void recordAutoHud(ID3D12GraphicsCommandList*, ID3D12Resource* real,
                       ID3D12Resource* generated);
    // Borrowed until the next recordShow or clearAutoHud. When passing to a
    // separate queue, copy it alongside the real endpoint before handoff.
    ID3D12Resource* autoHudState() const noexcept;
    // Also release the reduced capture kept for the next detailed show.
    void clearAutoHud() noexcept;

    // One mix and one show can share a submission. Finish the list before
    // reusing either operation's shader-visible descriptor table.
    void recordMix(ID3D12GraphicsCommandList*, ID3D12Resource* a, ID3D12Resource* b,
                   ID3D12Resource* dst, float weight);
    void recordShow(ID3D12GraphicsCommandList*, ID3D12Resource* original,
                    ID3D12Resource* result, ID3D12Resource* dst,
                    float gain, float split, unsigned badge,
                    std::span<const HudRegion> protectedRegions = {}, Comparison comparison = {},
                    ID3D12Resource* reference = nullptr, AutoHud autoHud = AutoHud::Off,
                    bool detail = false);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lens
