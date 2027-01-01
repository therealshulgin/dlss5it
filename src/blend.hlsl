// Presentation, input mix and automatic HUD mask. The build compiles one
// variant for each set of defines, listed in CMakeLists.txt.
// fxc takes every early return for an uninitialized result (4000). The signed
// divisions (3556) only size the automatic HUD mask.
#pragma warning(disable : 4000 3556)
#ifdef RESTORE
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
#else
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

#ifdef DETAIL
// The capture at the size of the result, reduced exactly like the model input.
Texture2D<float4> reduced : register(DETAIL);

// Enlarge only what the model changed, over the detail of the capture. Where
// the model lowered the contrast, the local slope between the change and the
// reduced capture lowers that detail as well. Many passes would otherwise
// leave dark outlines and the original relief on surfaces that the model has
// flattened. Detail is never amplified. Equal texels, including the whole
// image of an identity model, return the capture itself.
float4 modelPixel(Texture2D<float4> tex, PixelCoord pixel) {
    uint2 size;
    reduced.GetDimensions(size.x, size.y);
#ifdef COMPARE
    // Without a selected pass, the reference is the capture.
    uint2 own;
    tex.GetDimensions(own.x, own.y);
    [branch] if (any(own != size)) return fetchPixel(tex, pixel);
#endif
    float4 original = fetchPixel(sourceA, pixel);
    float2 pos = clamp((float2(pixel) + 0.5) * size / dimensions - 0.5,
                       float2(0, 0), float2(size - 1));
    uint2 lo = uint2(pos), hi = min(lo + 1, size - 1);
    float2 f = frac(pos);
    uint2 at[4] = {lo, uint2(hi.x, lo.y), uint2(lo.x, hi.y), hi};
    float4 part = float4((1 - f.x) * (1 - f.y), f.x * (1 - f.y), (1 - f.x) * f.y, f.x * f.y);
    float4x3 before, change;
    [unroll] for (uint i = 0; i < 4; ++i) {
        before[i] = reduced.Load(int3(at[i], 0)).rgb;
        change[i] = tex.Load(int3(at[i], 0)).rgb - before[i];
    }
    // All three channels share one slope, so that edges between colours of
    // equal luminance count too and the detail keeps its hue.
    float3 mean = mul(float4(0.25, 0.25, 0.25, 0.25), before);
    float joint = 0, spread = 0.012;
    [unroll] for (uint j = 0; j < 4; ++j) {
        joint += dot(before[j] - mean, change[j]);
        spread += dot(before[j] - mean, before[j] - mean);
    }
    float slope = clamp(joint / spread, -1.0, 0.0);
    float3 detail = original.rgb - mul(part, before);
    return float4(saturate(original.rgb + mul(part, change) + slope * detail), original.a);
}
#else
#define modelPixel fetchPixel
#endif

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
    [branch] if (showReference) return modelPixel(reference, pointAt);
    float w = weight;
#else
    float w = (keep || showReference) ? 0.0 : weight;
#endif
    float4 value;
    [branch] if (w == 0.0) value = fetchPixel(sourceA, pointAt);
    else if (w == 1.0) value = modelPixel(sourceB, pointAt);
    else {
        float4 a = decodeSRGB(fetchPixel(sourceA, pointAt));
        float4 b = decodeSRGB(modelPixel(sourceB, pointAt));
        value = encodeSRGB(a + w * (b - a));
    }
#ifdef COMPARE
    [branch] if (view == differenceView) {
        float3 a = floor(saturate(modelPixel(reference, pointAt).rgb) * 255.0 + 0.5);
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
#endif
