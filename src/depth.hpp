#pragma once
#include "gpu.hpp"
#include <memory>

namespace lens {
// A deliberately weak monocular prior, not metric geometry. A separate
// instance belongs to each GPU worker. No allocation until the first call.
class DepthEstimator {
public:
    explicit DepthEstimator(Gpu&);
    ~DepthEstimator();

    // Sample a raw SDR capture once per evaluated image, before feedback.
    // Returns a borrowed R32_FLOAT inverted-depth texture in COMMON. The
    // next call may reuse it. All submitted work is complete on return.
    ID3D12Resource* estimate(ID3D12Resource* source,unsigned width,unsigned height);
    // Live binds the prepared texture to NGX and fills it at the start of
    // the same command list. Keep the source alive until that list retires.
    ID3D12Resource* prepare(ID3D12Resource* source,unsigned width,unsigned height);
    void record(ID3D12GraphicsCommandList* list,ID3D12Resource* source,ID3D12Resource* map);
    void clear();
private:
    struct Impl;
    Gpu& gpu_;
    std::unique_ptr<Impl> impl_;
};
} // namespace lens
