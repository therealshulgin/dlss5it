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
RWStructuredBuffer<uint> score : register(u1);
SamplerState linearClamp : register(s0);

// A single group compares 256 patches of the raw images, with 4x4 taps per
// patch. Average before taking the absolute value to tolerate local motion.
groupshared float2 change[256];
[numthreads(16, 16, 1)]
void detect(uint3 id : SV_GroupThreadID, uint index : SV_GroupIndex) {
    float3 delta = 0;
    float activity = 0;
    [unroll] for (int j = 0; j < 4; ++j) {
        [unroll] for (int i = 0; i < 4; ++i) {
            float2 uv = (id.xy * 4 + float2(i, j) + 0.5) / 64;
            float3 d = current.SampleLevel(linearClamp, uv, 0).rgb -
                       previous.SampleLevel(linearClamp, uv, 0).rgb;
            delta += d;
            activity += max(max(abs(d.r), abs(d.g)), abs(d.b));
        }
    }
    delta = abs(delta);
    change[index] = float2(max(max(delta.r, delta.g), delta.b), activity) / 16;
    [unroll] for (uint stride = 128; stride; stride /= 2) {
        GroupMemoryBarrierWithGroupSync();
        if (index < stride) change[index] += change[index + stride];
    }
    if (index == 0) {
        score[0] = asuint(change[0].x / 256);
        score[1] = asuint(saturate(change[0].y / 256));
        score[2] = 0;
    }
}

// Capture APIs may timestamp the exact same crop again on the next refresh.
// A zero sampled activity is only a hint. Inspect the full source resolution
// before suppressing a publication, even with sub-resolution motion vectors.
[numthreads(16, 16, 1)]
void comparePixels(uint3 id : SV_DispatchThreadID) {
    if (score[1] != 0) return;
    uint w, h;
    current.GetDimensions(w, h);
    if (id.x >= w || id.y >= h) return;
    if (any(current.Load(int3(id.xy,0)).rgb != previous.Load(int3(id.xy,0)).rgb))
        InterlockedOr(score[2], asuint(1.0f));
}

// All candidates read the same cache, independent of the capture resolution.
// Work in the model's grid, so no additional MVecScale is needed at half size.
// Anchors can lag by several frames. Cover [-15,15] instead of [-7,7]
// with four candidates per lane, keeping the same 64 comparisons per lane.
#if defined(ANCHOR) || defined(LOCAL_WIDE)
static const uint span = 2;
#else
static const uint span = 1;
#endif
static const uint extent = 16 + 16 * span;
static const uint pitch = 2 * span;
static const uint taps = 256 / (pitch * pitch);
groupshared float past[extent * extent];
groupshared float tile[256];
#ifdef LOCAL_WIDE
groupshared uint2 packed[256];
#else
groupshared uint packed[256];
#endif
groupshared uint stationary;

float luma(Texture2D<float4> tex, float2 uv) {
    return dot(tex.SampleLevel(linearClamp, uv, 0).rgb, float3(0.2126,0.7152,0.0722));
}
[numthreads(16, 16, 1)]
void matchBlock(uint3 group : SV_GroupID, uint3 id : SV_GroupThreadID, uint index : SV_GroupIndex) {
    uint2 size;
    vectors.GetDimensions(size.x, size.y);
    uint2 pixel = group.xy * 16 + id.xy;
    tile[index] = luma(current, (pixel + 0.5) / size);
    [unroll] for (uint n = 0; n < extent * extent / 256; ++n) {
        uint p = index + 256 * n;
        float2 pos = group.xy * 16 + uint2(p % extent, p / extent);
        past[p] = luma(previous, (pos + 0.5 - 8 * span) / size);
    }
    GroupMemoryBarrierWithGroupSync();

    // Staggered samples, distance penalty and a deterministic tie break.
    uint minimum = 0xffffffffu;
    [unroll] for (uint k = 0; k < span * span; ++k) {
        uint2 q = id.xy + 16 * uint2(k % span, k / span);
        int2 mv = int2(q) - int(8 * span);
        float sad = 0;
        [unroll] for (uint j = 0; j < 16; j += pitch) {
            [unroll] for (uint i = 0; i < 16; i += pitch) {
                uint x = i + ((j / pitch) % pitch);
                uint y = j + ((i / pitch) % pitch);
                sad += abs(tile[y * 16 + x] - past[(y + q.y) * extent + x + q.x]);
            }
        }
        uint cost = uint(sad * 4096) + (taps / 2) * (abs(mv.x) + abs(mv.y));
#ifdef LOCAL_WIDE
        if (all(q > 0) && any(abs(mv)>7))
#else
        if (all(mv == 0)) stationary = cost;
        if (all(q > 0))
#endif
            minimum = min(minimum,(cost << 10) | (q.y << 5) | q.x);
    }
#ifdef LOCAL_WIDE
    // Keep the original 64-tap search around the centre unchanged. The
    // outer ring uses only 16 taps per candidate to nominate a challenger.
    uint2 local=id.xy+8;
    int2 delta=int2(id.xy)-8;
    float smallSad=0;
    [unroll] for (uint sy=0; sy<16; sy+=2) {
        [unroll] for (uint sx=0; sx<16; sx+=2) {
            uint x=sx+((sy/2)%2), y=sy+((sx/2)%2);
            smallSad+=abs(tile[y*16+x]-past[(y+local.y)*extent+x+local.x]);
        }
    }
    uint smallCost=uint(smallSad*4096)+32*(abs(delta.x)+abs(delta.y));
    if (all(delta==0)) stationary=smallCost;
    uint inner=(smallCost<<10)|(local.y<<5)|local.x;
    packed[index]=uint2(all(id.xy>0) ? inner : 0xffffffffu,minimum);
#else
    packed[index] = minimum;
#endif
    [unroll] for (uint stride = 128; stride; stride /= 2) {
        GroupMemoryBarrierWithGroupSync();
        if (index < stride) packed[index] = min(packed[index], packed[index + stride]);
    }
    GroupMemoryBarrierWithGroupSync();
#ifdef LOCAL_WIDE
    uint best=packed[0].x&1023;
    float error=(packed[0].x>>10)/(64*4096.0);
    float still=stationary/(64*4096.0);
    int2 offset=int2(best%32,best/32)-16;
    // Verify the long displacement over the entire block. In particular,
    // a few matching samples in a repeating texture must not dislodge a
    // good near match. Every lane participates, including edge padding.
    uint outer=packed[0].y&1023;
    uint2 farCell=uint2(outer%32,outer/32);
    int2 largeOffset=int2(farCell)-16;
    tile[index]=abs(tile[index]-past[(id.y+farCell.y)*extent+id.x+farCell.x]);
    [unroll] for (uint spanLeft=128; spanLeft; spanLeft/=2) {
        GroupMemoryBarrierWithGroupSync();
        if (index<spanLeft) tile[index]+=tile[index+spanLeft];
    }
    GroupMemoryBarrierWithGroupSync();
    float largeError=tile[0]/256+(abs(largeOffset.x)+abs(largeOffset.y))/8192.;
    if (largeError<error*.90 && largeError<.065) {
        offset=largeOffset;
        error=largeError;
    }
#else
    uint best = packed[0] & 1023;
    float error = (packed[0] >> 10) / (taps * 4096.0);
    float still = stationary / (taps * 4096.0);
    int2 offset = int2(best % 32, best / 32) - int(8 * span);
#endif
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

void validate(ID3D12Resource* raw, unsigned width, unsigned height) {
    if (!raw || !width || !height || width > 8192 || height > 8192)
        throw std::invalid_argument("Invalid motion input");
    const auto d = raw->GetDesc();
    if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.DepthOrArraySize != 1 || d.MipLevels != 1 ||
        d.SampleDesc.Count != 1 || (d.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ||
        (d.Format != DXGI_FORMAT_B8G8R8A8_UNORM && d.Format != DXGI_FORMAT_R8G8B8A8_UNORM))
        throw std::invalid_argument("Motion requires single-sample SDR RGBA8 or BGRA8");
}

// Read the cut score and activity together on the existing fence.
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
    check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, cpu ? to : idle,
          nullptr, IID_PPV_ARGS(&result)), "score buffer");
    return result;
}
} // namespace

struct Motion::Impl {
    Gpu& gpu;
    const bool paired;
    ComPtr<ID3D12DescriptorHeap> slots;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> detect, match, wideMatch, comparePixels;
    Texture previous, vectors, score, readback;
    unsigned width = 0, height = 0;
    uint64_t pendingScore=0;

    Impl(Gpu& g, bool pair) : gpu(g), paired(pair),
        score(scoreBuffer(g.device(), false)), readback(scoreBuffer(g.device(), true)) {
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
        compile("detect", detect.GetAddressOf());
        compile("matchBlock", match.GetAddressOf());
    }

    void compile(const char* entry,ID3D12PipelineState** pipeline,bool wide=false) {
        const D3D_SHADER_MACRO mode[] = {{wide ? "LOCAL_WIDE" : "ANCHOR","1"}, {nullptr,nullptr}};
        ComPtr<ID3DBlob> bytes,errors;
        const auto hr=D3DCompile(shader,sizeof(shader)-1,"motion.hlsl",(paired || wide) ? mode : nullptr,nullptr,
                                entry,"cs_5_1",D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,
                                0,bytes.GetAddressOf(),errors.GetAddressOf());
        check(hr,entry,errors.Get());
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature=root.Get();
        desc.CS={bytes->GetBufferPointer(),bytes->GetBufferSize()};
        check(gpu.device()->CreateComputePipelineState(&desc,IID_PPV_ARGS(pipeline)),"create pipeline");
    }

    MotionResult analyze(ID3D12Resource* raw, unsigned w, unsigned h, bool reset, bool estimate,
                         ID3D12Resource* anchor = nullptr,ID3D12GraphicsCommandList* batch = nullptr,
                         bool wide = false, bool compareExact = false) {
        pendingScore=0;
        if (wide && estimate && !wideMatch) compile("matchBlock",wideMatch.GetAddressOf(),true);
        if (compareExact && !comparePixels) compile("comparePixels",comparePixels.GetAddressOf());
        const auto d = raw->GetDesc();
        if (!anchor && (!previous || previous->GetDesc().Width != d.Width || previous->GetDesc().Height != d.Height ||
            previous->GetDesc().Format != d.Format)) {
            previous = gpu.make(UINT(d.Width), d.Height, d.Format);
            reset = true;
        }
        if (w != width || h != height) {
            reset = !anchor;
            vectors.Reset();
            width = w;
            height = h;
        }
        if (estimate && !vectors) vectors = gpu.make(w, h, vectorFormat, true);
        auto* device = gpu.device();
        const auto stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        auto slot = slots->GetCPUDescriptorHandleForHeapStart();
        auto* reference = anchor ? anchor : previous.Get();
        for (auto* tex : {raw, reference}) {
            device->CreateShaderResourceView(tex, nullptr, slot);
            slot.ptr += stride;
        }
        D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format = vectorFormat;
        view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        device->CreateUnorderedAccessView(vectors.Get(), nullptr, &view, slot);

        auto* cmd = batch ? batch : gpu.begin();
        if (!reset) {
            ID3D12DescriptorHeap* heaps[] = {slots.Get()};
            cmd->SetDescriptorHeaps(1, heaps);
            cmd->SetComputeRootSignature(root.Get());
            cmd->SetComputeRootDescriptorTable(0, slots->GetGPUDescriptorHandleForHeapStart());
            cmd->SetComputeRootUnorderedAccessView(1, score->GetGPUVirtualAddress());
            transition(cmd, raw, idle, read);
            if (reference != raw) transition(cmd, reference, idle, read);
            transition(cmd, score.Get(), idle, write);
            cmd->SetPipelineState(detect.Get());
            cmd->Dispatch(1, 1, 1);
            if (compareExact) {
                D3D12_RESOURCE_BARRIER fence{};
                fence.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
                fence.UAV.pResource=score.Get();
                cmd->ResourceBarrier(1,&fence);
                cmd->SetPipelineState(comparePixels.Get());
                cmd->Dispatch((UINT(d.Width)+15)/16, (d.Height+15)/16, 1);
            }
            if (estimate) {
                transition(cmd, vectors.Get(), idle, write);
                cmd->SetPipelineState(wide ? wideMatch.Get() : match.Get());
                cmd->Dispatch((w+15)/16, (h+15)/16, 1);
                transition(cmd, vectors.Get(), write, idle);
            }
            transition(cmd, score.Get(), write, from);
            cmd->CopyBufferRegion(readback.Get(), 0, score.Get(), 0, sizeof(Scores));
            transition(cmd, score.Get(), from, idle);
        }
        if (anchor) {
            if (anchor != raw) transition(cmd, anchor, read, idle);
            transition(cmd, raw, read, idle);
        } else {
            transition(cmd, raw, reset ? idle : read, from);
            transition(cmd, previous.Get(), reset ? idle : read, to);
            cmd->CopyResource(previous.Get(), raw);
            transition(cmd, previous.Get(), to, idle);
            transition(cmd, raw, from, idle);
        }
        if (batch) {
            pendingScore=gpu.submissions()+1;
            return {vectors.Get()};
        }
        const double elapsed=gpu.finish();
        auto result=reset ? MotionResult{} : resolve(estimate,compareExact);
        result.ms=elapsed;
        return result;
    }

    MotionResult resolve(bool estimate,bool compareExact=false) const {
        MotionResult result;
        const D3D12_RANGE readRange{0, sizeof(Scores)}, noWrites{};
        void* ptr = nullptr;
        check(readback->Map(0, &readRange, &ptr), "read score");
        Scores values;
        std::memcpy(values, ptr, sizeof(values));
        readback->Unmap(0, &noWrites);
        result.score = values[0];
        result.activity = values[1];
        result.unchanged = compareExact && !values[1] && !values[2];
        result.cut = result.score >= cutThreshold;
        if (estimate && !result.cut) result.vectors = vectors.Get();
        return result;
    }
};

Motion::Motion(Gpu& gpu) : gpu_(gpu) {}
Motion::~Motion() = default;

MotionResult Motion::analyze(ID3D12Resource* raw, unsigned width, unsigned height, bool reset, bool estimate,
                             bool wide,bool compareExact) {
    validate(raw,width,height);
    if (!impl_ || impl_->paired) impl_ = std::make_unique<Impl>(gpu_,false);
    return impl_->analyze(raw, width, height, reset, estimate,nullptr,nullptr,wide,compareExact);
}

MotionResult Motion::analyzePair(ID3D12Resource* anchor, ID3D12Resource* raw, unsigned width, unsigned height) {
    validate(anchor,width,height);
    validate(raw,width,height);
    if (anchor->GetDesc().Width != raw->GetDesc().Width || anchor->GetDesc().Height != raw->GetDesc().Height)
        throw std::invalid_argument("Motion endpoints have different sizes");
    if (!impl_ || !impl_->paired) impl_ = std::make_unique<Impl>(gpu_,true);
    return impl_->analyze(raw,width,height,false,true,anchor);
}

bool Motion::canAppend(ID3D12Resource* raw,unsigned w,unsigned h) const {
    if (!raw || !impl_ || impl_->paired || !impl_->previous || !impl_->vectors ||
        w!=impl_->width || h!=impl_->height) return false;
    const auto d=raw->GetDesc(),old=impl_->previous->GetDesc();
    return d.Width==old.Width && d.Height==old.Height && d.Format==old.Format;
}

ID3D12Resource* Motion::append(ID3D12GraphicsCommandList* batch,ID3D12Resource* raw) {
    if (!batch || !impl_ || !canAppend(raw,impl_->width,impl_->height))
        throw std::logic_error("Motion history must be seeded before batching");
    return impl_->analyze(raw,impl_->width,impl_->height,false,true,nullptr,batch).vectors;
}

MotionResult Motion::resolve() {
    if (!impl_ || !impl_->pendingScore || gpu_.submissions()!=impl_->pendingScore || !gpu_.retired())
        throw std::logic_error("Expected a completed motion batch");
    impl_->pendingScore=0;
    return impl_->resolve(true);
}

void Motion::clear() {
    if (impl_) {
        impl_->pendingScore=0;
        impl_->previous.Reset();
        impl_->vectors.Reset();
    }
}
} // namespace lens
