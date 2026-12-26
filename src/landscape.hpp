#pragma once
#include "image.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace lens {
// Local illustration for the screen placement control. It never samples
// the desktop or starts a capture. Render it once and cache as a D3D11 SRV.
inline Image placementLandscape() {
    struct Color { float r,g,b; };
    const auto mix=[](Color a,Color b,float t) {
        const float k=std::clamp(t,0.f,1.f);
        return Color{a.r+(b.r-a.r)*k,a.g+(b.g-a.g)*k,a.b+(b.b-a.b)*k};
    };
    const auto noise=[](unsigned n) {
        n=(n^(n>>16))*0x7feb352du;
        n=(n^(n>>15))*0x846ca68bu;
        return float((n^(n>>16))&65535u)/65535.f;
    };
    const auto hills=[&](float x,unsigned seed) {
        float v=0;
        for (float amplitude=.095f;amplitude>.0004f;amplitude*=.57f) {
            const unsigned pos=unsigned(x);
            const float t=x-pos;
            v+=amplitude*((1-t)*noise(seed+pos)+t*noise(seed+pos+1)-.5f);
            x*=2.07f;
            seed+=873;
        }
        return v;
    };
    constexpr unsigned w=1536,h=864;
    constexpr float horizon=.716f;
    Image image{w,h,std::vector<uint8_t>(4*w*h,255)};
    constexpr Color layers[]={{76,133,145},{51,111,125},{33,87,100},{16,62,75},{10,44,55},{6,28,40}};
    std::array<std::array<float,w>,6> ridges{};
    for (unsigned i=0;i<6;++i) {
        for (unsigned col=0;col<w;++col) {
            const float x=float(col)/w;
            const float side=i%2==0 ? x : 1-x;
            float y=.435f+.058f*i+.065f*std::sin(x*9+i*2.35f)+hills(x*10,301*i+15);
            y+=.27f*(.57f-side);
            if (i>=3) {
                const float f=std::max(0.f,side-.46f);
                y+=.23f-.75f*f;
                y-=f*(.03f*noise(col/3+i*37)+.016f*noise(col));
            }
            ridges[i][col]=y;
        }
    }
    const Color sky{11,30,51}, sun{255,240,201}, haze{120,197,196};
    for (unsigned row=0;row<h;++row) {
        const float y=float(row)/h;
        const bool water=y>horizon;
        const float dist=std::abs(y-horizon);
        const float rough=water ? (noise(row*3)-.5f)*(.004f+.06f*dist) : 0;
        for (unsigned col=0;col<w;++col) {
            const float x=float(col)/w;
            const auto idx=row*w+col;
            const float grain=noise(idx)-.5f;
            const float yy=water ? horizon-dist*.81f+rough+grain*.009f : y;
            const float dx=(x-.61f)*16.f/9.f,dy=yy-.365f;
            const float radius=std::sqrt(dx*dx+dy*dy);
            Color c=mix(sky,haze,yy*1.95f);
            c=mix(c,{250,197,140},std::exp(-radius*5.f)*.95f);
            if (radius<.059f) c=sun;
            if (yy<.33f && noise(idx+173)>.99969f) c=mix(c,sun,.65f);
            for (unsigned i=0;i<6;++i) {
                const float above=yy-ridges[i][col];
                if (above>=0) c=mix(layers[i],haze,std::min(.28f,above*.9f)*(1.f-i*.16f));
            }
            if (water) {
                c=mix(c,{7,39,55},.22f+dist*1.25f+rough*3);
                const float ripple=noise(row*1063+col/23);
                if (ripple>.96f) c=mix(c,haze,.12f);
                if (std::abs(dx+rough)<.012f+dist*.23f && ripple>.69f) c=mix(c,sun,.55f-dist);
            }
            const auto byte=[&](float v){return uint8_t(std::clamp(v+grain*3.f,0.f,255.f));};
            image.rgba[4*idx]=byte(c.r);
            image.rgba[4*idx+1]=byte(c.g);
            image.rgba[4*idx+2]=byte(c.b);
        }
    }
    return image;
}
} // namespace lens
