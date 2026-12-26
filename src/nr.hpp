#pragma once
#include "frames.hpp"
#include "model_file.hpp"
#include <iosfwd>
namespace lens {
#ifdef LENS_NR_HOST
__declspec(dllexport)
#else
__declspec(dllimport)
#endif
void runModel(Gpu&, const ModelFile&, const std::filesystem::path& output,
              ID3D12Resource* source, const Frame& control, std::ostream& log);
}
