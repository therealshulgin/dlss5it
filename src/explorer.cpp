#include "explorer.hpp"

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <stdexcept>

namespace lens {
bool validStages(const Stages& stages) noexcept {
    return stages.front() >= 1 && stages.back() <= 100
        && std::adjacent_find(stages.begin(), stages.end(), std::greater_equal<>{}) == stages.end();
}

namespace {
void require(bool ok) {
    if (!ok) throw std::invalid_argument("Invalid explorer recipe or source image.");
}

void checkSize(unsigned w, unsigned h) {
    require(w >= 64 && h >= 64 && w <= 8192 && h <= 8192 && uint64_t(w) * h <= 16777216);
}

void checkImage(const Image& image, unsigned w, unsigned h) {
    require(image.width == w && image.height == h && image.rgba.size() == size_t(w) * h * 4);
}

void checkRecipe(const Recipe& r) {
    const auto& m = r.model;
    const auto valid = [](float x) { return x >= 0.f && x <= 10.f; };
    require(validStages(r.stages) && valid(m.intensity) && valid(m.tone) && valid(m.structure)
            && m.style >= 0 && m.style <= 2 && m.mask >= 0 && m.mask <= 1
            && r.feedback >= 0.f && r.feedback <= 1.f);
}

using Color = std::array<uint8_t, 4>;
constexpr Color background{11,14,16,255}, pink{249,153,246,255}, cyan{166,235,255,255},
                lilac{156,153,255,255}, ink{235,239,247,255}, muted{151,160,182,255};

void rectangle(Image& out, unsigned x, unsigned y, unsigned w, unsigned h, Color color) {
    for (unsigned row = 0; row < h; ++row) {
        auto* pixel = out.rgba.data() + ((row + y) * out.width + x) * 4;
        for (unsigned col = 0; col < w; ++col) pixel = std::copy(color.begin(), color.end(), pixel);
    }
}

// Small, fixed bitmap alphabet. Labels are crisp at every Windows DPI setting.
void label(Image& out, unsigned x, unsigned y, std::string_view text, Color color, unsigned scale) {
    constexpr std::string_view alphabet = "0123456789ACDEILOPRSTUX";
    static constexpr uint8_t rows[][7] = {
        {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31},
        {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
        {6,8,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14},
        {14,17,17,15,1,2,12}, {14,17,17,31,17,17,17}, {15,16,16,16,16,16,15},
        {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {14,4,4,4,4,4,14},
        {16,16,16,16,16,16,31}, {14,17,17,17,17,17,14}, {30,17,17,30,16,16,16},
        {30,17,17,30,20,18,17}, {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4},
        {17,17,17,17,17,17,14}, {17,17,10,4,10,17,17}
    };
    static_assert(std::size(rows) == alphabet.size());
    for (char c : text) {
        const auto i = alphabet.find(c);
        if (i != alphabet.npos) {
            for (unsigned j = 0; j < 7; ++j)
                for (unsigned k = 0; k < 5; ++k)
                    if (rows[i][j] & (16 >> k))
                        rectangle(out, x + k * scale, y + j * scale, scale, scale, color);
        }
        x += 6 * scale;
    }
}

// Average each source footprint over the sheet background, preserving the
// original straight-alpha pixels only in the full-size replay PNG.
void thumbnail(Image& out, const Image& src, unsigned x, unsigned y, unsigned w, unsigned h) {
    for (unsigned j = 0; j < h; ++j) {
        const unsigned top = j * src.height / h, bottom = (j + 1) * src.height / h;
        for (unsigned i = 0; i < w; ++i) {
            const unsigned left = i * src.width / w, right = (i + 1) * src.width / w;
            unsigned sum[3]{}, alpha = 0;
            for (unsigned sy = top; sy < bottom; ++sy) {
                const auto* pixel = src.rgba.data() + (sy * src.width + left) * 4;
                for (unsigned sx = left; sx < right; ++sx, pixel += 4) {
                    for (int c = 0; c < 3; ++c) sum[c] += pixel[c] * pixel[3];
                    alpha += pixel[3];
                }
            }
            const unsigned total = (right - left) * (bottom - top) * 255;
            auto* dst = out.rgba.data() + ((y + j) * out.width + x + i) * 4;
            for (int c = 0; c < 3; ++c)
                dst[c] = uint8_t((sum[c] + (total - alpha) * background[c] + total / 2) / total);
        }
    }
}

Image sheet(const Gallery& gallery, const Stages& stages) {
    const unsigned w = gallery[0]->width, h = gallery[0]->height;
    const double ratio = std::min({1., 1024. / w, 720. / h});
    const unsigned tw = unsigned(std::lround(w * ratio)), th = unsigned(std::lround(h * ratio));
    const unsigned cw = std::max(tw, 264u), ch = std::max(th, 96u);
    constexpr unsigned pad = 20, header = 64, caption = 48;
    Image out{3 * cw + 4 * pad, header + 2 * (caption + ch + pad), {}};
    out.rgba.resize(size_t(out.width) * out.height * 4);
    rectangle(out, 0, 0, out.width, out.height, background);
    label(out, pad, 18, "DLSS5IT", pink, 4);
    const auto size = std::format("{} X {}", w, h);
    label(out, out.width - pad - unsigned(size.size()) * 12, 25, size, muted, 2);
    for (unsigned x = pad; x + 5 < out.width - pad; x += 10)
        rectangle(out, x, header - 4, 5, 1, muted);
    for (unsigned i = 0; i < gallery.size(); ++i) {
        const unsigned x = pad + i % 3 * (cw + pad);
        const unsigned y = header + i / 3 * (ch + caption + pad);
        const auto color = i == 0 ? cyan : i == stages.size() ? pink : lilac;
        rectangle(out, x, y + 12, 8, 24, color);
        label(out, x + 20, y + 14, i ? std::format("PASS {}", stages[i-1]) : "SOURCE", ink, 3);
        thumbnail(out, *gallery[i], x + (cw - tw) / 2, y + caption + (ch - th) / 2, tw, th);
    }
    return out;
}

std::string encode(const Recipe& recipe, unsigned w, unsigned h) {
    const auto& s = recipe.stages;
    const auto& m = recipe.model;
    return std::format(
        "{{\n  \"format\": \"DLSS5IT-EXPLORER-1\",\n  \"width\": {}, \"height\": {},\n"
        "  \"passes\": [{}, {}, {}, {}, {}],\n  \"feedback\": {}, \"temporal\": {},\n"
        "  \"intensity\": {}, \"tone\": {}, \"structure\": {},\n"
        "  \"style\": {}, \"mask\": {}\n}}\n",
        w, h, s[0], s[1], s[2], s[3], s[4], recipe.feedback, recipe.temporal,
        m.intensity, m.tone, m.structure, m.style, m.mask);
}

Recipe decode(const fs::path& path, unsigned& w, unsigned& h) try {
    std::ifstream input(path, std::ios::binary);
    char bytes[4097];
    input.read(bytes, sizeof(bytes));
    require(input.eof() && !input.bad() && input.gcount() > 0);
    const auto text = winrt::to_hstring(std::string_view(bytes, size_t(input.gcount())));
    const auto data = winrt::Windows::Data::Json::JsonObject::Parse(text);
    require(data.Size() == 11 && data.GetNamedString(L"format") == L"DLSS5IT-EXPLORER-1");
    const auto integer = [](double x) {
        require(x >= 0 && x <= 8192 && std::trunc(x) == x);
        return int(x);
    };
    const auto scalar = [](double x, double high) {
        require(x >= 0 && x <= high);
        return float(x);
    };
    w = unsigned(integer(data.GetNamedNumber(L"width")));
    h = unsigned(integer(data.GetNamedNumber(L"height")));
    checkSize(w, h);
    Recipe r;
    const auto passes = data.GetNamedArray(L"passes");
    require(passes.Size() == r.stages.size());
    for (unsigned i = 0; i < r.stages.size(); ++i) r.stages[i] = integer(passes.GetNumberAt(i));
    r.feedback = scalar(data.GetNamedNumber(L"feedback"), 1);
    r.temporal = data.GetNamedBoolean(L"temporal");
    r.model.intensity = scalar(data.GetNamedNumber(L"intensity"), 10);
    r.model.tone = scalar(data.GetNamedNumber(L"tone"), 10);
    r.model.structure = scalar(data.GetNamedNumber(L"structure"), 10);
    r.model.style = integer(data.GetNamedNumber(L"style"));
    r.model.mask = integer(data.GetNamedNumber(L"mask"));
    checkRecipe(r);
    return r;
} catch (const winrt::hresult_error&) {
    throw std::invalid_argument("Invalid explorer JSON.");
}

// Bound the decoder allocation before WIC reads the full image.
Image readSource(const fs::path& path, unsigned w, unsigned h) {
    require(!(GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT));
    std::ifstream input(path, std::ios::binary);
    uint8_t header[24]{};
    input.read(reinterpret_cast<char*>(header), sizeof(header));
    constexpr uint8_t signature[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82};
    require(input && std::equal(std::begin(signature), std::end(signature), header));
    auto dimension = [&](unsigned i) {
        return unsigned(header[i]) << 24 | unsigned(header[i+1]) << 16
             | unsigned(header[i+2]) << 8 | header[i+3];
    };
    require(dimension(16) == w && dimension(20) == h);
    auto image = loadPng(path);
    checkImage(image, w, h);
    return image;
}
} // namespace

Image driftMap(const Image& a, const Image& b, float gain) {
    checkSize(a.width, a.height);
    checkImage(a, a.width, a.height);
    checkImage(b, a.width, a.height);
    require(gain >= 1.f && gain <= 16.f);
    std::array<uint8_t,256> lut{};
    for (unsigned d = 0; d < lut.size(); ++d)
        lut[d] = uint8_t(std::min(255L, std::lround(float(d) * gain)));
    Image out{a.width, a.height, std::vector<uint8_t>(a.rgba.size(), 255)};
    for (size_t i = 0; i < a.rgba.size(); i += 4)
        for (size_t c = i; c < i + 3; ++c)
            out.rgba[c] = lut[std::abs(a.rgba[c] - b.rgba[c])];
    return out;
}

void exportGallery(const fs::path& png, const Gallery& gallery, const Recipe& recipe) {
    checkRecipe(recipe);
    require(!_wcsicmp(png.extension().c_str(), L".png") && gallery[0]);
    const unsigned w = gallery[0]->width, h = gallery[0]->height;
    checkSize(w, h);
    for (const auto& frame : gallery) {
        require(frame != nullptr);
        checkImage(*frame, w, h);
    }

    const std::array<fs::path,3> files{png, fs::path(png) += L".input.png", fs::path(png) += L".json"};
    for (const auto& file : files)
        if (fs::exists(file)) throw std::runtime_error("Explorer files already exist. Choose a new name.");

    // Keep incomplete encodes private. MoveFileW never replaces a conflicting
    // file, even if it appeared after the initial check. Publish JSON last.
    const auto temp = png.parent_path() / std::format(L".dlss5it-{}-{}", GetCurrentProcessId(), GetTickCount64());
    const std::array<fs::path,3> staged{temp / "sheet.png", temp / "input.png", temp / "recipe.json"};
    if (!fs::create_directory(temp)) throw std::runtime_error("Could not stage explorer export.");
    size_t published = 0;
    std::error_code ec;
    try {
        savePng(sheet(gallery, recipe.stages), staged[0]);
        savePng(*gallery[0], staged[1]);
        std::ofstream json;
        json.exceptions(std::ios::failbit | std::ios::badbit);
        json.open(staged[2], std::ios::binary);
        json << encode(recipe, w, h);
        json.close();
        for (; published < files.size(); ++published)
            if (!MoveFileW(staged[published].c_str(), files[published].c_str()))
                throw std::runtime_error("Could not save explorer files. Choose a new name.");
    } catch (...) {
        for (size_t i = 0; i < published; ++i) fs::remove(files[i], ec);
        for (const auto& file : staged) fs::remove(file, ec);
        fs::remove(temp, ec);
        throw;
    }
    fs::remove(temp, ec);
}

Replay loadGallery(const fs::path& json) {
    require(!_wcsicmp(json.extension().c_str(), L".json"));
    auto source = json;
    source.replace_extension();
    require(!_wcsicmp(source.extension().c_str(), L".png"));
    source += L".input.png";
    unsigned w, h;
    auto recipe = decode(json, w, h);
    return {readSource(source, w, h), recipe};
}
} // namespace lens
