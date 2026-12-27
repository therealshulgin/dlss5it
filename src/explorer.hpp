#pragma once
#include "studio.hpp"

namespace lens {
struct Recipe {
    Stages stages = defaultStages;
    Experiment model{};
    float feedback = 1.f;
    bool temporal = false;
};

struct Replay {
    Image original;
    Recipe recipe;
};

bool validStages(const Stages&) noexcept;
// Absolute RGB8 differences per channel, amplified and clamped. Alpha is opaque.
Image driftMap(const Image& a, const Image& b, float gain);

// The worker initializes WinRT. Export creates name.png, name.png.input.png
// and name.png.json. Replay takes the JSON path and never follows paths in it.
void exportGallery(const std::filesystem::path& png, const Gallery&, const Recipe&);
Replay loadGallery(const std::filesystem::path& json);
} // namespace lens
