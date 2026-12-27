#pragma once

#include "game_bridge.hpp"
#include <reshade.hpp>
#include <d3d12.h>
#include <dxgi1_6.h>

namespace lens {

// The game and the D3D11 bridge use independent queues. The shared fence
// orders each D3D11 read after the game's copy. A second, local fence retires
// the read before the game can reuse the same texture.
class GameDx12 {
    using Runtime=reshade::api::effect_runtime;
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    struct Slot {
        Ptr<ID3D12Resource> destination;
        Ptr<ID3D11Texture2D> input;
        UINT64 done=0;
    };

    GameBridge bridge_;
    Slot slots_[2];
    Ptr<ID3D12Fence> copy_;
    Ptr<ID3D11Fence> ready_, consumed_;
    feed::detail::Handle drained_;
    UINT64 submitted_=0, returned_=0;
    UINT width_=0, height_=0;
    DXGI_FORMAT format_=DXGI_FORMAT_UNKNOWN;

    static DXGI_FORMAT unorm(DXGI_FORMAT format) {
        switch (format) {
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM;
        default: throw std::runtime_error("DLSS5IT requires an SDR RGBA8 or BGRA8 D3D12 swap chain.");
        }
    }

    static D3D12_RESOURCE_DESC describe(reshade::api::resource source) {
        using feed::detail::require;
        require(source.handle!=0,"Missing D3D12 game buffer");
        const auto d=reinterpret_cast<ID3D12Resource*>(source.handle)->GetDesc();
        require(d.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.Width<=8192 &&
                d.DepthOrArraySize==1 && d.MipLevels==1 &&
                d.SampleDesc.Count==1 && !d.SampleDesc.Quality,"Unsupported D3D12 game buffer");
        feed::detail::dimensions(UINT(d.Width),d.Height);
        return d;
    }

    void retire(Slot& slot) {
        const auto hr=bridge_.context->Signal(consumed_.Get(),submitted_);
        bridge_.context->Flush();
        feed::detail::check(hr,"D3D11 bridge signal");
        slot.done=returned_=submitted_;
    }

public:
    GameDx12(HWND window,LUID luid,Runtime* runtime) : bridge_(window,luid) {
        using feed::detail::check;
        using feed::detail::require;
        require(runtime->get_device()->get_api()==reshade::api::device_api::d3d12,
                "Expected D3D12 game runtime");
        // ReShade 6.8 forwards the native swap chain through effect_runtime.
        auto* swap=reinterpret_cast<IDXGISwapChain*>(runtime->get_native());
        require(swap!=nullptr,"Missing D3D12 swap chain");
        DXGI_SWAP_CHAIN_DESC info{};
        check(swap->GetDesc(&info),"D3D12 swap-chain description");
        constexpr UINT restricted=DXGI_SWAP_CHAIN_FLAG_RESTRICTED_CONTENT |
            DXGI_SWAP_CHAIN_FLAG_RESTRICT_SHARED_RESOURCE_DRIVER | DXGI_SWAP_CHAIN_FLAG_DISPLAY_ONLY |
            DXGI_SWAP_CHAIN_FLAG_HW_PROTECTED;
        require(!(info.Flags&restricted) && info.OutputWindow==window && info.SampleDesc.Count==1,
                "Restricted or incompatible D3D12 swap chain");
        const auto source=runtime->get_current_back_buffer();
        const auto d=describe(source);
        width_=UINT(d.Width);
        height_=d.Height;
        format_=unorm(d.Format);
        require(format_==unorm(info.BufferDesc.Format),"Unexpected D3D12 game format");
        auto* resource=reinterpret_cast<ID3D12Resource*>(source.handle);
        Ptr<ID3D12Resource1> extended;
        if (SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(&extended)))) {
            Ptr<ID3D12ProtectedResourceSession> protection;
            extended->GetProtectedResourceSession(IID_PPV_ARGS(&protection));
            require(!protection,"Protected D3D12 game resource");
        }
        Ptr<ID3D12Device> device;
        check(resource->GetDevice(IID_PPV_ARGS(&device)),"D3D12 game device");
        const auto adapter=device->GetAdapterLuid();
        require(adapter.LowPart==luid.LowPart && adapter.HighPart==luid.HighPart,"D3D12 GPU mismatch");

        D3D12_HEAP_PROPERTIES heap{};
        heap.Type=D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask=heap.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=width_;
        desc.Height=height_;
        desc.DepthOrArraySize=desc.MipLevels=1;
        desc.Format=format_;
        desc.SampleDesc.Count=1;
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
        for (auto& slot:slots_) {
            check(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_SHARED,&desc,
                  D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&slot.destination)),"D3D12 game texture");
            feed::detail::Handle handle;
            check(device->CreateSharedHandle(slot.destination.Get(),nullptr,GENERIC_ALL,nullptr,&handle.value),
                  "share D3D12 game texture");
            check(bridge_.device->OpenSharedResource1(handle.value,IID_PPV_ARGS(&slot.input)),
                  "open D3D12 game texture");
        }
        check(device->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&copy_)),"D3D12 game fence");
        feed::detail::Handle handle;
        check(device->CreateSharedHandle(copy_.Get(),nullptr,GENERIC_ALL,nullptr,&handle.value),
              "share D3D12 game fence");
        check(bridge_.device->OpenSharedFence(handle.value,IID_PPV_ARGS(&ready_)),"open D3D12 game fence");
        check(bridge_.device->CreateFence(0,D3D11_FENCE_FLAG_NONE,IID_PPV_ARGS(&consumed_)),
              "D3D11 bridge fence");
        drained_.value=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        require(drained_.value!=nullptr,"D3D11 bridge completion event");
    }

    ~GameDx12() {
        // Wait only on teardown, and only for work submitted by this bridge.
        if (copy_->GetCompletedValue()<submitted_)
            copy_->SetEventOnCompletion(submitted_,nullptr);
        if (consumed_->GetCompletedValue()<returned_ &&
            SUCCEEDED(consumed_->SetEventOnCompletion(returned_,drained_.value)))
            WaitForSingleObject(drained_.value,INFINITE);
    }

    bool present(Runtime* runtime,int64_t stamp) {
        using feed::detail::check;
        using feed::detail::require;
        using Usage=reshade::api::resource_usage;
        auto& slot=slots_[submitted_&1];
        const auto completed=consumed_->GetCompletedValue();
        require(completed!=UINT64_MAX,"D3D11 bridge device lost");
        if (completed<slot.done) return false;
        const auto source=runtime->get_current_back_buffer();
        const auto d=describe(source);
        require(d.Width==width_ && d.Height==height_ && unorm(d.Format)==format_,
                "D3D12 game buffer changed");
        auto* queue=runtime->get_command_queue();
        require(queue!=nullptr,"D3D12 game queue unavailable");
        auto* native=reinterpret_cast<ID3D12CommandQueue*>(queue->get_native());
        auto* commands=queue->get_immediate_command_list();
        require(native && commands,"D3D12 immediate graphics queue unavailable");
        const reshade::api::resource resources[]={source,{reinterpret_cast<uint64_t>(slot.destination.Get())}};
        const Usage initial[]={Usage::present,Usage::general};
        const Usage copying[]={Usage::copy_source,Usage::copy_dest};
        commands->barrier(2,resources,initial,copying);
        commands->copy_resource(resources[0],resources[1]);
        commands->barrier(2,resources,copying,initial);
        queue->flush_immediate_command_list();
        const auto hr=native->Signal(copy_.Get(),submitted_+1);
        if (FAILED(hr)) {
            // The copy was already flushed. Never queue a wait for a value
            // which was not signalled or recycle the destination prematurely.
            queue->wait_idle();
            check(hr,"D3D12 game signal");
        }
        ++submitted_;
        check(bridge_.context->Wait(ready_.Get(),submitted_),"D3D11 bridge wait");
        bool published=false;
        try {
            published=bridge_.publish(slot.input.Get(),stamp);
        } catch (...) {
            retire(slot);
            throw;
        }
        retire(slot);
        return published;
    }
};

} // namespace lens
