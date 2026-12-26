#pragma once
#include "frames.hpp"
#include "model_file.hpp"
#include <iosfwd>
namespace lens {
struct Experiment {
    unsigned passes = 0; // 0 selects the one-pass repeatability test
    int series = 0;      // 0 selects all four series
    float intensity = 1, tone = 1, structure = 1;
    int style = 0, mask = 1;
};
#ifdef LENS_NR_HOST
__declspec(dllexport)
#else
__declspec(dllimport)
#endif
void runModel(Gpu&, const ModelFile&, const std::filesystem::path& output,
              ID3D12Resource* source, const Frame& control, std::ostream& log, const Experiment&);
}
