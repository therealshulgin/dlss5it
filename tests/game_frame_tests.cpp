#include "game_frame.hpp"
#include "game_request.hpp"

#include <cstring>
#include <iostream>
#include <vector>

namespace {
using Microsoft::WRL::ComPtr;
using lens::feed::detail::check;
using lens::feed::detail::require;
using Texture=ComPtr<ID3D11Texture2D>;

ComPtr<ID3D11Device> hardware() {
    ComPtr<ID3D11Device> device;
    constexpr D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
    check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                            &level,1,D3D11_SDK_VERSION,&device,nullptr,nullptr),"D3D11 hardware device");
    return device;
}

void requestLifetime(ID3D11Device* device) {
    using lens::feed::GameRequest;
    using lens::feed::requested;
    // Two distinct HWNDs in one process, without activating any desktop window.
    struct Window {
        HWND handle=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,
                                    nullptr,GetModuleHandleW(nullptr),nullptr);
        ~Window() { if (handle) DestroyWindow(handle); }
    } first, second;
    const HWND a=first.handle,b=second.handle;
    require(a && b && a!=b,"Message-only game test windows");
    const LUID gpu=lens::feed::detail::adapter(device);
    auto otherLow=gpu,otherHigh=gpu;
    otherLow.LowPart^=1u;
    otherHigh.HighPart^=1;
    require(!requested(a,gpu,960,540),"Unrequested game advertised");
    {
        GameRequest reader;
        reader.update(a,device,960,540);
        require(requested(a,gpu,960,540),"Missing request on matching adapter and size");
        require(!requested(a,otherLow,960,540) && !requested(a,otherHigh,960,540),
                "Request leaked to another adapter");
        require(!requested(b,gpu,960,540),"Request leaked to another window");
        require(!requested(a,gpu,800,540) && !requested(a,gpu,960,450),
                "Request matched a different client size");
        reader.update(a,device,800,540);
        require(!requested(a,gpu,960,540) && requested(a,gpu,800,540),"Width change left stale request");
        reader.update(a,device,800,450);
        require(!requested(a,gpu,800,540) && requested(a,gpu,800,450),"Height change left stale request");
        reader.update(b,device,800,450);
        require(!requested(a,gpu,800,450) && requested(b,gpu,800,450),"Window change left stale request");
        reader.clear();
        require(!requested(b,gpu,800,450),"Explicit withdrawal failed");
        reader.update(b,device,800,450);
        require(requested(b,gpu,800,450),"Same-size reconnection failed");
        GameRequest otherReader;
        otherReader.update(b,device,800,450);
        reader.clear();
        require(requested(b,gpu,800,450),"First reader withdrew a second reader's request");
    }
    require(!requested(b,gpu,800,450),"Request survived the last reader");
}

D3D11_TEXTURE2D_DESC description(DXGI_FORMAT format,UINT w=23,UINT h=17) {
    D3D11_TEXTURE2D_DESC d{};
    d.Width=w;
    d.Height=h;
    d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
    d.Format=format;
    d.Usage=D3D11_USAGE_DEFAULT;
    d.BindFlags=D3D11_BIND_RENDER_TARGET; // No shader access on the game's back buffer.
    return d;
}

Texture make(ID3D11Device* device,const D3D11_TEXTURE2D_DESC& d,const uint8_t* pixels=nullptr) {
    Texture result;
    const D3D11_SUBRESOURCE_DATA data{pixels,d.Width*4,0};
    check(device->CreateTexture2D(&d,pixels ? &data : nullptr,&result),"test texture");
    return result;
}

void pixels(ID3D11Device* device,ID3D11DeviceContext* context,ID3D11Texture2D* image,
            const std::vector<uint8_t>& expected) {
    D3D11_TEXTURE2D_DESC d{};
    image->GetDesc(&d);
    d.BindFlags=0;
    d.Usage=D3D11_USAGE_STAGING;
    d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    const auto staging=make(device,d);
    context->CopyResource(staging.Get(),image);
    D3D11_MAPPED_SUBRESOURCE map{};
    check(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&map),"readback");
    const auto* bytes=static_cast<const uint8_t*>(map.pData);
    const size_t pitch=4ull*d.Width;
    bool equal=expected.size()==pitch*d.Height;
    for (UINT y=0;y<d.Height && equal;++y)
        equal=std::memcmp(bytes+y*map.RowPitch,expected.data()+y*pitch,pitch)==0;
    context->Unmap(staging.Get(),0);
    require(equal,"Game capture changed a channel, an alpha value, the origin or SDR gamma");
}

struct Game {
    ComPtr<ID3D11Device> device=hardware();
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11ShaderResourceView> sentinel;
    lens::GameFrame frame{device.Get()};
    const D3D11_VIEWPORT viewport{1,2,7,9,.125f,.875f};

    Game() {
        device->GetImmediateContext(&context);
        auto d=description(DXGI_FORMAT_R8G8B8A8_UNORM);
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        const auto texture=make(device.Get(),d);
        check(device->CreateShaderResourceView(texture.Get(),nullptr,&sentinel),"game shader input");
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
        context->RSSetViewports(1,&viewport);
        context->PSSetShaderResources(0,1,sentinel.GetAddressOf());
    }

    void verifyState(ID3D11RenderTargetView* target) {
        D3D11_VIEWPORT current{};
        UINT count=1;
        context->RSGetViewports(&count,&current);
        require(count==1 && !std::memcmp(&current,&viewport,sizeof(current)),"Viewport changed");
        D3D11_PRIMITIVE_TOPOLOGY topology{};
        context->IAGetPrimitiveTopology(&topology);
        require(topology==D3D11_PRIMITIVE_TOPOLOGY_POINTLIST,"Topology changed");
        ComPtr<ID3D11ShaderResourceView> srv;
        ComPtr<ID3D11RenderTargetView> rtv;
        ComPtr<ID3D11VertexShader> vs;
        ComPtr<ID3D11PixelShader> ps;
        context->PSGetShaderResources(0,1,&srv);
        context->OMGetRenderTargets(1,&rtv,nullptr);
        context->VSGetShader(&vs,nullptr,nullptr);
        context->PSGetShader(&ps,nullptr,nullptr);
        require(srv.Get()==sentinel.Get() && rtv.Get()==target && !vs && !ps,"Game bindings changed");
    }

    void draw(DXGI_FORMAT format,UINT width,UINT height,UINT seed) {
        const bool rgba=format==DXGI_FORMAT_R8G8B8A8_UNORM || format==DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        // Odd lengths and all 256 RGB and alpha codes expose interpolation,
        // clipping, sRGB round trips and accidental premultiplication.
        std::vector<uint8_t> expected(width*height*4);
        for (UINT i=0;i<width*height;++i) {
            expected[4*i]=uint8_t(i+seed);
            expected[4*i+1]=uint8_t(3*i+seed+27);
            expected[4*i+2]=uint8_t(255-i-seed);
            expected[4*i+3]=uint8_t(7*i+seed+93);
        }
        auto source=expected;
        if (rgba)
            for (size_t i=0;i<source.size();i+=4) std::swap(source[i],source[i+2]);
        const auto input=make(device.Get(),description(format,width,height),source.data());
        ComPtr<ID3D11RenderTargetView> target;
        check(device->CreateRenderTargetView(input.Get(),nullptr,&target),"game render target");
        context->OMSetRenderTargets(1,target.GetAddressOf(),nullptr);
        auto* output=frame.prepare(input.Get());
        const auto desc=lens::feed::detail::describe(output);
        require(desc.Width==width && desc.Height==height,"Wrong converted size");
        require((output==input.Get())==(format==DXGI_FORMAT_B8G8R8A8_UNORM),"Wrong zero-copy path");
        verifyState(target.Get());
        context->OMSetRenderTargets(0,nullptr,nullptr);
        pixels(device.Get(),context.Get(),output,expected);
        pixels(device.Get(),context.Get(),input.Get(),source);
    }

    void unsupported() {
        require(!frame.prepare(nullptr),"Accepted null input");
        auto reject=[&](D3D11_TEXTURE2D_DESC d) {
            const auto buffer=make(device.Get(),d);
            require(!frame.prepare(buffer.Get()),"Accepted unsupported back buffer");
            verifyState(nullptr);
        };
        reject(description(DXGI_FORMAT_R10G10B10A2_UNORM));
        reject(description(DXGI_FORMAT_R16G16B16A16_FLOAT));
        reject(description(DXGI_FORMAT_R8G8B8A8_TYPELESS));
        reject(description(DXGI_FORMAT_B8G8R8A8_UNORM,8193,1));
        auto d=description(DXGI_FORMAT_R8G8B8A8_UNORM);
        d.SampleDesc.Count=4;
        reject(d);
        d.SampleDesc.Count=1;
        d.MipLevels=2;
        reject(d);
        d.MipLevels=1;
        d.ArraySize=2;
        reject(d);
        d.ArraySize=1;
        d.Usage=D3D11_USAGE_STAGING;
        d.BindFlags=0;
        d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        reject(d);
        const auto other=hardware();
        const auto foreign=make(other.Get(),description(DXGI_FORMAT_B8G8R8A8_UNORM));
        require(!frame.prepare(foreign.Get()),"Accepted another device's buffer");
    }
};
} // namespace

int main() try {
    Game game;
    requestLifetime(game.device.Get());
    std::cout<<"Game request lifetime OK for adapter, window, dimensions and concurrent readers\n";
    for (auto format : {DXGI_FORMAT_B8G8R8A8_UNORM,DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,
                        DXGI_FORMAT_R8G8B8A8_UNORM,DXGI_FORMAT_R8G8B8A8_UNORM_SRGB}) {
        game.draw(format,257,17,0);
        game.draw(format,257,17,41);
        game.draw(format,1,1,31);
        game.draw(format,73,55,253);
    }
    game.unsupported();
    game.draw(DXGI_FORMAT_R8G8B8A8_UNORM,73,55,11);
    require(game.device->GetDeviceRemovedReason()==S_OK,"Game GPU device lost");
    std::cout<<"D3D11 game frames OK: BGRA, RGBA, sRGB codes, alpha, resize, state and invalid inputs\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
