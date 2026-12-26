#pragma once
#include "gpu.hpp"
#include <memory>

namespace lens {

// Output-only temporal resolve. Never substitute this history for the raw
// capture, the model's own history or the experimental feedback texture.
class Stabilizer {
    struct Impl;
    Gpu& gpu_;
    std::unique_ptr<Impl> impl_;
public:
    explicit Stabilizer(Gpu&);
    ~Stabilizer();
    // Call once per distinct, processed frame. Null motion seeds a new shot.
    // The returned texture is borrowed and valid until the next call or clear.
    ID3D12Resource* resolve(ID3D12Resource* raw, ID3D12Resource* result,
                            ID3D12Resource* vectors, float strength);
    ID3D12Resource* output() const;
    void clear();
};
} // namespace lens
