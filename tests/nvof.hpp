#pragma once
#include "gpu.hpp"
#include "image.hpp"
#include <memory>

namespace lens::test {

// Offline only. Deliberate host readback to test the field independently
// of D3D12 interop, synchronisation and frame scheduling in the studio.
class OpticalFlow {
public:
    OpticalFlow(Gpu& gpu, unsigned w, unsigned h);
    ~OpticalFlow();
    void estimate(const Image& current, const Image& previous, bool lockExact = false);
    ID3D12Resource* vectors() const;
private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace lens::test
