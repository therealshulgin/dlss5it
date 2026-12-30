#include "blend.hpp"

#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>
#include <utility>

namespace lens {
namespace {
using Microsoft::WRL::ComPtr;

struct Arguments {
    UINT width, height;
    float weight;
    UINT originalColumns, opaque, halfTarget, badge, protect;
    struct Rect { UINT x0, y0, x1, y1; } regions[maxHudRegions];
    Comparison comparison;
};
constexpr UINT baseCount = offsetof(Arguments, comparison) / sizeof(UINT);
constexpr UINT argumentCount = sizeof(Arguments) / sizeof(UINT);
static_assert(maxHudRegions == 4 && baseCount == 24 && sizeof(Arguments) == 29 * sizeof(UINT));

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
#ifdef COMPARE
    uint view;
    float amplify, zoom, centerX, centerY;
#elif defined(AUTO_HUD)
    uint hudMode;
#endif
};

#ifdef AUTO_HUD
// One thread owns one history word. Only the immutable capture is sampled
// across pixels, so no second texture, group barrier or CPU readback is needed.
// Bits 0..23 = source RGB8, 24..29 = surround luma, 30..31 = confidence.
RWTexture2D<uint> hudState : register(u1);
static const uint hudReset = 1, hudHold = 3;

bool stroke(float3 center, float3 a, float3 b) {
    // Both sides must differ from the centre in the same direction.
    // A single horizon, window edge or letterbox boundary is insufficient.
    float3 left = a - center, right = b - center;
    return any(min(left, right) >= 0.19) || any(max(left, right) <= -0.19);
}

float shadeAt(int2 p) {
    p = clamp(p, int2(0,0), int2(dimensions)-1);
    return dot(sourceA.Load(int3(p, 0)).rgb, float3(0.213, 0.715, 0.072));
}

bool alignedSection(int2 middle, int2 a, int2 b, int2 offset) {
    int2 next = middle + offset;
    if (any(next < 0) || any(next >= int2(dimensions))) return false;
    float ink = shadeAt(next);
    return ink > 0.70 && ink-max(shadeAt(a+offset),shadeAt(b+offset)) > 0.22;
}

// A pale stroke with two narrow dark outlines is useful evidence even
// against a still background. Reject a lone edge or a plain bright stripe.
bool outlinedStroke(int2 p, int2 axis, float center, out bool elongated) {
    elongated = false;
    int shift = 0;
    [branch] if (center < 0.77) {
        float left = shadeAt(p - 2*axis), right = shadeAt(p + 2*axis);
        if (max(left, right) < 0.77 || center > 0.56) return false;
        shift = left > right ? -2 : 2;
    }
    int2 at = p + shift*axis;
    if (any(at < 0) || any(at >= int2(dimensions))) return false;
    float3 core = sourceA.Load(int3(at, 0)).rgb;
    if (min(core.r, min(core.g, core.b)) < 0.75) return false;
    int lo = 0, hi = 0;
    [loop] for (int k = 1; k <= 10; ++k) {
        if (!lo && shadeAt(at - axis*k) < 0.54) lo = k;
        if (!hi && shadeAt(at + axis*k) < 0.54) hi = k;
        if (lo && hi) break;
    }
    if (!lo || !hi || lo+hi < 4 || lo+hi > 11) return false;
    int2 a = at - axis*lo, b = at + axis*hi;
    float l = min(shadeAt(a), shadeAt(a-axis));
    float r = min(shadeAt(b), shadeAt(b+axis));
    if (max(l, r) > 0.47 || min(core.r, min(core.g, core.b)) - max(l, r) < 0.39) return false;
    // At least three pixels of continuous light ink across the centre.
    int2 middle = at + axis*((hi-lo)/2);
    if (min(shadeAt(middle-axis), shadeAt(middle+axis)) < 0.70) return false;
    if (shadeAt(a-3*axis) <= l+0.055 || shadeAt(b+3*axis) <= r+0.055) return false;
    // One cross-section can also describe a small light against a wall.
    // A bar needs two more aligned sections along its length.
    int2 step = axis.yx * 6;
    bool before = alignedSection(middle,a,b,-step);
    bool after = alignedSection(middle,a,b,step);
    elongated = (before && after) || (before && alignedSection(middle,a,b,-2*step)) ||
                (after && alignedSection(middle,a,b,2*step));
    return true;
}

bool compactInk(int2 p, float shade) {
    // Require a solid core and strong falloff on both axes. On dark scenes
    // the outer rim may be indistinguishable from the background itself.
    if (any(p < 7) || any(p + 7 >= int2(dimensions))) return false;
    const int2 dx=int2(1,0), dy=int2(0,1);
    if (min(max(shadeAt(p-dx),shadeAt(p+dx)),max(shadeAt(p-dy),shadeAt(p+dy))) < 0.74) return false;
    float l=min(shadeAt(p-5*dx),shadeAt(p-7*dx));
    float r=min(shadeAt(p+5*dx),shadeAt(p+7*dx));
    float u=min(shadeAt(p-5*dy),shadeAt(p-7*dy));
    float d=min(shadeAt(p+5*dy),shadeAt(p+7*dy));
    return max(max(l,r),max(u,d)) < shade-0.18;
}

bool detectHud(uint2 pixel) {
    if (hudMode == hudHold) return (hudState[pixel] >> 30) == 3;
    float3 center = saturate(sourceA.Load(int3(pixel, 0)).rgb);
    uint3 code = uint3(center * 255.0 + 0.5);
    uint packed = code.r | (code.g << 8) | (code.b << 16);
    int radius = clamp(int(dimensions.y + 180) / 360, 3, 6);
    int2 lo = max(int2(pixel) - radius, 0);
    int2 hi = min(int2(pixel) + radius, int2(dimensions) - 1);
    float3 tl = saturate(sourceA.Load(int3(lo, 0)).rgb);
    float3 tr = saturate(sourceA.Load(int3(hi.x, lo.y, 0)).rgb);
    float3 bl = saturate(sourceA.Load(int3(lo.x, hi.y, 0)).rgb);
    float3 br = saturate(sourceA.Load(int3(hi, 0)).rgb);
    uint luma = uint(dot(tl + tr + bl + br, float3(0.213, 0.715, 0.072)) * 15.75 + 0.5);
    uint confidence = 0;
    [branch] if (hudMode != hudReset) {
        uint previous = hudState[pixel];
        // Ordinary strokes need an exact match and a changing surround.
        [branch] if ((previous & 0x00ffffff) == packed) {
            uint oldLuma = (previous >> 24) & 63;
            bool moving = abs(int(luma) - int(oldLuma)) >= 3;
            uint credit = (previous >> 30) + (moving ? 1u : 0u);
            [branch] if (credit != 0) {
                bool thin = stroke(center, tl, br) || stroke(center, tr, bl);
                // At a T or cross, one arm can occupy both diagonal probes.
                [branch] if (!thin) {
                    float3 l = sourceA.Load(int3(lo.x, pixel.y, 0)).rgb;
                    float3 r = sourceA.Load(int3(hi.x, pixel.y, 0)).rgb;
                    float3 u = sourceA.Load(int3(pixel.x, lo.y, 0)).rgb;
                    float3 d = sourceA.Load(int3(pixel.x, hi.y, 0)).rgb;
                    thin = stroke(center, l, r) || stroke(center, u, d);
                }
                if (thin) confidence = min(3u, credit);
            }
        }
        // Antialiasing and partial opacity introduce small differences even
        // on static ink. Require a long outline or independent dot evidence.
        uint3 old = uint3(previous,previous>>8,previous>>16) & 255u;
        int3 drift = abs(int3(code)-int3(old));
        float low=min(center.r,min(center.g,center.b));
        uint prior=previous>>30;
        [branch] if (confidence < 3 && all(drift <= (prior==3 ? 28 : 10)) &&
                     max(center.r,max(center.g,center.b))-low < 0.12) {
            float shade=dot(center,float3(0.213, 0.715, 0.072));
            bool barX=false,barY=false,rimX=false,rimY=false;
            [branch] if (all(drift<=10)) {
                rimX=outlinedStroke(int2(pixel),int2(1,0),shade,barX);
                [branch] if (!barX) rimY=outlinedStroke(int2(pixel),int2(0,1),shade,barY);
            }
            if (barX || barY) confidence=min(3u,prior+1u);
            else if (low>=0.76 && compactInk(int2(pixel),shade)) {
                // Plain dots on a static dark surface earn no credit. A
                // previously locked dot can survive a change of opacity.
                bool evidence=(rimX && rimY) || luma!=((previous>>24)&63);
                confidence=min(3u,prior+(evidence ? 1u : 0u));
            }
        }
    }
    hudState[pixel] = packed | (luma << 24) | (confidence << 30);
    return confidence == 3;
}
#endif

#ifdef COMPARE
Texture2D<float4> reference : register(t2);
static const uint pairView = 1, differenceView = 2;
typedef float2 PixelCoord;
#else
typedef uint2 PixelCoord;
#endif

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

float4 fetchPixel(Texture2D<float4> tex, PixelCoord pixel) {
    uint2 size;
    tex.GetDimensions(size.x, size.y);
    bool direct = all(size == dimensions);
#ifdef COMPARE
    direct = direct && zoom == 1.0 && view != pairView;
#endif
    [branch] if (direct) return tex.Load(int3(pixel, 0));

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

float4 presentPixel(uint2 pixel, out bool keep) {
    keep = false;
    bool showReference = pixel.x < originalColumns;
    uint2 maskPixel = pixel;
    PixelCoord pointAt = pixel;
#ifdef COMPARE
    float2 delta = float2(pixel) + 0.5 - 0.5 * dimensions;
    if (view == pairView) {
        // Fit both full images with uniform scaling. An odd spare column
        // belongs to the central gutter, so both panes have identical grids.
        uint pane = max(1u, dimensions.x / 2u);
        showReference = pixel.x < pane;
        uint start = showReference ? 0u : dimensions.x - pane;
        float scale = float(dimensions.x) / pane;
        uint rows = max(1u, uint(dimensions.y / scale + 0.5));
        uint top = (dimensions.y - rows) / 2u;
        if (pixel.x < start || pixel.y < top || pixel.y >= top + rows)
            return float4(0, 0, 0, 1);
        delta.x = float(pixel.x - start) + 0.5 - 0.5 * pane;
        delta.y = float(pixel.y - top) + 0.5 - 0.5 * rows;
        delta *= scale;
    } else if (view == differenceView) showReference = false;
    pointAt = float2(centerX, centerY) * dimensions + delta / zoom - 0.5;
    maskPixel = uint2(clamp(pointAt + 0.5, 0.0, float2(dimensions - 1)));
#endif
    [branch] if (protect != 0)
        keep = inside(maskPixel, hud0) || inside(maskPixel, hud1) ||
               inside(maskPixel, hud2) || inside(maskPixel, hud3);
#ifdef AUTO_HUD
    // Continue learning underneath manual rectangles as they can be edited live.
    bool detected = detectHud(pixel);
    keep = keep || detected;
#endif
#ifdef COMPARE
    // Pass A never replaces the unprocessed source for gain or HUD masks.
    [branch] if (keep) return fetchPixel(sourceA, pointAt);
    [branch] if (showReference) return fetchPixel(reference, pointAt);
    float w = weight;
#else
    float w = (keep || showReference) ? 0.0 : weight;
#endif
    float4 value;
    [branch] if (w == 0.0) value = fetchPixel(sourceA, pointAt);
    else if (w == 1.0) value = fetchPixel(sourceB, pointAt);
    else {
        float4 a = decodeSRGB(fetchPixel(sourceA, pointAt));
        float4 b = decodeSRGB(fetchPixel(sourceB, pointAt));
        value = encodeSRGB(a + w * (b - a));
    }
#ifdef COMPARE
    [branch] if (view == differenceView) {
        float3 a = floor(saturate(fetchPixel(reference, pointAt).rgb) * 255.0 + 0.5);
        float3 b = floor(saturate(value.rgb) * 255.0 + 0.5);
        value.rgb = saturate(abs(b - a) * (amplify / 255.0));
    }
#endif
    return value;
}

[numthreads(8, 8, 1)]
void main(uint3 dispatchId : SV_DispatchThreadID) {
    uint2 pixel = dispatchId.xy;
    if (any(pixel >= dimensions)) return;
    bool keep;
    float4 value = presentPixel(pixel, keep);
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

constexpr char restoreShader[] = R"HLSL(
Texture2D<float4> endpoint : register(t0);
Texture2D<uint> mask : register(t1);
RWTexture2D<float4> generated : register(u0);
[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint2 size;
    mask.GetDimensions(size.x, size.y);
    if (any(id.xy >= size)) return;
    [branch] if ((mask.Load(int3(id.xy, 0)) >> 30) == 3)
        generated[id.xy] = endpoint.Load(int3(id.xy, 0));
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
ComPtr<ID3D12DescriptorHeap> makeViews(ID3D12Device* device,UINT count) {
    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap.NumDescriptors = count;
    heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> views;
    check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&views)), "view heap");
    return views;
}

enum class Pass { Basic, Compare, Detect, Restore };
struct Pipeline {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> state;

    static Pipeline compile(ID3D12Device* device, Pass pass) {
        Pipeline result;
        const bool compare=pass==Pass::Compare, detect=pass==Pass::Detect, restore=pass==Pass::Restore;
        const UINT sources = compare ? 3u : 2u;
        const D3D12_DESCRIPTOR_RANGE ranges[] = {
            {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, sources, 0, 0, 0},
            {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, detect ? 2u : 1u, 0, 0, sources},
        };
        D3D12_ROOT_PARAMETER parameters[2]{};
        parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        parameters[0].DescriptorTable = {2, ranges};
        parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        parameters[1].Constants = {0, 0, compare ? argumentCount : baseCount + UINT(detect)};
        D3D12_ROOT_SIGNATURE_DESC signature{};
        signature.NumParameters = restore ? 1u : 2u;
        signature.pParameters = parameters;
        ComPtr<ID3DBlob> bytes, errors;
        auto hr = D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, &bytes, &errors);
        check(hr, "serialize root", errors.Get());
        check(device->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(),
                                          IID_PPV_ARGS(&result.root)), "create root");
        const D3D_SHADER_MACRO defines[] = {{compare ? "COMPARE" : "AUTO_HUD", "1"}, {nullptr, nullptr}};
        hr = D3DCompile(restore ? restoreShader : shader, (restore ? sizeof(restoreShader) : sizeof(shader)) - 1,
                        "blend.hlsl", compare || detect ? defines : nullptr, nullptr, "main", "cs_5_1",
                        D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        bytes.ReleaseAndGetAddressOf(), errors.ReleaseAndGetAddressOf());
        check(hr, "compile", errors.Get());
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = result.root.Get();
        desc.CS = {bytes->GetBufferPointer(), bytes->GetBufferSize()};
        check(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&result.state)), "create pipeline");
        return result;
    }
};
} // namespace

struct Blend::Impl {
    static constexpr UINT showOffset = 3;
    Gpu& gpu;
    ComPtr<ID3D12DescriptorHeap> views;
    Texture hudState;
    Pipeline pipeline, comparisonPipeline, hudPipeline;
    HudRestore restore;

    explicit Impl(Gpu& context) : gpu(context) {
        views = makeViews(gpu.device(), showOffset + 4);
        pipeline = Pipeline::compile(gpu.device(), Pass::Basic);
    }

    void dispatch(ID3D12Resource* a, ID3D12Resource* b, ID3D12Resource* dst,
                  float weight, float split, UINT opaque, UINT badge,
                  ID3D12GraphicsCommandList* batch = nullptr,
                  std::span<const HudRegion> protectedRegions = {}, Comparison comparison = {},
                  ID3D12Resource* reference = nullptr, UINT hudMode = 0) {
        if (dst == a || dst == b || dst == reference)
            throw std::invalid_argument("Blend requires a separate output");
        if (!std::isfinite(weight) || !std::isfinite(split) || split < 0 || split > 1)
            throw std::invalid_argument("Invalid blend controls");
        if (!opaque && (weight < 0.f || weight > 1.f))
            throw std::invalid_argument("Feedback must be in [0,1]");
        if (comparison.view > CompareView::Difference ||
            !(comparison.zoom >= 1.f && comparison.zoom <= 16.f) ||
            !(comparison.amplify >= 1.f && comparison.amplify <= 16.f) ||
            !std::isfinite(comparison.centerX) || !std::isfinite(comparison.centerY))
            throw std::invalid_argument("Invalid live comparison controls");
        validate(a, false);
        validate(b, false);
        const bool extra = reference && reference != a && reference != b;
        if (extra) validate(reference, false);
        validate(dst, true);
        const auto size = dst->GetDesc();
        const auto width = static_cast<UINT>(size.Width);
        const auto cut = static_cast<UINT>(std::lround(split * static_cast<float>(width)));
        if (protectedRegions.size() > maxHudRegions)
            throw std::invalid_argument("Too many HUD regions");
        Arguments args{width, size.Height, weight, cut, opaque,
                       UINT(size.Format == DXGI_FORMAT_R16G16B16A16_FLOAT), badge,
                       UINT(!protectedRegions.empty()), {}, comparison};
        for (size_t i = 0; i < protectedRegions.size(); ++i)
            args.regions[i] = pixels(protectedRegions[i], width, size.Height);

        // Preserve the usual shader and upload size for feedback, normal
        // presentation and the unzoomed wipe. No extra texture or dispatch.
        const bool compare = comparison.view != CompareView::Wipe || comparison.zoom != 1.f ||
                             (reference && reference != a);
        if (compare) {
            const float edge = .5f / comparison.zoom;
            args.comparison.centerX = std::clamp(comparison.centerX, edge, 1.f - edge);
            args.comparison.centerY = std::clamp(comparison.centerY, edge, 1.f - edge);
            if (!comparisonPipeline.state) comparisonPipeline = Pipeline::compile(gpu.device(), Pass::Compare);
        }
        // Learn at capture resolution, before any split, gain or badge. A
        // changed viewport cannot share screen coordinates with the old mask.
        const bool detect = hudMode && !compare && a->GetDesc().Width == width &&
                            a->GetDesc().Height == size.Height;
        if (detect) {
            if (!hudPipeline.state) hudPipeline = Pipeline::compile(gpu.device(), Pass::Detect);
            if (!hudState || hudState->GetDesc().Width != width || hudState->GetDesc().Height != size.Height) {
                hudState = gpu.make(width, size.Height, DXGI_FORMAT_R32_UINT, true);
                hudMode = UINT(AutoHud::Reset);
            }
        } else if (opaque) {
            hudState.Reset();
        }
        const auto& selected = compare ? comparisonPipeline : detect ? hudPipeline : pipeline;

        auto* device = gpu.device();
        const UINT stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        // The GPU reads descriptors at execution time. An opaque presentation
        // must not overwrite the input mix recorded earlier on the same list.
        const UINT offset = opaque ? showOffset * stride : 0;
        auto slot = views->GetCPUDescriptorHandleForHeapStart();
        auto table = views->GetGPUDescriptorHandleForHeapStart();
        slot.ptr += offset;
        table.ptr += offset;
        for (auto* tex : {a, b}) {
            device->CreateShaderResourceView(tex, nullptr, slot);
            slot.ptr += stride;
        }
        if (compare) {
            device->CreateShaderResourceView(reference ? reference : a, nullptr, slot);
            slot.ptr += stride;
        }
        device->CreateUnorderedAccessView(dst, nullptr, nullptr, slot);
        if (detect) {
            slot.ptr += stride;
            device->CreateUnorderedAccessView(hudState.Get(), nullptr, nullptr, slot);
        }

        auto* cmd = batch ? batch : gpu.begin();
        constexpr auto idle = D3D12_RESOURCE_STATE_COMMON;
        constexpr auto read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        constexpr auto write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        transition(cmd, a, idle, read);
        if (a != b) transition(cmd, b, idle, read);
        if (extra) transition(cmd, reference, idle, read);
        transition(cmd, dst, idle, write);
        if (detect) transition(cmd, hudState.Get(), idle, write);
        ID3D12DescriptorHeap* heaps[] = {views.Get()};
        cmd->SetDescriptorHeaps(1, heaps);
        cmd->SetComputeRootSignature(selected.root.Get());
        cmd->SetComputeRootDescriptorTable(0, table);
        cmd->SetComputeRoot32BitConstants(1, compare ? argumentCount : baseCount, &args, 0);
        if (detect) cmd->SetComputeRoot32BitConstant(1, hudMode, baseCount);
        cmd->SetPipelineState(selected.state.Get());
        cmd->Dispatch((width + 7) / 8, (size.Height + 7) / 8, 1);
        if (detect) transition(cmd, hudState.Get(), write, idle);
        transition(cmd, dst, write, idle);
        if (extra) transition(cmd, reference, read, idle);
        if (a != b) transition(cmd, b, read, idle);
        transition(cmd, a, read, idle);
        if (!batch) gpu.finish();
    }
};

Blend::Blend(Gpu& gpu) : impl_(std::make_unique<Impl>(gpu)) {}
Blend::~Blend() = default;

void Blend::clearAutoHud() noexcept { impl_->hudState.Reset(); }
ID3D12Resource* Blend::autoHudState() const noexcept { return impl_->hudState.Get(); }

void Blend::recordAutoHud(ID3D12GraphicsCommandList* list, ID3D12Resource* real,
                          ID3D12Resource* generated) {
    impl_->restore.record(impl_->gpu, list, real, generated, autoHudState());
}

void HudRestore::record(Gpu& gpu, ID3D12GraphicsCommandList* list, ID3D12Resource* real,
                        ID3D12Resource* generated, ID3D12Resource* mask) {
    if (!mask) return;
    if (!list || !real || !generated || real==generated)
        throw std::invalid_argument("Invalid automatic HUD copy");
    validate(real,false);
    validate(generated,true);
    const auto src=real->GetDesc(), dst=generated->GetDesc(), bits=mask->GetDesc();
    if (src.Format!=dst.Format || src.Width!=dst.Width || src.Height!=dst.Height ||
        bits.Format!=DXGI_FORMAT_R32_UINT || bits.Width!=src.Width || bits.Height!=src.Height ||
        bits.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || bits.DepthOrArraySize!=1 ||
        bits.MipLevels!=1 || bits.SampleDesc.Count!=1 || (bits.Flags&D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
        throw std::invalid_argument("Mismatched automatic HUD textures");
    auto* device=gpu.device();
    if (!state_) {
        views_=makeViews(device,3);
        auto program=Pipeline::compile(device,Pass::Restore);
        root_=std::move(program.root);
        state_=std::move(program.state);
    }
    const auto stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto slot=views_->GetCPUDescriptorHandleForHeapStart();
    constexpr auto idle=D3D12_RESOURCE_STATE_COMMON;
    constexpr auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    constexpr auto write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    for (auto* tex:{real,mask}) {
        device->CreateShaderResourceView(tex,nullptr,slot);
        slot.ptr+=stride;
        transition(list,tex,idle,read);
    }
    device->CreateUnorderedAccessView(generated,nullptr,nullptr,slot);
    transition(list,generated,idle,write);
    ID3D12DescriptorHeap* heaps[]{views_.Get()};
    list->SetDescriptorHeaps(1,heaps);
    list->SetComputeRootSignature(root_.Get());
    list->SetComputeRootDescriptorTable(0,views_->GetGPUDescriptorHandleForHeapStart());
    list->SetPipelineState(state_.Get());
    list->Dispatch((UINT(src.Width)+7)/8,(src.Height+7)/8,1);
    transition(list,generated,write,idle);
    for (auto* tex:{real,mask}) transition(list,tex,read,idle);
}

void Blend::restoreHud(ID3D12GraphicsCommandList* list, ID3D12Resource* real,
                       ID3D12Resource* generated, std::span<const HudRegion> regions) {
    if (regions.empty()) return;
    if (regions.size()>maxHudRegions || !list || !real || !generated || real==generated)
        throw std::invalid_argument("Invalid HUD copy");
    const auto src=real->GetDesc(),dst=generated->GetDesc();
    if (src.Width!=dst.Width || src.Height!=dst.Height || src.Format!=dst.Format)
        throw std::invalid_argument("Mismatched HUD textures");

    D3D12_BOX boxes[maxHudRegions]{};
    for (size_t i=0;i<regions.size();++i) {
        const auto r=pixels(regions[i],UINT(src.Width),src.Height);
        boxes[i]={r.x0,r.y0,0,r.x1,r.y1,1};
    }
    const D3D12_TEXTURE_COPY_LOCATION from{real,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};
    const D3D12_TEXTURE_COPY_LOCATION to{generated,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};
    constexpr auto common=D3D12_RESOURCE_STATE_COMMON;
    transition(list,real,common,D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(list,generated,common,D3D12_RESOURCE_STATE_COPY_DEST);
    for (size_t i=0;i<regions.size();++i)
        list->CopyTextureRegion(&to,boxes[i].left,boxes[i].top,0,&from,&boxes[i]);
    transition(list,generated,D3D12_RESOURCE_STATE_COPY_DEST,common);
    transition(list,real,D3D12_RESOURCE_STATE_COPY_SOURCE,common);
}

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
                 std::span<const HudRegion> protectedRegions, Comparison comparison,
                 ID3D12Resource* reference) {
    if (badge > 100) throw std::invalid_argument("Pass badge must be in [0,100]");
    impl_->dispatch(original, result, dst, gain, split, 1u, badge,
                    nullptr, protectedRegions, comparison, reference);
}

void Blend::recordShow(ID3D12GraphicsCommandList* batch, ID3D12Resource* original, ID3D12Resource* result,
                       ID3D12Resource* dst, float gain, float split, unsigned badge,
                       std::span<const HudRegion> protectedRegions, Comparison comparison,
                       ID3D12Resource* reference, AutoHud autoHud) {
    if (!batch || badge>100 || autoHud>AutoHud::Hold)
        throw std::invalid_argument("Invalid presentation batch");
    impl_->dispatch(original,result,dst,gain,split,1u,badge,batch,protectedRegions,comparison,reference,
                    UINT(autoHud));
}

} // namespace lens
