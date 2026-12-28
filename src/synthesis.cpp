#include "synthesis.hpp"

#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

namespace lens {
namespace {
using Microsoft::WRL::ComPtr;
constexpr auto rgba = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr auto fp16 = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr auto idle = D3D12_RESOURCE_STATE_COMMON;
constexpr auto read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

struct Arguments {
    UINT width, height;
    float fraction;
    UINT count;
    struct Rect { UINT x0,y0,x1,y1; } hud[maxHudRegions];
};
constexpr UINT words = sizeof(Arguments)/sizeof(UINT);
static_assert(maxHudRegions == 4 && words == 20);

constexpr char shader[] = R"HLSL(
Texture2D<float4> previous : register(t0);
Texture2D<float4> current : register(t1);
Texture2D<float2> motion : register(t2);
Texture2D<float4> processed : register(t3);
RWTexture2D<float4> result : register(u0);
SamplerState bilinear : register(s0);
cbuffer Arguments : register(b0) {
    uint2 size;
    float t;
    uint count;
    uint4 hud[4];
};

float errorRGB(float3 a, float3 b) {
    float3 d=abs(a-b);
    return max(d.x,max(d.y,d.z));
}

bool valid(float2 p) {
    return all(p >= 0) && all(p <= float2(size-1));
}

float3 reuse(float2 p, float2 uv) {
    float3 fresh=current.SampleLevel(bilinear,uv,0).rgb;
    float2 old=p+motion.Load(int3(p,0));
    [branch] if (!valid(old)) return fresh;
    float2 at=(old+.5)/size;
    float3 base=previous.SampleLevel(bilinear,at,0).rgb;
    float confidence=1-smoothstep(.012,.10,errorRGB(fresh,base));
    [branch] if (confidence==0) return fresh;

    // Blend applies gain later, so keep the signed FP16 range even when
    // just one channel of an otherwise trusted sample has changed.
    float3 prior=processed.SampleLevel(bilinear,at,0).rgb;
    [branch] if (confidence==1) {
        precise float3 transported=prior+(fresh-base);
        return transported;
    }
    // Retain the original bound at low confidence. As confidence tends
    // to one, release it continuously even for residuals larger than one.
    float3 residual=prior-base;
    float bound=lerp(.08,1.0,confidence)/min(1.0,2.0*(1.0-confidence));
    return fresh+confidence*clamp(residual,-bound,bound);
}

bool touchesHud(float2 p) {
    // Include every texel in the bilinear footprint. The integer case uses
    // only one texel, including for single-pixel HUD rectangles.
    [loop] for (uint i=0;i<count;++i)
        if (all(ceil(p)>=float2(hud[i].xy)) && all(floor(p)<float2(hud[i].zw))) return true;
    return false;
}

// A backward field only describes the second endpoint. A moving foreground
// may cross a pixel whose own vector is zero. Probe for motion towards this
// pixel, measured in grid texels, not output pixels.
float2 nearby(int2 cell, int radius, int2 end) {
    float2 left=motion.Load(int3(max(cell-int2(radius,0),0),0));
    float2 right=motion.Load(int3(min(cell+int2(radius,0),end),0));
    float2 up=motion.Load(int3(max(cell-int2(0,radius),0),0));
    float2 down=motion.Load(int3(min(cell+int2(0,radius),end),0));
    float2 v=0;
    float speed=0;
    if (left.x>speed) { v=left; speed=left.x; }
    if (-right.x>speed) { v=right; speed=-right.x; }
    if (up.y>speed) { v=up; speed=up.y; }
    if (-down.y>speed) v=down;
    return v;
}

float2 corners(int2 cell, int2 end) {
    float2 v=motion.Load(int3(max(cell-8,0),0));
    if (all(v>0)) return v;
    v=motion.Load(int3(min(cell+8,end),0));
    if (all(v<0)) return v;
    v=motion.Load(int3(clamp(cell+int2(-8,8),0,end),0));
    if (v.x>0 && v.y<0) return v;
    v=motion.Load(int3(clamp(cell+int2(8,-8),0,end),0));
    return v.x<0 && v.y>0 ? v : 0;
}

float3 interpolate(float2 p, float2 uv) {
    float3 a=previous.Load(int3(p,0)).rgb;
    [branch] if (count && touchesHud(p)) return a;
    float3 b=current.Load(int3(p,0)).rgb;
    float fixedError=errorRGB(a,b);
    float3 nearest=t<.5 ? a : b;
    float3 still=lerp(a,b,t);
    float3 fallback=lerp(still,nearest,smoothstep(.08,.30,fixedError));
    uint2 grid;
    motion.GetDimensions(grid.x,grid.y);
    float2 scale=float2(size)/grid;

    // Keep subpixel precision in smooth fields. At discontinuities the
    // bilinear average may describe neither surface, so use the cell itself.
    int2 cell=int2(uv*grid);
    float2 center=motion.Load(int3(cell,0));
    float2 seed=motion.SampleLevel(bilinear,uv,0);
    if (all(center==0) || any(abs(seed-center)>.5)) seed=center;
    bool probe=all(seed==0);
    [branch] if (probe) {
        seed=nearby(cell,4,int2(grid)-1);
        [branch] if (all(seed==0)) seed=nearby(cell,8,int2(grid)-1);
        [branch] if (all(seed==0) && fixedError>.04) seed=corners(cell,int2(grid)-1);
        if (all(seed==0)) return fallback;
    }
    if (!all(abs(seed)<float2(grid))) return fallback;
    float2 projected=uv-(1-t)*seed/grid;
    float2 refined=motion.SampleLevel(bilinear,projected,0);
    [branch] if (probe || any(abs(refined-seed)>.5)) {
        int2 at=clamp(int2(projected*grid),0,int2(grid)-1);
        float2 support=motion.Load(int3(at,0));
        if (!all(abs(support-seed)<=.5)) {
            // The foreground does not cover this point at t. Verify the
            // full displacement before preferring the exposed background
            // over the nearest frame. Never read a protected footprint.
            float2 mate=p+(probe ? -seed : seed)*scale;
            if (!valid(mate) || (count && touchesHud(mate))) return fallback;
            float2 atMate=(mate+.5)/size;
            if (probe) {
                float2 back=motion.Load(int3(int2(atMate*grid),0));
                if (all(abs(back-seed)<=.5) && errorRGB(current.SampleLevel(bilinear,atMate,0).rgb,a)<.05)
                    return b;
            } else if (errorRGB(previous.SampleLevel(bilinear,atMate,0).rgb,b)<.05) return a;
            return fallback;
        }
        refined=seed;
    }
    if (!all(abs(refined)<float2(grid))) return fallback;
    float2 v=refined*scale;
    float2 first=p+t*v, last=p-(1-t)*v;
    [branch] if (count && (touchesHud(first) || touchesHud(last))) return fallback;
    if (!valid(first) && !valid(last)) return fallback;
    if ((!valid(first) || !valid(last)) && (probe || fixedError==0)) return fallback;
    float2 from=(first+.5)/size, to=(last+.5)/size;
    float3 old=previous.SampleLevel(bilinear,from,0).rgb;
    float3 fresh=current.SampleLevel(bilinear,to,0).rgb;
    if (!valid(first)) return fresh;
    if (!valid(last)) return old;

    // Preserve a static line even if both warped samples accidentally
    // agree on the same background. A real crossing changes the endpoints
    // at its origin and destination, even when a and b themselves match.
    [branch] if (fixedError==0) {
        float departure=errorRGB(old,current.SampleLevel(bilinear,from,0).rgb);
        float arrival=errorRGB(fresh,previous.SampleLevel(bilinear,to,0).rgb);
        if (max(departure,arrival)<.012) return a;
    }

    // Compare the moving and stationary hypotheses. In disocclusions a
    // large disagreement is safer to resolve from the nearer endpoint.
    float warpedError=errorRGB(old,fresh);
    float trust=1-smoothstep(.015,.09,warpedError-fixedError);
    float3 warped=lerp(old,fresh,t);
    float uncertain=smoothstep(.08,.30,min(warpedError,fixedError));
    return lerp(lerp(still,warped,trust),nearest,uncertain);
}

[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy>=size)) return;
    float2 p=id.xy, uv=(p+.5)/size;
    [branch] if (t==0) result[id.xy]=float4(reuse(p,uv),1);
    else result[id.xy]=float4(interpolate(p,uv),1);
}
)HLSL";

void check(HRESULT hr,const char* stage) {
    if (FAILED(hr)) throw std::runtime_error(std::format("Synthesis {} (0x{:08X})",stage,unsigned(hr)));
}

void validate(ID3D12Resource* tex, DXGI_FORMAT format, bool output=false) {
    if (!tex) throw std::invalid_argument("Missing synthesis texture");
    const auto d=tex->GetDesc();
    if (d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.DepthOrArraySize!=1 ||
        d.MipLevels!=1 || d.SampleDesc.Count!=1 ||
        (format==DXGI_FORMAT_UNKNOWN ? d.Format!=rgba && d.Format!=DXGI_FORMAT_B8G8R8A8_UNORM
                                     : d.Format!=format) ||
        (output ? !(d.Flags&D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)
                : !!(d.Flags&D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)))
        throw std::invalid_argument("Invalid synthesis texture");
}

bool sameSize(ID3D12Resource* a, ID3D12Resource* b) {
    return a->GetDesc().Width==b->GetDesc().Width && a->GetDesc().Height==b->GetDesc().Height;
}
} // namespace

struct Synthesis::Impl {
    Gpu& gpu;
    ComPtr<ID3D12DescriptorHeap> slots;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;

    explicit Impl(Gpu& device) : gpu(device) {
        auto* d=gpu.device();
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors=5;
        heap.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(d->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&slots)),"descriptors");
        const D3D12_DESCRIPTOR_RANGE ranges[]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,4,0,0,0},
                                               {D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,0,0,4}};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[0].DescriptorTable={2,ranges};
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[1].Constants={0,0,words};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter=D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.MaxAnisotropy=1;
        D3D12_ROOT_SIGNATURE_DESC signature{2,params,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> code,error;
        check(D3D12SerializeRootSignature(&signature,D3D_ROOT_SIGNATURE_VERSION_1,&code,&error),"signature");
        check(d->CreateRootSignature(0,code->GetBufferPointer(),code->GetBufferSize(),IID_PPV_ARGS(&root)),"root");
        auto hr=D3DCompile(shader,sizeof(shader)-1,"synthesis.hlsl",nullptr,nullptr,"main","cs_5_1",
                           D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,0,
                           code.ReleaseAndGetAddressOf(),error.ReleaseAndGetAddressOf());
        if (FAILED(hr) && error) throw std::runtime_error(static_cast<const char*>(error->GetBufferPointer()));
        check(hr,"shader");
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature=root.Get();
        desc.CS={code->GetBufferPointer(),code->GetBufferSize()};
        check(d->CreateComputePipelineState(&desc,IID_PPV_ARGS(&pipeline)),"pipeline");
    }

    void run(ID3D12Resource* prev, ID3D12Resource* current, ID3D12Resource* vectors,
             ID3D12Resource* processed, ID3D12Resource* dst, float fraction,
             std::span<const HudRegion> hud) {
        const auto size=dst->GetDesc();
        Arguments args{UINT(size.Width),size.Height,fraction,UINT(hud.size()),{}};
        if (hud.size()>maxHudRegions) throw std::invalid_argument("Too many HUD regions");
        for (size_t i=0;i<hud.size();++i) {
            const auto r=hud[i];
            if (!r.valid()) throw std::invalid_argument("Invalid HUD coordinates");
            // Same nearest-edge rounding as Blend::show, minimum one pixel.
            const auto x=[&](float u){return UINT(std::lround(u*float(args.width)));};
            const auto y=[&](float v){return UINT(std::lround(v*float(args.height)));};
            const auto x0=std::min(x(r.x0),args.width-1), y0=std::min(y(r.y0),args.height-1);
            args.hud[i]={x0,y0,std::max(x(r.x1),x0+1),std::max(y(r.y1),y0+1)};
        }
        auto* device=gpu.device();
        auto slot=slots->GetCPUDescriptorHandleForHeapStart();
        const auto stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        ID3D12Resource* inputs[]{prev,current,vectors,processed};
        for (auto* tex:inputs) {
            if (tex==dst) throw std::invalid_argument("Synthesis requires a separate target");
            device->CreateShaderResourceView(tex,nullptr,slot);
            slot.ptr+=stride;
        }
        device->CreateUnorderedAccessView(dst,nullptr,nullptr,slot);
        // The last descriptor aliases the first for interpolation. Transition
        // each unique input just once, including identical endpoint frames.
        if (processed==prev) inputs[3]=nullptr;
        if (current==prev) inputs[1]=nullptr;
        auto* cmd=gpu.begin();
        ID3D12DescriptorHeap* heaps[]={slots.Get()};
        cmd->SetDescriptorHeaps(1,heaps);
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetComputeRootDescriptorTable(0,slots->GetGPUDescriptorHandleForHeapStart());
        cmd->SetComputeRoot32BitConstants(1,words,&args,0);
        cmd->SetPipelineState(pipeline.Get());
        for (auto* tex:inputs) if (tex) transition(cmd,tex,idle,read);
        transition(cmd,dst,idle,write);
        cmd->Dispatch((args.width+7)/8,(args.height+7)/8,1);
        transition(cmd,dst,write,idle);
        for (auto* tex:inputs) if (tex) transition(cmd,tex,read,idle);
        gpu.finish();
    }
};

Synthesis::Synthesis(Gpu& gpu) : gpu_(gpu) {}
Synthesis::~Synthesis()=default;

void Synthesis::reuse(ID3D12Resource* prevRaw, ID3D12Resource* prevProcessed,
                      ID3D12Resource* currentRaw, ID3D12Resource* vectors, ID3D12Resource* dst) {
    validate(prevRaw,DXGI_FORMAT_UNKNOWN);
    validate(currentRaw,DXGI_FORMAT_UNKNOWN);
    validate(prevProcessed,fp16);
    validate(vectors,DXGI_FORMAT_R16G16_FLOAT);
    validate(dst,fp16,true);
    if (!sameSize(prevProcessed,dst) || !sameSize(vectors,dst))
        throw std::invalid_argument("Inconsistent Half Rate model dimensions");
    if (!impl_) impl_=std::make_unique<Impl>(gpu_);
    impl_->run(prevRaw,currentRaw,vectors,prevProcessed,dst,0.f,{});
}

void Synthesis::interpolate(ID3D12Resource* prev, ID3D12Resource* current, ID3D12Resource* vectors,
                            ID3D12Resource* dst, float fraction, std::span<const HudRegion> hud) {
    validate(prev,rgba);
    validate(current,rgba);
    validate(vectors,DXGI_FORMAT_R16G16_FLOAT);
    validate(dst,rgba,true);
    if (!(fraction>0 && fraction<1) || !sameSize(prev,dst) || !sameSize(current,dst))
        throw std::invalid_argument("Invalid interpolation interval");
    if (!impl_) impl_=std::make_unique<Impl>(gpu_);
    impl_->run(prev,current,vectors,prev,dst,fraction,hud);
}
} // namespace lens
