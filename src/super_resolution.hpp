#pragma once
#include "gpu.hpp"
#include <filesystem>
#include <memory>

namespace lens {
// Optional DLSS Super Resolution on the display queue. All textures enter
// and leave in COMMON. The caller must finish any pending commands first.
class SuperResolution {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    SuperResolution(Gpu&,const std::filesystem::path& plugins,const std::filesystem::path& cache);
    ~SuperResolution();
    // Returns false if the requested dimensions do not support upscaling.
    bool configure(unsigned iw,unsigned ih,unsigned ow,unsigned oh);
    // FP16 SDR in and out, RG16F current-to-previous offsets in input pixels,
    // inverted R32F depth. Missing vectors force a temporal reset.
    // The returned texture is borrowed until reconfiguration or clear().
    ID3D12Resource* evaluate(ID3D12Resource* color,ID3D12Resource* vectors,
                             ID3D12Resource* depth,bool reset,float elapsedMs);
    void clear();
};
} // namespace lens
