#pragma once
#include "blend.hpp"
#include "overlay_guard.hpp"
#include <filesystem>

namespace lens {
// Optional AMD FSR 3.1 frame interpolation. DLSS5IT still owns Present.
// All input and output textures use the display device and COMMON state.
class FsrFg {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    FsrFg(Gpu&,const std::filesystem::path& root);
    ~FsrFg();
    void clear();
    void invalidate();
    // Only call for adjacent real endpoints. The captures behind them give
    // the motion, at the size of the depth map, and protect thin overlays.
    // The optional mixer owns the current endpoint's automatic HUD mask.
    // Returns a borrowed RGBA8 midpoint.
    ID3D12Resource* interpolate(ID3D12Resource* previous,ID3D12Resource* current,
                               CapturePair captures,ID3D12Resource* depth,
                               double intervalMs,std::span<const HudRegion> regions={},
                               Blend* autoHud=nullptr);
};
} // namespace lens
