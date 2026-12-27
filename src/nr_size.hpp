#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace lens {
// A D3D12 device hang was observed while evaluating the exact 64 x 64
// configuration. Quarantine that pair for both allocations and subrects.
struct NrSize {
    unsigned width, height;
    constexpr bool blocked() const { return width==64 && height==64; }
    void requireSupported() const {
        if (blocked()) throw std::invalid_argument("64 x 64 neural rendering is disabled. Increase the scale or source size.");
    }
};

inline NrSize workingSize(unsigned w, unsigned h, float scale) {
    const auto axis=[scale](unsigned n) {
        return unsigned(std::clamp(std::lround(float(n)*scale),64L,8192L));
    };
    return {axis(w),axis(h)};
}

// For Auto, stop reducing before the quarantined pair. A blocked manual
// ceiling is handled separately by showing the unmodified source.
inline float safeAutoScale(unsigned w, unsigned h, float desired, float ceiling) {
    if (!workingSize(w,h,desired).blocked()) return desired;
    return std::min(ceiling,65.f/float(std::max({1u,w,h})));
}
} // namespace lens
