#pragma once

#include "game_frame.hpp"
#include <d3d11_4.h>
#include <dxgi1_6.h>

namespace lens {
// A private D3D11 context on the game's adapter keeps the published feed
// identical for all APIs. It never presents or accesses the desktop.
struct GameBridge {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D11Device5> device;
    Ptr<ID3D11DeviceContext4> context;
    GameFrame frame;
    feed::Producer producer;

    static Ptr<ID3D11Device5> open(LUID luid) {
        using feed::detail::check;
        Ptr<IDXGIFactory4> factory;
        Ptr<IDXGIAdapter1> adapter;
        Ptr<ID3D11Device> base;
        Ptr<ID3D11Device5> device;
        check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),"game bridge factory");
        check(factory->EnumAdapterByLuid(luid,IID_PPV_ARGS(&adapter)),"game bridge adapter");
        check(D3D11CreateDevice(adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                nullptr,0,D3D11_SDK_VERSION,&base,nullptr,nullptr),"game bridge device");
        // A host can provide a COM wrapper at device creation. Use the same
        // owning device returned by textures for the feed's identity checks.
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=desc.Height=desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        Ptr<ID3D11Texture2D> probe;
        check(base->CreateTexture2D(&desc,nullptr,&probe),"game bridge probe");
        Ptr<ID3D11Device> owner;
        probe->GetDevice(&owner);
        check(owner.As(&device),"D3D11.4 game bridge");
        return device;
    }

    GameBridge(HWND window,LUID luid) : device(open(luid)),frame(device.Get()),producer(window,device.Get()) {
        Ptr<ID3D11DeviceContext> base;
        device->GetImmediateContext(&base);
        feed::detail::check(base.As(&context),"D3D11 game bridge context");
    }

    bool publish(ID3D11Texture2D* input,int64_t stamp) {
        auto* output=frame.prepare(input);
        if (!output) {
            D3D11_TEXTURE2D_DESC d{};
            input->GetDesc(&d);
            Ptr<ID3D11Device> owner;
            input->GetDevice(&owner);
            throw std::runtime_error(std::format("Unsupported game bridge format={} flags={:x} owner={}",
                                                UINT(d.Format),d.MiscFlags,owner.Get()==device.Get()));
        }
        return producer.publish(output,stamp);
    }
};
} // namespace lens
