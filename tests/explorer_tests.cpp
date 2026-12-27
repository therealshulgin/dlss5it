#include "explorer.hpp"

#include <roapi.h>
#include <algorithm>
#include <format>
#include <fstream>
#include <iostream>
#include <limits>

namespace {
using namespace lens;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void reject(auto operation) {
    try { operation(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error("Expected explorer validation failure");
}

Image solid(unsigned w, unsigned h, uint8_t red) {
    Image out{w,h,std::vector<uint8_t>(size_t(w)*h*4,255)};
    for (size_t i = 0; i < out.rgba.size(); i += 4) out.rgba[i] = red;
    return out;
}

void testDrift() {
    check(validStages(defaultStages) && validStages({2,4,6,8,10}), "Valid passes refused");
    check(!validStages({0,2,3,4,5}) && !validStages({1,3,3,4,5})
          && !validStages({1,3,2,4,5}) && !validStages({1,3,7,10,101}), "Invalid passes accepted");
    auto a = solid(64,64,5), b = a;
    a.rgba[0] = 4;
    a.rgba[1] = 210;
    b.rgba[2] = 239;
    b.rgba[3] = 0;
    const auto d = driftMap(a,b,1.5f);
    constexpr uint8_t expected[] = {2,68,24,255,0,0,0,255};
    check(std::equal(std::begin(expected), std::end(expected), d.rgba.begin()), "Incorrect RGB drift");
    check(d == driftMap(b,a,1.5f) && driftMap(a,b,16).rgba[2] == 255, "Asymmetric or wrapping drift");
    for (float gain : {0.f, .99f, 16.1f, std::numeric_limits<float>::quiet_NaN()})
        reject([&] { driftMap(a,b,gain); });
    reject([&] { driftMap(a,solid(65,64,0),1); });
    b.rgba.pop_back();
    reject([&] { driftMap(a,b,1); });
}

void testGallery() {
    const auto dir = fs::temp_directory_path() /
        std::format(L"dlss5it-explorer-{}-{}", GetCurrentProcessId(), GetTickCount64());
    check(fs::create_directory(dir), "Cannot create explorer test directory");
    const auto png = dir / L"étude 01.PNG", json = dir / L"étude 01.PNG.json",
               input = dir / L"étude 01.PNG.input.png";
    Gallery gallery{};
    Recipe r;
    r.stages = {2,4,9,15,100};
    r.model.intensity = 10;
    r.model.tone = .31234567f;
    r.model.structure = 0;
    r.model.style = 2;
    r.model.mask = 0;
    r.temporal = true;
    r.feedback = .75f;
    reject([&] { exportGallery(png, gallery, r); });
    for (unsigned i = 0; i < gallery.size(); ++i) {
        auto image = std::make_shared<Image>(solid(2048,256,uint8_t(i*32)));
        image->rgba[3] = 80;
        gallery[i] = image;
    }
    auto invalid = gallery;
    invalid[3].reset();
    reject([&] { exportGallery(png, invalid, r); });
    invalid[3] = std::make_shared<Image>(solid(64,64,0));
    reject([&] { exportGallery(png, invalid, r); });
    auto bad = r;
    bad.model.structure = std::numeric_limits<float>::infinity();
    reject([&] { exportGallery(png, gallery, bad); });
    check(fs::is_empty(dir), "Invalid export left partial files");

    exportGallery(png, gallery, r);
    const auto sheet = loadPng(png);
    check(sheet.width == 3152 && sheet.height == 456, "Unexpected 3x2 sheet size");
    for (unsigned i = 0; i < gallery.size(); ++i) {
        const unsigned x = 20 + i % 3 * 1044, y = 64 + i / 3 * 196;
        const auto red = [&](unsigned dx, unsigned dy) {
            return sheet.rgba[((y+dy)*sheet.width + x+dx)*4];
        };
        check(red(512,112) == i*32 && red(1023,175) == i*32 && red(512,176) == 11,
              "Incorrect aspect ratio, order or colors");
        check(red(0,12) != 11 && red(26,14) == 235, "Missing pass label");
        if (i == 1) {
            // First digit is a 2 (custom pass), not a 1 (default).
            check(red(113,14) == 235 && red(110,32) == 235, "Wrong custom pass label");
        }
    }
    const auto replay = loadGallery(json);
    check(replay.original == *gallery[0], "Replay source lost resolution, RGB or alpha");
    const auto& q = replay.recipe;
    check(q.stages == r.stages && q.feedback == r.feedback && q.temporal == r.temporal
        && q.model.intensity == r.model.intensity && q.model.tone == r.model.tone
        && q.model.structure == r.model.structure && q.model.style == r.model.style
        && q.model.mask == r.model.mask, "Replay settings changed");

    reject([&] { loadGallery(png); });
    std::string original;
    {
        std::ifstream stream(json, std::ios::binary);
        original.assign(std::istreambuf_iterator<char>(stream), {});
    }
    const auto write = [&](const std::string& data) { std::ofstream(json, std::ios::binary) << data; };
    const auto corrupt = [&](std::string_view token, std::string_view replacement) {
        auto text = original;
        text.replace(text.find(token), token.size(), replacement);
        write(text);
        reject([&] { loadGallery(json); });
    };
    corrupt("EXPLORER-1", "EXPLORER-2");
    corrupt("2048", "2047");
    corrupt("256", "8193");
    corrupt("256", "63");
    corrupt("2, 4", "4, 4");
    corrupt("2, 4", "2.5, 4");
    corrupt("2, 4", "2");
    corrupt("100]", "101]");
    corrupt("true", "1");
    corrupt("0.75", "1.01");
    corrupt("\"mask\": 0", "\"mask\": 2");
    corrupt("\"style\": 2", "\"style\": -1");
    corrupt("\"intensity\": 10", "\"intensity\": 10.1");
    corrupt("{", "{\"source\":\"../outside.png\",");
    write("{");
    reject([&] { loadGallery(json); });
    write(original + std::string(4096, ' '));
    reject([&] { loadGallery(json); });
    write(original);

    // Each of the three files alone must prevent an export.
    fs::remove(json);
    fs::remove(input);
    reject([&] { exportGallery(png, gallery, r); });
    check(loadPng(png) == sheet && !fs::exists(json) && !fs::exists(input), "Sheet overwritten");
    fs::remove(png);
    savePng(solid(64,64,80), input);
    reject([&] { exportGallery(png, gallery, r); });
    check(loadPng(input).width == 64 && !fs::exists(json) && !fs::exists(png), "Source overwritten");
    write(original);
    reject([&] { loadGallery(json); });
    fs::remove(input);
    reject([&] { loadGallery(json); });
    reject([&] { exportGallery(png, gallery, r); });
    check(fs::file_size(json) == original.size() && !fs::exists(input) && !fs::exists(png), "JSON overwritten");
    fs::remove(json);
    check(fs::remove(dir), "Export left staging files");
}
} // namespace

int main() {
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return 1;
    int result = 0;
    try {
        testDrift();
        testGallery();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        result = 1;
    }
    RoUninitialize();
    return result;
}
