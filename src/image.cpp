#include "image.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

namespace lens {
namespace {

using Microsoft::WRL::ComPtr;

void checkWic(HRESULT result, const char* operation) {
    if (FAILED(result)) {
        throw std::runtime_error(std::format("{} failed (HRESULT 0x{:08X})",
                                             operation, static_cast<uint32_t>(result)));
    }
}

uint32_t imageBytes(uint32_t width, uint32_t height) {
    // D3D12 texture limit. Also keeps WIC's UINT stride and byte count in range.
    if (!width || !height || width > 16384 || height > 16384) {
        throw std::invalid_argument("Image dimensions must be in [1, 16384]");
    }
    return width * height * 4;
}

ComPtr<IWICImagingFactory> makeFactory() {
    ComPtr<IWICImagingFactory> factory;
    checkWic(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&factory)), "Create WIC factory");
    return factory;
}

} // namespace

Image loadPng(const std::filesystem::path& path) {
    auto factory = makeFactory();
    ComPtr<IWICStream> stream;
    checkWic(factory->CreateStream(&stream), "Create input stream");
    checkWic(stream->InitializeFromFilename(path.c_str(), GENERIC_READ), "Open input PNG");
    ComPtr<IWICBitmapDecoder> decoder;
    checkWic(factory->CreateDecoder(GUID_ContainerFormatPng, nullptr, &decoder), "Create PNG decoder");
    checkWic(decoder->Initialize(stream.Get(), WICDecodeMetadataCacheOnDemand), "Decode PNG");
    ComPtr<IWICBitmapFrameDecode> frame;
    checkWic(decoder->GetFrame(0, &frame), "Get first PNG frame");
    Image out;
    checkWic(frame->GetSize(&out.width, &out.height), "Read PNG dimensions");
    const auto size = imageBytes(out.width, out.height);
    ComPtr<IWICBitmapSource> source;
    checkWic(WICConvertBitmapSource(GUID_WICPixelFormat32bppRGBA, frame.Get(), &source),
             "Convert PNG to RGBA8");
    out.rgba.resize(size);
    checkWic(source->CopyPixels(nullptr, out.width * 4, size, out.rgba.data()), "Read PNG pixels");
    return out;
}

void savePng(const Image& image, const std::filesystem::path& path) {
    const auto size = imageBytes(image.width, image.height);
    if (image.rgba.size() != size) {
        throw std::invalid_argument("Invalid RGBA8 buffer length");
    }
    auto factory = makeFactory();
    ComPtr<IStream> stream;
    // FAILIFTHERE with fCreate=TRUE atomically refuses existing files.
    checkWic(SHCreateStreamOnFileEx(path.c_str(), STGM_WRITE | STGM_SHARE_EXCLUSIVE | STGM_FAILIFTHERE,
                                    FILE_ATTRIBUTE_NORMAL, TRUE, nullptr, &stream), "Create new PNG");
    ComPtr<IWICBitmapEncoder> encoder;
    checkWic(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "Create PNG encoder");
    checkWic(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "Initialize PNG encoder");
    ComPtr<IWICBitmapFrameEncode> frame;
    checkWic(encoder->CreateNewFrame(&frame, nullptr), "Create PNG frame");
    checkWic(frame->Initialize(nullptr), "Initialize PNG frame");
    checkWic(frame->SetSize(image.width, image.height), "Set PNG dimensions");
    auto format = GUID_WICPixelFormat32bppBGRA;
    checkWic(frame->SetPixelFormat(&format), "Set PNG pixel format");
    if (format != GUID_WICPixelFormat32bppBGRA) {
        throw std::runtime_error("PNG encoder rejected straight BGRA8");
    }
    // WIC's native PNG encoder expects BGRA. Use one scratch row for the swizzle.
    const auto stride = image.width * 4;
    std::vector<uint8_t> row(stride);
    for (uint32_t y = 0; y < image.height; ++y) {
        std::copy_n(image.rgba.data() + y * stride, stride, row.data());
        for (uint32_t i = 0; i < stride; i += 4) {
            std::swap(row[i], row[i + 2]);
        }
        checkWic(frame->WritePixels(1, stride, stride, row.data()), "Write PNG row");
    }
    checkWic(frame->Commit(), "Commit PNG frame");
    checkWic(encoder->Commit(), "Commit PNG");
    checkWic(stream->Commit(STGC_DEFAULT), "Flush output PNG");
}

namespace {

struct Color {
    float r, g, b;
};

float clamp01(float x) { return std::clamp(x, 0.f, 1.f); }
float fract(float x) { return x - std::floor(x); }

Color mix(Color a, Color b, float t) {
    t = clamp01(t);
    return {a.r + t * (b.r - a.r), a.g + t * (b.g - a.g), a.b + t * (b.b - a.b)};
}

Color shade(Color c, float k) { return {c.r * k, c.g * k, c.b * k}; }

// Coordinate-based noise keeps a given input reproducible across runs.
float noise(int x, int y) {
    uint32_t v = uint32_t(x) * 0x9E3779B1u + uint32_t(y) * 0x85EBCA77u;
    v ^= v >> 16;
    v *= 0x7FEB352Du;
    v ^= v >> 15;
    return float(v & 65535) / 65535.f;
}

float clouds(float x, float y) {
    const int i = int(std::floor(x)), j = int(std::floor(y));
    const float top = std::lerp(noise(i, j), noise(i + 1, j), fract(x));
    const float bottom = std::lerp(noise(i, j + 1), noise(i + 1, j + 1), fract(x));
    return std::lerp(top, bottom, fract(y));
}

Color chart(float u, float v, uint32_t x, uint32_t y) {
    constexpr Color swatches[] = {
        {255,255,255}, {255,255,0}, {0,255,255}, {0,255,0},
        {255,0,255}, {255,0,0}, {0,0,255}, {0,0,0}
    };
    if ((u < .09f || u > .91f) && (v < .09f || v > .91f)) {
        // Distinct corner markers catch flips, channel swaps and cropping.
        if (v < .5f) return u < .5f ? swatches[5] : swatches[3];
        return u < .5f ? swatches[6] : swatches[1];
    }
    if (v >= .13f && v < .38f) return swatches[int(u * 8)];
    if (v >= .41f && v < .56f) return shade(swatches[0], u);
    if (v >= .6f && v < .87f) {
        const auto period = 1u << int(u * 5);
        const auto n = v < .69f ? x : v < .78f ? y : (x ^ y);
        return swatches[(n / period) & 1 ? 0 : 7];
    }
    // Five-bit rows of "DLSS5IT" at the top and bottom of the chart.
    constexpr uint8_t glyphs[][7] = {
        {30,17,17,17,17,17,30}, {16,16,16,16,16,16,31},
        {15,16,16,14,1,1,30}, {15,16,16,14,1,1,30},
        {31,16,16,30,1,1,30}, {31,4,4,4,4,4,31}, {31,4,4,4,4,4,4}
    };
    const float col = (u - .25f) * 82, row = (v - (v < .5f ? .025f : .905f)) * 100;
    if (col >= 0 && col < 41 && row >= 0 && row < 7 && int(col) % 6 < 5) {
        if (glyphs[int(col) / 6][int(row)] & (16 >> (int(col) % 6))) return swatches[0];
    }
    return {20, 27, 38};
}

Color mountainLake(float u, float v, float aspect) {
    Color c = mix({51,75,136}, {255,147,122}, v * 3);
    c = mix(c, {255,222,155}, (v - .29f) * 5);
    const float cloud = clouds(8 * u, 20 * v) + .4f * clouds(34 * u, 140 * v);
    c = mix(c, {255,192,162}, (cloud - .8f) * 1.6f);
    const float sun = std::hypot((u - .66f) * aspect, v - .36f);
    c = mix(c, {255,251,204}, (.071f - sun) * 600);

    // Silhouettes with wind-blown snow and broken sunlit rock faces.
    const float ridge = .28f + .44f * std::abs(u - .29f) + .047f * std::sin(u * 34)
                        + .066f * clouds(u * 35, 7) + .019f * clouds(u * 150, 6);
    if (v > ridge) {
        const float rock = clouds(39 * u - 21 * v, 15 * v) + .28f * clouds(210 * u, 130 * v);
        c = mix({74,70,113}, {240,147,123}, rock - .24f);
        c = mix(c, {255,220,178}, (ridge - v + .115f * rock) * 32);
    }
    const float hill = .43f + .16f * std::sin(3.9f * u) + .055f * clouds(u * 10, 87);
    if (v > hill) c = mix({48,59,101}, {105,80,116}, clouds(u * 80, 46 * v));
    const float bank = .55f + .16f * std::sin(3.14f * u) + .04f * clouds(u * 15, 91);
    const int tree = int(u * 126);
    const float crown = 1.f - std::abs(fract(u * 126) * 2 - 1);
    if (v > bank - crown * (.03f + .082f * noise(tree, 5))) {
        c = mix({14,31,53}, {32,62,80}, noise(tree, 8));
    }
    return c;
}

Color canal(float u, float v) {
    Color c = mix({27,69,123}, {250,165,127}, v * 1.65f);
    c = mix(c, {255,218,162}, (clouds(u * 9, v * 32) - .65f) * .75f);
    if (v < .24f && noise(int(u * 800), int(v * 500)) > .998f) c = {251,238,197};
    constexpr Color plaster[] = {{151,64,55}, {211,135,90}, {66,110,126}, {190,169,131}, {94,71,87}};
    const int house = int(u * 11);
    const float x = fract(u * 11), edge = std::abs(x - .5f);
    const float roof = .28f + .16f * noise(house, 2);
    const float floor = (v - roof) * 13;
    if (x > .71f && x < .82f && v > roof - .088f) c = {49,46,57};
    if (v > roof - .093f + .18f * edge) c = {33,41,61};
    if (v > roof - .076f + .18f * edge && edge < .48f) {
        c = shade(plaster[house % 5], .91f + .15f * noise(int(x * 13), int(v * 260)));
        if (fract(floor) > .94f) c = shade(c, .72f);
        const float paneX = std::abs(fract(x * 3) - .5f);
        const float paneY = std::abs(fract(floor) - .5f);
        if (floor > 0 && paneX < .31f && paneY < .35f) {
            const bool lit = noise(int(u * 33), int(floor)) > .43f;
            c = lit ? Color{255,192,94} : Color{26,47,70};
            if (paneX < .03f || paneY < .03f) c = shade(c, .33f);
            if (paneX > .255f || paneY > .30f) c = {223,183,133};
        }
    }
    if (v > .67f) c = v < .679f ? Color{222,145,102} : Color{26,37,51};
    return c;
}

} // namespace

Image makeScene(uint32_t width, uint32_t height, unsigned index) {
    if (index > 2) throw std::invalid_argument("Unknown scene index");
    Image out{width, height, std::vector<uint8_t>(imageBytes(width, height))};
    const float aspect = float(width) / float(height);
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            float u = (float(x) + .5f) / float(width), v = (float(y) + .5f) / float(height);
            constexpr float shore = .72f;
            const float depth = v - shore;
            const bool water = index != 0 && depth > 0;
            const float ripple = water ? clouds(u * 24, v * 450) - .5f : 0;
            if (water) {
                u = std::clamp(u + ripple * depth * .2f, 0.f, .99999f);
                v = shore - depth * 1.6f + ripple * .07f;
            }
            Color c = index == 0 ? chart(u, v, x, y)
                                 : index == 1 ? mountainLake(u, v, aspect) : canal(u, v);
            if (water) {
                c = mix(c, {29,65,84}, .35f - ripple * .65f);
                if (index == 1) {
                    c = mix(c, {255,207,147}, ripple * 2.8f - 10 * std::abs(u - .66f));
                }
            }
            auto pixel = out.rgba.data() + (y * width + x) * 4;
            const auto byte = [](float n) { return static_cast<uint8_t>(std::clamp(n, 0.f, 255.f) + .5f); };
            pixel[0] = byte(c.r);
            pixel[1] = byte(c.g);
            pixel[2] = byte(c.b);
            pixel[3] = 255;
        }
    }
    return out;
}

} // namespace lens
