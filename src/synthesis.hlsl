Texture2D<float4> previous : register(t0);
Texture2D<float4> current : register(t1);
Texture2D<float2> motion : register(t2);
Texture2D<float4> processed : register(t3);
RWTexture2D<float4> result : register(u0);
SamplerState bilinear : register(s0);
cbuffer Arguments : register(b0) {
    uint2 size;
    float t;
    uint count;
    uint4 hud[4];
};

float errorRGB(float3 a, float3 b) {
    float3 d=abs(a-b);
    return max(d.x,max(d.y,d.z));
}

bool valid(float2 p) {
    return all(p >= 0) && all(p <= float2(size-1));
}

void reuse(float2 p, float2 uv, inout float3 color) {
    float3 fresh=current.SampleLevel(bilinear,uv,0).rgb;
    color=fresh;
    float2 old=p+motion.Load(int3(p,0));
    [branch] if (!valid(old)) return;
    float2 at=(old+.5)/size;
    float3 base=previous.SampleLevel(bilinear,at,0).rgb;
    float confidence=1-smoothstep(.012,.10,errorRGB(fresh,base));
    [branch] if (confidence==0) return;

    // Blend applies gain later, so keep the signed FP16 range even when
    // just one channel of an otherwise trusted sample has changed.
    float3 prior=processed.SampleLevel(bilinear,at,0).rgb;
    [branch] if (confidence==1) {
        precise float3 transported=prior+(fresh-base);
        color=transported;
        return;
    }
    // Retain the original bound at low confidence. As confidence tends
    // to one, release it continuously even for residuals larger than one.
    float3 residual=prior-base;
    float bound=lerp(.08,1.0,confidence)/min(1.0,2.0*(1.0-confidence));
    color=fresh+confidence*clamp(residual,-bound,bound);
}

bool touchesHud(float2 p) {
    // Include every texel in the bilinear footprint. The integer case uses
    // only one texel, including for single-pixel HUD rectangles.
    [loop] for (uint i=0;i<count;++i)
        if (all(ceil(p)>=float2(hud[i].xy)) && all(floor(p)<float2(hud[i].zw))) return true;
    return false;
}

// A backward field only describes the second endpoint. A moving foreground
// may cross a pixel whose own vector is zero. Probe for motion towards this
// pixel, measured in grid texels, not output pixels.
float2 nearby(int2 cell, int radius, int2 end) {
    float2 left=motion.Load(int3(max(cell-int2(radius,0),0),0));
    float2 right=motion.Load(int3(min(cell+int2(radius,0),end),0));
    float2 up=motion.Load(int3(max(cell-int2(0,radius),0),0));
    float2 down=motion.Load(int3(min(cell+int2(0,radius),end),0));
    float2 v=0;
    float speed=0;
    if (left.x>speed) { v=left; speed=left.x; }
    if (-right.x>speed) { v=right; speed=-right.x; }
    if (up.y>speed) { v=up; speed=up.y; }
    if (-down.y>speed) v=down;
    return v;
}

// A small diagonal mover may miss both axes and cross pixels with identical
// endpoint colors. Share a search on an eight-output-pixel lattice across
// the tile. Each lane samples just one vector, independent of flow resolution.
groupshared uint best;
groupshared float2 candidates[64];
void findCrossing(uint2 group, uint2 lane, uint index) {
    if (!index) best=0;
    GroupMemoryBarrierWithGroupSync();
    uint2 grid;
    motion.GetDimensions(grid.x,grid.y);
    float2 center=float2(group)*8+4;
    float2 offset=float2(lane)*8-28;
    float2 v=motion.Load(int3(floor((center+offset)*grid/size),0));
    candidates[index]=v;
    [branch] if (all(v!=0) && all(abs(v)<float2(grid))) {
        // Include the departure to recover background exposed by the mover.
        // Per-pixel reprojection below still has to verify actual support.
        float2 delta=v*size/grid;
        float2 at=abs(offset+(1-t)*delta), from=abs(offset+delta);
        float dist=min(max(at.x,at.y),max(from.x,from.y));
        if (dist<12) InterlockedMax(best,(uint(12-dist)+1)*64+index);
    }
    GroupMemoryBarrierWithGroupSync();
}

void interpolate(float2 p, float2 uv, inout float3 color) {
    float3 a=previous.Load(int3(p,0)).rgb;
    color=a;
    [branch] if (count && touchesHud(p)) return;
    float3 b=current.Load(int3(p,0)).rgb;
    float fixedError=errorRGB(a,b);
    float3 nearest=t<.5 ? a : b;
    float3 still=lerp(a,b,t);
    color=lerp(still,nearest,smoothstep(.08,.30,fixedError));
    uint2 grid;
    motion.GetDimensions(grid.x,grid.y);
    float2 scale=float2(size)/grid;

    // Keep subpixel precision in smooth fields. At discontinuities the
    // bilinear average may describe neither surface, so use the cell itself.
    int2 cell=int2(uv*grid);
    float2 center=motion.Load(int3(cell,0));
    float2 seed=motion.SampleLevel(bilinear,uv,0);
    if (all(center==0) || any(abs(seed-center)>=.5)) seed=center;
    bool probe=all(seed==0);
    [branch] if (probe) {
        seed=nearby(cell,4,int2(grid)-1);
        [branch] if (all(seed==0)) seed=nearby(cell,8,int2(grid)-1);
        [branch] if (all(seed==0) && best) seed=candidates[best%64];
        if (all(seed==0)) return;
    }
    if (!all(abs(seed)<float2(grid))) return;
    float2 projected=uv-(1-t)*seed/grid;
    float2 refined=motion.SampleLevel(bilinear,projected,0);
    [branch] if (probe || any(abs(refined-seed)>=.5)) {
        int2 at=clamp(int2(projected*grid),0,int2(grid)-1);
        float2 support=motion.Load(int3(at,0));
        if (!all(abs(support-seed)<=.5)) {
            // The foreground does not cover this point at t. Verify the
            // full displacement before preferring the exposed background
            // over the nearest frame. Never read a protected footprint.
            float2 mate=p+(probe ? -seed : seed)*scale;
            if (!valid(mate) || (count && touchesHud(mate))) return;
            float2 atMate=(mate+.5)/size;
            if (probe) {
                float2 back=motion.Load(int3(int2(atMate*grid),0));
                if (all(abs(back-seed)<=.5) && errorRGB(current.SampleLevel(bilinear,atMate,0).rgb,a)<.05)
                    color=b;
            } else if (errorRGB(previous.SampleLevel(bilinear,atMate,0).rgb,b)<.05) color=a;
            return;
        }
        refined=seed;
    }
    if (!all(abs(refined)<float2(grid))) return;
    float2 v=refined*scale;
    float2 first=p+t*v, last=p-(1-t)*v;
    [branch] if (count && (touchesHud(first) || touchesHud(last))) return;
    if (!valid(first) && !valid(last)) return;
    if ((!valid(first) || !valid(last)) && (probe || fixedError==0)) return;
    float2 from=(first+.5)/size, to=(last+.5)/size;
    float3 old=previous.SampleLevel(bilinear,from,0).rgb;
    float3 fresh=current.SampleLevel(bilinear,to,0).rgb;
    if (!valid(first)) { color=fresh; return; }
    if (!valid(last)) { color=old; return; }

    // Preserve a static line even if both warped samples accidentally
    // agree on the same background. A real crossing changes the endpoints
    // at its origin and destination, even when a and b themselves match.
    [branch] if (fixedError==0) {
        float departure=errorRGB(old,current.SampleLevel(bilinear,from,0).rgb);
        float arrival=errorRGB(fresh,previous.SampleLevel(bilinear,to,0).rgb);
        if (max(departure,arrival)<.012) return;
    }

    // Compare the moving and stationary hypotheses. In disocclusions a
    // large disagreement is safer to resolve from the nearer endpoint.
    float warpedError=errorRGB(old,fresh);
    float trust=1-smoothstep(.015,.09,warpedError-fixedError);
    float3 warped=lerp(old,fresh,t);
    float uncertain=smoothstep(.08,.30,min(warpedError,fixedError));
    color=lerp(lerp(still,warped,trust),nearest,uncertain);
}

[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID,
          uint3 lane : SV_GroupThreadID, uint index : SV_GroupIndex) {
    // All lanes, including the padding of a partial tile, must synchronize.
    [branch] if (t!=0) findCrossing(group.xy,lane.xy,index);
    if (any(id.xy>=size)) return;
    float2 p=id.xy, uv=(p+.5)/size;
    float3 color=0;
    [branch] if (t==0) reuse(p,uv,color);
    else interpolate(p,uv,color);
    result[id.xy]=float4(color,1);
}
