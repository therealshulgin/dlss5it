#pragma once
#include "blend.hpp"
#include <filesystem>
#include <memory>

namespace lens {
class TextureFg {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    TextureFg(Gpu&,const std::filesystem::path& plugins,const std::filesystem::path& cache,unsigned limit);
    ~TextureFg();
    unsigned maximum() const;
    unsigned reportedExtraLimit() const;
    static constexpr unsigned minimumDimension=100; // Conservative floor from the bundled SL runtime.
    void configure(unsigned w,unsigned h,unsigned rw,unsigned rh);
    ID3D12Resource* interpolate(ID3D12Resource* color,ID3D12Resource* vectors,ID3D12Resource* depth,
                               unsigned factor,unsigned index,bool reset,Gpu* context=nullptr,
                               ID3D12GraphicsCommandList** deferred=nullptr,
                               std::span<const HudRegion> regions={},ID3D12Resource* autoHud=nullptr);
    bool matches(unsigned w,unsigned h,unsigned rw,unsigned rh) const;
    bool configured() const;
    void clear();
};
}
