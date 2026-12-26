#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lens {

using Texture = Microsoft::WRL::ComPtr<ID3D12Resource>;

// Synchronous D3D12 context, owned by a single thread (the worker for the UI).
class Gpu {
public:
    explicit Gpu(bool debug);
    Gpu(const Gpu&) = delete;
    Gpu& operator=(const Gpu&) = delete;

    ID3D12Device* device() const { return device_.Get(); }
    ID3D12CommandQueue* queue() const { return queue_.Get(); }
    ID3D12GraphicsCommandList* begin();
    double finish(); // Submit, wait and return GPU milliseconds.
    double elapsedMs() const { return elapsedMs_; }
    void discard() noexcept;

    // Textures have one mip and start in COMMON. Transfers use tightly packed
    // rows, run outside begin()/finish(), and leave the texture in COMMON.
    Texture make(uint32_t w, uint32_t h, DXGI_FORMAT fmt, bool uav = false);
    void upload(ID3D12Resource* texture, std::span<const uint8_t> data);
    std::vector<uint8_t> read(ID3D12Resource* texture);

    uint64_t memoryUsed() const;
    uint64_t memoryBudget() const;
    std::string info() const;

private:
    DXGI_QUERY_VIDEO_MEMORY_INFO memory() const;

    Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter_;
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator_;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> timestamps_;
    Microsoft::WRL::ComPtr<ID3D12Resource> ticks_;
    uint64_t frequency_ = 0;
    uint64_t serial_ = 0;
    double elapsedMs_ = 0;
    bool recording_ = false;
    bool debug_ = false;
};

void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* texture,
                D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after);

} // namespace lens
