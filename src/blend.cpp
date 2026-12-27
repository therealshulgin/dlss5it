#include "blend.hpp"

#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

namespace lens {
namespace {
using Microsoft::WRL::ComPtr;

struct Arguments {
    UINT width, height;
    float weight;
    UINT originalColumns, opaque, halfTarget, badge, protect;
    struct Rect { UINT x0, y0, x1, y1; } regions[maxHudRegions];
};
constexpr UINT argumentCount = sizeof(Arguments) / sizeof(UINT);
static_assert(maxHudRegions == 4 && sizeof(Arguments) == 24 * sizeof(UINT));

// Snap edges to presentation pixels, preserving a one-pixel region if the
// user subsequently shrinks the window. Empty slots are zero-sized.
Arguments::Rect pixels(HudRegion r, UINT w, UINT h) {
    if (!r.valid()) throw std::invalid_argument("Invalid HUD coordinates");
    const auto edge = [](float t, UINT size) { return UINT(std::lround(t * float(size))); };
    const UINT left = std::min(edge(r.x0, w), w - 1);
    const UINT top = std::min(edge(r.y0, h), h - 1);
    return {left, top, std::max(edge(r.x1, w), left + 1), std::max(edge(r.y1, h), top + 1)};
}

constexpr char shader[] = R"HLSL(
Texture2D<float4> sourceA : register(t0);
Texture2D<float4> sourceB : register(t1);
RWTexture2D<float4> outputImage : register(u0);
cbuffer Arguments : register(b0) {
    uint2 dimensions;
    float weight;
    uint originalColumns;
    uint opaque;
    uint halfTarget;
    uint badge;
    uint protect;
    uint4 hud0, hud1, hud2, hud3;
};

bool inside(uint2 pixel, uint4 rect) {
    return all(pixel >= rect.xy) && all(pixel < rect.zw);
}

float4 decodeSRGB(float4 v) {
    float3 high = pow(max((v.rgb + 0.055) / 1.055, 0.0), 2.4);
    return float4(v.rgb <= 0.04045 ? v.rgb / 12.92 : high, v.a);
}
float4 encodeSRGB(float4 v) {
    float3 high = 1.055 * pow(max(v.rgb, 0.0), 1.0 / 2.4) - 0.055;
    return float4(v.rgb <= 0.0031308 ? 12.92 * v.rgb : high, v.a);
}

float4 fetchPixel(Texture2D<float4> tex, uint2 pixel) {
    uint2 size;
    tex.GetDimensions(size.x, size.y);
    [branch] if (all(size == dimensions)) return tex.Load(int3(pixel, 0));

    // Bilinear reconstruction at pixel centres. Filtering the encoded SDR
    // channels directly would darken high-contrast edges during resizing.
    float2 pos = clamp((float2(pixel) + 0.5) * size / dimensions - 0.5,
                       float2(0, 0), float2(size - 1));
    uint2 lo = uint2(pos), hi = min(lo + 1, size - 1);
    float2 f = frac(pos);
    float4 tl = decodeSRGB(tex.Load(int3(lo, 0)));
    float4 tr = decodeSRGB(tex.Load(int3(hi.x, lo.y, 0)));
    float4 bl = decodeSRGB(tex.Load(int3(lo.x, hi.y, 0)));
    float4 br = decodeSRGB(tex.Load(int3(hi, 0)));
    return encodeSRGB(lerp(lerp(tl, tr, f.x), lerp(bl, br, f.x), f.y));
}

// Four columns per digit. Each hexadecimal nibble is a row, top to bottom.
static const uint digitMasks[10] = {
    0x6999996u, 0x2622227u, 0x691248fu, 0xe11611eu, 0x1359f11u,
    0xf88e11eu, 0x688e996u, 0xf112444u, 0x6996996u, 0x6997116u
};

float3 drawBadge(float3 base, uint2 pixel) {
    uint digits = badge >= 100 ? 3 : badge >= 10 ? 2 : 1;
    uint2 size = uint2(32 + 10 * digits, 28);
    uint2 pos = pixel - uint2(12, 12);
    if (any(pos >= size)) return base;

    // Two screen pixels per font pixel. The multiplication sign occupies
    // five columns, followed by two empty columns and the decimal digits.
    uint2 cell = (pos - uint2(10, 7)) / 2u;
    bool lit = false;
    if (cell.x < 5 && cell.y >= 1 && cell.y <= 5) {
        lit = cell.x + 1 == cell.y || cell.x + cell.y == 5;
    } else if (cell.x >= 7 && cell.x < 7 + digits * 5 && cell.y < 7) {
        uint place = digits - 1 - (cell.x - 7) / 5;
        uint divisor = place == 2 ? 100 : place == 1 ? 10 : 1;
        uint mask = digitMasks[(badge / divisor) % 10];
        uint col = (cell.x - 7) % 5;
        lit = ((mask >> (24 - 4 * cell.y)) & (8u >> col)) != 0;
    }
    if (lit) return float3(255, 145, 99) / 255.0;
    float2 edge = float2(min(pos, size - 1 - pos));
    float coverage = saturate(5.5 - length(max(4.5 - edge, 0.0)));
    return lerp(base, float3(17, 19, 23) / 255.0, 0.94 * coverage);
}

[numthreads(8, 8, 1)]
void main(uint3 dispatchId : SV_DispatchThreadID) {
    uint2 pixel = dispatchId.xy;
    if (any(pixel >= dimensions)) return;
    bool keep = false;
    [branch] if (protect != 0)
        keep = inside(pixel, hud0) || inside(pixel, hud1) || inside(pixel, hud2) || inside(pixel, hud3);
    float w = (keep || pixel.x < originalColumns) ? 0.0 : weight;
    float4 value;
    [branch] if (w == 0.0) value = fetchPixel(sourceA, pixel);
    else if (w == 1.0) value = fetchPixel(sourceB, pixel);
    else {
        float4 a = decodeSRGB(fetchPixel(sourceA, pixel));
        float4 b = decodeSRGB(fetchPixel(sourceB, pixel));
        value = encodeSRGB(a + w * (b - a));
    }
    if (opaque != 0) value.a = 1.0;
    [branch] if (!keep && badge != 0 && pixel.x < 74 && pixel.y < 40)
        value.rgb = drawBadge(value.rgb, pixel);
    // FP16 UAV writes may truncate. Match XMConvertFloatToHalf used for PNG
    // inputs by rounding the 23-bit mantissa to 10 bits, ties to even.
    if (halfTarget != 0) {
        uint4 bits = asuint(value);
        float4 rounded = asfloat((bits + 4095u + ((bits >> 13) & 1u)) & 0xffffe000u);
        value = abs(value) >= 0.00006103515625 ? rounded : value;
    } else {
        // Use the bench's half-up byte rounding for the SDR swap chain.
        value = floor(saturate(value) * 255.0 + 0.5) / 255.0;
    }
    outputImage[pixel] = value;
}
)HLSL";

void check(HRESULT hr, const char* stage, ID3DBlob* errors = nullptr) {
    if (FAILED(hr)) {
        const char* detail = errors ? static_cast<const char*>(errors->GetBufferPointer()) : "";
        throw std::runtime_error(std::format("Blend {} failed (0x{:08X}) {}",
                                             stage, static_cast<unsigned>(hr), detail));
    }
}

void validate(ID3D12Resource* texture, bool output) {
    if (!texture) throw std::invalid_argument("Null blend texture");
    const auto desc = texture->GetDesc();
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.DepthOrArraySize != 1
        || desc.MipLevels != 1 || desc.SampleDesc.Count != 1)
        throw std::invalid_argument("Blend expects a single 2D image");
    if (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT && desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM
        && (output || desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM))
        throw std::invalid_argument("Unsupported blend format");
    if (output && !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
        throw std::invalid_argument("Blend output requires a UAV");
    if (!output && (desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
        throw std::invalid_argument("Blend input requires an SRV");
}
} // namespace

struct Blend::Impl {
    static constexpr UINT tableSize = 3; // Two SRVs and one UAV.
    Gpu& gpu;
    ComPtr<ID3D12DescriptorHeap> views;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;

    explicit Impl(Gpu& context) : gpu(context) {
        auto* device = gpu.device();
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = 2 * tableSize;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&views)), "view heap");

        const D3D12_DESCRIPTOR_RANGE ranges[] = {
            {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0},
            {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 2},
        };
        D3D12_ROOT_PARAMETER parameters[2]{};
        parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        parameters[0].DescriptorTable = {2, ranges};
        parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        parameters[1].Constants = {0, 0, argumentCount};
        D3D12_ROOT_SIGNATURE_DESC signature{};
        signature.NumParameters = 2;
        signature.pParameters = parameters;
        ComPtr<ID3DBlob> bytes, errors;
        auto hr = D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, &bytes, &errors);
        check(hr, "serialize root", errors.Get());
        check(device->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(),
                                          IID_PPV_ARGS(&root)), "create root");
        hr = D3DCompile(shader, sizeof(shader) - 1, "blend.hlsl", nullptr, nullptr, "main", "cs_5_1",
                        D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        bytes.ReleaseAndGetAddressOf(), errors.ReleaseAndGetAddressOf());
        check(hr, "compile", errors.Get());
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root.Get();
        desc.CS = {bytes->GetBufferPointer(), bytes->GetBufferSize()};
        check(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline)), "create pipeline");
    }

    void dispatch(ID3D12Resource* a, ID3D12Resource* b, ID3D12Resource* dst,
                  float weight, float split, UINT opaque, UINT badge,
                  ID3D12GraphicsCommandList* batch = nullptr,
                  std::span<const HudRegion> protectedRegions = {}) {
        if (dst == a || dst == b) throw std::invalid_argument("Blend requires a separate output");
        if (!std::isfinite(weight) || !std::isfinite(split) || split < 0 || split > 1)
            throw std::invalid_argument("Invalid blend controls");
        if (!opaque && (weight < 0.f || weight > 1.f))
            throw std::invalid_argument("Feedback must be in [0,1]");
        validate(a, false);
        validate(b, false);
        validate(dst, true);
        const auto size = dst->GetDesc();
        const auto width = static_cast<UINT>(size.Width);
        const auto cut = static_cast<UINT>(std::lround(split * static_cast<float>(width)));
        if (protectedRegions.size() > maxHudRegions)
            throw std::invalid_argument("Too many HUD regions");
        Arguments args{width, size.Height, weight, cut, opaque,
                       UINT(size.Format == DXGI_FORMAT_R16G16B16A16_FLOAT), badge,
                       UINT(!protectedRegions.empty()), {}};
        for (size_t i = 0; i < protectedRegions.size(); ++i)
            args.regions[i] = pixels(protectedRegions[i], width, size.Height);

        auto* device = gpu.device();
        const UINT stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        // The GPU reads descriptors at execution time. An opaque presentation
        // must not overwrite the input mix recorded earlier on the same list.
        const UINT offset = opaque ? tableSize * stride : 0;
        auto slot = views->GetCPUDescriptorHandleForHeapStart();
        auto table = views->GetGPUDescriptorHandleForHeapStart();
        slot.ptr += offset;
        table.ptr += offset;
        for (auto* tex : {a, b}) {
            device->CreateShaderResourceView(tex, nullptr, slot);
            slot.ptr += stride;
        }
        device->CreateUnorderedAccessView(dst, nullptr, nullptr, slot);

        auto* cmd = batch ? batch : gpu.begin();
        constexpr auto idle = D3D12_RESOURCE_STATE_COMMON;
        constexpr auto read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        constexpr auto write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        transition(cmd, a, idle, read);
        if (a != b) transition(cmd, b, idle, read);
        transition(cmd, dst, idle, write);
        ID3D12DescriptorHeap* heaps[] = {views.Get()};
        cmd->SetDescriptorHeaps(1, heaps);
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetComputeRootDescriptorTable(0, table);
        cmd->SetComputeRoot32BitConstants(1, argumentCount, &args, 0);
        cmd->SetPipelineState(pipeline.Get());
        cmd->Dispatch((width + 7) / 8, (size.Height + 7) / 8, 1);
        transition(cmd, dst, write, idle);
        if (a != b) transition(cmd, b, read, idle);
        transition(cmd, a, read, idle);
        if (!batch) gpu.finish();
    }
};

Blend::Blend(Gpu& gpu) : impl_(std::make_unique<Impl>(gpu)) {}
Blend::~Blend() = default;

void Blend::mix(ID3D12Resource* a, ID3D12Resource* b, ID3D12Resource* dst, float weight) {
    impl_->dispatch(a, b, dst, weight, 0.f, 0u, 0u);
}

void Blend::recordMix(ID3D12GraphicsCommandList* batch, ID3D12Resource* a, ID3D12Resource* b,
                      ID3D12Resource* dst, float weight) {
    if (!batch) throw std::invalid_argument("Invalid mix batch");
    impl_->dispatch(a, b, dst, weight, 0.f, 0u, 0u, batch);
}

void Blend::show(ID3D12Resource* original, ID3D12Resource* result, ID3D12Resource* dst,
                 float gain, float split, unsigned badge,
                 std::span<const HudRegion> protectedRegions) {
    if (badge > 100) throw std::invalid_argument("Pass badge must be in [0,100]");
    impl_->dispatch(original, result, dst, gain, split, 1u, badge,
                    nullptr, protectedRegions);
}

void Blend::recordShow(ID3D12GraphicsCommandList* batch, ID3D12Resource* original, ID3D12Resource* result,
                       ID3D12Resource* dst, float gain, float split, unsigned badge,
                       std::span<const HudRegion> protectedRegions) {
    if (!batch || badge>100) throw std::invalid_argument("Invalid presentation batch");
    impl_->dispatch(original,result,dst,gain,split,1u,badge,batch,protectedRegions);
}

} // namespace lens
