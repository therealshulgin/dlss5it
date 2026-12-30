#include "stabilizer.hpp"

#include <d3dcompiler.h>
#include <cmath>
#include <format>
#include <stdexcept>

namespace lens {
namespace {
using Microsoft::WRL::ComPtr;
constexpr auto idle=D3D12_RESOURCE_STATE_COMMON;
constexpr auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr auto fp16=DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr auto rgba=DXGI_FORMAT_R8G8B8A8_UNORM;

// Validate the local shape in raw captures. Retain the previous correction
// relative to its source, so a change in the source itself is not delayed.
constexpr char shader[]=R"HLSL(
Texture2D<float4> raw : register(t0);
Texture2D<float4> current : register(t1);
Texture2D<float2> motion : register(t2);
Texture2D<float4> oldRaw : register(t3);
Texture2D<float4> history : register(t4);
RWTexture2D<float4> saveRaw : register(u0);
RWTexture2D<float4> resolved : register(u1);
SamplerState linearClamp : register(s0);
cbuffer Parameters : register(b0) { float amount; };

float largest(float3 v) { return max(max(v.x,v.y),v.z); }

[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint2 size;
    current.GetDimensions(size.x,size.y);
    if (any(id.xy>=size)) return;
    int2 p=id.xy;
    float2 uv=(p+.5)/size;
    float4 capture=raw.SampleLevel(linearClamp,uv,0);
    // Match the UNORM8 history precision, otherwise quarter-levels from
    // downsampling would accumulate as colour shifts on a static source.
    capture.rgb=round(capture.rgb*255)/255;
    saveRaw[p]=capture;
    float4 fresh=current.Load(int3(p,0));
    float2 prev=float2(p)+motion.Load(int3(p,0));
    bool invalid=any((asuint(prev)&0x7f800000u)==0x7f800000u);
    [branch] if (amount==0 || invalid || any(prev<0) || any(prev>float2(size-1))) {
        resolved[p]=fresh;
        return;
    }
    float2 at=(prev+.5)/size;
    float3 previous=oldRaw.SampleLevel(linearClamp,at,0).rgb;
    float3 delta=capture.rgb-previous;
    float confidence=1-smoothstep(0.008,0.07,largest(abs(delta)));
    [branch] if (confidence==0) { resolved[p]=fresh; return; }
    float3 prior=history.SampleLevel(linearClamp,at,0).rgb+delta;
    // At a fractional displacement, opposing colours can average to a
    // perfect raw match. Reject such a mixed sample only when the model
    // correction also disagrees, retaining normal subpixel denoising.
    float3 nearest=oldRaw.Load(int3(int2(prev+.5),0)).rgb;
    confidence*=1-smoothstep(.04,.14,largest(abs(nearest-previous))) *
                  smoothstep(.025,.06,largest(abs(prior-fresh.rgb)));
    float3 lo=fresh.rgb,hi=fresh.rgb;
    float3 mismatch=0;
    const int2 neighbors[4]={int2(1,0),int2(-1,0),int2(0,1),int2(0,-1)};
    [unroll] for (int i=0;i<4;i++) {
        int2 q=p+neighbors[i];
        float3 v=current.Load(int3(clamp(q,int2(0,0),int2(size)-1),0)).rgb;
        lo=min(lo,v);
        hi=max(hi,v);
        // Compare both neighbourhoods with the centre's displacement.
        // A newly exposed edge can share its centre colour with an old
        // foreground object. A uniform change in brightness is harmless.
        float2 r=prev+neighbors[i];
        if (all(q>=0) && all(q<int2(size)) && all(r>=0) && all(r<=float2(size-1))) {
            float3 a=raw.SampleLevel(linearClamp,(q+.5)/size,0).rgb;
            float3 b=oldRaw.SampleLevel(linearClamp,(r+.5)/size,0).rgb;
            mismatch=max(mismatch,abs((a-b)-delta));
        }
    }
    confidence*=1-smoothstep(.025,.105,largest(mismatch));
    float3 bounded=clamp(prior,max(lo-.018,fresh.rgb-.09),min(hi+.018,fresh.rgb+.09));
    resolved[p]=float4(lerp(fresh.rgb,bounded,confidence*amount*.8),fresh.a);
}
)HLSL";
void check(HRESULT hr,const char* stage) {
    if (FAILED(hr)) throw std::runtime_error(std::format("Stabilisation {} (0x{:08X})",stage,unsigned(hr)));
}
} // namespace

struct Stabilizer::Impl {
    Gpu& gpu;
    Texture raw[2], frames[2];
    unsigned width=0, height=0, last=0;
    ComPtr<ID3D12DescriptorHeap> slots;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    explicit Impl(Gpu& device) : gpu(device) {
        auto* d=gpu.device();
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors=7;
        heap.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(d->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&slots)),"descripteurs");
        const D3D12_DESCRIPTOR_RANGE ranges[]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,5,0,0,0},
                                               {D3D12_DESCRIPTOR_RANGE_TYPE_UAV,2,0,0,5}};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[0].DescriptorTable={2,ranges};
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[1].Constants={0,0,1};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter=D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.MaxAnisotropy=1;
        D3D12_ROOT_SIGNATURE_DESC signature{2,params,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> code,error;
        check(D3D12SerializeRootSignature(&signature,D3D_ROOT_SIGNATURE_VERSION_1,&code,&error),"signature");
        check(d->CreateRootSignature(0,code->GetBufferPointer(),code->GetBufferSize(),IID_PPV_ARGS(&root)),"racine");
        auto hr=D3DCompile(shader,sizeof(shader)-1,"stabilize.hlsl",nullptr,nullptr,"main","cs_5_1",
                           D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,0,
                           code.ReleaseAndGetAddressOf(),error.ReleaseAndGetAddressOf());
        if (FAILED(hr) && error) throw std::runtime_error(static_cast<const char*>(error->GetBufferPointer()));
        check(hr,"shader");
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature=root.Get();
        desc.CS={code->GetBufferPointer(),code->GetBufferSize()};
        check(d->CreateComputePipelineState(&desc,IID_PPV_ARGS(&pipeline)),"pipeline");
    }

    ID3D12Resource* run(ID3D12Resource* capture, ID3D12Resource* result, ID3D12Resource* motion, float amount) {
        const auto size=result->GetDesc();
        if (size.Width!=width || size.Height!=height) {
            for (auto& t:raw) t=gpu.make(UINT(size.Width),size.Height,rgba,true);
            for (auto& t:frames) t=gpu.make(UINT(size.Width),size.Height,fp16,true);
            width=UINT(size.Width);
            height=size.Height;
            amount=0;
        }
        auto* device=gpu.device();
        const auto stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        auto slot=slots->GetCPUDescriptorHandleForHeapStart();
        const auto next=1u-last;
        ID3D12Resource* inputs[]{capture,result,motion,raw[last].Get(),frames[last].Get()};
        for (auto* tex:inputs) {
            if (tex) device->CreateShaderResourceView(tex,nullptr,slot);
            else {
                D3D12_SHADER_RESOURCE_VIEW_DESC none{};
                none.Format=DXGI_FORMAT_R16G16_FLOAT;
                none.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
                none.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                none.Texture2D.MipLevels=1;
                device->CreateShaderResourceView(nullptr,&none,slot);
            }
            slot.ptr+=stride;
        }
        ID3D12Resource* outputs[]{raw[next].Get(),frames[next].Get()};
        for (auto* tex:outputs) {
            device->CreateUnorderedAccessView(tex,nullptr,nullptr,slot);
            slot.ptr+=stride;
        }
        auto* cmd=gpu.begin();
        ID3D12DescriptorHeap* heaps[]={slots.Get()};
        cmd->SetDescriptorHeaps(1,heaps);
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetComputeRootDescriptorTable(0,slots->GetGPUDescriptorHandleForHeapStart());
        cmd->SetComputeRoot32BitConstants(1,1,&amount,0);
        cmd->SetPipelineState(pipeline.Get());
        for (auto* tex:inputs) if (tex) transition(cmd,tex,idle,read);
        for (auto* tex:outputs) transition(cmd,tex,idle,write);
        cmd->Dispatch((width+7)/8,(height+7)/8,1);
        for (auto* tex:outputs) transition(cmd,tex,write,idle);
        for (auto* tex:inputs) if (tex) transition(cmd,tex,read,idle);
        gpu.finish();
        last=next;
        return frames[last].Get();
    }
};

Stabilizer::Stabilizer(Gpu& gpu):gpu_(gpu) {}
Stabilizer::~Stabilizer()=default;
void Stabilizer::clear() { impl_.reset(); }
ID3D12Resource* Stabilizer::output() const { return impl_ ? impl_->frames[impl_->last].Get() : nullptr; }
ID3D12Resource* Stabilizer::resolve(ID3D12Resource* raw, ID3D12Resource* result,
                                   ID3D12Resource* vectors, float strength) {
    if (!raw || !result || result==output() || result->GetDesc().Format!=fp16 ||
        (raw->GetDesc().Format!=rgba && raw->GetDesc().Format!=DXGI_FORMAT_B8G8R8A8_UNORM) ||
        !std::isfinite(strength) || strength<0 || strength>1)
        throw std::invalid_argument("Invalid temporal resolve");
    if (vectors && (vectors->GetDesc().Format!=DXGI_FORMAT_R16G16_FLOAT ||
                    vectors->GetDesc().Width!=result->GetDesc().Width || vectors->GetDesc().Height!=result->GetDesc().Height))
        throw std::invalid_argument("Invalid temporal motion field");
    if (!impl_) impl_=std::make_unique<Impl>(gpu_);
    return impl_->run(raw,result,vectors,vectors ? strength : 0.f);
}
} // namespace lens
