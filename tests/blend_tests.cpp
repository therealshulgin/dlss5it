#include "blend.hpp"
#include "frames.hpp"

#include <DirectXPackedVector.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string_view>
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

void automaticHud(Gpu& gpu, Blend& blend) {
    // Thin opaque HI and a reticle over a changing background. The left band
    // contains identical-looking static scenery. A bright line moves on the right.
    constexpr std::array manual{HudRegion{0,0,.125f,.125f}};
    unsigned strokes = 0, background = 0;
    for (const auto& [w,h] : {std::pair{137u,93u}, {181u,109u}}) {
        auto raw = gpu.make(w,h,DXGI_FORMAT_B8G8R8A8_UNORM);
        auto model = gpu.make(w/2,h/2,rgba);
        auto real = gpu.make(w,h,rgba,true);
        auto midpoint = gpu.make(w,h,rgba,true);
        std::vector<uint8_t> pixels(4*w*h);
        const std::vector<uint8_t> blank(4*w*h,0);
        gpu.upload(model.Get(),std::vector<uint8_t>(4*(w/2)*(h/2),24));
        auto mark = [&](unsigned x,unsigned y) {
            const bool cross = (x==w/2 && y>=h/2-9 && y<=h/2+9) ||
                               (y==h/2 && x>=w/2-9 && x<=w/2+9);
            const bool letterH = y>=20 && y<=26 && x>=30 && x<=34 && (x==30 || x==34 || y==23);
            const bool letterI = y>=20 && y<=26 && x>=38 && x<=40 && (x==39 || y==20 || y==26);
            return cross || letterH || letterI;
        };
        auto frame = [&](unsigned t, AutoHud mode, bool confirmed, bool visible = true) {
            for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
                const auto p=4*(y*w+x);
                const bool scenery = x==9 && y>=25 && y<=45;
                const bool bright = scenery || x==w-22+t || (visible && mark(x,y));
                const uint8_t level = x<20 ? 0 : (t%2 ? 128 : 40);
                pixels[p]   = bright ? 233 : level;
                pixels[p+1] = bright ? 252 : level;
                pixels[p+2] = bright ? 194 : level;
                pixels[p+3] = uint8_t(t); // capture alpha must not influence detection
            }
            gpu.upload(raw.Get(),pixels);
            gpu.upload(midpoint.Get(),blank);
            auto* list=gpu.begin();
            blend.recordShow(list,raw.Get(),model.Get(),real.Get(),1.f,0.f,0,manual,{},nullptr,mode);
            Blend::restoreHud(list,real.Get(),midpoint.Get(),manual);
            blend.recordAutoHud(list,real.Get(),midpoint.Get());
            gpu.finish();
            auto actual=gpu.read(real.Get()), generated=gpu.read(midpoint.Get());
            for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
                const auto p=4*(y*w+x);
                const bool fixed = x<(w+4)/8 && y<(h+4)/8;
                const bool detected = confirmed && mark(x,y);
                if (detected) ++strokes;
                if (!fixed && !detected) ++background;
                for (unsigned c=0;c<4;++c) {
                    const auto expected = c==3 ? 255 : (fixed || detected ? pixels[p+2-c] : 24);
                    require(actual[p+c]==expected,"Automatic HUD miss, false positive or stale mask");
                    require(generated[p+c]==(fixed || detected ? expected : 0),"Automatic post-FG copy escaped mask");
                }
            }
        };
        // A new size seeds even with Update. Repaints and identical captures
        // cannot earn extra confidence. Three surrounding changes confirm.
        frame(0,AutoHud::Update,false);
        frame(1,AutoHud::Update,false);
        frame(2,AutoHud::Update,false);
        frame(2,AutoHud::Hold,false);
        frame(2,AutoHud::Update,false);
        frame(3,AutoHud::Update,true);
        frame(3,AutoHud::Hold,true);
        frame(3,AutoHud::Update,true);
        frame(4,AutoHud::Update,false,false);  // disappeared on this very frame
        frame(5,AutoHud::Update,false);
        frame(6,AutoHud::Update,false);
        frame(7,AutoHud::Update,false);
        frame(8,AutoHud::Update,true);
        frame(9,AutoHud::Reset,false);         // cut with a matching centre colour
        frame(10,AutoHud::Update,false);
        frame(11,AutoHud::Update,false);
        frame(12,AutoHud::Update,true);
        frame(13,AutoHud::Off,false);
        frame(14,AutoHud::Update,false);
        frame(15,AutoHud::Update,false);
        frame(16,AutoHud::Update,false);
        frame(17,AutoHud::Update,true);
    }
    blend.clearAutoHud();
    std::cout<<"Automatic HUD: protected="<<strokes<<" background="<<background
             <<" false positives=0 real and interpolated, hold, cut, resize, off OK\n";
}

void outlinedHud(Gpu& gpu,Blend& blend) {
    // Two off-centre strokes with antialiased edges over an almost still
    // scene. An unoutlined white stripe on a dark wall is a negative control.
    constexpr unsigned w=151,h=105;
    constexpr std::array<int,10> profile{53,122,230,245,245,245,245,230,122,53};
    auto raw=gpu.make(w,h,rgba), model=gpu.make(w,h,rgba), real=gpu.make(w,h,rgba,true);
    std::vector<uint8_t> rgb(4*w*h,17);
    gpu.upload(model.Get(),rgb);
    unsigned protectedPixels=0;
    for (unsigned i=0;i<6;++i) {
        std::vector<uint8_t> expected(4*w*h,17);
        for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
            const auto p=4*(y*w+x);
            const bool vertical=x>=24 && x<34 && y>=20 && y<44;
            const bool horizontal=x>=60 && x<84 && y>=65 && y<75;
            const bool ink=(vertical || horizontal) && i<5;
            int level=x<44 && y>51 ? 24 : 189;
            if (x>=19 && x<25 && y>=64 && y<88) level=245;
            if (ink) level=profile[vertical ? x-24 : y-65]+int(i%3)-1;
            for (unsigned k=0;k<3;++k) rgb[p+k]=uint8_t(level);
            rgb[p+3]=expected[p+3]=255;
            if (ink && i>=3) {
                for (unsigned k=0;k<3;++k) expected[p+k]=rgb[p+k];
                ++protectedPixels;
            }
        }
        gpu.upload(raw.Get(),rgb);
        blend.recordShow(gpu.begin(),raw.Get(),model.Get(),real.Get(),1.f,0.f,0,{},{},nullptr,
                         i ? AutoHud::Update : AutoHud::Reset);
        gpu.finish();
        require(gpu.read(real.Get())==expected,"Outlined HUD missed, escaped or persisted after removal");
    }
    blend.clearAutoHud();
    std::cout<<"Outlined HUD: protected="<<protectedPixels<<" false positives=0, removal OK\n";
}

void compactHud(Gpu& gpu,Blend& blend) {
    constexpr int w=155,h=103;
    auto raw=gpu.make(w,h,rgba), model=gpu.make(w,h,rgba), real=gpu.make(w,h,rgba,true);
    std::vector<uint8_t> rgb(4*w*h,17);
    gpu.upload(model.Get(),rgb);
    unsigned confirmed=0,negative=0;
    auto distance=[](int x,int y){return x*x+y*y;};
    for (int i=0;i<8;++i) {
        for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
            const auto p=4*(y*w+x);
            int level=26;
            // A plain spot, a spot between narrow dark rails (only one
            // outlined axis), a moving spot and a clipped corner.
            if (y>=64 && x>=66 && x<=108 && std::abs(x-85)>5) level=164;
            if (distance(x-32,y-80)<=10 || distance(x-85,y-80)<=10 ||
                distance(x-65-10*i,y-28)<=10 || distance(x,y)<=10) level=246;
            // Off-centre ink. Three changes around the stationary core,
            // followed by a strong darkening, a still interval and removal.
            if (x>=12 && x<51 && y>=11 && y<50) {
                level=i<4 ? 61+29*i : 35;
                const int r2=distance(x-31,y-30);
                if (i<7 && r2<=16) level=i<4 ? 94 : 42;
                if (i<7 && r2<=12) level=i<4 ? 189 : 163;
                if (i<7 && r2<=8) level=i<4 ? 241-i : 219+i%2;
            }
            for (int k=0;k<3;++k) rgb[p+k]=uint8_t(level);
            rgb[p+3]=255;
        }
        gpu.upload(raw.Get(),rgb);
        blend.recordShow(gpu.begin(),raw.Get(),model.Get(),real.Get(),1.f,0.f,0,{},{},nullptr,
                         i ? AutoHud::Update : AutoHud::Reset);
        gpu.finish();
        const auto frame=gpu.read(real.Get());
        for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
            const auto p=4*(y*w+x);
            const int r2=distance(x-31,y-30);
            if (r2<=2 && i>=3 && i<7) {
                require(frame[p]==rgb[p],"Stationary compact HUD core lost on a darker background");
                ++confirmed;
            }
            if (r2>16 || i<3 || i==7) {
                require(frame[p]==17,"Compact HUD escaped, persisted or protected a control spot");
                ++negative;
            }
        }
    }
    blend.clearAutoHud();
    std::cout<<"Compact HUD: core="<<confirmed<<" controls="<<negative
             <<" false positives=0, dark transition and removal OK\n";
}

// Content that a reduced image cannot hold: one-pixel white strokes on dark,
// single columns of saturated colours, then noise. BGRA with zero alpha, like
// a capture.
std::vector<uint8_t> thinDetail(unsigned w, unsigned h) {
    std::vector<uint8_t> bgra(4*w*h);
    uint32_t noise = 1;
    for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
        noise = noise * 1664525u + 1013904223u;
        const bool stroke = x % 7 == 3 || y % 11 == 5 || (x + y) % 13 == 0;
        for (unsigned c = 0; c < 3; ++c)
            bgra[4*(y*w+x)+c] = y < h/3 ? (stroke ? 255 : 12) :
                                y < 2*h/3 ? ((x ^ y/9) >> c & 1 ? 255 : 0) : uint8_t(noise >> (8+8*c));
    }
    return bgra;
}

std::vector<uint8_t> displayed(std::vector<uint8_t> bgra) {
    for (size_t i = 0; i < bgra.size(); i += 4) {
        std::swap(bgra[i],bgra[i+2]);
        bgra[i+3] = 255;
    }
    return bgra;
}

void fineDetail(Gpu& gpu, Blend& blend) {
    // A model that changes nothing must show the exact capture at any scale,
    // on each of the three shaders and through every control.
    constexpr unsigned w = 183, h = 121;
    auto raw = gpu.make(w,h,DXGI_FORMAT_B8G8R8A8_UNORM);
    auto dst = gpu.make(w,h,rgba,true);
    const auto bgra = thinDetail(w,h), expected = displayed(bgra);
    gpu.upload(raw.Get(),bgra);
    std::vector<uint8_t> black(expected.size());
    for (size_t i = 3; i < black.size(); i += 4) black[i] = 255;
    constexpr std::array hud{HudRegion{.25f,.25f,.5f,.75f}};
    // The last model is taller than the capture, like a thin crop raised to
    // the 64-pixel minimum on one side.
    for (const auto& [mw,mh] : {std::pair{137u,91u}, {122u,81u}, {92u,61u}, {69u,45u}, {61u,40u}, {23u,15u}, {92u,140u}}) {
        auto model = gpu.make(mw,mh,colorFormat,true), pass = gpu.make(mw,mh,colorFormat,true);
        blend.mix(raw.Get(),raw.Get(),pass.Get(),0.f);
        const auto show = [&](float gain, Comparison c = {}, ID3D12Resource* reference = nullptr,
                              AutoHud mode = AutoHud::Off, bool detail = true) {
            // One submission, as in the worker when the last pass stays open.
            auto* list = gpu.begin();
            blend.recordMix(list,raw.Get(),raw.Get(),model.Get(),0.f);
            // Protected pixels are not compared, so keep the difference whole.
            const std::span regions(hud.data(),c.view == CompareView::Difference ? 0u : hud.size());
            blend.recordShow(list,raw.Get(),model.Get(),dst.Get(),gain,.4f,0,regions,c,reference,mode,detail);
            gpu.finish();
            return gpu.read(dst.Get());
        };
        require(show(1.f,{},nullptr,AutoHud::Off,false) != expected,"Fixture has no detail to lose");
        for (float gain : {0.f,.5f,1.f,2.f}) {
            require(show(gain) == expected,"Reduced identity model changed the capture");
            require(show(gain,{},nullptr,AutoHud::Reset) == expected,"Automatic HUD lost the capture detail");
            require(show(gain,{},pass.Get()) == expected,"Comparison of two passes lost the capture detail");
        }
        for (auto* reference : {static_cast<ID3D12Resource*>(nullptr),pass.Get()})
            require(show(1.f,{CompareView::Difference,16},reference) == black,"Resizing counted as a difference");
    }
    blend.clearAutoHud();

    // At equal sizes the option must not change one FP16 code nor the mask.
    auto left = gpu.make(w,h,colorFormat,true), right = gpu.make(w,h,colorFormat,true);
    auto other = gpu.make(w,h,rgba), plain = gpu.make(w,h,colorFormat,true), same = gpu.make(w,h,colorFormat,true);
    gpu.upload(other.Get(),makeScene(w,h,1).rgba);
    blend.mix(raw.Get(),other.Get(),left.Get(),.3f);
    blend.mix(raw.Get(),other.Get(),right.Get(),.7f);
    for (float gain : {.5f,1.f,2.f}) for (auto view : {CompareView::Wipe,CompareView::Difference})
        for (auto mode : {AutoHud::Off,AutoHud::Reset}) {
            auto* reference = mode == AutoHud::Off ? left.Get() : nullptr;
            for (bool detail : {false,true}) {
                blend.recordShow(gpu.begin(),raw.Get(),right.Get(),(detail ? same : plain).Get(),
                                 gain,.2f,0,hud,{view},reference,mode,detail);
                gpu.finish();
            }
            require(gpu.read(same.Get()) == gpu.read(plain.Get()),"Detail changed a full-size result");
        }
    blend.clearAutoHud();
    std::cout << "Fine detail: exact capture through a reduced identity model, unchanged at full size OK\n";
}

void detailContrast(Gpu& gpu, Blend& blend) {
    // Strokes of one pixel around flat 7x7 tiles. Each texel at half size is
    // the mean of four pixels, so the model sees every stroke, but blurred.
    constexpr unsigned size = 128;
    auto raw = gpu.make(size,size,rgba), dst = gpu.make(size,size,rgba,true);
    auto model = gpu.make(size/2,size/2,colorFormat,true);
    std::vector<uint8_t> capture(4*size*size,255);
    for (unsigned i = 0; i < size*size; ++i)
        for (unsigned c = 0; c < 3; ++c) capture[4*i+c] = i%size%8 == 3 || i/size%8 == 3 ? 220 : 40;
    gpu.upload(raw.Get(),capture);
    blend.mix(raw.Get(),raw.Get(),model.Get(),0.f);
    std::vector<uint8_t> reduced = gpu.read(model.Get());
    const auto run = [&](float contrast, const std::array<float,3>& shift) {
        // Contrast around mid grey, then one offset per channel.
        auto data = reduced;
        for (size_t i = 0; i < data.size()/2; ++i) if (i%4 != 3) {
            DirectX::PackedVector::HALF v;
            std::memcpy(&v,&data[2*i],2);
            v = DirectX::PackedVector::XMConvertFloatToHalf(
                .5f+contrast*(DirectX::PackedVector::XMConvertHalfToFloat(v)-.5f)+shift[i%4]);
            std::memcpy(&data[2*i],&v,2);
        }
        gpu.upload(model.Get(),data);
        blend.show(raw.Get(),model.Get(),dst.Get(),1.f,0.f,0,{},{},nullptr,true);
        const auto actual = gpu.read(dst.Get());
        float most = 0;
        for (size_t i = 0; i < actual.size(); ++i) if (i%4 != 3) {
            const float ideal = 127.5f+contrast*(float(capture[i])-127.5f)+255*shift[i%4];
            most = std::max(most,std::abs(float(actual[i])-ideal));
        }
        return most;
    };
    // A tint keeps the strokes intact. A loss of contrast, up to a flat
    // surface, also applies to the strokes that the model could not resolve.
    require(run(1.f,{.08f,-.05f,.03f}) <= 1.f,"Uniform correction changed the detail");
    for (float contrast : {.75f,.5f,.25f,0.f})
        require(run(contrast,{}) <= 3.f,"Capture detail ignored the contrast of the model");
    // More contrast never sharpens them. A fifth of the detail is missing.
    require(run(1.2f,{}) > 10.f,"Capture detail was amplified");
    std::cout << "Fine detail follows the tint and local contrast of the model OK\n";
}

// Optional microbenchmark. Keep uploads, pipeline setup and GPU readback
// outside the timed interval. The post-FG pass excludes interpolation itself.
void hudTiming(Gpu& gpu, Blend& blend) {
    constexpr unsigned w=1920,h=1080;
    Texture sources[2];
    std::vector<uint8_t> rgb(4*w*h);
    for (unsigned phase=0;phase<2;++phase) {
        sources[phase]=gpu.make(w,h,DXGI_FORMAT_B8G8R8A8_UNORM);
        for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
            const auto p=4*(y*w+x);
            const bool cross=(x==w/2 && y>=h/2-9 && y<=h/2+9) ||
                             (y==h/2 && x>=w/2-9 && x<=w/2+9);
            const auto offset=x<w/4 ? 0u : phase*7;
            const auto value=uint8_t(28+8*((x+y+offset)%14));
            rgb[p]=rgb[p+1]=rgb[p+2]=cross ? 255 : value;
            rgb[p+3]=255;
        }
        gpu.upload(sources[phase].Get(),rgb);
    }
    auto model=gpu.make(w,h,rgba), real=gpu.make(w,h,rgba,true), midpoint=gpu.make(w,h,rgba,true);
    gpu.upload(model.Get(),rgb);
    gpu.upload(midpoint.Get(),rgb);
    std::vector<double> plain,automatic,restore;
    for (int pass=0;pass<4;++pass) {
        const bool detect=pass==1 || pass==2;
        for (int i=0;i<36;++i) {
            const auto mode=!detect ? AutoHud::Off : i==0 ? AutoHud::Reset : AutoHud::Update;
            blend.recordShow(gpu.begin(),sources[i%2].Get(),model.Get(),real.Get(),
                             1.f,0.f,0,{},{},nullptr,mode);
            const double ms=gpu.finish();
            if (i>=6) (detect ? automatic : plain).push_back(ms);
            if (detect) {
                blend.recordAutoHud(gpu.begin(),real.Get(),midpoint.Get());
                const double copy=gpu.finish();
                if (i>=6) restore.push_back(copy);
            }
        }
    }
    auto print=[](const char* name, std::vector<double>& values) {
        std::sort(values.begin(),values.end());
        auto percentile=[&](size_t p) { return values.at((values.size()*p+99)/100-1); };
        std::cout<<"1920x1080 "<<name<<" n="<<values.size()<<" GPU_ms p50="<<percentile(50)
                 <<" p95="<<percentile(95)<<'\n';
    };
    print("show",plain);
    print("show_auto_hud",automatic);
    print("restore_auto_hud",restore);
}
} // namespace

int main(int argc, char** argv) {
    try {
        const bool timing=argc==2 && std::string_view(argv[1])=="--timing";
        require(argc==1 || timing,"Usage: blend-tests [--timing]");
        lens::Gpu gpu(false);
        lens::Blend blend(gpu);
        identities(gpu, blend);
        linearLight(gpu, blend);
        captureCodes(gpu, blend);
        combinedBatch(gpu, blend);
        resizeAndSplit(gpu, blend);
        passBadge(gpu, blend);
        protectHud(gpu, blend);
        automaticHud(gpu, blend);
        outlinedHud(gpu, blend);
        compactHud(gpu, blend);
        comparisons(gpu, blend);
        fineDetail(gpu, blend);
        detailContrast(gpu, blend);
        if (timing) hudTiming(gpu,blend);
        std::cout << "Blend: exact endpoints, feedback 0/0.5/0.9/1, gain 0/1/2, BGRA, resize, split, badge, HUD, comparison OK\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
