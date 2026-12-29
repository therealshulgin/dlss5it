#include "gpu.hpp"
#include "adapter_selection.hpp"

#include <d3d12sdklayers.h>

#include <chrono>
#include <cstring>
#include <format>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace lens {
namespace {

using Microsoft::WRL::ComPtr;

void check(HRESULT hr, std::string_view action) {
    if (FAILED(hr)) {
        throw std::runtime_error(std::format("{} failed (HRESULT 0x{:08X})",
                                             action, static_cast<uint32_t>(hr)));
    }
}

ComPtr<IDXGIAdapter3> selectAdapter() {
    ComPtr<IDXGIFactory6> factory;
    check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "CreateDXGIFactory2");
    ComPtr<IDXGIAdapter3> fallback;
    for (UINT index = 0;; ++index) {
        ComPtr<IDXGIAdapter3> adapter;
        const HRESULT hr = factory->EnumAdapterByGpuPreference(
            index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter));
        if (hr == DXGI_ERROR_NOT_FOUND) {
            if (fallback) return fallback;
            throw std::runtime_error("DXGI could not find a GeForce RTX 30 Series or newer GPU.");
        }
        check(hr, "EnumAdapterByGpuPreference");
        DXGI_ADAPTER_DESC1 desc{};
        check(adapter->GetDesc1(&desc), "GetDesc1");
        const auto preference = adapterPreference(desc.VendorId, (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0,
                                                  desc.Description);
        if (preference == AdapterPreference::preferred) return adapter;
        if (preference == AdapterPreference::fallback && !fallback) fallback = adapter;
    }
}

ComPtr<ID3D12Resource> buffer(ID3D12Device* device, D3D12_HEAP_TYPE type, uint64_t bytes) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = type;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    const auto state = type == D3D12_HEAP_TYPE_UPLOAD
                         ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST;
    ComPtr<ID3D12Resource> result;
    check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                          IID_PPV_ARGS(&result)), "CreateCommittedResource(buffer)");
    return result;
}

// For an odd width the staging pitch can be larger than the packed image row.
struct Transfer {
    D3D12_TEXTURE_COPY_LOCATION image{};
    D3D12_TEXTURE_COPY_LOCATION staging{};
    UINT rows = 0;
    UINT64 rowBytes = 0;
    UINT64 bytes = 0;
    ComPtr<ID3D12Resource> storage;

    Transfer(ID3D12Device* device, ID3D12Resource* texture, D3D12_HEAP_TYPE type) {
        if (!texture) {
            throw std::invalid_argument("Null texture");
        }
        const auto desc = texture->GetDesc();
        D3D12_FEATURE_DATA_FORMAT_INFO format{desc.Format, 0};
        check(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_INFO, &format, sizeof(format)),
              "CheckFeatureSupport(format)");
        if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.DepthOrArraySize != 1
            || desc.MipLevels != 1 || desc.SampleDesc.Count != 1 || format.PlaneCount != 1) {
            throw std::invalid_argument("Transfer requires a single-plane 2D texture with one mip");
        }
        image.pResource = texture;
        image.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        staging.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &staging.PlacedFootprint, &rows, &rowBytes, &bytes);
        if (!rows || !rowBytes || bytes == UINT64_MAX) {
            throw std::runtime_error("Invalid D3D12 copy layout");
        }
        storage = buffer(device, type, bytes);
        staging.pResource = storage.Get();
    }
};

} // namespace

Gpu::Gpu(bool debug,const QueueDevice& onDevice,const BeforeDevice& beforeDevice) : debug_(debug) {
    if (debug) {
        ComPtr<ID3D12Debug> layer;
        check(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)),
              "D3D12GetDebugInterface (Windows Graphics Tools required)");
        layer->EnableDebugLayer();
    }
    adapter_ = selectAdapter();
    if (beforeDevice) {
        DXGI_ADAPTER_DESC1 selected{};
        check(adapter_->GetDesc1(&selected),"GetDesc1 (selected adapter)");
        beforeDevice(selected);
    }
    check(D3D12CreateDevice(adapter_.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_)),
          "D3D12CreateDevice");
    createQueue(onDevice ? onDevice(device_.Get()) : device_.Get());
}

Gpu::Gpu(const Gpu& owner, SeparateQueue)
    : adapter_(owner.adapter_), device_(owner.device_), debug_(owner.debug_) {
    createQueue(device_.Get());
}

void Gpu::createQueue(ID3D12Device* queueDevice) {
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    check(queueDevice->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue_)), "CreateCommandQueue");
    check(device_->CreateCommandAllocator(queueDesc.Type, IID_PPV_ARGS(&allocator_)),
          "CreateCommandAllocator");
    check(device_->CreateCommandList(0, queueDesc.Type, allocator_.Get(), nullptr,
                                     IID_PPV_ARGS(&list_)), "CreateCommandList");
    check(list_->Close(), "Close(initial list)");
    check(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "CreateFence");
    check(queue_->GetTimestampFrequency(&frequency_), "GetTimestampFrequency");
    if (!frequency_) {
        throw std::runtime_error("Invalid D3D12 timestamp frequency");
    }
    D3D12_QUERY_HEAP_DESC queries{};
    queries.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    queries.Count = 5; // Start, optional preparation end, optional range, end.
    check(device_->CreateQueryHeap(&queries, IID_PPV_ARGS(&timestamps_)), "CreateQueryHeap");
    ticks_ = buffer(device(), D3D12_HEAP_TYPE_READBACK, queries.Count * sizeof(uint64_t));
}

Gpu::~Gpu() { discard(); }

ID3D12GraphicsCommandList* Gpu::begin() {
    if (pending_) throw std::logic_error("A command list is still in flight");
    if (deferredFailure_) std::rethrow_exception(std::exchange(deferredFailure_, {}));
    if (queryCount_) {
        throw std::logic_error("A command list is already open");
    }
    check(allocator_->Reset(), "CommandAllocator::Reset");
    check(list_->Reset(allocator_.Get(), nullptr), "CommandList::Reset");
    list_->EndQuery(timestamps_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
    queryCount_ = 1;
    hasPreparation_ = false;
    return list_.Get();
}

void Gpu::endPreparation() {
    if (queryCount_!=1 || hasPreparation_) throw std::logic_error("Expected a single preparation prefix");
    list_->EndQuery(timestamps_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, queryCount_++);
    hasPreparation_=true;
}

void Gpu::beginTimedRange() {
    if (queryCount_ != 1+int(hasPreparation_)) throw std::logic_error("Expected an open list with no timed range");
    list_->EndQuery(timestamps_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, queryCount_++);
}

void Gpu::endTimedRange() {
    if (queryCount_ != 2+int(hasPreparation_)) throw std::logic_error("No timed range is open");
    list_->EndQuery(timestamps_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, queryCount_++);
}

Gpu::Submission::Submission(Gpu& owner, uint8_t end, Texture source, Texture destination) noexcept
    : owner_(&owner), end_(end), source_(std::move(source)), destination_(std::move(destination)) {
    owner.pending_ = this;
}

Gpu::Submission::~Submission() {
    if (owner_) owner_->discard();
}

bool Gpu::Submission::ready() const noexcept {
    return !owner_ || owner_->fence_->GetCompletedValue() >= owner_->serial_;
}

double Gpu::Submission::wait() {
    if (!owner_) throw std::logic_error("Submission already retired");
    return owner_->retire();
}

Gpu::Submission Gpu::submit(Texture source, Texture destination) {
    if (!queryCount_) {
        throw std::logic_error("No command list is open");
    }
    const auto end = queryCount_;
    list_->EndQuery(timestamps_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, end);
    list_->ResolveQueryData(timestamps_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, end + 1, ticks_.Get(), 0);
    queryCount_ = 0;
    check(list_->Close(), "CommandList::Close");
    ID3D12CommandList* work[] = {list_.Get()};
    queue_->ExecuteCommandLists(1, work);
    const auto hr = queue_->Signal(fence_.Get(), ++serial_);
    if (FAILED(hr)) {
        // Execute already owns borrowed resources. Get a marker behind this
        // batch before throwing, or end the local device if it cannot signal.
        while (SUCCEEDED(device_->GetDeviceRemovedReason())) {
            if (SUCCEEDED(queue_->Signal(fence_.Get(), serial_))) {
                waitFence();
                break;
            }
            ComPtr<ID3D12Device5> device5;
            if (SUCCEEDED(device_.As(&device5))) {
                device5->RemoveDevice();
                break;
            }
            Sleep(1);
        }
        check(hr, "CommandQueue::Signal");
    }
    return Submission(*this, end, std::move(source), std::move(destination));
}

HRESULT Gpu::waitFence() noexcept {
    if (fence_->GetCompletedValue() >= serial_) return S_OK;
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    // A null event requests a synchronous wait on this worker only.
    const auto hr = fence_->SetEventOnCompletion(serial_, nullptr);
    if (FAILED(hr)) {
        // A failed wait does not cancel the commands. Do not release their
        // resources before the fence advances or the device is lost.
        while (fence_->GetCompletedValue() < serial_ && SUCCEEDED(device_->GetDeviceRemovedReason()))
            Sleep(1);
    }
    waitMs_ += std::chrono::duration<double, std::milli>(Clock::now()-start).count();
    return hr;
}

double Gpu::retire() {
    const auto hr = waitFence();
    auto* token = std::exchange(pending_, nullptr);
    const UINT end = token->end_;
    token->owner_ = nullptr;
    token->source_.Reset();
    token->destination_.Reset();
    check(device_->GetDeviceRemovedReason(), "D3D12 device status");
    check(hr, "Fence::SetEventOnCompletion");

    uint64_t ticks[5]{};
    const D3D12_RANGE readRange{0, (end + 1) * sizeof(uint64_t)};
    const D3D12_RANGE noWrites{};
    void* mapped = nullptr;
    check(ticks_->Map(0, &readRange, &mapped), "Map(timestamps)");
    std::memcpy(ticks, mapped, readRange.End);
    ticks_->Unmap(0, &noWrites);
    const auto ms = [&](uint64_t delta) {
        return static_cast<double>(delta) * 1000.0 / static_cast<double>(frequency_);
    };
    const double total = ms(ticks[end] - ticks[0]);
    elapsedMs_ += total;
    if (hasPreparation_) preparationMs_+=ms(ticks[1]-ticks[0]);
    const UINT first=hasPreparation_ ? 2 : 1;
    return end==first ? total : ms(ticks[first+1]-ticks[first]);
}

double Gpu::finish() {
    return submit().wait();
}

void Gpu::discard() noexcept {
    if (pending_) {
        // Never replace an exception already unwinding the worker. Surface
        // a failed implicit wait on the next attempt to use this context.
        try { retire(); }
        catch (...) { deferredFailure_ = std::current_exception(); }
    }
    if (!queryCount_) return;
    list_->Close();
    queryCount_ = 0;
}

Texture Gpu::make(uint32_t w, uint32_t h, DXGI_FORMAT fmt, bool uav) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = w;
    desc.Height = h;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = fmt;
    desc.SampleDesc.Count = 1;
    desc.Flags = uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;
    Texture result;
    check(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                          D3D12_RESOURCE_STATE_COMMON, nullptr,
                                          IID_PPV_ARGS(&result)), "CreateCommittedResource(texture)");
    return result;
}

void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* texture,
                D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    if (before == after) {
        return;
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = texture;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    list->ResourceBarrier(1, &barrier);
}

void Gpu::upload(ID3D12Resource* texture, std::span<const uint8_t> data) {
    Transfer copy(device(), texture, D3D12_HEAP_TYPE_UPLOAD);
    if (data.size() != copy.rows * copy.rowBytes) {
        throw std::invalid_argument(std::format("Upload size mismatch: expected {}, got {}",
                                                copy.rows * copy.rowBytes, data.size()));
    }
    const D3D12_RANGE noReads{};
    void* mapped = nullptr;
    check(copy.storage->Map(0, &noReads, &mapped), "Map(upload)");
    const size_t pitch = copy.staging.PlacedFootprint.Footprint.RowPitch;
    for (size_t y = 0; y < copy.rows; ++y) {
        std::memcpy(static_cast<uint8_t*>(mapped) + y * pitch,
                    data.data() + y * copy.rowBytes, copy.rowBytes);
    }
    copy.storage->Unmap(0, nullptr);
    auto* cmd = begin();
    transition(cmd, texture, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    cmd->CopyTextureRegion(&copy.image, 0, 0, 0, &copy.staging, nullptr);
    transition(cmd, texture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
    finish();
}

std::vector<uint8_t> Gpu::read(ID3D12Resource* texture) {
    Transfer copy(device(), texture, D3D12_HEAP_TYPE_READBACK);
    auto* cmd = begin();
    transition(cmd, texture, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
    cmd->CopyTextureRegion(&copy.staging, 0, 0, 0, &copy.image, nullptr);
    transition(cmd, texture, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
    finish();

    std::vector<uint8_t> result(copy.rows * copy.rowBytes);
    const D3D12_RANGE readRange{0, copy.bytes};
    const D3D12_RANGE noWrites{};
    void* mapped = nullptr;
    check(copy.storage->Map(0, &readRange, &mapped), "Map(readback)");
    const size_t pitch = copy.staging.PlacedFootprint.Footprint.RowPitch;
    for (size_t y = 0; y < copy.rows; ++y) {
        std::memcpy(result.data() + y * copy.rowBytes,
                    static_cast<const uint8_t*>(mapped) + y * pitch, copy.rowBytes);
    }
    copy.storage->Unmap(0, &noWrites);
    return result;
}

DXGI_QUERY_VIDEO_MEMORY_INFO Gpu::memory() const {
    DXGI_QUERY_VIDEO_MEMORY_INFO stats{};
    check(adapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &stats),
          "QueryVideoMemoryInfo");
    return stats;
}

uint64_t Gpu::memoryUsed() const { return memory().CurrentUsage; }
uint64_t Gpu::memoryBudget() const { return memory().Budget; }

static std::string describeAdapter(IDXGIAdapter3* adapter) {
    DXGI_ADAPTER_DESC1 desc{};
    check(adapter->GetDesc1(&desc), "GetDesc1");
    char name[512]{};
    if (!WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), nullptr, nullptr)) {
        throw std::runtime_error("Unable to convert DXGI adapter name");
    }
    LARGE_INTEGER version{};
    std::string driver = "unavailable";
    if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &version))) {
        driver = std::format("{}.{}.{}.{}", HIWORD(version.HighPart), LOWORD(version.HighPart),
                             HIWORD(version.LowPart), LOWORD(version.LowPart));
    }
    return std::format("{} | PCI {:04X}:{:04X} | LUID {:08X}-{:08X} | driver {} | VRAM {} MiB",
                       name, desc.VendorId, desc.DeviceId, static_cast<UINT>(desc.AdapterLuid.HighPart),
                       desc.AdapterLuid.LowPart, driver, desc.DedicatedVideoMemory / (1024 * 1024));
}

std::string Gpu::adapterInfo() { return describeAdapter(selectAdapter().Get()); }

std::string Gpu::info() const {
    return std::format("{} | Direct queue {} Hz | debug {}",describeAdapter(adapter_.Get()),frequency_,debug_);
}

} // namespace lens
