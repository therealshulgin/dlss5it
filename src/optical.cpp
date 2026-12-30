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

using Scores = float[3];
Texture scoreBuffer(ID3D12Device* device, bool cpu) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = cpu ? D3D12_HEAP_TYPE_READBACK : D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = sizeof(Scores);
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

void validate(ID3D12Resource* raw, unsigned width, unsigned height) {
    if (!raw || !width || !height || width>8192 || height>8192)
        throw std::invalid_argument("Optical Flow · dimensions invalides.");
    const auto d = raw->GetDesc();
    if (d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.DepthOrArraySize!=1 || d.MipLevels!=1 ||
        d.SampleDesc.Count!=1 || (d.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ||
        (d.Format!=DXGI_FORMAT_B8G8R8A8_UNORM && d.Format!=DXGI_FORMAT_R8G8B8A8_UNORM))
        throw std::invalid_argument("Optical Flow · image SDR RGBA8 ou BGRA8 requise.");
}
} // namespace

struct OpticalFlow::Impl {
    Gpu& gpu;
    optical::Driver driver;
    std::unique_ptr<optical::Session> session;
    ComPtr<ID3D12DescriptorHeap> slots;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pack, detect, compare, unpack;
    Texture score, readback, lastRaw;
    D3D12_RESOURCE_DESC last{};

    explicit Impl(Gpu& g) : gpu(g), driver(g.device()->GetAdapterLuid()),
        score(scoreBuffer(g.device(),false)), readback(scoreBuffer(g.device(),true)) {
        auto* device = gpu.device();
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = 6;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&slots)),"descriptor heap");
        const D3D12_DESCRIPTOR_RANGE ranges[] = {
            {D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0},
            {D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,0,0,1},
            {D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,3,0,2}
        };
        D3D12_ROOT_PARAMETER params[6]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[0].DescriptorTable = {3,ranges};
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
        compile("comparePixels",compare.GetAddressOf());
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

    void bindFrame(ID3D12GraphicsCommandList* cmd, bool anchor) {
        auto& s = *session;
        auto table = slots->GetGPUDescriptorHandleForHeapStart();
        if (anchor) table.ptr += 3 * gpu.device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        const auto frame = anchor ? 1-s.current : s.current;
        cmd->SetComputeRootDescriptorTable(0,table);
        cmd->SetComputeRootShaderResourceView(1,s.frames[1-frame].buffer->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(3,s.frames[frame].buffer->GetGPUVirtualAddress());
    }

    ID3D12GraphicsCommandList* begin(bool stabilize, bool anchor = false) {
        auto& s = *session;
        auto* cmd = gpu.begin();
        ID3D12DescriptorHeap* heaps[] = {slots.Get()};
        cmd->SetDescriptorHeaps(1,heaps);
        cmd->SetComputeRootSignature(root.Get());
        bindFrame(cmd,anchor);
        cmd->SetComputeRootShaderResourceView(2,s.field.buffer->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(4,score->GetGPUVirtualAddress());
        const UINT constants[] = {s.w,s.h,s.paddedW,s.paddedH,UINT(stabilize),s.cell};
        cmd->SetComputeRoot32BitConstants(5,UINT(std::size(constants)),constants,0);
        return cmd;
    }

    MotionResult analyze(ID3D12Resource* raw, unsigned w, unsigned h,
                         bool reset, bool stabilize, bool quality, ID3D12Resource* anchor, History history) {
        optical::Driver::ScopedContext scope(driver);
        const auto cell = quality ? 1u : 4u;
        if (!session || w!=session->w || h!=session->h || cell!=session->cell) {
            session.reset();
            session = std::make_unique<optical::Session>(driver,cell);
            session->init(gpu,w,h);
        }
        auto& s = *session;
        const auto d = raw->GetDesc();
        if (!anchor) reset |= !s.valid || d.Width!=last.Width || d.Height!=last.Height || d.Format!=last.Format;
        // Native-size packFrame already stores every byte in the two OF buffers.
        // Only scaled motion with interpolation needs another full-size texture.
        const bool scaled = d.Width!=w || d.Height!=h;
        const bool compareExact = !reset && history==History::Compare && (!scaled || lastRaw);
        if (!scaled || history==History::Off) lastRaw.Reset();
        else if (!lastRaw || d.Width!=last.Width || d.Height!=last.Height || d.Format!=last.Format)
            lastRaw=gpu.make(UINT(d.Width),d.Height,d.Format);
        auto* current = s.frames[s.current].buffer.Get();
        auto* previous = s.frames[1-s.current].buffer.Get();
        auto* device = gpu.device();
        auto slot = slots->GetCPUDescriptorHandleForHeapStart();
        const auto stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        for (auto* tex : {raw,anchor}) {
            if (!tex) break;
            device->CreateShaderResourceView(tex,nullptr,slot);
            slot.ptr += stride;
            device->CreateUnorderedAccessView(s.vectors.Get(),nullptr,nullptr,slot);
            slot.ptr += stride;
            device->CreateShaderResourceView(lastRaw ? lastRaw.Get() : tex,nullptr,slot);
            slot.ptr += stride;
        }

        // Pack both endpoints on the same list. Distinct descriptor tables
        // keep the anchor's SRV intact when recording the current dispatch.
        auto* cmd = begin(stabilize,anchor!=nullptr);
        cmd->SetPipelineState(pack.Get());
        if (anchor) {
            transition(cmd,anchor,idle,read);
            transition(cmd,previous,idle,write);
            cmd->Dispatch((s.paddedW+15)/16,(s.paddedH+15)/16,1);
            transition(cmd,previous,write,idle);
            transition(cmd,anchor,read,idle);
            bindFrame(cmd,false);
        }
        transition(cmd,raw,idle,read);
        transition(cmd,current,idle,write);
        cmd->Dispatch((s.paddedW+15)/16,(s.paddedH+15)/16,1);
        if (!reset) {
            D3D12_RESOURCE_BARRIER written{};
            written.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            written.UAV.pResource = current;
            cmd->ResourceBarrier(1,&written);
            transition(cmd,previous,idle,read);
            transition(cmd,score.Get(),idle,write);
            cmd->SetPipelineState(detect.Get());
            cmd->Dispatch(1,1,1);
            if (compareExact) {
                written.UAV.pResource=score.Get();
                cmd->ResourceBarrier(1,&written);
                if (lastRaw) transition(cmd,lastRaw.Get(),idle,read);
                cmd->SetPipelineState(compare.Get());
                cmd->Dispatch((UINT(d.Width)+15)/16,(d.Height+15)/16,1);
                if (lastRaw) transition(cmd,lastRaw.Get(),read,idle);
            }
            transition(cmd,previous,read,idle);
            transition(cmd,score.Get(),write,from);
            cmd->CopyBufferRegion(readback.Get(),0,score.Get(),0,sizeof(Scores));
            transition(cmd,score.Get(),from,idle);
        }
        if (lastRaw) {
            transition(cmd,raw,read,from);
            transition(cmd,lastRaw.Get(),idle,to);
            cmd->CopyResource(lastRaw.Get(),raw);
            transition(cmd,lastRaw.Get(),to,idle);
            transition(cmd,raw,from,idle);
        } else transition(cmd,raw,read,idle);
        transition(cmd,current,write,idle);
        gpu.finish();

        MotionResult result;
        if (!reset) {
            const D3D12_RANGE readRange{0,sizeof(Scores)}, noWrites{};
            void* ptr = nullptr;
            check(readback->Map(0,&readRange,&ptr),"map cut score");
            Scores values;
            std::memcpy(values,ptr,sizeof(values));
            readback->Unmap(0,&noWrites);
            result.score = values[0];
            result.activity = values[1];
            result.cut = result.score >= 0.16f;
            result.unchanged = compareExact && !values[1] && !values[2];
            // The input slot was packed, but never transferred to CUDA. Keep
            // the previous endpoint and the NVIDIA temporal hints in sync.
            if (result.unchanged) return result;
        }
        if (anchor) {
            s.valid = false;
            if (result.cut) return result;
            // Same CUDA stream as the current upload and nvOFExecute.
            s.frames[1-s.current].transfer(driver,s.input,s.paddedW,s.paddedH,false);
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
        s.valid = !anchor;
        return result;
    }
};

OpticalFlow::OpticalFlow(Gpu& gpu) : gpu_(gpu) {}
OpticalFlow::~OpticalFlow() = default;
void OpticalFlow::clear() { impl_.reset(); }

MotionResult OpticalFlow::analyze(ID3D12Resource* raw, unsigned width, unsigned height,
                                  bool reset, bool stabilize, bool quality, History history) {
    return evaluate(raw,width,height,reset,stabilize,quality,nullptr,history);
}

MotionResult OpticalFlow::analyzePair(ID3D12Resource* anchor, ID3D12Resource* raw,
                                      unsigned width, unsigned height, bool quality) {
    validate(anchor,width,height);
    return evaluate(raw,width,height,false,true,quality,anchor,History::Off);
}

MotionResult OpticalFlow::evaluate(ID3D12Resource* raw, unsigned width, unsigned height,
                                   bool reset, bool stabilize, bool quality, ID3D12Resource* anchor, History history) {
    validate(raw,width,height);
    if (anchor && (anchor->GetDesc().Width!=raw->GetDesc().Width || anchor->GetDesc().Height!=raw->GetDesc().Height))
        throw std::invalid_argument("Optical Flow · tailles d’images incompatibles.");
    const auto started = std::chrono::steady_clock::now();
    if (!impl_) impl_ = std::make_unique<Impl>(gpu_);
    try {
        auto result = impl_->analyze(raw,width,height,reset,stabilize,quality,anchor,history);
        result.ms = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
        return result;
    } catch (...) {
        gpu_.discard();
        clear();
        throw;
    }
}
} // namespace lens
