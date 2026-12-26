#include "frames.hpp"
#include <DirectXPackedVector.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <ostream>
#include <stdexcept>

namespace lens {
using namespace DirectX::PackedVector;
namespace {
// Packed rows keep the layout exact without assuming alignment of byte vectors.
float sample(const std::vector<uint8_t>& raw, size_t index) {
    HALF h;
    std::memcpy(&h, raw.data() + 2 * index, sizeof(h));
    return XMConvertHalfToFloat(h);
}
}

Texture prepare(Gpu& gpu, const Image& src, std::ostream& log) {
    auto make = [&] { return gpu.make(src.width, src.height, DXGI_FORMAT_R8G8B8A8_UNORM); };
    auto input = make(), copy = make();
    gpu.upload(input.Get(), src.rgba);
    auto* list = gpu.begin();
    constexpr auto common = D3D12_RESOURCE_STATE_COMMON;
    transition(list, input.Get(), common, D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(list, copy.Get(), common, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyResource(copy.Get(), input.Get());
    transition(list, copy.Get(), D3D12_RESOURCE_STATE_COPY_DEST, common);
    transition(list, input.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, common);
    const double ms = gpu.finish();
    if (gpu.read(copy.Get()) != src.rgba) throw std::runtime_error("D3D12 RGBA8 copy changed pixels");
    log << "CopyResource: exact RGBA8, gpu_ms=" << ms << '\n';

    // Preserve SDR code values. No linearization or second sRGB transfer.
    std::vector<uint8_t> packed(2 * src.rgba.size());
    for (size_t i = 0; i < src.rgba.size(); ++i) {
        const HALF h = XMConvertFloatToHalf(src.rgba[i] / 255.0f);
        std::memcpy(packed.data() + i * 2, &h, sizeof(h));
    }
    auto color = gpu.make(src.width, src.height, colorFormat, true);
    gpu.upload(color.Get(), packed);
    return color;
}

Frame readFrame(Gpu& gpu, ID3D12Resource* tex) {
    const auto desc = tex->GetDesc();
    if (desc.Format != colorFormat) throw std::invalid_argument("Expected RGBA16F");
    Image image{static_cast<uint32_t>(desc.Width), desc.Height, {}};
    auto data = gpu.read(tex);
    size_t clipped = 0;
    image.rgba.resize(data.size() / 2);
    for (size_t i = 0; i < image.rgba.size(); ++i) {
        const float v = sample(data, i);
        if (!std::isfinite(v)) throw std::runtime_error("Non-finite or unwritten RGBA16F output");
        if (i % 4 != 3 && (v < 0.f || v > 1.f)) ++clipped;
        image.rgba[i] = static_cast<uint8_t>(std::lround(255.0f * std::clamp(v, 0.f, 1.f)));
    }
    const double ratio = clipped / (3.0 * image.width * image.height);
    return {std::move(image), std::move(data), ratio};
}

Difference compare(const Frame& a, const Frame& b) {
    if (a.png.width != b.png.width || a.png.height != b.png.height || a.half.empty()
        || a.half.size() != b.half.size() || a.half.size() != a.png.rgba.size() * 2)
        throw std::invalid_argument("Incompatible frames");
    Difference diff{a.png, 0.0, 0.0, 0};
    for (size_t i = 0; i < a.png.rgba.size(); i += 4) {
        bool changed = false;
        for (size_t c = i; c < i + 3; ++c) {
            const double d = std::abs(sample(a.half, c) - sample(b.half, c));
            diff.mae += d;
            diff.maximum = std::max(diff.maximum, d);
            changed |= a.png.rgba[c] != b.png.rgba[c];
            diff.heatmap.rgba[c] = static_cast<uint8_t>(std::lround(255 * std::min(1.0, d * 8)));
        }
        diff.changedPixels += changed;
        diff.heatmap.rgba[i + 3] = 255;
    }
    diff.mae /= 3.0 * a.png.width * a.png.height;
    return diff;
}
} // namespace lens
