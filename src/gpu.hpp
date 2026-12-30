#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdint>
#include <exception>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace lens {

using Texture = Microsoft::WRL::ComPtr<ID3D12Resource>;

// Single-owner D3D12 context. One list can be in flight while the worker
// does CPU work, without queuing a second frame or resetting the allocator.
class Gpu {
public:
    // Optional presentation hook. The GPU and all render resources stay native.
    using QueueDevice = std::function<ID3D12Device*(ID3D12Device*)>;
    // Called synchronously on the actual rendering adapter before creating
    // the device. Never run this hook for a second queue on the same device.
    using BeforeDevice = std::function<void(const DXGI_ADAPTER_DESC1&)>;
    explicit Gpu(bool debug,const QueueDevice& onDevice={},const BeforeDevice& beforeDevice={});
    struct SeparateQueue {};
    Gpu(const Gpu& owner, SeparateQueue);
    ~Gpu();
    Gpu(const Gpu&) = delete;
    Gpu& operator=(const Gpu&) = delete;

    ID3D12Device* device() const { return device_.Get(); }
    ID3D12CommandQueue* queue() const { return queue_.Get(); }
    ID3D12GraphicsCommandList* begin();
    // Optional prefix from the start of this list, before the timed range.
    // The cumulative counter advances only when a list retires.
    void endPreparation();
    double preparationMs() const { return preparationMs_; }
    // Optionally measure one part of a submission. A range without an end
    // marker extends to finish(). The cumulative time always covers all work.
    void beginTimedRange();
    void endTimedRange();
    // Keep this token on the worker stack, inside the lifetime of every
    // resource referenced by the list. Dropping it waits even during unwind.
    // Extra references protect both endpoints of the final presentation copy.
    class Submission {
    public:
        Submission(const Submission&) = delete;
        Submission& operator=(const Submission&) = delete;
        ~Submission();
        bool ready() const noexcept;
        double wait(); // Retire exactly once and return the same range as finish().
    private:
        friend class Gpu;
        Submission(Gpu& owner, uint8_t end, Texture source, Texture destination) noexcept;
        Gpu* owner_;
        uint8_t end_;
        Texture source_, destination_;
    };
    [[nodiscard]] Submission submit(Texture source = {}, Texture destination = {});
    bool pending() const noexcept { return pending_ != nullptr; }
    // Covers only command lists submitted through this Gpu. A raw queue
    // client may still have outstanding reads outside this timeline.
    bool retired() const noexcept {
        return !queryCount_ && !pending_ && !deferredFailure_ && fence_->GetCompletedValue()==serial_;
    }
    double finish(); // Submit, wait and return range or whole-list GPU milliseconds.
    double elapsedMs() const { return elapsedMs_; }
    double waitMs() const { return waitMs_; } // CPU blocked on this context's fences.
    uint64_t submissions() const { return serial_; }
    // Cancel recording. Submitted commands cannot be canceled, so drain them.
    void discard() noexcept;

    // Textures have one mip and start in COMMON. Transfers use tightly packed
    // rows, run outside begin()/finish(), and leave the texture in COMMON.
    Texture make(uint32_t w, uint32_t h, DXGI_FORMAT fmt, bool uav = false);
    void upload(ID3D12Resource* texture, std::span<const uint8_t> data);
    std::vector<uint8_t> read(ID3D12Resource* texture);

    DXGI_QUERY_VIDEO_MEMORY_INFO memory() const;
    uint64_t memoryUsed() const;
    uint64_t memoryBudget() const;
    // Call after slInit when using the optional Streamline runtime.
    static std::string adapterInfo();
    std::string info() const;

private:
    void createQueue(ID3D12Device* queueDevice);
    HRESULT waitFence() noexcept;
    double retire();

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
    uint8_t queryCount_ = 0; // Zero outside begin()/finish().
    bool hasPreparation_ = false;
    bool debug_ = false;
    Submission* pending_ = nullptr;
    double waitMs_ = 0;
    std::exception_ptr deferredFailure_;
    double preparationMs_ = 0;
};

void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* texture,
                D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after);

} // namespace lens
