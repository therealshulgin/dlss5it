#include "motion.hpp"

#include <d3dcompiler.h>
#include <cstring>
#include <format>
#include <stdexcept>

namespace lens {
namespace {
using Microsoft::WRL::ComPtr;
constexpr auto idle = D3D12_RESOURCE_STATE_COMMON;
constexpr auto read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr auto from = D3D12_RESOURCE_STATE_COPY_SOURCE;
constexpr auto to = D3D12_RESOURCE_STATE_COPY_DEST;
constexpr auto vectorFormat = DXGI_FORMAT_R16G16_FLOAT;
constexpr float cutThreshold = 0.16f;

constexpr char shader[] = R"HLSL(
Texture2D<float4> current : register(t0);
Texture2D<float4> previous : register(t1);
RWTexture2D<float2> vectors : register(u0);
RWStructuredBuffer<float> score : register(u1);
SamplerState linearClamp : register(s0);

// A single group compares 256 patches of the raw images, with 4x4 taps per
// patch. Average before taking the absolute value to tolerate local motion.
groupshared float change[256];
[numthreads(16, 16, 1)]
void detect(uint3 id : SV_GroupThreadID, uint index : SV_GroupIndex) {
    float3 delta = 0;
    [unroll] for (int j = 0; j < 4; ++j) {
        [unroll] for (int i = 0; i < 4; ++i) {
            float2 uv = (id.xy * 4 + float2(i, j) + 0.5) / 64;
            delta += current.SampleLevel(linearClamp, uv, 0).rgb -
                      previous.SampleLevel(linearClamp, uv, 0).rgb;
        }
    }
    delta = abs(delta);
    change[index] = max(max(delta.r, delta.g), delta.b) / 16;
    [unroll] for (uint stride = 128; stride; stride /= 2) {
        GroupMemoryBarrierWithGroupSync();
        if (index < stride) change[index] += change[index + stride];
    }
    if (index == 0) score[0] = change[0] / 256;
}

// All candidates read the same cache, independent of the capture resolution.
// Work in the model's grid, so no additional MVecScale is needed at half size.
groupshared float past[32 * 32];
groupshared float tile[256];
groupshared uint packed[256];

float luma(Texture2D<float4> tex, float2 uv) {
    return dot(tex.SampleLevel(linearClamp, uv, 0).rgb, float3(0.2126,0.7152,0.0722));
}
[numthreads(16, 16, 1)]
void matchBlock(uint3 group : SV_GroupID, uint3 id : SV_GroupThreadID, uint index : SV_GroupIndex) {
    uint2 size;
    vectors.GetDimensions(size.x, size.y);
    uint2 pixel = group.xy * 16 + id.xy;
    tile[index] = luma(current, (pixel + 0.5) / size);
    [unroll] for (uint n = 0; n < 4; ++n) {
        uint p = index + 256 * n;
        float2 pos = group.xy * 16 + uint2(p % 32, p / 32);
        past[p] = luma(previous, (pos - 7.5) / size);
    }
    GroupMemoryBarrierWithGroupSync();

    // One thread per displacement. 64 staggered samples, distance penalty
    // and a deterministic tie break biased toward the stationary candidate.
    int2 mv = int2(id.xy) - 8;
    float sad = 0;
    [unroll] for (uint j = 0; j < 16; j += 2) {
        [unroll] for (uint i = 0; i < 16; i += 2) {
            uint x = i + ((j / 2) & 1);
            uint y = j + ((i / 2) & 1);
            sad += abs(tile[y * 16 + x] - past[(y + id.y) * 32 + x + id.x]);
        }
    }
    uint cost = uint(sad * 4096) + 32 * (abs(mv.x) + abs(mv.y));
    // Keep symmetric offsets [-7,7]. Lane 136 holds the zero-motion cost,
    // untouched by the reduction which only writes lanes 0 through 127.
    packed[index] = any(id.xy == 0) ? 0xffffffffu : (cost << 8) | index;
    [unroll] for (uint stride = 128; stride; stride /= 2) {
        GroupMemoryBarrierWithGroupSync();
        if (index < stride) packed[index] = min(packed[index], packed[index + stride]);
    }
    GroupMemoryBarrierWithGroupSync();
    uint best = packed[0] & 255;
    float error = (packed[0] >> 8) / (64.0 * 4096.0);
    float still = (packed[136] >> 8) / (64.0 * 4096.0);
    int2 offset = int2(best % 16, best / 16) - 8;
    // Suppress poor matches, textureless blocks and uncovered borders.
    if (error > 0.08 || error >= still * 0.8 ||
        any(int2(pixel) + offset < 0) || any(int2(pixel) + offset >= int2(size))) offset = 0;
    if (all(pixel < size)) vectors[pixel] = float2(offset);
}
)HLSL";

void check(HRESULT hr, const char* stage, ID3DBlob* errors = nullptr) {
    if (FAILED(hr)) {
        const auto* detail = errors ? static_cast<const char*>(errors->GetBufferPointer()) : "";
        throw std::runtime_error(std::format("Motion {} (0x{:08X}) {}", stage, unsigned(hr), detail));
    }
}

// One scalar crosses to the CPU before choosing the DLSSNR.Reset flag.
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
    check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, cpu ? to : idle,
          nullptr, IID_PPV_ARGS(&result)), "score buffer");
    return result;
}
} // namespace

struct Motion::Impl {
    Gpu& gpu;
    ComPtr<ID3D12DescriptorHeap> slots;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> detect, match;
    Texture previous, vectors, score, readback;
    unsigned width = 0, height = 0;

    explicit Impl(Gpu& g) : gpu(g), score(scalar(g.device(), false)), readback(scalar(g.device(), true)) {
        auto* device = gpu.device();
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = 3;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&slots)), "heap");
        const D3D12_DESCRIPTOR_RANGE ranges[] = {
            {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0},
            {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 2}
        };
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[0].DescriptorTable = {2, ranges};
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[1].Descriptor = {1, 0};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.MaxAnisotropy = 1;
        D3D12_ROOT_SIGNATURE_DESC signature{};
        signature.NumParameters = 2;
        signature.pParameters = params;
        signature.NumStaticSamplers = 1;
        signature.pStaticSamplers = &sampler;
        ComPtr<ID3DBlob> bytes, errors;
        auto hr = D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, &bytes, &errors);
        check(hr, "serialize root", errors.Get());
        check(device->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(),
                                          IID_PPV_ARGS(&root)), "create root");
        const auto compile = [&](const char* entry, ID3D12PipelineState** pipeline) {
            hr = D3DCompile(shader, sizeof(shader)-1, "motion.hlsl", nullptr, nullptr, entry, "cs_5_1",
                            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                            bytes.ReleaseAndGetAddressOf(), errors.ReleaseAndGetAddressOf());
            check(hr, entry, errors.Get());
            D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
            desc.pRootSignature = root.Get();
            desc.CS = {bytes->GetBufferPointer(), bytes->GetBufferSize()};
            check(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(pipeline)), "create pipeline");
        };
        compile("detect", detect.GetAddressOf());
        compile("matchBlock", match.GetAddressOf());
    }

    MotionResult analyze(ID3D12Resource* raw, unsigned w, unsigned h, bool reset, bool estimate) {
        const auto d = raw->GetDesc();
        if (!previous || previous->GetDesc().Width != d.Width || previous->GetDesc().Height != d.Height ||
            previous->GetDesc().Format != d.Format) {
            previous = gpu.make(UINT(d.Width), d.Height, d.Format);
            reset = true;
        }
        if (w != width || h != height) {
            reset = true;
            vectors.Reset();
            width = w;
            height = h;
        }
        if (estimate && !vectors) vectors = gpu.make(w, h, vectorFormat, true);
        auto* device = gpu.device();
        const auto stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        auto slot = slots->GetCPUDescriptorHandleForHeapStart();
        for (auto* tex : {raw, previous.Get()}) {
            device->CreateShaderResourceView(tex, nullptr, slot);
            slot.ptr += stride;
        }
        D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format = vectorFormat;
        view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        device->CreateUnorderedAccessView(vectors.Get(), nullptr, &view, slot);

        auto* cmd = gpu.begin();
        if (!reset) {
            ID3D12DescriptorHeap* heaps[] = {slots.Get()};
            cmd->SetDescriptorHeaps(1, heaps);
            cmd->SetComputeRootSignature(root.Get());
            cmd->SetComputeRootDescriptorTable(0, slots->GetGPUDescriptorHandleForHeapStart());
            cmd->SetComputeRootUnorderedAccessView(1, score->GetGPUVirtualAddress());
            transition(cmd, raw, idle, read);
            transition(cmd, previous.Get(), idle, read);
            transition(cmd, score.Get(), idle, write);
            cmd->SetPipelineState(detect.Get());
            cmd->Dispatch(1, 1, 1);
            if (estimate) {
                transition(cmd, vectors.Get(), idle, write);
                cmd->SetPipelineState(match.Get());
                cmd->Dispatch((w+15)/16, (h+15)/16, 1);
                transition(cmd, vectors.Get(), write, idle);
            }
            transition(cmd, score.Get(), write, from);
            cmd->CopyBufferRegion(readback.Get(), 0, score.Get(), 0, sizeof(float));
            transition(cmd, score.Get(), from, idle);
        }
        transition(cmd, raw, reset ? idle : read, from);
        transition(cmd, previous.Get(), reset ? idle : read, to);
        cmd->CopyResource(previous.Get(), raw);
        transition(cmd, previous.Get(), to, idle);
        transition(cmd, raw, from, idle);
        MotionResult result;
        result.ms = gpu.finish();
        if (!reset) {
            const D3D12_RANGE readRange{0, sizeof(float)}, noWrites{};
            void* ptr = nullptr;
            check(readback->Map(0, &readRange, &ptr), "read score");
            std::memcpy(&result.score, ptr, sizeof(float));
            readback->Unmap(0, &noWrites);
            result.cut = result.score >= cutThreshold;
            if (estimate && !result.cut) result.vectors = vectors.Get();
        }
        return result;
    }
};

Motion::Motion(Gpu& gpu) : gpu_(gpu) {}
Motion::~Motion() = default;

MotionResult Motion::analyze(ID3D12Resource* raw, unsigned width, unsigned height, bool reset, bool estimate) {
    if (!raw || !width || !height || width > 8192 || height > 8192)
        throw std::invalid_argument("Invalid motion input");
    const auto d = raw->GetDesc();
    if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.DepthOrArraySize != 1 || d.MipLevels != 1 ||
        d.SampleDesc.Count != 1 || (d.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ||
        (d.Format != DXGI_FORMAT_B8G8R8A8_UNORM && d.Format != DXGI_FORMAT_R8G8B8A8_UNORM))
        throw std::invalid_argument("Motion requires single-sample SDR RGBA8 or BGRA8");
    if (!impl_) impl_ = std::make_unique<Impl>(gpu_);
    return impl_->analyze(raw, width, height, reset, estimate);
}

void Motion::clear() {
    if (impl_) {
        impl_->previous.Reset();
        impl_->vectors.Reset();
    }
}
} // namespace lens
