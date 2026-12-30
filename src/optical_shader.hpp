#pragma once

// GPU-to-GPU bridge. The D3D12 buffers use packed rows. cudaMemcpy2DAsync
// accounts for NVIDIA's independent pitches on the other side of the bridge.
namespace lens::optical {
inline constexpr char shader[] = R"HLSL(
Texture2D<float4> raw : register(t0);
ByteAddressBuffer previous : register(t1);
ByteAddressBuffer flow : register(t2);
Texture2D<float4> lastRaw : register(t3);
RWTexture2D<float2> vectors : register(u0);
RWByteAddressBuffer current : register(u1);
RWByteAddressBuffer score : register(u2);
SamplerState linearClamp : register(s0);
cbuffer Params : register(b0) {
    uint2 size;
    uint2 padded;
    uint stabilize;
    uint cell;
};

uint offset(uint2 p) { return 4 * (p.y * padded.x + p.x); }

// NVIDIA's ABGR8 is RGBA in little-endian memory. Sampling an SRV deals
// with WGC's BGRA layout. Extend tiny frames only by clamping the last row
// and column, so vectors stay in the coordinate system of the model.
[numthreads(16, 16, 1)]
void packFrame(uint3 thread : SV_DispatchThreadID) {
    if (any(thread.xy >= padded)) return;
    uint2 pixel = min(thread.xy, size - 1);
    uint2 nativeSize;
    raw.GetDimensions(nativeSize.x, nativeSize.y);
    float4 color;
    if (all(nativeSize == size)) color = raw.Load(int3(pixel, 0));
    else color = raw.SampleLevel(linearClamp, (pixel + 0.5) / size, 0);
    uint4 bytes = uint4(color * 255.0 + 0.5);
    current.Store(offset(thread.xy), bytes.x | (bytes.y << 8) | (bytes.z << 16) | (bytes.w << 24));
}

int3 rgb(uint v) {
    return int3(v & 255, (v >> 8) & 255, (v >> 16) & 255);
}
float3 difference(uint2 p) {
    uint pos = offset(p);
    return (rgb(current.Load(pos)) - rgb(previous.Load(pos))) / 255.0;
}
float3 sampleDifference(float2 uv) {
    float2 pos = clamp(uv * size - 0.5, 0.0, float2(size - 1));
    uint2 lo = uint2(pos), hi = min(lo + 1, size - 1);
    float2 f = frac(pos);
    return lerp(lerp(difference(lo), difference(uint2(hi.x, lo.y)), f.x),
                lerp(difference(uint2(lo.x, hi.y)), difference(hi), f.x), f.y);
}

// Same patch and per-tap statistics as Motion on the two packed inputs.
groupshared float2 change[256];
[numthreads(16,16,1)]
void detect(uint3 id : SV_GroupThreadID, uint index : SV_GroupIndex) {
    float3 delta = 0;
    float activity = 0;
    [loop] for (uint j = 0; j < 4; ++j) {
        [loop] for (uint i = 0; i < 4; ++i) {
            float3 d = sampleDifference((id.xy * 4 + float2(i,j) + 0.5) / 64);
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
    if (!index) {
        score.Store(0, asuint(change[0].x / 256));
        score.Store(4, asuint(saturate(change[0].y / 256)));
        score.Store(8, 0);
    }
}

// A small detail can disappear entirely during downsampling. Compare
// the original crop, ignoring alpha, before rejecting a repeated capture.
[numthreads(16,16,1)]
void comparePixels(uint3 id : SV_DispatchThreadID) {
    if (score.Load(4) != 0) return;
    uint2 dims;
    raw.GetDimensions(dims.x, dims.y);
    if (any(id.xy >= dims)) return;
    bool changed;
    if (all(dims == size)) {
        uint pos = offset(id.xy);
        changed = ((current.Load(pos) ^ previous.Load(pos)) & 0x00ffffff) != 0;
    } else {
        changed = any(raw.Load(int3(id.xy,0)).rgb != lastRaw.Load(int3(id.xy,0)).rgb);
    }
    if (changed) score.InterlockedOr(8, asuint(1.0));
}

bool exactMatch(int2 p, int2 q) {
    if (any(p < 1) || any(q < 1) || any(p + 1 >= int2(size)) || any(q + 1 >= int2(size)))
        return false;
    bool same = true;
    [unroll] for (int j=-1; j<=1; ++j) {
        uint a = offset(uint2(p + int2(-1,j)));
        uint b = offset(uint2(q + int2(-1,j)));
        same = same && all(current.Load3(a) == previous.Load3(b));
    }
    return same;
}

[numthreads(16,16,1)]
void unpackFlow(uint3 thread : SV_DispatchThreadID) {
    uint2 p = thread.xy;
    if (any(p >= size)) return;
    // Two signed S10.5 displacements, current pixel to previous pixel.
    // The grid describes coverage, not units. Use the owning cell, without
    // inventing interpolated vectors between independently moving objects.
    uint2 block = p / cell;
    uint value = flow.Load(4 * (block.y * (padded.x / cell) + block.x));
    int2 pair = int2(asint(value << 16) >> 16, asint(value) >> 16);
    float2 delta = float2(pair) / 32.0;
    [branch] if (stabilize) {
        float2 nearest = round(delta);
        if (all(abs(delta-nearest) <= 0.25) && exactMatch(int2(p), int2(p) + int2(nearest)))
            delta = nearest;
    }
    float2 q = p + delta;
    vectors[p] = all(q >= 0.0) && all(q < size) ? delta : 0.0;
}
)HLSL";
} // namespace lens::optical
