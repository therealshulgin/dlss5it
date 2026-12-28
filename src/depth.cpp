#include "depth.hpp"
#include "nr_size.hpp"

#include <d3dcompiler.h>
#include <format>
#include <stdexcept>

namespace lens {
namespace {
using Microsoft::WRL::ComPtr;

// Heuristic for upright outdoor scenes. On similarly textured surfaces,
// contrast can fall with distance. Height in the image supplies a weaker
// ground-plane prior. Uniform patches have no evidence and stay neutral.
constexpr char shader[]=R"HLSL(
Texture2D<float4> capture : register(t0);
RWTexture2D<float> depth : register(u0);
SamplerState pointClamp : register(s0);

float luma(float2 uv) {
    float3 c=saturate(capture.SampleLevel(pointClamp,uv,0).rgb);
    return dot(c,float3(.2126,.7152,.0722));
}

[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint2 size,source;
    depth.GetDimensions(size.x,size.y);
    if (any(id.xy>=size)) return;
    capture.GetDimensions(source.x,source.y);
    // Measure contrast before filtering. Blending colours at fractional
    // texel positions destroys fine detail at e.g. half resolution. Choose
    // one source lattice for all taps, even at exact texel boundaries.
    uint2 pixel=(2*id.xy+1)*source/(2*size);
    float2 uv=(pixel+.5)/source;
    float center=luma(uv);
    // Work in source pixels so an automatic NR scale change does not also
    // change the size of the contrast neighbourhood. Use two spatial scales.
    float r=max(1.,round(min(source.x,source.y)/460.0));
    float offsets[5]={-2*r-1,-r,0,r,2*r+1};
    float sum=0,squares=0;
    [unroll] for (int j=0;j<5;++j) {
        [unroll] for (int i=0;i<5;++i) {
            float delta=luma(uv+float2(offsets[i],offsets[j])/source)-center;
            sum+=delta;
            squares+=delta*delta;
        }
    }
    float mean=sum/25;
    float sigma=sqrt(max(0,squares/25-mean*mean));
    float confidence=smoothstep(.008,.025,sigma);
    float detail=2*smoothstep(.032,.195,sigma)-1;
    // DLSSNR.DepthInverted is set. Larger values mean closer. Stay away
    // from near/far extremes, particularly on text or specular highlights.
    depth[id.xy]=.5+confidence*(.20*detail+.08*(2*uv.y-1));
}
)HLSL";

void check(HRESULT hr,const char* op) {
    if (FAILED(hr)) throw std::runtime_error(std::format("Depth {} (0x{:08X})",op,unsigned(hr)));
}
} // namespace

struct DepthEstimator::Impl {
    ComPtr<ID3D12DescriptorHeap> slots;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    Texture result;
    ID3D12Resource* preparedSource=nullptr;

    explicit Impl(ID3D12Device* device) {
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors=2;
        heap.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&slots)),"descriptors");
        const D3D12_DESCRIPTOR_RANGE ranges[]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0},
                                               {D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,0,0,1}};
        D3D12_ROOT_PARAMETER table{};
        table.ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        table.DescriptorTable={2,ranges};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter=D3D12_FILTER_MIN_MAG_MIP_POINT;
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.MaxAnisotropy=1;
        D3D12_ROOT_SIGNATURE_DESC signature{1,&table,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> code,error;
        check(D3D12SerializeRootSignature(&signature,D3D_ROOT_SIGNATURE_VERSION_1,&code,&error),"signature");
        check(device->CreateRootSignature(0,code->GetBufferPointer(),code->GetBufferSize(),IID_PPV_ARGS(&root)),"root");
        auto hr=D3DCompile(shader,sizeof(shader)-1,"depth.hlsl",nullptr,nullptr,"main","cs_5_1",
                           D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,0,
                           code.ReleaseAndGetAddressOf(),error.ReleaseAndGetAddressOf());
        if (FAILED(hr) && error) throw std::runtime_error(static_cast<const char*>(error->GetBufferPointer()));
        check(hr,"shader");
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature=root.Get();
        desc.CS={code->GetBufferPointer(),code->GetBufferSize()};
        check(device->CreateComputePipelineState(&desc,IID_PPV_ARGS(&pipeline)),"pipeline");
    }
};

DepthEstimator::DepthEstimator(Gpu& gpu) : gpu_(gpu) {}
DepthEstimator::~DepthEstimator()=default;
void DepthEstimator::clear() {
    if (impl_) {
        impl_->preparedSource=nullptr;
        impl_->result.Reset();
    }
}

ID3D12Resource* DepthEstimator::prepare(ID3D12Resource* source,unsigned width,unsigned height) {
    if (!gpu_.retired()) throw std::logic_error("Depth calculation still in flight");
    NrSize{width,height}.requireSupported();
    if (!source || !width || !height || width>8192 || height>8192)
        throw std::invalid_argument("Invalid depth input or dimensions");
    const auto src=source->GetDesc();
    ComPtr<ID3D12Device> owner;
    if (src.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || src.DepthOrArraySize!=1 ||
        src.MipLevels!=1 || src.SampleDesc.Count!=1 || (src.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ||
        (src.Format!=DXGI_FORMAT_R8G8B8A8_UNORM && src.Format!=DXGI_FORMAT_B8G8R8A8_UNORM &&
         src.Format!=DXGI_FORMAT_R16G16B16A16_FLOAT) ||
        FAILED(source->GetDevice(IID_PPV_ARGS(&owner))) || owner.Get()!=gpu_.device())
        throw std::invalid_argument("Expected readable RGBA8, BGRA8 or RGBA16F on the same GPU device");
    if (!impl_) impl_=std::make_unique<Impl>(gpu_.device());
    auto& p=*impl_;
    if (!p.result || p.result->GetDesc().Width!=width || p.result->GetDesc().Height!=height)
        p.result=gpu_.make(width,height,DXGI_FORMAT_R32_FLOAT,true);

    p.preparedSource=source;
    return p.result.Get();
}

void DepthEstimator::record(ID3D12GraphicsCommandList* list,ID3D12Resource* source,ID3D12Resource* map) {
    if (!list || !source || !map || !impl_ || impl_->preparedSource!=source || impl_->result.Get()!=map)
        throw std::logic_error("Depth calculation must match the prepared textures");
    auto& p=*impl_;
    p.preparedSource=nullptr;
    const auto size=map->GetDesc();
    auto slot=p.slots->GetCPUDescriptorHandleForHeapStart();
    gpu_.device()->CreateShaderResourceView(source,nullptr,slot);
    slot.ptr+=gpu_.device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    gpu_.device()->CreateUnorderedAccessView(p.result.Get(),nullptr,nullptr,slot);
    ID3D12DescriptorHeap* heaps[]={p.slots.Get()};
    list->SetDescriptorHeaps(1,heaps);
    list->SetComputeRootSignature(p.root.Get());
    list->SetComputeRootDescriptorTable(0,p.slots->GetGPUDescriptorHandleForHeapStart());
    list->SetPipelineState(p.pipeline.Get());
    constexpr auto idle=D3D12_RESOURCE_STATE_COMMON;
    constexpr auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    constexpr auto write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    transition(list,source,idle,read);
    transition(list,p.result.Get(),idle,write);
    list->Dispatch((UINT(size.Width)+7)/8,(size.Height+7)/8,1);
    transition(list,p.result.Get(),write,idle);
    transition(list,source,read,idle);
}

ID3D12Resource* DepthEstimator::estimate(ID3D12Resource* source,unsigned width,unsigned height) {
    auto* result=prepare(source,width,height);
    record(gpu_.begin(),source,result);
    gpu_.finish();
    return result;
}
} // namespace lens
