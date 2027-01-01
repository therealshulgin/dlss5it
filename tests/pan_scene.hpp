#pragma once
// A camera that pans over a wide picture. The image between two captures is
// known exactly, so a wrong vector cannot pass for a right one.
#include "image.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace lens {
using Pixels = std::vector<uint8_t>;

struct Pan {
    int w, h, dx, dy; // Size, and even displacement of the camera per capture.
    Image world;
    int left, top;
    std::vector<size_t> ink; // First byte of every overlay pixel.

    Pan(int width, int height, int x, int y, int captures)
        : w(width), h(height), dx(x), dy(y),
          world(makeScene(w+std::abs(x)*captures, h+std::abs(y)*captures, 2)),
          left(x < 0 ? -x*captures : 0), top(y < 0 ? -y*captures : 0) {}
    // A one-pixel crosshair and a dot of two pixels, away from each other.
    void overlay() {
        for (int k = -10; k <= 10; ++k) {
            ink.push_back(4*(size_t(h/2)*w+w/2+k));
            if (k) ink.push_back(4*(size_t(h/2+k)*w+w/2));
        }
        for (int k = 0; k < 4; ++k) ink.push_back(4*(size_t(h/3+k/2)*w+w/4+k%2));
    }
    // half = 2n is capture n, and half = 2n-1 the image right before it.
    Pixels at(int half) const {
        Pixels p(size_t(w)*h*4);
        for (int y = 0; y < h; ++y)
            std::memcpy(&p[size_t(y)*w*4],
                &world.rgba[4*(size_t(y+top+half*dy/2)*world.width+left+half*dx/2)], size_t(w)*4);
        for (auto i : ink) p[i] = p[i+1] = p[i+2] = 255;
        return p;
    }
    // Vectors go from the current capture to the previous one. What moves in
    // from outside has none, and only one capture can show it.
    bool visible(int x, int y) const {
        return x+dx >= 0 && x+dx < w && y+dy >= 0 && y+dy < h && x-dx >= 0 && x-dx < w && y-dy >= 0 && y-dy < h;
    }
    double psnr(const Pixels& a, const Pixels& b) const {
        double sum = 0;
        size_t n = 0;
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            if (!visible(x,y)) continue;
            for (int c = 0; c < 3; ++c, ++n) {
                const double d = double(a[4*(size_t(y)*w+x)+c])-b[4*(size_t(y)*w+x)+c];
                sum += d*d;
            }
        }
        return 10*std::log10(255.*255./std::max(1e-9,sum/double(std::max<size_t>(1,n))));
    }
};
} // namespace lens
