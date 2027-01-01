// Coarse-to-fine block search between two captures, for generated frames only.
// Vectors go from the current capture to the previous one, in pixels of the
// model grid, whatever the level that found them. CMake compiles each entry
// point ahead of time: the search loops would stall the first generated frame.
cbuffer Arguments : register(b0) {
    uint2 size;    // Model grid.
    uint2 padded;  // Level 0, rounded up so that every level halves exactly.
    uint2 grid;    // Cells written by this pass, `cell` pixels of the level each.
    uint2 parents; // Cells of the field read by this pass, `step` pixels each.
    uint level, cell, step, reach;
    uint from, to;
    uint hint;     // Field with one more candidate per cell, 0 for none.
    uint common;   // Exhaustive search: 0 without the common motion, 1 with it, 2 centred on it and finer.
};
static const uint levels=6;
static const uint camera=15; // Field with a slow common motion, measured again at level 0.
Texture2D<float4> captures[2] : register(t0); // Current, previous.
Texture2D<float> luma[2*levels] : register(t2);
// Vector, confidence, brightness relative to the previous capture. Field 0
// sums up the image: the common motion, its share of the votes and the median
// brightness. At level 0 the last number becomes a verdict, see `unexplained`.
Texture2D<float4> fields[16] : register(t14);
RWTexture2D<float> lumaOut[2*levels] : register(u0);
RWTexture2D<float4> fieldsOut[16] : register(u12);
RWTexture2D<float2> vectors : register(u28);
SamplerState linearClamp : register(s0);

static const int2 ring[9]={int2(0,0),int2(1,0),int2(-1,0),int2(0,1),int2(0,-1),int2(1,1),int2(-1,-1),int2(1,-1),int2(-1,1)};
static const uint2 dims=padded>>level;
static const int2 limit=int2((size+(1u<<level)-1)>>level);
static const float unit=float(1u<<level);

[numthreads(8,8,1)] void prepare(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy>=padded)) return;
    const float2 uv=(min(id.xy,size-1)+.5)/size;
    // Four taps share a model pixel larger than one of the capture. A single
    // one would skip some of them, and fine text would change as it moves.
    float2 full;
    captures[0].GetDimensions(full.x,full.y);
    const float2 apart=max(0,min(1./size-1/full,.5/size))/2;
    float3 now=0,before=0;
    [unroll] for (uint k=0;k<4;++k) {
        const float2 at=uv+apart*(2.*float2(k&1,k>>1)-1);
        now+=captures[0].SampleLevel(linearClamp,at,0).rgb/4;
        before+=captures[1].SampleLevel(linearClamp,at,0).rgb/4;
    }
    const float3 weights=float3(.2126,.7152,.0722);
    lumaOut[0][id.xy]=dot(now,weights);
    lumaOut[levels][id.xy]=dot(before,weights);
}
[numthreads(8,8,1)] void shrink(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy>=grid)) return;
    const float2 uv=(2.*id.xy+1)/dims;
    lumaOut[level+1][id.xy]=luma[level].SampleLevel(linearClamp,uv,0);
    lumaOut[levels+level+1][id.xy]=luma[levels+level].SampleLevel(linearClamp,uv,0);
}

// Share of the error that the best vector removes. Low on flat ground and
// where nothing matches, whatever the contrast of the scene.
float confidence(float rise,float least) { rise=max(0,rise); return rise/(rise+least+.006); }
// Flat areas follow their surroundings. The floor only settles exact ties.
float smoothing(float detail) { return max(.05,saturate(detail*50)); }

// Every displacement of an 8 x 8 window within 16 pixels, one cell per group.
static const int range=16;
static const int span=2*range+1;
static const int extent=2*range+8;
groupshared float past[extent*extent];
groupshared float now[64];
groupshared float costs[span*span];
groupshared uint first,again;
// In a small format a slow motion never falls on whole pixels, and a period of
// a repeated pattern may: the wrong one would match better. The cost rises
// about linearly on each side of a minimum, so the best fraction of a pixel
// would remove half the difference of the two sides, and never more than half
// of the higher one. The coarse searches forgive the second amount: what they
// miss comes back in no finer level.
float settled(uint k,bool coarse) {
    const float s=costs[k];
    const uint2 o=uint2(k%span,k/span);
    float less=0;
    [branch] if (all(o>0) && all(o<uint(span-1))) {
        float4 around=float4(costs[k-1],costs[k+1],costs[k-span],costs[k+span]);
        around=around<1 ? around : around.yxwz; // One side is enough at the border.
        if (all(around>=s) && all(around<1)) {
            const float2 high=max(around.xz,around.yw),low=coarse ? s : min(around.xz,around.yw);
            less=dot(high-low,.5);
        }
    }
    return max(0,s-less);
}
// What surrounds the window, in one capture or the other.
void surround(uint index,uint capture,int2 at,float by) {
    [loop] for (uint n=index;n<uint(extent*extent)/4;n+=64) {
        const int2 q=2*int2(n%(extent/2),n/(extent/2));
        const float4 g=by*luma[capture*levels+level].Gather(linearClamp,float2(at-range+q+1)/dims);
        const uint i=q.y*extent+q.x;
        past[i]=g.w; past[i+1]=g.z; past[i+extent]=g.x; past[i+extent+1]=g.y;
    }
}
void compare(uint index,int2 home) {
    [loop] for (uint k=index;k<uint(span*span);k+=64) {
        const int2 o=int2(k%span,k/span),centre=home+o-range;
        float s=0;
        [loop] for (uint j=0;j<64;++j) s+=abs(now[j]-past[(o.y+j/8)*extent+o.x+j%8]);
        costs[k]=any(centre<0) || any(centre>=limit) ? 1 : s/64;
    }
}
[numthreads(64,1,1)] void search(uint3 group : SV_GroupID,uint index : SV_GroupIndex) {
    const int2 corner=int2(group.xy*cell+cell/2)-4;
    float2 world=0;
    float gain=1;
    [branch] if (common) { world=fields[0][uint2(0,0)].xy/unit; gain=fields[0][uint2(0,0)].w; }
    const int2 base=common==2 ? int2(round(world)) : 0;
    // The last cells reach past the image. Without a centre inside it, they
    // could not stand still.
    const int2 home=min(corner+4,limit-1);
    if (!index) first=again=~0u;
    surround(index,1,corner+base,gain);
    now[index]=luma[level].Load(int3(clamp(corner+int2(index%8,index/8),0,int2(dims)-1),0));
    GroupMemoryBarrierWithGroupSync();
    compare(index,home+base);
    GroupMemoryBarrierWithGroupSync();
    float mean=0,detail=0;
    [loop] for (uint a=0;a<64;++a) mean+=now[a]/64;
    [loop] for (uint b=0;b<64;++b) detail+=abs(now[b]-mean)/64;
    // A repeated pattern matches at every period. Prefer to stand still or to
    // follow the common motion, by a share of the contrast.
    const float weight=max(.03*detail,1.5e-6);
    [loop] for (uint r=index;r<uint(span*span);r+=64) {
        const int2 v=int2(r%span,r/span)-range+base;
        const float s=settled(r,common<2)+weight*min(dot(abs(v),1),dot(abs(v-world),1));
        InterlockedMin(first,(min(uint(s*2097151.),2097151u)<<11)|r);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint best=first&2047;
    const int2 found=int2(best%span,best/span);
    const float fit=settled(best,true);
    float4 result=0;
    if (!index) {
        // An edge says nothing about the motion along itself. Keep the worst of
        // four axes, each with its better side to tolerate half a pixel.
        float least=1;
        [loop] for (uint axis=1;axis<9;axis+=2) {
            float rise=0;
            [loop] for (int side=-2;side<=2;side+=4) {
                const int2 p=found+side*ring[axis];
                if (all(p>=0) && all(p<span) && costs[p.y*span+p.x]<1) rise=max(rise,costs[p.y*span+p.x]-costs[best]);
            }
            least=min(least,rise);
        }
        float before=0;
        [loop] for (uint i=0;i<64;++i) before+=past[(found.y+i/8)*extent+found.x+i%8]/64;
        result=float4(float2(found-range+base)*unit,confidence(least,settled(best,false)),gain*mean/max(before,.001));
    }
    // Does the window match another place of its own capture as well? The windows
    // of a front and the tiles of a wall will follow the common motion, but have
    // little say in it.
    [branch] if (!common) {
        GroupMemoryBarrierWithGroupSync();
        surround(index,0,corner,1);
        GroupMemoryBarrierWithGroupSync();
        compare(index,home);
        GroupMemoryBarrierWithGroupSync();
        [loop] for (uint w=index;w<uint(span*span);w+=64) {
            const int2 away=abs(int2(w%span,w/span)-range);
            if (max(away.x,away.y)>2) InterlockedMin(again,uint(settled(w,true)*2097151.));
        }
        GroupMemoryBarrierWithGroupSync();
        if (again<=uint((fit+.1*detail)*2097151.)) result.z*=.05;
    }
    if (!index) fieldsOut[to][group.xy]=result;
}

// The most frequent displacement away from zero, weighted by confidence. A slow
// one does not show in the smallest format: level 0 votes on it at the end, in
// steps of `reach` pixels, wide enough to meet the first motion seen there.
groupshared uint votes[span*span];
groupshared uint tones[512]; // Brightness ratios from .5 to 1.5.
groupshared uint most,total;
[numthreads(64,1,1)] void vote(uint index : SV_GroupIndex) {
    [loop] for (uint a=index;a<uint(span*span);a+=64) votes[a]=0;
    [loop] for (uint b=index;b<512;b+=64) tones[b]=0;
    if (!index) most=total=0;
    GroupMemoryBarrierWithGroupSync();
    const uint skip=level ? 1 : 2; // One cell in four is enough there.
    const float bin=level ? unit : reach;
    const uint2 cells=parents/skip;
    [loop] for (uint i=index;i<cells.x*cells.y;i+=64) {
        const float4 f=fields[from][skip*uint2(i%cells.x,i/cells.x)];
        const int2 v=int2(round(f.xy/bin));
        const uint weight=uint(f.z*63.);
        InterlockedAdd(total,weight);
        InterlockedAdd(tones[uint(clamp(f.w*512-256,0,511))],weight);
        if (all(abs(v)<=range) && any(abs(v)>(level ? 1 : 0))) InterlockedAdd(votes[(v.y+range)*span+v.x+range],weight);
    }
    GroupMemoryBarrierWithGroupSync();
    [loop] for (uint k=index;k<uint(span*span);k+=64) {
        const int2 o=int2(k%span,k/span);
        uint sum=0;
        [loop] for (uint j=0;j<9;++j) { const int2 p=o+ring[j]; if (all(p>=0) && all(p<span)) sum+=votes[p.y*span+p.x]; }
        // Level 0 has far more cells. In 8K their sum would not fit in 21 bits.
        InterlockedMax(most,(min(level ? sum : sum/8,0x1fffffu)<<11)|k);
    }
    GroupMemoryBarrierWithGroupSync();
    if (index) return;
    const int2 peak=int2((most&2047)%span,(most&2047)/span);
    float2 sum=0;
    float n=0;
    [loop] for (uint j=0;j<9;++j) {
        const int2 p=peak+ring[j];
        if (all(p>=0) && all(p<span)) { const float w=votes[p.y*span+p.x]; sum+=w*(p-range); n+=w; }
    }
    // One cell in twenty is enough to break a tie, never to override a match.
    // A fade or an exposure change would favour whatever has the right
    // brightness. Undo the median ratio, unless it is within half a percent.
    uint tone=0;
    [loop] for (uint seen=0;tone<511;++tone) { seen+=tones[tone]; if (seen*2>=total) break; }
    const float gain=(tone+256.5)/512;
    fieldsOut[to][uint2(0,0)]=float4(n>0 && n*20>=float(total) ? sum/n*(level ? unit : reach) : 0,n/max(1,float(total)),total && abs(gain-1)>.005 ? gain : 1);
}

static const uint quads=16; // An 8 x 8 window, four texels per gather.
static float4 tile[quads];
static float detail;
static float blur; // What half a pixel of motion costs on average.
static const float gain=fields[0][uint2(0,0)].w;
int2 quad(uint k) { return int2(k%4,k/4)*2; }
float2 corner(int2 texel) { return float2(texel+1)/dims; } // Between the four texels of a gather.
void loadTile(int2 c) {
    float mean=0;
    [unroll] for (uint k=0;k<quads;++k) { tile[k]=luma[level].Gather(linearClamp,corner(c+quad(k))); mean+=dot(tile[k],1)/64; }
    detail=blur=0;
    [unroll] for (uint i=0;i<quads;++i) {
        detail+=dot(abs(tile[i]-mean),1)/64;
        blur+=dot(abs(tile[i].wx-tile[i].zy)+abs(tile[i].wz-tile[i].xy),1)/64;
    }
}
bool inside(int2 at,int side) { return all(at>=0) && all(at+side<=limit); }
// Mean absolute difference. What comes from outside the previous capture has
// nothing to compare with and gets a fixed cost, so that borders keep the
// motion of the interior. A part of the window outside the image has none.
float difference(int2 c,int2 v) {
    const int2 q=c+v;
    float s=0;
    [branch] if (inside(c,8) && inside(q,8)) {
        [unroll] for (uint k=0;k<quads;++k) s+=dot(abs(tile[k]-gain*luma[levels+level].Gather(linearClamp,corner(q+quad(k)))),1);
    } else {
        [loop] for (uint i=0;i<quads;++i) {
            const int2 o=quad(i);
            if (!inside(c+o,2)) continue;
            if (inside(q+o,2)) s+=dot(abs(tile[i]-gain*luma[levels+level].Gather(linearClamp,corner(q+o))),1);
            else s+=4*.04;
        }
    }
    return s/64;
}
// Share of what changed in the window that the vector leaves unexplained.
// 0 where nothing changed, -1 where there is too little to judge: on flat
// ground, at a border and where the change is small.
float unexplained(int2 c,float2 v) {
    float moved=0,stood=0,change=0;
    [loop] for (uint k=0;k<quads;++k) {
        // Two by two: grain and the finest detail never match exactly.
        const float now=dot(tile[k],.25);
        const float2 at=c+quad(k)+1;
        const float stay=abs(now-gain*luma[levels+level].SampleLevel(linearClamp,at/dims,0));
        change+=stay;
        if (stay<=.008) continue;
        stood+=stay;
        moved+=abs(now-gain*luma[levels+level].SampleLevel(linearClamp,(at+v)/dims,0));
    }
    const bool judged=detail>.02 && stood>.03*quads && inside(c,8) && inside(int2(round(c+v)),8);
    return change<=.008*quads ? 0 : judged ? max(moved/stood,.001) : -1;
}
static float3 near[9]; // Vector in pixels of this level, weight.
static float weights,strength;
void loadNear(int2 at,int stride) {
    weights=0;
    [unroll] for (uint k=0;k<9;++k) {
        const float4 f=fields[from][clamp(at+ring[k]*stride,0,int2(parents)-1)];
        near[k]=float3(f.xy/unit,f.z+.02);
        weights+=near[k].z;
    }
    strength=.002*unit*smoothing(detail);
}
// Distance to the neighbours, up to a point: an object may differ from all
// of them. One pixel is free, the parent level cannot tell it apart.
float stray(float2 v) {
    float d=0;
    [unroll] for (uint k=0;k<9;++k) {
        const float2 away=max(0,abs(v-near[k].xy)-1);
        d+=near[k].z*min(16,away.x+away.y);
    }
    return strength*d/weights;
}
// Try the vectors of the level above, zero and the hint, then every pixel around the winner.
[numthreads(8,8,1)] void refine(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy>=grid)) return;
    const int2 c=int2(id.xy*cell+cell/2)-4;
    loadTile(c);
    loadNear(int2((id.xy*cell+cell/2)/step),1);
    int2 tries[11];
    [unroll] for (uint i=0;i<9;++i) tries[i]=int2(round(near[i].xy));
    tries[9]=0;
    tries[10]=hint ? int2(round(fields[hint][id.xy].xy/unit)) : 0;
    int2 v=tries[0];
    float raw=difference(c,v),cost=raw+stray(v);
    [loop] for (uint k=1;k<11;++k) {
        const int2 t=tries[k];
        if (all(t==v) || all(t==tries[0])) continue;
        const float d=difference(c,t),s=d+stray(t);
        if (s<cost) { cost=s; raw=d; v=t; }
    }
    const int2 centre=v;
    const float middle=raw;
    float side[9];
    [loop] for (uint r=1;r<9;++r) {
        const int2 t=centre+ring[r];
        const float d=difference(c,t),s=d+stray(t);
        side[r]=d;
        if (s<cost) { cost=s; raw=d; v=t; }
    }
    const float least=min(middle,raw);
    const float rise=min(min(max(side[1],side[2]),max(side[3],side[4])),min(max(side[5],side[6]),max(side[7],side[8])))-least;
    fieldsOut[to][id.xy]=float4(float2(v)*unit,confidence(rise,least),0);
}
// The cost rises on both sides of the true offset. Below 100 % half a pixel
// of this grid is a visible error.
float2 between(int2 c,int2 v,inout float raw,out float edge) {
    const float2 a=float2(difference(c,v-int2(1,0)),difference(c,v-int2(0,1)));
    const float2 b=float2(difference(c,v+int2(1,0)),difference(c,v+int2(0,1)));
    const float2 f=clamp((a-b)/(2*max(max(a,b)-raw,0)+.004),-.5,.5);
    // A straight edge is sure of its motion across itself, not along itself.
    const float2 rise=max(a,b)-raw;
    edge=confidence(max(v.x ? rise.x : 0,v.y ? rise.y : 0),raw);
    raw=max(0,raw-dot(min(a,b)<raw ? 0 : abs(a-b),.5));
    return all(abs(f)<.125) ? 0 : f;
}
// What a flash or a menu uncovers may look like another place, such as the next
// tile of a wall. Did that place follow `world` instead of coming here? Only
// relief along the difference can tell.
bool elsewhere(int2 source,float2 v,int2 world) {
    const float2 apart=v-world;
    const float most=max(abs(apart.x),abs(apart.y));
    const int2 c=source-world;
    bool stayed=false;
    [branch] if (most>=1 && inside(source,8) && inside(c,8)) {
        loadTile(c);
        const float relief=difference(c,world+int2(round(2*apart/most)));
        stayed=relief>.01 && difference(c,world)<.25*relief;
    }
    return stayed;
}
// Give the vectors of the neighbours a chance. This removes isolated errors
// and fills flat or uncovered cells, from far away at first.
[numthreads(8,8,1)] void spread(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy>=grid)) return;
    const int2 c=int2(id.xy*cell+cell/2)-4;
    loadTile(c);
    loadNear(int2(id.xy),reach);
    float cost=1e3,raw=0,sure=fields[from][id.xy].z,state=0;
    float2 v=near[0].xy;
    [loop] for (uint k=0;k<9;++k) {
        const float2 t=near[k].xy;
        if (k && all(t==v)) continue;
        const float d=difference(c,int2(round(t)));
        // After the coarse search a cell may only follow its neighbours, not
        // the one that happens to match on whole pixels: see `settled`.
        const float s=(common==1 ? max(0,d-blur) : d)+stray(t);
        if (s<cost-1e-6) { cost=s; raw=d; v=t; }
    }
    [branch] if (!level) {
        float edge=0;
        [branch] if (raw>0 || any(v!=0)) {
            const bool exact=raw<=0;
            const float2 part=between(c,int2(round(v)),raw,edge);
            if (!exact) v=round(v)+part;
        }
        state=unexplained(c,v);
        if (raw>(detail>.02 ? .12 : .05)) state=max(state,1); // Nothing matches: new or gone, not moved.
        // A straight edge says nothing of the motion along itself. If the rest
        // explains the change, that will do.
        if (state>0) sure=max(sure,.5*edge*saturate(1-state));
        // An even window fits any even patch of its tone.
        sure*=saturate(200*detail);
        // `judge` turns down what would come from a place that stayed, such as
        // the row above a new one. It must not speak for its neighbours either.
        [branch] if (sure>0 && any(abs(v)>=1) && elsewhere(int2(round(c+v)),v,0)) sure=0;
    }
    fieldsOut[to][id.xy]=float4(v*unit,sure,state);
}
// New content matches nothing, except here and there by chance. Water, leaves
// and smoke are no better. What moves finds its match without doubt, and so do
// the cells around it. A cell keeps its vector if those that share it are sure
// of theirs, and averages them to a fraction of a pixel. Where little changes,
// as around a star, few can be: ask for less. Otherwise it stands still, so
// that the captures blend, or follows the camera where that is clearly better.
[numthreads(8,8,1)] void judge(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy>=grid)) return;
    const float4 f=fields[from][id.xy],fast=fields[0][uint2(0,0)],slow=fields[camera][uint2(0,0)];
    const float4 image=slow.z>fast.z ? slow : fast;
    const bool trusted=image.z>.25;
    const int2 c=int2(id.xy*cell+cell/2)-4;
    float2 v=f.xy;
    const int2 source=int2(round(c+v)),world=trusted ? int2(round(image.xy)) : 0;
    // What enters the picture had no place in it before. The nearest cells that
    // had one answer for it.
    const int2 enters=int2(round((clamp(source,0,limit-8)-source)/float(cell)));
    float support=0,changed=0;
    float3 sum=1e-4*float3(v,1); // Alone it keeps its own.
    [loop] for (int y=-3;y<=3;++y) {
        [loop] for (int x=-3;x<=3;++x) {
            const int2 o=enters+int2(x,y);
            const float4 n=fields[from][int2(id.xy)+o];
            const float2 away=abs(n.xy-f.xy);
            const float other=max(away.x,away.y);
            const int distance=max(abs(o.x),abs(o.y));
            changed+=n.w!=0;
            // The motion of a zoom changes from cell to cell.
            if (all(n.xy==0) || other>1+distance) continue;
            support+=n.z*saturate(1-n.w);
            if (other<=1 && distance<=2) sum+=float3(n.xy,1)*(n.z+.02);
        }
    }
    // A clear sky cannot be sure, and may as well follow the camera.
    bool lost=support<(f.w!=0 ? min(2,.05*changed) : 2) && (f.w!=0 || !trusted);
    bool follows=false;
    [branch] if (!lost && f.w!=0) {
        follows=trusted && elsewhere(source,v,world);
        lost=follows || elsewhere(source,v,0);
    }
    [branch] if (lost || (trusted && f.w>=1)) {
        loadTile(c);
        v=follows || (trusted && (!inside(c+world,8) || difference(c,world)<.5*difference(c,0))) ? float2(world) : 0;
    }
    else if (any(v!=0)) v=sum.xy/sum.z;
    fieldsOut[to][id.xy]=float4(v,f.z,lost);
}
// Turns and zooms vary smoothly: interpolate between cells that agree. Where
// they differ the pixel chooses, so that objects keep their outline. A cell
// that stands still keeps zero for a thin overlay that shares it, but one that
// was lost may hold the edge of a neighbour.
[numthreads(8,8,1)] void expand(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy>=size)) return;
    const float4 own=fields[from][id.xy/cell];
    float2 v=own.xy;
    [branch] if (own.w>0 || any(v!=0)) {
        const float2 at=(id.xy+.5)/cell-.5;
        const int2 b=int2(floor(at));
        const float2 f=at-b;
        float2 corners[4],mix=0;
        bool same=true;
        [unroll] for (uint k=0;k<4;++k) {
            const int2 o=int2(k&1,k>>1);
            corners[k]=fields[from][clamp(b+o,0,int2(parents)-1)].xy;
            same=same && all(abs(corners[k]-v)<=2);
            mix+=corners[k]*(o.x ? f.x : 1-f.x)*(o.y ? f.y : 1-f.y);
        }
        [branch] if (same) v=mix;
        else {
            float here[9],best=-.004; // Keep the vector of the cell at equal merit.
            [unroll] for (uint i=0;i<9;++i) {
                const float2 p=id.xy+.5+ring[i];
                here[i]=luma[0].SampleLevel(linearClamp,p/dims,0);
                best+=abs(here[i]-gain*luma[levels].SampleLevel(linearClamp,(p+v)/dims,0))/9;
            }
            [loop] for (uint j=0;j<4;++j) {
                float s=0;
                [unroll] for (uint n=0;n<9;++n) s+=abs(here[n]-gain*luma[levels].SampleLevel(linearClamp,(id.xy+.5+ring[n]+corners[j])/dims,0))/9;
                if (s<best) { best=s; v=corners[j]; }
            }
        }
    }
    // Each capture moves by half the vector. A whole number of its own pixels
    // keeps it sharp, and what the rounding misses is the same on both sides.
    // Half way between two pixels nothing is gained: keep the exact vector.
    float2 full;
    captures[0].GetDimensions(full.x,full.y);
    const float2 shift=v*full/size/2,whole=round(shift);
    vectors[id.xy]=abs(shift-whole)<.42 ? whole*2*size/full : v;
}
