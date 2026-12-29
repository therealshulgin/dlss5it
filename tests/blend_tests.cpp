#include "blend.hpp"
#include "frames.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace {
using namespace lens;
constexpr auto rgba = DXGI_FORMAT_R8G8B8A8_UNORM;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void reject(auto operation) {
    try { operation(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Invalid blend request unexpectedly succeeded");
}

void identities(Gpu& gpu, Blend& blend) {
    // Both inputs are opaque. At 0 and 1 check all half words, including
    // fractional values that an unnoticed RGBA8 round trip would change.
    constexpr unsigned w = 17, h = 13;
    std::ostringstream log;
    auto a = prepare(gpu, makeScene(w, h, 0), log);
    auto b = prepare(gpu, makeScene(w, h, 1), log);
    auto dst = gpu.make(w, h, colorFormat, true);
    const auto left = gpu.read(a.Get());
    auto right = gpu.read(b.Get());
    right[0] = 0x11;
    right[1] = 0x35; // Finite half, not representable as an 8-bit SDR code.
    gpu.upload(b.Get(), right);
    require(left != right, "Invalid identity fixtures");
    for (float weight : {0.f, 1.f}) {
        const auto& expected = weight == 0 ? left : right;
        blend.mix(a.Get(), b.Get(), dst.Get(), weight);
        require(gpu.read(dst.Get()) == expected, "Feedback endpoint changed an FP16 code");
        blend.show(a.Get(), b.Get(), dst.Get(), weight, 0.f);
        require(gpu.read(dst.Get()) == expected, "Gain endpoint changed an FP16 code");
    }
    blend.show(a.Get(), b.Get(), dst.Get(), 2.f, 1.f);
    require(gpu.read(dst.Get()) == left, "100% original split changed a pixel");
    require(gpu.read(a.Get()) == left && gpu.read(b.Get()) == right, "Input texture mutated");

    reject([&] { blend.mix(a.Get(), b.Get(), a.Get(), 0.5f); });
    reject([&] { blend.mix(a.Get(), b.Get(), dst.Get(), -0.5f); });
    reject([&] { blend.show(a.Get(), b.Get(), dst.Get(), 1.f, 1.1f); });
    reject([&] { blend.show(a.Get(), b.Get(), dst.Get(), std::numeric_limits<float>::quiet_NaN(), 0.f); });
}

void linearLight(Gpu& gpu, Blend& blend) {
    auto a = gpu.make(1, 1, rgba);
    auto b = gpu.make(1, 1, rgba);
    auto dst = gpu.make(1, 1, rgba, true);
    const auto put = [&](ID3D12Resource* tex, uint8_t level) {
        gpu.upload(tex, std::array<uint8_t, 4>{level, level, level, 255});
    };
    put(a.Get(), 0);
    put(b.Get(), 255);
    const auto code = [](double linear) {
        return std::lround((1.055 * std::pow(linear, 1.0 / 2.4) - 0.055) * 255);
    };
    for (float weight : {0.5f, 0.9f}) {
        blend.mix(a.Get(), b.Get(), dst.Get(), weight);
        const auto result = gpu.read(dst.Get());
        require(std::abs(result[0] - code(weight)) <= 1 && result[3] == 255, "Feedback applied in encoded space");
    }

    // An amplified value may exceed the display range. Keep it until export.
    auto floating = gpu.make(1, 1, colorFormat, true);
    blend.show(a.Get(), b.Get(), floating.Get(), 2.f, 0.f);
    require(readFrame(gpu, floating.Get()).clipped == 1., "Float gain clipped before display");
    put(a.Get(), 128);
    put(b.Get(), 160);
    blend.show(a.Get(), b.Get(), dst.Get(), 2.f, 0.f);
    const auto linear = [](double v) { return std::pow((v / 255. + 0.055) / 1.055, 2.4); };
    const auto expected = code(2 * linear(160) - linear(128));
    require(std::abs(gpu.read(dst.Get())[0] - expected) <= 1, "Gain 2 deviates from linear RGB reference");
}

void captureCodes(Gpu& gpu, Blend& blend) {
    std::ostringstream log;
    Image v{256,1,{}};
    for (unsigned i=0; i<256; ++i) {
        v.rgba.insert(v.rgba.end(),3,uint8_t(i));
        v.rgba.push_back(255);
    }
    auto fromCpu = prepare(gpu,v,log);
    auto bgra = gpu.make(256,1,DXGI_FORMAT_B8G8R8A8_UNORM);
    gpu.upload(bgra.Get(),v.rgba);
    auto dest = gpu.make(256,1,colorFormat,true);
    blend.mix(bgra.Get(),bgra.Get(),dest.Get(),0);
    const auto actual=gpu.read(dest.Get()), expected=gpu.read(fromCpu.Get());
    require(actual==expected, "Live and frozen FP16 conversion differ");
}

void combinedBatch(Gpu& gpu, Blend& blend) {
    // Keep distinct destinations so an overwritten descriptor cannot pass
    // by leaving the output of the reference dispatch in place.
    constexpr unsigned w = 137, h = 93;
    std::ostringstream log;
    auto raw = gpu.make(w,h,DXGI_FORMAT_B8G8R8A8_UNORM);
    gpu.upload(raw.Get(),makeScene(w,h,0).rgba);
    auto previous = prepare(gpu,makeScene(w/2,h/2,1),log);
    auto refMix = gpu.make(w/2,h/2,colorFormat,true);
    auto refShow = gpu.make(w,h,rgba,true);
    auto mixed = gpu.make(w/2,h/2,colorFormat,true);
    auto shown = gpu.make(w,h,rgba,true);
    constexpr std::array hud{HudRegion{.25f,.75f,.5f,1.f}};
    for (float weight : {0.f, .5f, 1.f}) {
        blend.mix(raw.Get(),previous.Get(),refMix.Get(),weight);
        blend.show(raw.Get(),refMix.Get(),refShow.Get(),1.25f,.1f,10,hud);
        const auto before = gpu.elapsedMs();
        auto* list = gpu.begin();
        blend.recordMix(list,raw.Get(),previous.Get(),mixed.Get(),weight);
        gpu.beginTimedRange();
        blend.recordShow(list,raw.Get(),mixed.Get(),shown.Get(),1.25f,.1f,10,hud);
        if (weight == .5f) gpu.endTimedRange();
        const auto range = gpu.finish();
        const auto total = gpu.elapsedMs() - before;
        require(range >= 0 && range <= total + 1e-8, "GPU range outside submission");
        require(gpu.read(mixed.Get()) == gpu.read(refMix.Get()), "Batched mix changed FP16 codes");
        require(gpu.read(shown.Get()) == gpu.read(refShow.Get()), "Batched show changed RGBA8 codes");
    }
}

void passBadge(Gpu& gpu, Blend& blend) {
    constexpr unsigned w = 97, h = 53;
    auto src = gpu.make(w, h, rgba);
    auto dst = gpu.make(w, h, rgba, true);
    const std::vector<uint8_t> plain(w * h * 4, 255);
    gpu.upload(src.Get(), plain);
    for (unsigned count : {1u, 10u, 100u}) {
        blend.show(src.Get(), src.Get(), dst.Get(), 1.f, 0.f, count);
        const auto frame = gpu.read(dst.Get());
        const unsigned digits = count == 100 ? 3 : count == 10 ? 2 : 1;
        const unsigned right = 12 + 32 + 10 * digits;
        for (unsigned y = 0; y < h; ++y) {
            for (unsigned x = 0; x < w; ++x) {
                const auto p = (y * w + x) * 4;
                require(frame[p + 3] == 255, "Badge changed display alpha");
                if (x >= 12 && x < right && y >= 12 && y < 40) continue;
                for (unsigned c = 0; c < 3; ++c)
                    require(frame[p + c] == plain[p + c], "Badge escaped its bounds");
            }
        }
        const auto accent = [&](unsigned x, unsigned y) {
            const auto p = (y * w + x) * 4;
            return frame[p] == 255 && frame[p + 1] == 145 && frame[p + 2] == 99;
        };
        require(frame[(25 * w + 16) * 4] < 64, "Badge background missing");
        require(accent(22, 21) && accent(26, 25), "Multiplication sign missing");
        require(accent(40, 19) && !accent(38, 19), "Leading one missing");
        for (unsigned i = 1; i < digits; ++i)
            require(accent(38 + i * 10, 19) && !accent(38 + i * 10, 25), "Trailing zero missing");

        blend.show(src.Get(), src.Get(), dst.Get(), 1.f, 0.f, count, {}, {CompareView::Wipe, 4, 2});
        require(gpu.read(dst.Get()) == frame, "Zoom moved or resized the pass badge");
        blend.show(src.Get(), src.Get(), dst.Get(), 1.f, 0.f);
        require(gpu.read(dst.Get()) == plain, "Badge persisted into the next frame");
    }
    reject([&] { blend.show(src.Get(), src.Get(), dst.Get(), 1.f, 0.f, 101); });
}

void resizeAndSplit(Gpu& gpu, Blend& blend) {
    auto bgra = gpu.make(2, 2, DXGI_FORMAT_B8G8R8A8_UNORM);
    auto exact = gpu.make(2, 2, rgba, true);
    auto resized = gpu.make(3, 3, rgba, true);
    auto src = gpu.make(1, 1, rgba);
    // Red and blue with intentionally transparent capture alpha.
    gpu.upload(bgra.Get(), std::array<uint8_t, 16>{
        0, 0, 255, 0, 255, 0, 0, 0,
        255, 0, 0, 0, 0, 0, 255, 0});
    gpu.upload(src.Get(), std::array<uint8_t, 4>{19, 207, 9, 255});
    blend.show(bgra.Get(), bgra.Get(), exact.Get(), 1.f, 0.f);
    require(gpu.read(exact.Get()) == std::vector<uint8_t>{
        255, 0, 0, 255, 0, 0, 255, 255,
        0, 0, 255, 255, 255, 0, 0, 255}, "BGRA conversion, orientation or display alpha");
    blend.show(src.Get(), bgra.Get(), resized.Get(), 1.f, 1.f / 3.f);
    const auto v = gpu.read(resized.Get());
    for (size_t row = 0; row < 3; ++row) {
        const size_t i = row * 12;
        require(v[i] == 19 && v[i + 1] == 207 && v[i + 2] == 9, "Wrong original split width");
        require(std::abs(v[i + 4] - 188) <= 1 && std::abs(v[i + 6] - 188) <= 1 && v[i + 7] == 255,
                "Bilinear interpolation failed at midpoint");
    }
    require(v[8] == 0 && v[10] == 255 && v[32] == 255 && v[34] == 0,
            "Bilinear edge clamp failed");
    reject([&] { blend.mix(bgra.Get(), bgra.Get(), src.Get(), 1.f); });
}

void comparisons(Gpu& gpu, Blend& blend) {
    // Four solid quadrants let us check framing independently of filtering.
    constexpr unsigned size = 8;
    auto a = gpu.make(size, size, DXGI_FORMAT_B8G8R8A8_UNORM);
    auto b = gpu.make(size, size, rgba);
    auto dst = gpu.make(size, size, rgba, true);
    std::vector<uint8_t> bgra, rgbaBytes;
    for (unsigned y = 0; y < size; ++y) {
        for (unsigned x = 0; x < size; ++x) {
            const uint8_t r = x < 4 ? 9 : 85, g = y < 4 ? 150 : 220;
            bgra.insert(bgra.end(), {240, g, r, 0});
            rgbaBytes.insert(rgbaBytes.end(), {uint8_t(r + 1), uint8_t(g - 40), 4, 255});
        }
    }
    gpu.upload(a.Get(), bgra);
    gpu.upload(b.Get(), rgbaBytes);
    const auto pixel = [](const auto& data, unsigned i, int r, int g, int b) {
        return data[4*i] == r && data[4*i+1] == g && data[4*i+2] == b && data[4*i+3] == 255;
    };
    constexpr std::array hud{HudRegion{0, 0, .5f, .5f}};
    auto* list = gpu.begin();
    blend.recordShow(list, a.Get(), b.Get(), dst.Get(), 1.f, 1.f, 0, hud, {CompareView::Difference});
    gpu.finish();
    const auto diff = gpu.read(dst.Get());
    require(pixel(diff, 0, 9, 150, 240), "Difference lost original HUD");
    for (unsigned i : {4u, 32u, 63u})
        require(pixel(diff, i, 4, 160, 255), "Difference must amplify absolute displayed RGB8 codes");
    blend.show(a.Get(), b.Get(), dst.Get(), 0.f, 0.f, 0, {}, {CompareView::Difference});
    require(pixel(gpu.read(dst.Get()), 63, 0, 0, 0), "Difference ignored zero gain");

    for (const unsigned width : {8u, 9u}) {
        auto pair = gpu.make(width, size, rgba, true);
        blend.show(a.Get(), b.Get(), pair.Get(), 1.f, 1.f, 0, hud, {CompareView::Pair});
        const auto frame = gpu.read(pair.Get());
        for (unsigned y = 0; y < size; ++y) {
            for (unsigned x = 0; x < width; ++x) {
                const unsigned i = y * width + x;
                if (y < 2 || y > 5 || (width == 9 && x == 4)) {
                    require(pixel(frame, i, 0, 0, 0), "Unexpected side-by-side border");
                    continue;
                }
                const bool left = x < 4, first = (left ? x : x - (width - 4)) < 2;
                const bool raw = left || (first && y < 4);
                require(pixel(frame, i, (first ? 9 : 85) + !raw, (y < 4 ? 150 : 220) - (raw ? 0 : 40),
                              raw ? 240 : 4), "Side-by-side framing, split override or HUD mismatch");
            }
        }
    }

    // At either extreme the viewport stays inside a single quadrant.
    blend.show(a.Get(), b.Get(), dst.Get(), 1.f, .5f, 0, {}, {CompareView::Wipe, 4, 4, 0, 1});
    const auto wipe = gpu.read(dst.Get());
    require(pixel(wipe, 0, 9, 220, 240) && pixel(wipe, 63, 10, 180, 4), "Zoomed wipe lost A/B alignment");
    blend.show(a.Get(), b.Get(), dst.Get(), 1.f, 0.f, 0, hud, {CompareView::Pair, 4, 16, 1, 0});
    const auto pair = gpu.read(dst.Get());
    require(pixel(pair, 16, 85, 150, 240) && pixel(pair, 20, 86, 110, 4), "Zoomed pair used screen-space HUD");
    blend.show(a.Get(), b.Get(), dst.Get(), 1.f, 0.f, 0, hud, {CompareView::Difference, 16, 4, 1, 1});
    require(pixel(gpu.read(dst.Get()), 0, 16, 255, 255), "Zoomed difference with HUD or 16x amplification");

    // Generate a distinct reference texture in the same submission. Zero
    // gain should still restore the capture on the result side and in HUDs.
    auto reference = gpu.make(size, size, rgba, true);
    list = gpu.begin();
    blend.recordMix(list, b.Get(), b.Get(), reference.Get(), 1.f);
    blend.recordShow(list, a.Get(), b.Get(), dst.Get(), 0.f, .5f, 0, hud, {}, reference.Get());
    gpu.finish();
    const auto selected = gpu.read(dst.Get());
    require(pixel(selected, 0, 9, 150, 240) && pixel(selected, 32, 10, 180, 4) &&
            pixel(selected, 63, 85, 220, 240), "Selected reference changed HUD, gain or split");
    blend.show(a.Get(), b.Get(), dst.Get(), 0.f, 0.f, 0, {}, {CompareView::Difference, 1}, b.Get());
    require(pixel(gpu.read(dst.Get()), 63, 1, 40, 236), "Difference ignored reference shared with result");
    reject([&] { blend.show(a.Get(), b.Get(), dst.Get(), 1.f, 0.f, 0, {}, {}, dst.Get()); });
    blend.show(a.Get(), b.Get(), dst.Get(), 1.f, 0.f);
    require(gpu.read(dst.Get()) == rgbaBytes, "Comparison persisted after disabling it");
    for (auto c : {Comparison{CompareView::Difference, 0}, Comparison{CompareView::Pair, 4, 17},
                   Comparison{CompareView::Wipe, 4, 1, std::numeric_limits<float>::quiet_NaN()},
                   Comparison{static_cast<CompareView>(3)}})
        reject([&] { blend.show(a.Get(), b.Get(), dst.Get(), 1.f, 0.f, 0, {}, c); });
}

void protectHud(Gpu& gpu, Blend& blend) {
    // Odd dimensions exercise non-aligned dispatches and window resizing.
    // The WGC source keeps its native resolution, the model runs at half size.
    for (const auto& [w,h] : {std::pair{137u,93u}, {241u,157u}}) {
        std::ostringstream log;
        auto raw = gpu.make(w,h,DXGI_FORMAT_B8G8R8A8_UNORM);
        auto result = prepare(gpu,makeScene(w/2,h/2,2),log);
        auto dst = gpu.make(w,h,rgba,true);
        const auto pristine = gpu.read(result.Get());
        std::vector<uint8_t> bgra(4*w*h), original(4*w*h);
        for (unsigned y=0; y<h; ++y) {
            for (unsigned x=0; x<w; ++x) {
                const unsigned p = 4*(y*w+x);
                original[p]   = bgra[p+2] = uint8_t(3*x+y);
                original[p+1] = bgra[p+1] = uint8_t(x+5*y);
                original[p+2] = bgra[p]   = uint8_t(x^y);
                original[p+3] = 255; // Capture alpha is zero, presentation alpha must be one.
            }
        }
        gpu.upload(raw.Get(),bgra);
        constexpr std::array regions{
            HudRegion{0,0,.25f,.5f}, HudRegion{.125f,.25f,.5f,.75f},
            HudRegion{.75f,.75f,1,1}, HudRegion{.5f,.5f,.75f,.875f}};
        for (const unsigned badge : {0u,100u}) {
            const float gain = badge ? 2.f : 1.f, split = badge ? .2f : 0.f;
            blend.show(raw.Get(),result.Get(),dst.Get(),gain,split,badge);
            const auto baseline = gpu.read(dst.Get());
            auto* list = gpu.begin();
            blend.recordShow(list,raw.Get(),result.Get(),dst.Get(),gain,split,badge,regions);
            gpu.finish();
            const auto actual = gpu.read(dst.Get());
            require(actual!=baseline && actual!=original,"HUD control is not discriminating");
            for (unsigned y=0; y<h; ++y) {
                for (unsigned x=0; x<w; ++x) {
                    // Reference rounds rational boundaries with integer arithmetic.
                    const bool inside =
                        (x < (w+2)/4 && y < (h+1)/2) ||
                        (x >= (w+4)/8 && x < (w+1)/2 && y >= (h+2)/4 && y < (3*h+2)/4) ||
                        (x >= (3*w+2)/4 && y >= (3*h+2)/4) ||
                        (x >= (w+1)/2 && x < (3*w+2)/4 && y >= (h+1)/2 && y < (7*h+4)/8);
                    const auto& expected = inside ? original : baseline;
                    const unsigned p = 4*(y*w+x);
                    for (unsigned c=0; c<4; ++c)
                        require(actual[p+c]==expected[p+c],"HUD boundary, gain, split or channel mismatch");
                }
            }
            blend.show(raw.Get(),result.Get(),dst.Get(),gain,split,badge);
            require(gpu.read(dst.Get())==baseline,"HUD persisted after disabling protection");
        }
        // Compare the post-NGX region copy to the exact shader mask, including
        // overlap, a one-pixel corner, odd resized surfaces and no protection.
        auto real=gpu.make(w,h,rgba);
        gpu.upload(real.Get(),original);
        auto generated=gpu.make(w,h,rgba,true);
        const std::array masks{regions[0],regions[1],regions[2],HudRegion{.9999f,0,1,.0001f}};
        blend.show(raw.Get(),result.Get(),dst.Get(),1.f,0.f);
        const auto unprotected=gpu.read(dst.Get());
        for (size_t n=0;n<=maxHudRegions;n++) {
            const std::span<const HudRegion> active(masks.data(),n);
            blend.show(raw.Get(),result.Get(),dst.Get(),1.f,0.f,0,active);
            gpu.upload(generated.Get(),unprotected);
            Blend::restoreHud(gpu.begin(),real.Get(),generated.Get(),active);
            gpu.finish();
            require(gpu.read(generated.Get())==gpu.read(dst.Get()),"Generated HUD differs from real mask");
            require(gpu.read(real.Get())==original,"HUD copy mutated the real image");
        }
        const auto show = [&](std::span<const HudRegion> r) {
            blend.show(raw.Get(),result.Get(),dst.Get(),1.f,0.f,0,r);
        };
        show(std::array{HudRegion{0,0,1,1}});
        require(gpu.read(dst.Get())==original,"Full HUD changed raw pixels");
        show({});
        auto expected = gpu.read(dst.Get());
        // A small region at the bottom right may shrink below a single pixel.
        show(std::array{HudRegion{.99999f,.99999f,1,1}});
        for (size_t i=expected.size()-4; i<expected.size(); ++i) expected[i]=original[i];
        require(gpu.read(dst.Get())==expected,"Subpixel HUD did not preserve the corner pixel");
        require(gpu.read(raw.Get())==bgra && gpu.read(result.Get())==pristine,"HUD changed model input or output");
        reject([&] { show(std::array<HudRegion,5>{{regions[0],regions[1],regions[2],regions[3],regions[0]}}); });
        for (auto r : {HudRegion{-.01f,0,1,1}, HudRegion{0,0,1,1.01f},
                       HudRegion{.5f,0,.5f,1}, HudRegion{0,.9f,.6f,.2f},
                       HudRegion{0,0,std::numeric_limits<float>::quiet_NaN(),1},
                       HudRegion{0,0,1,std::numeric_limits<float>::infinity()}})
            reject([&] { show(std::array{r}); });
    }
}
} // namespace

int main() {
    try {
        lens::Gpu gpu(false);
        lens::Blend blend(gpu);
        identities(gpu, blend);
        linearLight(gpu, blend);
        captureCodes(gpu, blend);
        combinedBatch(gpu, blend);
        resizeAndSplit(gpu, blend);
        passBadge(gpu, blend);
        protectHud(gpu, blend);
        comparisons(gpu, blend);
        std::cout << "Blend: exact endpoints, feedback 0/0.5/0.9/1, gain 0/1/2, BGRA, resize, split, badge, HUD, comparison OK\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
