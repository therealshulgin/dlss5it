#pragma once
#include "gpu.hpp"
#ifdef LENS_DLSSG
#include "native_fg.hpp"
#endif
#include <format>
#include <stdexcept>

namespace lens {
class Presenter {
    static constexpr auto rgba = DXGI_FORMAT_R8G8B8A8_UNORM;
    // A fifth surface avoids blocking the entire NR batch on a buffer
    // still held by the compositor. Keep the GPU fence before Present.
    static UINT bufferCount() {
#ifdef LENS_STUDIO_PROBES
        wchar_t value[2]{};
        if (GetEnvironmentVariableW(L"DLSS5IT_TEST_DXGI_BUFFERS",value,2)==1 &&
            value[0]>=L'2' && value[0]<=L'5') return UINT(value[0]-L'0');
#endif
        return 5;
    }
    static void verify(HRESULT hr, const char* text) {
        if (FAILED(hr)) throw std::runtime_error(std::format("{} (0x{:08X})", text, unsigned(hr)));
    }

    Gpu& gpu;
    Microsoft::WRL::ComPtr<IDXGISwapChain3> swap;
    Texture surface;
    unsigned w = 0, h = 0;
    HRESULT lastPresent = S_OK;
public:
    Presenter(Gpu& g, HWND window
#ifdef LENS_DLSSG
              , NativeFg* native=nullptr
#endif
              ) : gpu(g) {
        Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
        verify(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "DXGI");
#ifdef LENS_DLSSG
        if (native) native->upgrade(factory.GetAddressOf());
#endif
        DXGI_SWAP_CHAIN_DESC1 d{};
        d.Format = rgba;
        d.SampleDesc.Count = 1;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount = bufferCount();
        d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        d.Scaling = DXGI_SCALING_STRETCH;
        Microsoft::WRL::ComPtr<IDXGISwapChain1> chain;
        verify(factory->CreateSwapChainForHwnd(g.queue(), window, &d, nullptr, nullptr, &chain),
               "Création de la lentille");
        verify(factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER), "Association DXGI");
        verify(chain.As(&swap), "DXGI 1.4");
    }

    ID3D12Resource* target(unsigned width, unsigned height) {
        if (w != width || h != height) {
            if (gpu.pending()) throw std::logic_error("Cannot resize with a GPU submission in flight");
            verify(swap->ResizeBuffers(0, width, height, rgba, 0), "Taille de la lentille");
            surface = gpu.make(width,height,rgba,true);
            w = width;
            h = height;
        }
        return surface.Get();
    }

    // Intermediates are ephemeral. Keep the actual endpoint in surface for
    // screenshots, preview and the next interpolation pair.
    [[nodiscard]] Gpu::Submission submit(ID3D12GraphicsCommandList* list,ID3D12Resource* frame=nullptr) {
        if (gpu.pending()) throw std::logic_error("Presentation copy already in flight");
        if (!frame) frame=surface.Get();
        Texture back;
        verify(swap->GetBuffer(swap->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&back)), "Back buffer");
        constexpr auto ready = D3D12_RESOURCE_STATE_COMMON;
        transition(list, frame, ready, D3D12_RESOURCE_STATE_COPY_SOURCE);
        transition(list, back.Get(), ready, D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyResource(back.Get(), frame);
        transition(list, frame, D3D12_RESOURCE_STATE_COPY_SOURCE, ready);
        transition(list, back.Get(), D3D12_RESOURCE_STATE_COPY_DEST, ready);
        return gpu.submit(frame,back);
    }

    double copy(ID3D12GraphicsCommandList* list,ID3D12Resource* frame=nullptr) {
        return submit(list,frame).wait();
    }

    UINT lastPresentId() const {
        UINT id=0;
        return SUCCEEDED(swap->GetLastPresentCount(&id)) ? id : 0;
    }
    UINT observedId(UINT* refresh=nullptr) const {
        DXGI_FRAME_STATISTICS stats{};
        if (FAILED(swap->GetFrameStatistics(&stats))) return 0;
        if (refresh) *refresh=stats.PresentRefreshCount;
        return stats.PresentCount;
    }
    bool flip(bool sync=false) {
        if (gpu.pending()) throw std::logic_error("Presentation requires a completed GPU submission");
        lastPresent=swap->Present(sync ? 1 : 0,0);
        verify(lastPresent, "Présentation");
        return lastPresent==S_OK;
    }
    HRESULT lastStatus() const { return lastPresent; }
    void present() { copy(gpu.begin()); flip(); }
};
} // namespace lens
