#include "overlay_guard.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

namespace lens {
namespace {
using Microsoft::WRL::ComPtr;

// overlay_guard.hlsl, compiled ahead of time.
#include "overlay_guard_flow.hpp"
#include "overlay_guard_survey.hpp"
#include "overlay_guard_mark.hpp"
#include "overlay_guard_grow.hpp"
#include "overlay_guard_restore.hpp"

// Constants of overlay_guard.hlsl, in the same order.
struct Arguments {
    int width, height, columns, rows;
    unsigned cell;
    int side;
    float toField[2], toPixels[2];
    unsigned turn;
};

void check(HRESULT hr, const char* operation) {
    if (FAILED(hr)) throw std::runtime_error(std::format("Overlay guard {} (0x{:08X})", operation, unsigned(hr)));
}
} // namespace

OverlayGuard::OverlayGuard(Gpu& gpu) : gpu_(gpu) {
    auto* device=gpu.device();
    const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,10,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
    check(device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&views_)),"heap");
    const D3D12_DESCRIPTOR_RANGE ranges[]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,5,0,0,0},
                                          {D3D12_DESCRIPTOR_RANGE_TYPE_UAV,5,0,0,5}};
    D3D12_ROOT_PARAMETER parameters[2]{};
    parameters[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable={2,ranges};
    parameters[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[1].Constants={0,0,sizeof(Arguments)/4};
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter=D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    const D3D12_ROOT_SIGNATURE_DESC signature{2,parameters,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> bytes,errors;
    check(D3D12SerializeRootSignature(&signature,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,&errors),"root");
    check(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&root_)),"root");
    const D3D12_SHADER_BYTECODE code[passes]{{overlay_guard_flow,sizeof(overlay_guard_flow)},
                                             {overlay_guard_survey,sizeof(overlay_guard_survey)},
                                             {overlay_guard_mark,sizeof(overlay_guard_mark)},
                                             {overlay_guard_grow,sizeof(overlay_guard_grow)},
                                             {overlay_guard_restore,sizeof(overlay_guard_restore)}};
    for (int i=0;i<passes;++i) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature=root_.Get();
        desc.CS=code[i];
        check(device->CreateComputePipelineState(&desc,IID_PPV_ARGS(&state_[i])),"pipeline");
    }
}

void OverlayGuard::record(ID3D12GraphicsCommandList* list,CapturePair raw,ID3D12Resource* previousReal,
                          ID3D12Resource* currentReal,ID3D12Resource* vectors,ID3D12Resource* midpoint) {
    if (!list || !raw.previous || !raw.current || !previousReal || !currentReal || !vectors || !midpoint)
        throw std::invalid_argument("Overlay guard: missing texture");
    const auto image=midpoint->GetDesc(),field=vectors->GetDesc();
    const auto w=unsigned(image.Width),h=image.Height;
    for (auto* t:{raw.previous,raw.current,previousReal,currentReal})
        if (t->GetDesc().Width!=w || t->GetDesc().Height!=h) throw std::invalid_argument("Overlay guard: mismatched sizes");
    // Distances for a 1080-line image.
    const auto lines=[&](double at1080,int least) { return std::max(least,int(std::lround(at1080*h/1080.))); };
    const unsigned cell=lines(8,4),columns=(w+cell-1)/cell,rows=(h+cell-1)/cell;
    if (!marks_ || marks_->GetDesc().Width!=w || marks_->GetDesc().Height!=h) {
        marks_=gpu_.make(w,h,DXGI_FORMAT_R32_UINT,true);
        flows_=gpu_.make(columns,rows,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
        around_=gpu_.make(columns,rows,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
        sure_=gpu_.make(columns,rows,DXGI_FORMAT_R32_UINT,true);
        fresh_=true;
    }
    auto* device=gpu_.device();
    constexpr auto idle=D3D12_RESOURCE_STATE_COMMON, read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    constexpr auto write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    const auto stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto slot=views_->GetCPUDescriptorHandleForHeapStart();
    ID3D12Resource* inputs[]{raw.previous,raw.current,previousReal,currentReal,vectors};
    // A capture can also be the real endpoint. Transition each texture once.
    const auto first=[&](size_t i) { return std::find(inputs,inputs+i,inputs[i])==inputs+i; };
    for (size_t i=0;i<std::size(inputs);++i) {
        device->CreateShaderResourceView(inputs[i],nullptr,slot);
        slot.ptr+=stride;
        if (first(i)) transition(list,inputs[i],idle,read);
    }
    for (auto* t:{marks_.Get(),midpoint,flows_.Get(),around_.Get(),sure_.Get()}) {
        device->CreateUnorderedAccessView(t,nullptr,nullptr,slot);
        slot.ptr+=stride;
        transition(list,t,idle,write);
    }
    ID3D12DescriptorHeap* heaps[]{views_.Get()};
    list->SetDescriptorHeaps(1,heaps);
    list->SetComputeRootSignature(root_.Get());
    list->SetComputeRootDescriptorTable(0,views_->GetGPUDescriptorHandleForHeapStart());
    const float fx=float(field.Width)/w, fy=float(field.Height)/h;
    const Arguments arguments{int(w),int(h),int(columns),int(rows),cell,lines(4,2),{fx,fy},{1/fx,1/fy},turn_ | (fresh_ ? 2u : 0u)};
    fresh_=false;
    turn_^=1;
    list->SetComputeRoot32BitConstants(1,sizeof(arguments)/4,&arguments,0);
    for (int pass:{Flow,Survey,Mark,Grow,Restore}) {
        const bool coarse=pass==Flow || pass==Survey;
        list->SetPipelineState(state_[pass].Get());
        list->Dispatch(((coarse ? columns : w)+7)/8,((coarse ? rows : h)+7)/8,1);
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
        barrier.UAV.pResource=nullptr; // Every texture that a pass leaves to the next one.
        list->ResourceBarrier(1,&barrier);
    }
    for (auto* t:{marks_.Get(),midpoint,flows_.Get(),around_.Get(),sure_.Get()}) transition(list,t,write,idle);
    for (size_t i=0;i<std::size(inputs);++i) if (first(i)) transition(list,inputs[i],read,idle);
}

} // namespace lens
