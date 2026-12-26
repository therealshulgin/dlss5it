#pragma once
#include "gpu.hpp"
#include "image.hpp"
#include <iosfwd>

namespace lens {
inline constexpr DXGI_FORMAT colorFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
struct Frame {
    Image png;
    std::vector<uint8_t> half;
    double clipped = 0;
};
struct Difference {
    Image heatmap;
    double mae;
    double maximum;
    uint64_t changedPixels;
};
Texture prepare(Gpu&, const Image&, std::ostream&);
Frame readFrame(Gpu&, ID3D12Resource*);
Difference compare(const Frame&, const Frame&);
} // namespace lens
