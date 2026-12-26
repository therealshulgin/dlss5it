#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace lens {

// Top-down, tightly packed RGBA8 with straight alpha. The caller initializes COM.
struct Image {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba;

    bool operator==(const Image&) const = default;
};

Image loadPng(const std::filesystem::path& path);
void savePng(const Image& image, const std::filesystem::path& path);

// 0 = test chart, 1 = mountain lake, 2 = canal houses.
Image makeScene(uint32_t width, uint32_t height, unsigned index);

} // namespace lens
