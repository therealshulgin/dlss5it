#include "optical.hpp"
#include "optical_driver.hpp"
#include "optical_shader.hpp"
#include <chrono>
#include <d3dcompiler.h>

namespace lens {
namespace {
using Microsoft::WRL::ComPtr;
using optical::check;
constexpr auto idle = D3D12_RESOURCE_STATE_COMMON;
constexpr auto read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr auto from = D3D12_RESOURCE_STATE_COPY_SOURCE;
constexpr auto to = D3D12_RESOURCE_STATE_COPY_DEST;

Texture scalar(ID3D12Device* device, bool cpu) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = cpu ? D3D12_HEAP_TYPE_READBACK : D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = sizeof(float);
    desc.Height = desc.SampleDesc.Count = 1;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (!cpu) desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    Texture result;
    check(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,cpu ? to : idle,
          nullptr,IID_PPV_ARGS(&result)),"score buffer");
    return result;
}

const char* detail(ID3DBlob* errors) {
    return errors ? static_cast<const char*>(errors->GetBufferPointer()) : "";
}
} // namespace

struct OpticalFlow::Impl {
    Gpu& gpu;
    optical::Driver driver;
    std::unique_ptr<optical::Session> session;
    ComPtr<ID3D12DescriptorHeap> slots;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pack, detect, unpack;
    Texture score, readback;
    D3D12_RESOURCE_DESC last{};

    explicit Impl(Gpu& g) : gpu(g), driver(g.device()->GetAdapterLuid()),
        score(scalar(g.device(),false)), readback(scalar(g.device(),true)) {
        auto* device = gpu.device();
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = 2;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&slots)),"descriptor heap");
        const D3D12_DESCRIPTOR_RANGE ranges[] = {
            {D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0},
            {D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,0,0,1}
        };
        D3D12_ROOT_PARAMETER params[6]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[0].DescriptorTable = {2,ranges};
        for (UINT i=1; i<=4; ++i) {
            params[i].ParameterType = i<=2 ? D3D12_ROOT_PARAMETER_TYPE_SRV : D3D12_ROOT_PARAMETER_TYPE_UAV;
            params[i].Descriptor = {i<=2 ? i : i-2,0};
        }
        params[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[5].Constants = {0,0,6};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.MaxAnisotropy = 1;
        D3D12_ROOT_SIGNATURE_DESC signature{};
        signature.NumParameters = UINT(std::size(params));
        signature.pParameters = params;
        signature.NumStaticSamplers = 1;
        signature.pStaticSamplers = &sampler;
        ComPtr<ID3DBlob> bytes, errors;
        auto hr = D3D12SerializeRootSignature(&signature,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,&errors);
        check(hr,"serialize root",detail(errors.Get()));
        check(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),
                                          IID_PPV_ARGS(&root)),"create root");
        const auto compile = [&](const char* entry, ID3D12PipelineState** pipeline) {
            hr = D3DCompile(optical::shader,sizeof(optical::shader)-1,"optical.hlsl",nullptr,nullptr,
                            entry,"cs_5_1",D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,
                            0,bytes.ReleaseAndGetAddressOf(),errors.ReleaseAndGetAddressOf());
            check(hr,entry,detail(errors.Get()));
            D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
            desc.pRootSignature = root.Get();
            desc.CS = {bytes->GetBufferPointer(),bytes->GetBufferSize()};
            check(device->CreateComputePipelineState(&desc,IID_PPV_ARGS(pipeline)),"create pipeline");
        };
        compile("packFrame",pack.GetAddressOf());
        compile("detect",detect.GetAddressOf());
        compile("unpackFlow",unpack.GetAddressOf());
    }

    ~Impl() {
        if (!session) return;
        try {
            optical::Driver::ScopedContext scope(driver);
            session.reset();
        } catch (...) {
            // The context itself may be unavailable during device loss.
            session.reset();
        }
    }

    ID3D12GraphicsCommandList* begin(bool stabilize) {
        auto& s = *session;
        auto* cmd = gpu.begin();
        ID3D12DescriptorHeap* heaps[] = {slots.Get()};
        cmd->SetDescriptorHeaps(1,heaps);
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetComputeRootDescriptorTable(0,slots->GetGPUDescriptorHandleForHeapStart());
        cmd->SetComputeRootShaderResourceView(1,s.frames[1-s.current].buffer->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(2,s.field.buffer->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(3,s.frames[s.current].buffer->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(4,score->GetGPUVirtualAddress());
        const UINT constants[] = {s.w,s.h,s.paddedW,s.paddedH,UINT(stabilize),s.cell};
        cmd->SetComputeRoot32BitConstants(5,UINT(std::size(constants)),constants,0);
        return cmd;
    }

    MotionResult analyze(ID3D12Resource* raw, unsigned w, unsigned h,
                         bool reset, bool stabilize, bool quality) {
        optical::Driver::ScopedContext scope(driver);
        const auto cell = quality ? 1u : 4u;
        if (!session || w!=session->w || h!=session->h || cell!=session->cell) {
            session.reset();
            session = std::make_unique<optical::Session>(driver,cell);
            session->init(gpu,w,h);
        }
        auto& s = *session;
        const auto d = raw->GetDesc();
        reset |= !s.valid || d.Width!=last.Width || d.Height!=last.Height || d.Format!=last.Format;
        auto* current = s.frames[s.current].buffer.Get();
        auto* previous = s.frames[1-s.current].buffer.Get();
        auto* device = gpu.device();
        auto slot = slots->GetCPUDescriptorHandleForHeapStart();
        device->CreateShaderResourceView(raw,nullptr,slot);
        slot.ptr += device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        device->CreateUnorderedAccessView(s.vectors.Get(),nullptr,nullptr,slot);

        auto* cmd = begin(stabilize);
        transition(cmd,raw,idle,read);
        transition(cmd,current,idle,write);
        cmd->SetPipelineState(pack.Get());
        cmd->Dispatch((s.paddedW+15)/16,(s.paddedH+15)/16,1);
        transition(cmd,raw,read,idle);
        if (!reset) {
            D3D12_RESOURCE_BARRIER written{};
            written.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            written.UAV.pResource = current;
            cmd->ResourceBarrier(1,&written);
            transition(cmd,previous,idle,read);
            transition(cmd,score.Get(),idle,write);
            cmd->SetPipelineState(detect.Get());
            cmd->Dispatch(1,1,1);
            transition(cmd,previous,read,idle);
            transition(cmd,score.Get(),write,from);
            cmd->CopyBufferRegion(readback.Get(),0,score.Get(),0,sizeof(float));
            transition(cmd,score.Get(),from,idle);
        }
        transition(cmd,current,write,idle);
        gpu.finish();

        MotionResult result;
        if (!reset) {
            const D3D12_RANGE readRange{0,sizeof(float)}, noWrites{};
            void* ptr = nullptr;
            check(readback->Map(0,&readRange,&ptr),"map cut score");
            std::memcpy(&result.score,ptr,sizeof(float));
            readback->Unmap(0,&noWrites);
            result.cut = result.score >= 0.16f;
        }
        s.run(reset || result.cut);
        if (!reset && !result.cut) {
            cmd = begin(stabilize);
            transition(cmd,s.field.buffer.Get(),idle,read);
            transition(cmd,current,idle,write);
            transition(cmd,previous,idle,read);
            transition(cmd,s.vectors.Get(),idle,write);
            cmd->SetPipelineState(unpack.Get());
            cmd->Dispatch((w+15)/16,(h+15)/16,1);
            transition(cmd,s.vectors.Get(),write,idle);
            transition(cmd,previous,read,idle);
            transition(cmd,current,write,idle);
            transition(cmd,s.field.buffer.Get(),read,idle);
            gpu.finish();
            result.vectors = s.vectors.Get();
        }
        last = d;
        s.current = 1-s.current;
        s.valid = true;
        return result;
    }
};

OpticalFlow::OpticalFlow(Gpu& gpu) : gpu_(gpu) {}
OpticalFlow::~OpticalFlow() = default;
void OpticalFlow::clear() { impl_.reset(); }

MotionResult OpticalFlow::analyze(ID3D12Resource* raw, unsigned width, unsigned height,
                                  bool reset, bool stabilize, bool quality) {
    if (!raw || !width || !height || width>8192 || height>8192)
        throw std::invalid_argument("Optical Flow · dimensions invalides.");
    const auto d = raw->GetDesc();
    if (d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.DepthOrArraySize!=1 || d.MipLevels!=1 ||
        d.SampleDesc.Count!=1 || (d.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ||
        (d.Format!=DXGI_FORMAT_B8G8R8A8_UNORM && d.Format!=DXGI_FORMAT_R8G8B8A8_UNORM))
        throw std::invalid_argument("Optical Flow · image SDR RGBA8 ou BGRA8 requise.");
    const auto started = std::chrono::steady_clock::now();
    if (!impl_) impl_ = std::make_unique<Impl>(gpu_);
    try {
        auto result = impl_->analyze(raw,width,height,reset,stabilize,quality);
        result.ms = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
        return result;
    } catch (...) {
        gpu_.discard();
        clear();
        throw;
    }
}
} // namespace lens
