Texture2D<float4> previousRaw : register(t0);
Texture2D<float4> currentRaw : register(t1);
Texture2D<float4> previousReal : register(t2);
Texture2D<float4> currentReal : register(t3);
Texture2D<float2> vectors : register(t4);
RWTexture2D<uint> marks : register(u0);     // Kept from one pair to the next, see below.
RWTexture2D<unorm float4> midpoint : register(u1);
RWTexture2D<float4> flows : register(u2);   // Per cell: motion, whether the picture really follows it.
RWTexture2D<float4> around : register(u3);  // Per cell: the two main motions of the picture around it.
RWTexture2D<uint> sure : register(u4);      // Per cell: how many pixels are overlay for sure.
SamplerState smooth : register(s0);
cbuffer Arguments : register(b0) {
    int2 size, cells;
    uint cell;                      // both in output pixels, scaled to the image height
    int side;
    float2 toField, toPixels;       // between output pixels and vector texels
    uint turn;                      // 0 or 1, in alternation. 2 more: forget the past.
};

// marks: the colour of a pixel (24 bits), the proof that it is overlay (3 bits),
// whether it is still, then whether it is overlay, for even and for odd turns.
// Proof stays as long as the pixel keeps its colour: a turn starts slowly,
// where letters cannot be mistaken for each other, and only then gets fast.
static const uint STILL_BIT = 1u << 27;
static const uint certain = 2;
uint overlayBit(uint t) { return 1u << (28 + (t & 1)); }
uint proof(uint m) { return m >> 24 & 7; }
uint pack(float3 c) {
    const uint3 v = uint3(round(saturate(c)*255));
    return v.r | v.g << 8 | v.b << 16;
}
float3 unpack(uint m) { return float3(m & 255, m >> 8 & 255, m >> 16 & 255)/255; }

static const float level = 1.0/255;
static const float alike = 32*level; // the same colour, give or take the resampling
static const float unchanged = 2.01*level;
static const int2 ring[8] = {
    int2(1,0), int2(-1,0), int2(0,1), int2(0,-1), int2(1,1), int2(1,-1), int2(-1,1), int2(-1,-1)
};

float apart(float3 a, float3 b) {
    a = abs(a-b);
    return max(a.r, max(a.g, a.b));
}
float3 before(int2 p) { return previousRaw.Load(int3(p, 0)).rgb; }
float3 now(int2 p) { return currentRaw.Load(int3(p, 0)).rgb; }
bool inside(int2 p) { return all(p >= 0) && all(p < size); }
int2 cellOf(int2 p) { return int2(uint2(p)/cell); }
float speed(float2 v) { return max(abs(v.x), abs(v.y)); }

// From current to previous, in output pixels.
float2 motion(int2 p) { return vectors.Load(int3((p+0.5)*toField, 0)) * toPixels; }

// Does the picture follow its vector here, in both directions? An object in
// front of a still scene does not: the scene that it hides goes nowhere.
[numthreads(8, 8, 1)]
void flow(uint3 id : SV_DispatchThreadID) {
    if (any(int2(id.xy) >= cells)) return;
    const int2 corner = int2(id.xy*cell);
    const float2 v = motion(min(corner + int(cell/2), size-1));
    const int2 step = int2(round(v));
    int changed = 0, follows = 0;
    float3 low = 1, high = 0;
    [loop] for (uint i=0; i<16; ++i) {
        const int2 p = corner + int2((2*uint2(i%4, i/4)+1)*cell/8);
        if (!inside(p)) continue;
        const float3 a = before(p), b = now(p);
        low = min(low, b);
        high = max(high, b);
        if (apart(a, b) < 10*level || !inside(p+step) || !inside(p-step)) continue;
        ++changed;
        follows += apart(before(p+step), b) < alike && apart(now(p-step), a) < alike;
    }
    // 1 follows, -1 does not, 0 flat ground, which says nothing.
    const bool moving = speed(v) >= 0.5 && changed >= 3;
    flows[id.xy] = float4(v, moving && 3*follows >= 2*changed ? 1 : moving || apart(low, high) >= 24*level ? -1 : 0, 0);
    sure[id.xy] = 0;
}

// Enough of the picture nearby has to move, or further away around flat ground.
// In a turn or a zoom the motion changes evenly from place to place. Fit it and
// read it right here: the centre of a zoom goes nowhere, yet is no overlay.
// Otherwise take the most frequent motion, and a second one.
[numthreads(8, 8, 1)]
void survey(uint3 id : SV_DispatchThreadID) {
    if (any(int2(id.xy) >= cells)) return;
    static const int strides[4] = {2, 4, 10, 24};
    float4 found = 0;
    [loop] for (int scale=0; scale<4 && all(found==0); ++scale) {
        float2 seen[25];
        float3 places[25], products[2] = {float3(0,0,0), float3(0,0,0)};
        float3x3 squares = 0;
        int n = 0, against = 0;
        [loop] for (uint i=0; i<25; ++i) {
            const int2 o = int2(i%5, i/5)-2, q = int2(id.xy) + o*strides[scale];
            if (any(q < 0) || any(q >= cells)) continue;
            const float4 f = flows[q];
            against += f.z < 0;
            if (f.z <= 0) continue;
            const float3 place = float3(1, o);
            squares += float3x3(place, o.x*place, o.y*place);
            products[0] += f.x*place;
            products[1] += f.y*place;
            seen[n] = f.xy;
            places[n++] = place;
        }
        if (n <= against) continue;
        const float3x3 minors = float3x3(cross(squares[1], squares[2]), cross(squares[2], squares[0]), cross(squares[0], squares[1]));
        const float volume = dot(squares[0], minors[0]);
        [branch] if (n >= 6 && volume > 1) {
            const float2x3 fit = float2x3(mul(minors, products[0]), mul(minors, products[1]))/volume;
            const float2 centre = float2(fit[0].x, fit[1].x);
            int fits = 0;
            [loop] for (int c=0; c<n; ++c) fits += speed(mul(fit, places[c]) - seen[c]) <= 1 + speed(centre)/16;
            if (8*fits >= 7*n) { found = float4(centre, 0, 0); break; }
        }
        const int needed = n > 2*against ? 2 : 5;
        float2 first = 0;
        [loop] for (int pick=0; pick<2; ++pick) {
            int most = needed-1;
            float2 best = 0;
            [loop] for (int a=0; a<n; ++a) {
                if (pick && speed(seen[a]-first) <= 2+speed(first)/8) continue;
                int same = 0;
                [loop] for (int b=0; b<n; ++b) same += speed(seen[b]-seen[a]) <= 2+speed(seen[a])/8;
                if (same > most) { most = same; best = seen[a]; }
            }
            if (!pick) first = best;
            else found = float4(first, best);
            if (all(best==0)) break;
        }
        if (all(found==0)) found = float4(first, 0, 0);
    }
    around[id.xy] = found;
}

// Overlay at the last pair. It hides the picture, and goes nowhere itself.
bool hidden(int2 p) { return turn < 2 && (marks[p] & overlayBit(turn+1)); }

// Best match around the place a vector leads to. Accept a vector one pixel
// off, more in a fast turn, which also stretches the picture. A short one must
// not find p itself again. 2 means nothing to compare with: outside the image,
// or behind the overlay. The same ink there may be a letter of the same text.
// 1 more on a miss where nothing moved: that may be overlay too, or flat ground.
float match(Texture2D<float4> image, int2 p, int2 step, float3 colour, inout bool ink) {
    const int2 at = p + step;
    float best = 2;
    [branch] if (inside(at)) {
        [branch] if (hidden(at)) ink = ink || apart(image.Load(int3(at, 0)).rgb, colour) < alike;
        else {
            const int reach = min(1 + int(uint(speed(step))/16), 4);
            [loop] for (int r=0; r<=reach && best>=alike; ++r) [loop] for (int x=-r; x<=r; ++x) {
                [unroll] for (int y=-1; y<=1; y+=2) {
                    const int2 q = at + int2(x, y*(r-abs(x)));
                    if (!inside(q) || all(q == p)) continue;
                    const float d = apart(image.Load(int3(q, 0)).rgb, colour);
                    [branch] if (d < best && !hidden(q)) best = d;
                }
            }
            if (best >= alike && apart(before(at), now(at)) <= unchanged) best += 1;
        }
    }
    return best;
}

[numthreads(8, 8, 1)]
void mark(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy);
    if (any(p >= size)) return;
    const uint old = turn < 2 ? marks[p] : 0;
    const float3 a = before(p), b = now(p);
    const float change = apart(a, b);
    const bool still = change <= unchanged;
    // Partly transparent ink lets a fifth of the background change through.
    int known = still && apart(unpack(old), a) <= unchanged ? int(proof(old)) : 0;
    const float4 main = around[cellOf(p)];
    [branch] if (change <= 0.2 && any(main != 0)) {
        // Overlay ink is wrong for every motion seen around it. A pixel that
        // moved with one of them, a fence that slid by its period or a flat
        // sky all find their colour again, on one side at least: the other
        // side may be behind the overlay.
        const float4 here = flows[cellOf(p)];
        const float2 tries[3] = {main.xy, main.zw, here.z > 0 ? here.xy : 0};
        float one = 2, both = 2; // The worse side, then what is left after a match, for the best motion.
        bool ink = false;
        [loop] for (int j=0; j<3 && one>=alike; ++j) {
            if (speed(tries[j]) < max(0.5, speed(main.xy)/4)) continue;
            const int2 step = int2(round(tries[j]));
            const float back = match(previousRaw, p, step, b, ink), ahead = match(currentRaw, p, -step, a, ink);
            const bool nothing = back == 2 && ahead == 2;
            const float x = back > 1 ? back == 2 ? 0 : back-1 : back, y = ahead > 1 ? ahead == 2 ? 0 : ahead-1 : ahead;
            if (nothing) continue;
            one = min(one, max(x, y));
            both = min(both, min(back, ahead) < alike && max(back, ahead) > 1 ? 0 : max(x, y));
        }
        [branch] if (one >= alike || ink) {
            // Ink that stands out on the same sides in both captures may meet
            // another letter on one side. A larger area where nothing changed
            // needs proof from both. Otherwise wait for a second capture.
            int sides = 0, calm = 0;
            [unroll] for (int k=0; k<8; ++k) {
                const int2 q = clamp(p + ring[k]*side, 0, size-1), n = clamp(p + ring[k], 0, size-1);
                sides += apart(before(q), a) >= 24*level && apart(now(q), b) >= 24*level;
                calm += apart(before(n), now(n)) <= unchanged;
            }
            const bool thin = sides >= 4;
            const float worst = thin ? one : both;
            if (worst < alike) known = thin && ink && still ? min(known+1, 6) : max(known-1, 0);
            else if (worst <= 1 && (still || change <= 0.2*worst)) known = min(known + (thin || (still && calm >= 7) ? 2 : still), 6);
            else if (worst > 1 && thin && ink && still) known = min(known+1, 6);
        } else known = max(known-1, 0);
    }
    uint kind = pack(b) | uint(known) << 24;
    if (still) kind |= STILL_BIT;
    if (known >= int(certain)) {
        kind |= overlayBit(turn);
        InterlockedAdd(sure[cellOf(p)], 1);
    }
    marks[p] = kind | (old & overlayBit(turn+1));
}

// Did this pixel go along with the picture, seen from one capture at least?
bool follows(int2 p, int2 step) {
    return (inside(p+step) && apart(before(p+step), now(p)) < alike) ||
           (inside(p-step) && apart(now(p-step), before(p)) < alike);
}

// Certain pixels in the cells around.
uint nearby(int2 p) {
    uint count = 0;
    [unroll] for (uint k=0; k<9; ++k) count += sure[clamp(cellOf(p) + int2(k%3, k/3)-1, 0, cells-1)];
    return count;
}

// Some ink finds its own colour by chance along the motion, or lets a little of
// the picture through. Follow the certain pixels of the same colour nearby, if
// they are not lost in a larger area. Only the certain ones count, which do not
// change here, so the order of the threads does not matter.
[numthreads(8, 8, 1)]
void grow(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy);
    if (any(p >= size)) return;
    [branch] if (!nearby(p)) return;
    const uint own = marks[p];
    if (proof(own) >= certain) return;
    const float3 a = before(p), b = now(p);
    int touching = 0;
    [unroll] for (int j=0; j<8; ++j) {
        const int2 q = p + ring[j];
        touching += inside(q) && proof(marks[q]) >= certain;
    }
    [branch] if (touching >= 2) {
        // The soft edge of a letter mixes the two: neither still nor moving along.
        const float4 here = flows[cellOf(p)];
        const float2 v = here.z > 0 ? here.xy : around[cellOf(p)].xy;
        if (speed(v) >= 0.5 && !follows(p, int2(round(v)))) { marks[p] = own | overlayBit(turn); return; }
    }
    if (apart(a, b) > 0.2) return;
    int same = 0, found = 0;
    [loop] for (uint i=0; i<81; ++i) {
        const int2 q = p + int2((int2(i%9, i/9)-4)*side*0.5);
        if (!inside(q) || apart(now(q), b) > 48*level || apart(before(q), b) > 48*level) continue;
        ++same;
        found += proof(marks[q]) >= certain;
    }
    if (found >= 2 && 4*found >= same) marks[p] = own | overlayBit(turn);
}

bool overlay(int2 p) { return inside(p) && (marks[p] & overlayBit(turn)); }

// Does a bilinear sample at this place read overlay ink?
bool covered(float2 at) {
    const int2 corner = int2(floor(at));
    const float2 f = at - corner;
    bool found = false;
    [unroll] for (int i=0; i<4; ++i) {
        const int2 o = int2(i & 1, i >> 1);
        const float2 w = o ? f : 1-f;
        found = found || (w.x*w.y >= 0.02 && overlay(corner + o));
    }
    return found;
}

[numthreads(8, 8, 1)]
void restore(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy);
    if (any(p >= size)) return;
    [branch] if (overlay(p)) {
        midpoint[p] = float4(currentReal.Load(int3(p, 0)).rgb, 1);
        return;
    }
    // Letters often lead the search astray. Where the picture moved but does
    // not follow its vector, take the motion of the picture around it, unless
    // the two hardly differ: the search is more precise.
    const float4 main = around[cellOf(p)];
    const float2 own = motion(p);
    const bool still = marks[p] & STILL_BIT, astray = !still && flows[cellOf(p)].z < 0 && any(main != 0) &&
                                                      speed(own-main.xy) > 2 + speed(main.xy)/8;
    const float2 v = astray ? main.xy : own;
    [branch] if (speed(v) < 0.5) return;
    const float2 back = p + v/2, ahead = p - v/2;
    const bool a = covered(back), b = covered(ahead);
    const bool close = astray && nearby(p) >= 8 && follows(p, int2(round(v)));
    [branch] if (!a && !b && !close) return;
    const float3 old = previousReal.SampleLevel(smooth, (back+0.5)/size, 0).rgb;
    const float3 next = currentReal.SampleLevel(smooth, (ahead+0.5)/size, 0).rgb;
    [branch] if (!a && !b) {
        // Between two letters. Both endpoints agree on what is behind them.
        if (all(back >= 0) && all(back <= size-1) && all(ahead >= 0) && all(ahead <= size-1) && apart(old, next) <= 24*level)
            midpoint[p] = float4((old+next)/2, 1);
        return;
    }
    // Further away, only undo a blend of these two samples, or a copy of the
    // overlay where the picture shows none. The interpolation may have followed
    // another vector there. Where `v` is a guess, a blend is the only proof.
    const float3 made = midpoint[p].rgb;
    const bool copy = !astray && apart(a ? old : next, made) <= 64*level && apart(currentReal.Load(int3(p, 0)).rgb, made) > 64*level;
    if (!close && !copy && apart((old+next)/2, made) > 64*level) return;
    const float2 at = a ? ahead : back;
    if (a && b) midpoint[p] = float4(currentReal.Load(int3(p, 0)).rgb, 1);
    else if (all(at >= 0) && all(at <= size-1)) midpoint[p] = float4(a ? next : old, 1);
}
