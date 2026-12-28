#pragma once

// Original procedural scene for the D3D11 test source. All geometry, lighting
// and materials are computed per ray. No image, clip or external shader file.
namespace orbit {
inline constexpr char shader[] = R"HLSL(
cbuffer Scene : register(b0) {
    float2 dimensions;
    float seconds;
    float padding;
};

float4 vs(uint id : SV_VertexID) : SV_Position {
    return float4(id == 1 ? 3.0 : -1.0, id == 2 ? -3.0 : 1.0, 0, 1);
}

static const float3 eye = float3(0, 0, -5);
static const float3 sun = float3(-0.48, 0.64, -0.60);
static const float miss = 100.0;

float hitSphere(float3 offset, float3 direction, float radius) {
    float projection = -dot(offset, direction);
    float discriminant = projection * projection - dot(offset, offset) + radius * radius;
    return discriminant > 0.0 ? projection - sqrt(max(discriminant, 0.0)) : miss;
}

// Soft shadow cast by the planet on its rings and two moons.
float shadow(float3 p) {
    float3 nearest = p + sun * max(-dot(p, sun), 0.0);
    return 0.16 + 0.84 * smoothstep(0.94, 1.06, length(nearest));
}

float3 sky(float3 ray) {
    float2 grid = ray.xy / ray.z * 68.0;
    float2 tile = floor(grid);
    float seed = frac(sin(dot(tile, float2(37.17, 91.43))) * 15473.1);
    float2 dotPos = frac(grid) - 0.16 - 0.68 * frac(float2(31.7, 27.1) * seed);
    float star = (1.0 - smoothstep(0.0, 0.11, length(dotPos))) * smoothstep(0.78, 1.0, seed);
    float glow = saturate(1.0 - length(eye - ray * dot(eye, ray)) * 0.43);
    float3 base = lerp(float3(0.066, 0.016, 0.092), float3(0.003, 0.008, 0.036),
                       smoothstep(-0.4, 0.21, ray.y));
    return base + float3(0.04, 0.18, 0.29) * glow * glow + star;
}

// Broad swirls and fine, bright fronts rotate with the surface. The inclined
// bands cross the centre of the validation patch even in the absence of moons.
float3 clouds(float3 q) {
    float wave = 7.0 * q.x + 17.0 * q.y
               + 2.7 * sin(5.0 * q.x - 3.0 * q.y + 2.0 * q.z)
               + 0.6 * sin(14.0 * q.z + 11.0 * q.y);
    float fine = sin(6.0 * wave + sin(19.0 * q.x));
    float phase = sin(wave + 0.12 * fine);
    float3 water = lerp(float3(0.008, 0.056, 0.13), float3(0.015, 0.67, 0.72),
                        smoothstep(-1.0, 0.14, phase));
    float3 ochre = lerp(float3(0.95, 0.19, 0.06), float3(1.0, 0.82, 0.35),
                        smoothstep(0.18, 1.0, phase));
    float3 bands = lerp(water, ochre, smoothstep(0.10, 0.22, phase));
    float crest = 1.0 - smoothstep(0.035, 0.11, abs(phase + 0.23));
    return lerp(bands * (0.89 + 0.11 * fine), float3(0.90, 0.99, 1.0), crest);
}

float3 trace(float3 ray) {
    float3 axis = normalize(float3(0.28, 1.0, -0.32));
    float3 east = normalize(cross(axis, float3(0, 0, 1)));
    float3 north = cross(east, axis);
    float a = seconds * 0.86;
    float b = seconds * 0.69 + 2.75;
    float3 coral = 2.26 * (east * cos(a) + north * sin(a));
    float3 ice = 2.62 * (east * cos(b) + north * sin(b));
    float body = hitSphere(eye, ray, 1.0);
    float red = hitSphere(eye - coral, ray, 0.19);
    float blue = hitSphere(eye - ice, ray, 0.13);
    float nearest = min(body, min(red, blue));

    float divisor = dot(ray, axis);
    if (divisor < -0.0001) {
        float distanceToPlane = -dot(eye, axis) / divisor;
        if (distanceToPlane < nearest) {
            float3 p = eye + ray * distanceToPlane;
            float r = length(p);
            if ((r > 1.23 && r < 1.64) || (r > 1.70 && r < 1.97)) {
                float streak = 0.5 + 0.5 * sin(r * 118.0 + 1.6 * sin(r * 50.0));
                float3 copper = lerp(float3(0.47, 0.105, 0.04), float3(1, 0.68, 0.27), streak);
                float3 dust = lerp(copper, float3(1, 0.95, 0.69), smoothstep(1.78, 1.97, r));
                return dust * shadow(p);
            }
        }
    }

    if (nearest == miss) return sky(ray);
    float3 hit = eye + ray * nearest;
    float3 normal, pigment;
    if (nearest == body) {
        normal = normalize(hit);
        float s = sin(seconds * 0.59), c = cos(seconds * 0.59);
        float x = dot(normal, east), z = dot(normal, north);
        pigment = clouds(float3(x*c - z*s, dot(normal, axis), z*c + x*s));
    } else {
        normal = normalize(hit - (nearest == red ? coral : ice));
        pigment = (nearest == red ? float3(1, 0.19, 0.085) : float3(0.52, 0.90, 1)) * shadow(hit);
    }
    float rim = pow(saturate(1.0 + dot(normal, ray)), 3.0);
    float diffuse = saturate(dot(normal, sun));
    return pigment * (0.096 + 0.95 * diffuse) + float3(0.17, 0.51, 0.82) * rim;
}

float4 ps(float4 pos : SV_Position) : SV_Target {
    // Test build only. A nonzero fourth constant enables ClipCounter's
    // 16-bit pixel code. Ordinary animation always supplies zero.
    if (padding>0 && pos.y>=12 && pos.y<21 && pos.x>=12 && pos.x<140) {
        uint bit=(uint(pos.x)-12)/8;
        float value=float((uint(padding)>>bit)&1);
        return float4(value,value,value,1);
    }
    float2 uv = (pos.xy - 0.5 * dimensions) * float2(1, -1) / dimensions.y;
    float2 delta = float2(0.25, 0.25) / dimensions.y;
    float3 color = trace(normalize(float3(uv - delta, 1.35)))
                 + trace(normalize(float3(uv + delta, 1.35)));
    return float4(sqrt(saturate(0.5 * color)), 1.0);
}
)HLSL";
} // namespace orbit
