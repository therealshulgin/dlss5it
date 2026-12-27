#pragma once

#include "gpu_feed.hpp"
#include <d3dcompiler.h>

namespace lens {

// Use on the game's render thread before Present. No references to the
// caller's back buffer survive prepare(), including in the command list.
class GameFrame {
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D11Device> device_;
    Ptr<ID3D11DeviceContext> immediate_;
    Ptr<ID3D11VertexShader> vs_;
    Ptr<ID3D11PixelShader> ps_;

    struct Surfaces {
        UINT width=0, height=0;
        Ptr<ID3D11Texture2D> bgra, rgba;
        Ptr<ID3D11CommandList> convert;
    } surfaces_;

    static Ptr<ID3DBlob> compile(const char* entry, const char* profile) {
        // The views are linear UNORM so Load preserves the SDR code values.
        // The BGRA render target does the channel reordering, including alpha.
        static constexpr char shader[] = R"(
            float4 vs(uint id : SV_VertexID) : SV_Position {
                float2 uv = float2((id << 1) & 2, id & 2);
                return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
            }
            Texture2D<float4> image : register(t0);
            float4 ps(float4 pos : SV_Position) : SV_Target {
                return image.Load(int3(pos.xy, 0));
            }
        )";
        Ptr<ID3DBlob> code;
        feed::detail::check(D3DCompile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,entry,profile,
            D3DCOMPILE_ENABLE_STRICTNESS,0,&code,nullptr),"compile channel conversion");
        return code;
    }

    void conversion(Surfaces& s) {
        using feed::detail::check;
        if (!vs_) {
            static const auto code=compile("vs","vs_4_0");
            check(device_->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&vs_),
                  "channel conversion vertex shader");
        }
        if (!ps_) {
            static const auto code=compile("ps","ps_4_0");
            check(device_->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps_),
                  "channel conversion pixel shader");
        }

        // Some swap chains cannot be sampled. Always bind our own texture.
        D3D11_TEXTURE2D_DESC desc{};
        s.bgra->GetDesc(&desc);
        desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        check(device_->CreateTexture2D(&desc,nullptr,&s.rgba),"channel conversion input");
        Ptr<ID3D11ShaderResourceView> input;
        Ptr<ID3D11RenderTargetView> output;
        check(device_->CreateShaderResourceView(s.rgba.Get(),nullptr,&input),"RGBA view");
        check(device_->CreateRenderTargetView(s.bgra.Get(),nullptr,&output),"BGRA target");

        // Record once per size. Replaying restores the game's pipeline,
        // including bindings such as stream output and its rasterizer state.
        Ptr<ID3D11DeviceContext> record;
        check(device_->CreateDeferredContext(0,&record),"channel conversion context");
        const D3D11_VIEWPORT viewport{0,0,float(s.width),float(s.height),0,1};
        record->RSSetViewports(1,&viewport);
        record->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        record->VSSetShader(vs_.Get(),nullptr,0);
        record->PSSetShader(ps_.Get(),nullptr,0);
        record->PSSetShaderResources(0,1,input.GetAddressOf());
        record->OMSetRenderTargets(1,output.GetAddressOf(),nullptr);
        record->Draw(3,0);
        check(record->FinishCommandList(FALSE,&s.convert),"channel conversion commands");
    }

public:
    explicit GameFrame(ID3D11Device* device) : device_(device) {
        if (!device) throw std::invalid_argument("Missing game GPU device");
        device_->GetImmediateContext(&immediate_);
    }

    // The returned texture is borrowed. Publish it before releasing the
    // input or preparing another frame. Unsupported inputs return nullptr.
    ID3D11Texture2D* prepare(ID3D11Texture2D* backBuffer) {
        if (!backBuffer) return nullptr;
        D3D11_TEXTURE2D_DESC d{};
        backBuffer->GetDesc(&d);
        if (!d.Width || !d.Height || d.Width>8192 || d.Height>8192 || d.Width*d.Height>16777216 ||
            d.MipLevels!=1 || d.ArraySize!=1 || d.SampleDesc.Count!=1 || d.SampleDesc.Quality!=0 ||
            d.Usage!=D3D11_USAGE_DEFAULT || d.CPUAccessFlags ||
            (d.MiscFlags & (D3D11_RESOURCE_MISC_RESTRICTED_CONTENT | D3D11_RESOURCE_MISC_HW_PROTECTED |
                            D3D11_RESOURCE_MISC_RESTRICT_SHARED_RESOURCE | D3D11_RESOURCE_MISC_GUARDED |
                            D3D11_RESOURCE_MISC_RESTRICT_SHARED_RESOURCE_DRIVER)))
            return nullptr;
        Ptr<ID3D11Device> owner;
        backBuffer->GetDevice(&owner);
        if (owner.Get()!=device_.Get()) return nullptr;
        if (d.Format==feed::detail::format) return backBuffer;
        const bool rgba=d.Format==DXGI_FORMAT_R8G8B8A8_UNORM || d.Format==DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        if (!rgba && d.Format!=DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) return nullptr;
        if (rgba && (device_->GetFeatureLevel()<D3D_FEATURE_LEVEL_10_0 ||
                     (device_->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED))) return nullptr;

        auto& s=surfaces_;
        if (s.width!=d.Width || s.height!=d.Height || (rgba && !s.convert)) {
            Surfaces fresh;
            fresh.width=d.Width;
            fresh.height=d.Height;
            d.Format=feed::detail::format;
            d.BindFlags=D3D11_BIND_RENDER_TARGET;
            d.MiscFlags=0;
            feed::detail::check(device_->CreateTexture2D(&d,nullptr,&fresh.bgra),"BGRA conversion output");
            if (rgba) conversion(fresh);
            s=std::move(fresh);
        }
        // CopyResource reinterprets sRGB as UNORM within the same format
        // family. BGRA sRGB therefore needs no shader or transfer function.
        immediate_->CopyResource(rgba ? s.rgba.Get() : s.bgra.Get(),backBuffer);
        if (rgba) immediate_->ExecuteCommandList(s.convert.Get(),TRUE);
        return s.bgra.Get();
    }
};

} // namespace lens
