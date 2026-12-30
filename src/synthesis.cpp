#include "synthesis.hpp"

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
    UINT useTiles, detached;
};
constexpr UINT words = sizeof(Arguments)/sizeof(UINT);
static_assert(maxHudRegions == 4 && words == 22);

#include "synthesis_cs.hpp"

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
    Texture tiles;
    unsigned tileWidth=0,tileHeight=0;
    ID3D12Resource* lastField=nullptr;
    float lastPhase=0;

    explicit Impl(Gpu& device) : gpu(device) {
        auto* d=gpu.device();
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors=6;
        heap.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(d->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&slots)),"descriptors");
        const D3D12_DESCRIPTOR_RANGE ranges[]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,4,0,0,0},
                                               {D3D12_DESCRIPTOR_RANGE_TYPE_UAV,2,0,0,4}};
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
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature=root.Get();
        desc.CS={synthesisBytecode,sizeof(synthesisBytecode)};
        check(d->CreateComputePipelineState(&desc,IID_PPV_ARGS(&pipeline)),"pipeline");
    }

    void releasePair() noexcept {
        tiles.Reset();
        tileWidth=tileHeight=0;
        lastField=nullptr;
    }

    void reserveTiles(UINT width, UINT height) {
        // A single uint per 4 x 4 output tile, independent of the number of
        // phases. Keep the original local search if the allocation fails.
        const auto w=(width+3)/4, h=(height+3)/4;
        if (w==tileWidth && h==tileHeight) return;
        releasePair();
        tileWidth=w;
        tileHeight=h;
        try {
            const auto budget=gpu.memory();
            if (budget.Budget && budget.CurrentUsage+4ull*w*h+16*1024*1024>budget.Budget) return;
            tiles=gpu.make(w,h,DXGI_FORMAT_R32_UINT,true);
        } catch (const std::exception&) {
            if (FAILED(gpu.device()->GetDeviceRemovedReason())) throw;
        }
    }

    void run(ID3D12Resource* prev, ID3D12Resource* current, ID3D12Resource* vectors,
             ID3D12Resource* processed, ID3D12Resource* dst, float fraction,
             std::span<const HudRegion> hud,bool continuePair=false,Reuse policy=Reuse::HalfRate) {
        const auto size=dst->GetDesc();
        Arguments args{UINT(size.Width),size.Height,fraction,UINT(hud.size()),{},0,
                       UINT(policy==Reuse::Detached)};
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
        if (fraction) reserveTiles(args.width,args.height);
        auto* map=fraction ? tiles.Get() : nullptr;
        args.useTiles=map!=nullptr;
        D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format=DXGI_FORMAT_R32_UINT;
        view.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
        slot.ptr+=stride;
        device->CreateUnorderedAccessView(map,nullptr,&view,slot);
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
        if (map) {
            transition(cmd,map,idle,write);
            if (!continuePair || lastField!=vectors || fraction<=lastPhase) {
                D3D12_RESOURCE_BARRIER fence{};
                fence.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
                fence.UAV.pResource=map;
                auto phase=[&](float t) {
                    cmd->SetComputeRoot32BitConstants(1,1,&t,offsetof(Arguments,fraction)/sizeof(UINT));
                };
                // Clear, scatter and resolve on the same list. No extra CPU wait.
                phase(-1);
                cmd->Dispatch((tileWidth+7)/8,(tileHeight+7)/8,1);
                cmd->ResourceBarrier(1,&fence);
                phase(-2);
                const auto grid=vectors->GetDesc();
                cmd->Dispatch((UINT(grid.Width)+7)/8,(grid.Height+7)/8,1);
                cmd->ResourceBarrier(1,&fence);
                phase(fraction);
            }
        }
        cmd->Dispatch((args.width+7)/8,(args.height+7)/8,1);
        if (map) transition(cmd,map,write,idle);
        transition(cmd,dst,write,idle);
        for (auto* tex:inputs) if (tex) transition(cmd,tex,read,idle);
        lastField=nullptr;
        gpu.finish();
        lastField=map ? vectors : nullptr;
        lastPhase=fraction;
    }
};

Synthesis::Synthesis(Gpu& gpu) : gpu_(gpu) {}
Synthesis::~Synthesis()=default;

void Synthesis::prepare() {
    if (!impl_) impl_=std::make_unique<Impl>(gpu_);
}
void Synthesis::releasePair() noexcept {
    if (impl_) impl_->releasePair();
}

void Synthesis::reuse(ID3D12Resource* prevRaw, ID3D12Resource* prevProcessed,
                      ID3D12Resource* currentRaw, ID3D12Resource* vectors, ID3D12Resource* dst,
                      Reuse policy) {
    validate(prevRaw,DXGI_FORMAT_UNKNOWN);
    validate(currentRaw,DXGI_FORMAT_UNKNOWN);
    validate(prevProcessed,fp16);
    validate(vectors,DXGI_FORMAT_R16G16_FLOAT);
    validate(dst,fp16,true);
    if (!sameSize(prevProcessed,dst) || !sameSize(vectors,dst))
        throw std::invalid_argument("Inconsistent Half Rate model dimensions");
    prepare();
    impl_->run(prevRaw,currentRaw,vectors,prevProcessed,dst,0.f,{},false,policy);
}

void Synthesis::interpolate(ID3D12Resource* prev, ID3D12Resource* current, ID3D12Resource* vectors,
                            ID3D12Resource* dst, float fraction, std::span<const HudRegion> hud,bool continuePair) {
    validate(prev,rgba);
    validate(current,rgba);
    validate(vectors,DXGI_FORMAT_R16G16_FLOAT);
    validate(dst,rgba,true);
    if (!(fraction>0 && fraction<1) || !sameSize(prev,dst) || !sameSize(current,dst))
        throw std::invalid_argument("Invalid interpolation interval");
    prepare();
    impl_->run(prev,current,vectors,prev,dst,fraction,hud,continuePair);
}
} // namespace lens
