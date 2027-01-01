Texture2D<float4> previous : register(t0);
Texture2D<float4> current : register(t1);
Texture2D<float2> motion : register(t2);
Texture2D<float4> processed : register(t3);
RWTexture2D<float4> result : register(u0);
RWTexture2D<uint> trajectories : register(u1);
SamplerState bilinear : register(s0);
cbuffer Arguments : register(b0) {
    uint2 size;
    float t;
    uint count;
    uint4 hud[4];
    uint useTiles;
    uint detached;
};

float errorRGB(float3 a, float3 b) {
    float3 d=abs(a-b);
    return max(d.x,max(d.y,d.z));
}

bool valid(float2 p) {
    return all(p >= 0) && all(p <= float2(size-1));
}

// Both flow estimators can replace off-screen vectors with zero. Near a
// border, infer a pan from the interior only if the old texel is accounted
// for at its new position. A moving neighbour alone could be a foreground.
bool exposedBorder(float2 p, float2 inward, float3 base) {
    float2 probe=p+16*inward;
    if (!valid(probe)) return false;
    float2 delta=motion.Load(int3(probe,0));
    float2 owner=p-delta;
    if (valid(p+delta*abs(inward)) || !valid(owner)) return false;
    if (any(abs(motion.Load(int3(round(owner),0))-delta)>.75)) return false;
    return errorRGB(current.SampleLevel(bilinear,(owner+.5)/size,0).rgb,base)<.05;
}

// Check the local contrast on either side of the current match. Offsets
// are in model pixels even when the input captures are higher resolution.
float supportError(float2 uv, float2 at, float2 stepUV, float3 change) {
    float3 now=current.SampleLevel(bilinear,uv+stepUV,0).rgb;
    float3 then=previous.SampleLevel(bilinear,at+stepUV,0).rgb;
    return errorRGB(now-then,change);
}

float3 decodeSRGB(float3 v) {
    return v<=.04045 ? v/12.92 : pow(max((v+.055)/1.055,0),2.4);
}
float3 encodeSRGB(float3 v) {
    return v<=.0031308 ? 12.92*v : 1.055*pow(max(v,0),1/2.4)-.055;
}

// One texel of the model input. Same linear-light reduction and FP16 rounding
// as fetchPixel and main in blend.hlsl, so an unchanged texel cancels exactly.
float3 modelInput(Texture2D<float4> capture, uint2 texel, uint2 full) {
    float2 at=clamp((float2(texel)+.5)*full/size-.5,0,float2(full-1));
    uint2 lo=uint2(at), hi=min(lo+1,full-1);
    float2 f=frac(at);
    float3 tl=decodeSRGB(capture.Load(int3(lo,0)).rgb);
    float3 tr=decodeSRGB(capture.Load(int3(hi.x,lo.y,0)).rgb);
    float3 bl=decodeSRGB(capture.Load(int3(lo.x,hi.y,0)).rgb);
    float3 br=decodeSRGB(capture.Load(int3(hi,0)).rgb);
    float3 v=encodeSRGB(lerp(lerp(tl,tr,f.x),lerp(bl,br,f.x),f.y));
    uint3 bits=asuint(v);
    return v>=.00006103515625 ? asfloat((bits+4095u+((bits>>13)&1u))&0xffffe000u) : v;
}

void reuse(float2 p, float2 uv, inout float3 color) {
    float3 fresh=current.SampleLevel(bilinear,uv,0).rgb;
    // Below full scale, the encoded average above only serves the tests. The
    // colour starts from what the model would have seen for this capture.
    uint2 full;
    current.GetDimensions(full.x,full.y);
    bool reduced=any(full!=size);
    float3 now=fresh;
    [branch] if (reduced) now=modelInput(current,uint2(p),full);
    color=now;
    float2 old=p+motion.Load(int3(p,0));
    [branch] if (!valid(old)) return;
    float2 at=(old+.5)/size;
    float3 base=previous.SampleLevel(bilinear,at,0).rgb;
    float confidence=1-smoothstep(.012,.10,errorRGB(fresh,base));
    [branch] if (confidence==0) return;

    [branch] if (detached) {
        float2 edge=min(p,float2(size-1)-p);
        [branch] if (all(old==p) && any(edge<16)) {
            [branch] if (edge.x<16 && exposedBorder(p,float2(p.x==edge.x ? 1 : -1,0),base)) return;
            [branch] if (edge.y<16 && exposedBorder(p,float2(0,p.y==edge.y ? 1 : -1),base)) return;
        }
        // A newly revealed surface can match the old foreground at the
        // centre. Require disagreement on BOTH sides of at least one axis.
        // A single changed neighbour is normal at a valid silhouette.
        float2 room=min(edge,min(old,float2(size-1)-old));
        float2 dx=float2(1./size.x,0),dy=float2(0,1./size.y);
        float3 change=fresh-base;
        float x=min(supportError(uv,at,dx,change),supportError(uv,at,-dx,change));
        float y=min(supportError(uv,at,dy,change),supportError(uv,at,-dy,change));
        float mismatch=max(room.x>=1 ? x : 0,room.y>=1 ? y : 0);
        confidence*=1-smoothstep(.06,.22,mismatch);
        [branch] if (confidence==0) return;
    }

    // Blend applies gain later, so keep the signed FP16 range even when
    // just one channel of an otherwise trusted sample has changed.
    float3 prior, then=base;
    [branch] if (reduced) {
        // Give the old input and output the same weights at model texels.
        uint2 lo=uint2(old), hi=min(lo+1,size-1);
        float2 f=old-lo;
        prior=then=0;
        [unroll] for (uint i=0;i<4;++i) {
            uint2 texel=uint2(i&1 ? hi.x : lo.x,i&2 ? hi.y : lo.y);
            float share=(i&1 ? f.x : 1-f.x)*(i&2 ? f.y : 1-f.y);
            [branch] if (share>0) {
                prior+=share*processed.Load(int3(texel,0)).rgb;
                then+=share*modelInput(previous,texel,full);
            }
        }
    } else prior=processed.SampleLevel(bilinear,at,0).rgb;
    [branch] if (confidence==1) {
        precise float3 transported=prior+(now-then);
        color=transported;
        return;
    }
    // Retain the original bound at low confidence. As confidence tends
    // to one, release it continuously even for residuals larger than one.
    float3 residual=prior-then;
    float bound=lerp(.08,1.0,confidence)/min(1.0,2.0*(1.0-confidence));
    color=now+confidence*clamp(residual,-bound,bound);
}

bool touchesHud(float2 p) {
    // Include every texel in the bilinear footprint. The integer case uses
    // only one texel, including for single-pixel HUD rectangles.
    [loop] for (uint i=0;i<count;++i)
        if (all(ceil(p)>=float2(hud[i].xy)) && all(floor(p)<float2(hud[i].zw))) return true;
    return false;
}

// Scatter only exposed leading edges of a backwards motion field. A pan
// with coherent motion has no internal edges. A fast moving thin object
// leaves candidates along its entire path, including its old position.
// The same grid serves all fractions of the pair. Winner selection favours
// faster motion, then a deterministic cell, not thread scheduling order.
void scatter(uint2 cell) {
    uint2 grid;
    motion.GetDimensions(grid.x,grid.y);
    if (any(cell>=grid)) return;
    float2 v=motion.Load(int3(cell,0));
    if (!all(abs(v)<float2(grid)) || all(abs(v)<.5)) return;
    int2 next=clamp(int2(cell)+int2(sign(v)),0,int2(grid)-1);
    if (all(abs(motion.Load(int3(next,0))-v)<=.5)) return;
    // Do not let isolated flow spikes overwrite a coherent neighbouring
    // trajectory or turn a noisy field into millions of long scatter loops.
    // No motion hypothesis is invented for these pixels. Their own vector
    // is still available to the direct, per-pixel reprojection below.
    int2 inside=int2(cell)-int2(sign(v));
    if (!all(abs(motion.Load(int3(inside,0))-v)<=.5)) {
        int2 axis=abs(v.x)>abs(v.y) ? int2(0,1) : int2(1,0);
        if (!all(abs(motion.Load(int3(int2(cell)-axis,0))-v)<=.5) &&
            !all(abs(motion.Load(int3(int2(cell)+axis,0))-v)<=.5)) return;
    }
    float2 scale=float2(size)/grid;
    float2 start=(cell+.5)*scale, delta=v*scale;
    float span=max(abs(delta.x),abs(delta.y));
    // Bound the work on corrupt/discontinuous flow. The unwarped fallback
    // remains available for motion beyond the search range.
    if (span>128) return;
    uint key=(min(15u,1+uint(span/4))<<28) | (cell.y*grid.x+cell.x);
    uint steps=max(1u,uint(ceil(span/2)));
    // Cover the source cell footprint and the half step to either side
    // of each sample. A diagonal segment can otherwise miss a tile corner.
    float2 radius=min(5.,scale*.5+.999);
    uint4 last=0xffffffff;
    [loop] for (uint j=0;j<=steps;++j) {
        float2 at=start+delta*(float(j)/steps);
        if (any(at<0) || any(at>=float2(size))) break;
        uint2 lo=uint2(max(0.,at-radius))/4;
        uint2 hi=min(uint2(at+radius),size-1)/4;
        if (all(last==uint4(lo,hi))) continue;
        [loop] for (uint y=lo.y;y<=hi.y;++y)
            [loop] for (uint x=lo.x;x<=hi.x;++x) InterlockedMax(trajectories[uint2(x,y)],key);
        last=uint4(lo,hi);
    }
}

// Keep a persistent one-pixel stroke over a moving background. Require
// two stable, contrasting neighbours, otherwise a genuine crossing over
// an unchanged patch would be incorrectly treated as part of the overlay.
bool fixedStroke(int2 p,int2 axis,float3 center) {
    int2 loPos=max(0,p-axis), hiPos=min(int2(size)-1,p+axis);
    float3 lo=previous.Load(int3(loPos,0)).rgb;
    float3 hi=previous.Load(int3(hiPos,0)).rgb;
    return min(errorRGB(lo,center),errorRGB(hi,center))>=.15 && errorRGB(lo,hi)<=.04 &&
           errorRGB(lo,current.Load(int3(loPos,0)).rgb)<.012 &&
           errorRGB(hi,current.Load(int3(hiPos,0)).rgb)<.012;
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
        [branch] if (useTiles) {
            uint key=trajectories[uint2(p)/4];
            if (!key) return;
            uint id=key&0x0fffffffu;
            seed=motion.Load(int3(id%grid.x,id/grid.x,0));
        } else {
            seed=nearby(cell,4,int2(grid)-1);
            [branch] if (all(seed==0)) seed=nearby(cell,8,int2(grid)-1);
            [branch] if (all(seed==0) && best) seed=candidates[best%64];
        }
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
    [branch] if (fixedError<.012) {
        float departure=errorRGB(old,current.SampleLevel(bilinear,from,0).rgb);
        float arrival=errorRGB(fresh,previous.SampleLevel(bilinear,to,0).rgb);
        if (max(departure,arrival)<.012) return;
        if (errorRGB(a,old)>.15 &&
            (fixedStroke(int2(p),int2(1,0),a) || fixedStroke(int2(p),int2(0,1),a))) return;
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
    [branch] if (t==-1) {
        if (all(id.xy<(size+3)/4)) trajectories[id.xy]=0;
        return;
    }
    [branch] if (t==-2) { scatter(id.xy); return; }
    // All lanes, including the padding of a partial tile, must synchronize.
    [branch] if (t>0 && !useTiles) findCrossing(group.xy,lane.xy,index);
    if (any(id.xy>=size)) return;
    float2 p=id.xy, uv=(p+.5)/size;
    float3 color=0;
    [branch] if (t==0) reuse(p,uv,color);
    else interpolate(p,uv,color);
    result[id.xy]=float4(color,1);
}
