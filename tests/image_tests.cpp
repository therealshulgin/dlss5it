#include "image.hpp"

#include <windows.h>
#include <objbase.h>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

namespace fs = std::filesystem;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void requireFailure(auto operation) {
    try {
        operation();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error("Expected failure");
}

void testImages() {
    using namespace lens;
    requireFailure([] { makeScene(0, 20, 1); });
    requireFailure([] { makeScene(16385, 20, 2); });
    requireFailure([] { makeScene(10, 10, 3); });

    const auto directory = fs::temp_directory_path() /
        (L"dlss5it-png-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    require(fs::create_directory(directory), "Cannot create unique test directory");
    const auto file = directory / L"t\u00e9moin 01.png";
    requireFailure([&] { loadPng(file); });
    requireFailure([&] { savePng(Image{1, 1, {1, 2, 3}}, file); });
    require(!fs::exists(file), "Malformed image created an output file");

    Image previous;
    for (unsigned index = 0; index < 3; ++index) {
        const auto image = makeScene(257, 131, index);
        require(image == makeScene(257, 131, index), "Non-reproducible scene");
        require(image != previous, "Duplicate scenes");
        require(image.rgba.size() == 257 * 131 * 4, "Unexpected buffer size");
        require(image.width == 257 && image.height == 131, "Unexpected dimensions");
        if (index == 0) {
            const auto corner = [&](uint32_t x, uint32_t y) {
                const auto p = image.rgba.data() + (y * image.width + x) * 4;
                return std::array<int, 4>{p[0], p[1], p[2], p[3]};
            };
            require(corner(0, 0) == std::array{255,0,0,255} &&
                    corner(256, 0) == std::array{0,255,0,255} &&
                    corner(0, 130) == std::array{0,0,255,255} &&
                    corner(256, 130) == std::array{255,255,0,255}, "Wrong chart orientation or channels");
        }
        savePng(image, file);
        requireFailure([&] { savePng(Image{1, 1, {7, 8, 9, 10}}, file); });
        require(image == loadPng(file), "PNG round-trip changed pixels or overwrite succeeded");
        fs::remove(file);
        previous = image;
    }

    const Image alpha{3, 1, {30, 40, 50, 0, 16, 200, 125, 3, 87, 24, 55, 180}};
    savePng(alpha, file);
    require(loadPng(file) == alpha, "PNG round-trip did not preserve straight alpha");
    fs::remove(file);
    std::ofstream(file, std::ios::binary) << "Not a PNG";
    requireFailure([&] { loadPng(file); });
    fs::remove(file);
    fs::remove(directory);
}

} // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        std::cerr << "Could not initialize COM\n";
        return 1;
    }
    int status = 0;
    try {
        testImages();
        std::cout << "PNG and procedural scenes passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        status = 1;
    }
    CoUninitialize();
    return status;
}
