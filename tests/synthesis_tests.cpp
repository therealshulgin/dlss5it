#include "synthesis.hpp"

#include <DirectXPackedVector.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <tuple>

namespace {
using namespace lens;
using namespace DirectX::PackedVector;
constexpr auto flow=DXGI_FORMAT_R16G16_FLOAT;
constexpr auto rgba=DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr auto fp16=DXGI_FORMAT_R16G16B16A16_FLOAT;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void reject(auto call) {
    try { call(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Invalid synthesis input accepted");
}

std::span<const uint8_t> bytes(const std::vector<HALF>& data) {
    return {reinterpret_cast<const uint8_t*>(data.data()),data.size()*sizeof(HALF)};
}

void halfRate(Gpu& gpu,Synthesis& synth) {
    constexpr unsigned w=67,h=41,dx=3,dy=2;
    auto old=gpu.make(w*2,h*2,DXGI_FORMAT_B8G8R8A8_UNORM);
    auto current=gpu.make(w*2,h*2,rgba);
    auto processed=gpu.make(w,h,fp16,true);
    auto field=gpu.make(w,h,flow);
    auto result=gpu.make(w,h,fp16,true);
    std::vector<uint8_t> a(16*w*h),b(16*w*h);
    std::vector<HALF> v(2*w*h),effect(4*w*h);
    std::vector<int> expected(4*w*h);
    const auto source=[](unsigned x,unsigned y,unsigned c) { return 35+int((x*13+y*23+c*31)%120); };
    const auto residual=[](unsigned x,unsigned c) { return (x%2 ? -15 : 30)+int(c)*5; };
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
        const auto i=y*w+x;
        const bool changed=x>=31 && x<42;
        const bool covered=x>=dx && y>=dy;
        v[2*i]=XMConvertFloatToHalf(-float(dx));
        v[2*i+1]=XMConvertFloatToHalf(-float(dy));
        for (unsigned c=0;c<3;++c) {
            const int original=source(x,y,c);
            // A small change in the raw input must survive residual transfer.
            const int fresh=changed ? 233 : covered ? source(x-dx,y-dy,c)+2 : original;
            expected[4*i+c]=fresh+(covered && !changed ? residual(x-dx,c) : 0);
            effect[4*i+c]=XMConvertFloatToHalf(float(original+residual(x,c))/255.f);
            for (unsigned j=0;j<2;++j) for (unsigned k=0;k<2;++k) {
                const auto p=4*((y*2+j)*w*2+x*2+k);
                a[p+2-c]=uint8_t(original);
                b[p+c]=uint8_t(fresh);
            }
        }
        expected[4*i+3]=255;
    }
    gpu.upload(old.Get(),a);
    gpu.upload(current.Get(),b);
    gpu.upload(processed.Get(),bytes(effect));
    gpu.upload(field.Get(),bytes(v));
    synth.reuse(old.Get(),processed.Get(),current.Get(),field.Get(),result.Get());
    const auto pixels=gpu.read(result.Get());
    for (size_t i=0;i<expected.size();++i) {
        HALF value;
        std::memcpy(&value,&pixels[i*sizeof(HALF)],sizeof(value));
        require(std::abs(XMConvertHalfToFloat(value)*255.f-float(expected[i]))<.6f,
                "Incorrect Half Rate motion, fresh detail or occlusion");
    }
    require(gpu.read(old.Get())==a && gpu.read(current.Get())==b,"Capture modified in place");
    require(!std::memcmp(gpu.read(processed.Get()).data(),effect.data(),bytes(effect).size()),"NR modified");
    // At rest gain can still be applied later, so don't clip FP16 early.
    for (auto& motion:v) motion=0;
    for (size_t i=0;i<effect.size();i+=4) {
        effect[i]=XMConvertFloatToHalf(1.25f);
        effect[i+1]=XMConvertFloatToHalf(-.125f);
        effect[i+3]=XMConvertFloatToHalf(1.f);
    }
    gpu.upload(field.Get(),bytes(v));
    gpu.upload(processed.Get(),bytes(effect));
    synth.reuse(old.Get(),processed.Get(),old.Get(),field.Get(),result.Get());
    require(!std::memcmp(gpu.read(result.Get()).data(),effect.data(),bytes(effect).size()),
            "Stationary Half Rate changed an FP16 correction");
    synth.reuse(old.Get(),processed.Get(),old.Get(),field.Get(),result.Get(),Synthesis::Reuse::Detached);
    require(!std::memcmp(gpu.read(result.Get()).data(),effect.data(),bytes(effect).size()),
            "Stationary detached reconstruction changed an FP16 correction");
    reject([&]{synth.reuse(old.Get(),processed.Get(),current.Get(),nullptr,result.Get());});
    reject([&]{synth.reuse(old.Get(),processed.Get(),current.Get(),field.Get(),processed.Get());});
    auto other=gpu.make(w+1,h,flow);
    reject([&]{synth.reuse(old.Get(),processed.Get(),current.Get(),other.Get(),result.Get());});
    std::cout<<"Half Rate RGB residual, BGRA conversion, occlusions and edges OK\n";
}

void halfRateRange(Gpu& gpu,Synthesis& synth) {
    // Each column differs from the original by x blue levels. Red and green
    // must keep their signed FP16 corrections until confidence starts to fall.
    constexpr unsigned w=32,h=3;
    constexpr float base=96.f/255.f;
    constexpr float red[h]{1.25f,1.625f,8.f}, green[h]{-.125f,-.75f,-8.f};
    auto old=gpu.make(w,h,rgba), current=gpu.make(w,h,rgba);
    auto processed=gpu.make(w,h,fp16,true), result=gpu.make(w,h,fp16,true);
    auto field=gpu.make(w,h,flow);
    auto display=gpu.make(w,h,rgba,true);
    std::vector<uint8_t> a(4*w*h,96),b=a;
    std::vector<HALF> effect(4*w*h),motion(2*w*h);
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
        const auto i=4*(y*w+x);
        a[i+3]=b[i+3]=255;
        b[i+2]=uint8_t(96+x);
        effect[i]=XMConvertFloatToHalf(red[y]);
        effect[i+1]=XMConvertFloatToHalf(green[y]);
        effect[i+2]=XMConvertFloatToHalf(base);
        effect[i+3]=XMConvertFloatToHalf(1.f);
    }
    gpu.upload(old.Get(),a);
    gpu.upload(current.Get(),b);
    gpu.upload(processed.Get(),bytes(effect));
    gpu.upload(field.Get(),bytes(motion));
    synth.reuse(old.Get(),processed.Get(),current.Get(),field.Get(),result.Get());
    const auto pixels=gpu.read(result.Get());
    auto channel=[&](unsigned i) {
        HALF value;
        std::memcpy(&value,&pixels[i*sizeof(value)],sizeof(value));
        return XMConvertHalfToFloat(value);
    };
    Blend blend(gpu);
    blend.show(current.Get(),processed.Get(),display.Get(),.5f,0.f);
    const auto reference=gpu.read(display.Get());
    blend.show(current.Get(),result.Get(),display.Get(),.5f,0.f);
    const auto shown=gpu.read(display.Get());
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
        const auto i=4*(y*w+x);
        const float r=channel(i),g=channel(i+1);
        require(std::abs(channel(i+2)*255.f-b[i+2])<.2f,"Half Rate lost fresh blue detail");
        if (x<=3) {
            require(r==red[y] && g==green[y],"Trusted Half Rate clipped signed FP16 values");
            for (unsigned c=0;c<2;++c)
                require(std::abs(int(shown[i+c])-int(reference[i+c]))<=1,"Half Rate fractional gain flicker");
        }
        if (x==4 && y<2)
            require(std::abs(r-red[y])<.01f && std::abs(g-green[y])<.01f,
                    "Half Rate jump at confidence threshold");
        if (x>3)
            require(r<=channel(i-4) && g>=channel(i-3),"Uncertain Half Rate correction increased");
        if (x>=15)
            require(std::abs(r-base)<.27f && std::abs(g-base)<.27f,"Uncertain Half Rate leaked an outlier");
        if (x>=26)
            require(std::abs(r-base)<.001f && std::abs(g-base)<.001f,"Half Rate retained stale colors");
    }
    std::cout<<"Half Rate FP16 range, fractional gain and confidence gradient OK\n";
}

void detachedReconstruction(Gpu& gpu,Synthesis& synth,bool pan) {
    // Two pairs of captures, mirrored and transposed. Compare both paths
    // on identical inputs. The oracle is fresh RGB for newly visible
    // pixels and the known transported correction everywhere else.
    constexpr int w=97,h=67;
    constexpr int correction[]{64,-48,32};
    auto processed=gpu.make(w,h,fp16,true),result=gpu.make(w,h,fp16,true);
    auto field=gpu.make(w,h,flow);
    double error[2]{};
    int exposed=0,retained=0;
    for (int axis:{0,1}) for (int sign:{1,-1}) {
        const int scale=sign>0 ? 1 : 2;
        auto prev=gpu.make(w*scale,h*scale,rgba),current=gpu.make(w*scale,h*scale,rgba);
        std::vector<uint8_t> a(4*w*h*scale*scale,255),b=a;
        std::vector<HALF> effect(4*w*h),motion(2*w*h);
        std::vector<bool> uncovered(w*h);
        for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
            const int i=y*w+x,u=axis ? y : x,v=axis ? x : y;
            const int d=sign>0 ? u : (axis ? h : w)-1-u;
            // A pan leaves four nearly identical columns behind. The
            // encoder reports zero where the true vector is off screen.
            // Keep a small fixed overlay on the first scanline as control.
            const bool fixed=pan && !v && d<8;
            // A moving striped panel has a centre line identical to the
            // background. Its old correction must not follow that match.
            const auto panel=[](int k) { return k>=23 && k<=27; };
            const auto source=[&](int k) {
                if (pan) return k<4 ? 96 : 40+(k*29+v*13)%170;
                return panel(k) && k!=25 ? 224 : 96;
            };
            const int shift=pan ? (d>=4 && !fixed ? 4 : 0) : (panel(d-12) ? 12 : 0);
            uncovered[i]=pan ? d<4 && !fixed : panel(d);
            if (uncovered[i]) ++exposed;
            else ++retained;
            motion[2*i+axis]=XMConvertFloatToHalf(float(-sign*shift));
            const int old=source(d),fresh=(pan || shift ? source(d-shift) : 96)+2;
            for (int c=0;c<3;++c) {
                effect[4*i+c]=XMConvertFloatToHalf(float(old+correction[c])/255.f);
                for (int j=0;j<scale;++j) for (int k=0;k<scale;++k) {
                    const int at=4*((y*scale+j)*w*scale+x*scale+k)+c;
                    a[at]=uint8_t(old);
                    b[at]=uint8_t(fresh);
                }
            }
        }
        gpu.upload(prev.Get(),a);
        gpu.upload(current.Get(),b);
        gpu.upload(processed.Get(),bytes(effect));
        gpu.upload(field.Get(),bytes(motion));
        for (int pass:{0,1}) {
            synth.reuse(prev.Get(),processed.Get(),current.Get(),field.Get(),result.Get(),
                        pass ? Synthesis::Reuse::Detached : Synthesis::Reuse::HalfRate);
            const auto pixels=gpu.read(result.Get());
            for (int i=0;i<w*h;++i) for (int c=0;c<3;++c) {
                HALF value;
                std::memcpy(&value,&pixels[(4*i+c)*sizeof(value)],sizeof(value));
                const int raw=b[4*((i/w)*w*scale+i%w)*scale+c];
                const float ideal=float(raw+(uncovered[i] ? 0 : correction[c]));
                const float delta=std::abs(XMConvertHalfToFloat(value)*255.f-ideal);
                if (uncovered[i]) error[pass]+=delta;
                if (pass || !uncovered[i])
                    require(delta<.6f,"Reconstruction leaked a stale correction or lost a valid one");
            }
        }
    }
    require(error[0]>3*exposed && error[1]<error[0]*.1,"Missing disocclusion improvement");
    std::cout<<(pan ? "Pan borders" : "Moving panel")<<" revealed="<<exposed<<" retained="<<retained
             <<" revealed RGB MAE (0..255) baseline="<<error[0]/(3*exposed)
             <<" detached="<<error[1]/(3*exposed)<<'\n';
}

void reducedCaptures(Gpu& gpu,Synthesis& synth) {
    // The model sees a linear-light reduction of the capture. A transported
    // result must start from the same reduction of the new capture, whatever
    // the confidence. An encoded average is up to 60 levels darker on strokes.
    constexpr int w=184,h=120;
    Blend blend(gpu);
    auto prev=gpu.make(w,h,rgba),current=gpu.make(w,h,DXGI_FORMAT_B8G8R8A8_UNORM);
    for (const auto& [mw,mh]:{std::pair{138,90},{92,60},{69,45},{61,40}}) {
        auto input=gpu.make(mw,mh,fp16,true),fresh=gpu.make(mw,mh,fp16,true),result=gpu.make(mw,mh,fp16,true);
        auto field=gpu.make(mw,mh,flow);
        // Whole and fractional displacements in model pixels. The third one
        // brightens gradually from left to right to cover every confidence.
        for (const auto& [dx,dy,ramp]:{std::tuple{0,0,0},{8,-16,0},{8,-16,1},{5,3,0},{5,3,1},{0,0,1}}) {
            const auto at=[](int x,int y,int c) { return (x*5+y*3)%16<2 ? 200 : 40+((x*(c+2)+y*7)%23); };
            std::vector<uint8_t> a(4*w*h,255),b=a;
            for (int y=0;y<h;++y) for (int x=0;x<w;++x) for (int c=0;c<3;++c) {
                a[4*(y*w+x)+c]=uint8_t(at(x+64,y+64,c));
                b[4*(y*w+x)+2-c]=uint8_t(at(x+dx+64,y+dy+64,c)+ramp*32*x/w);
            }
            std::vector<HALF> v(2*mw*mh);
            for (int i=0;i<mw*mh;++i) {
                v[2*i]=XMConvertFloatToHalf(float(dx)*mw/w);
                v[2*i+1]=XMConvertFloatToHalf(float(dy)*mh/h);
            }
            gpu.upload(prev.Get(),a);
            gpu.upload(current.Get(),b);
            gpu.upload(field.Get(),bytes(v));
            blend.mix(prev.Get(),prev.Get(),input.Get(),0);
            blend.mix(current.Get(),current.Get(),fresh.Get(),0);
            const auto expected=gpu.read(fresh.Get());
            for (auto mode:{Synthesis::Reuse::HalfRate,Synthesis::Reuse::Detached}) {
                // An identity model returns its own input.
                synth.reuse(prev.Get(),input.Get(),current.Get(),field.Get(),result.Get(),mode);
                const auto actual=gpu.read(result.Get());
                float most=0;
                for (int i=0;i<4*mw*mh;++i) {
                    if (i%4==3) continue;
                    HALF p,q;
                    std::memcpy(&p,&actual[i*sizeof(p)],sizeof(p));
                    std::memcpy(&q,&expected[i*sizeof(q)],sizeof(q));
                    most=std::max(most,255*std::abs(XMConvertHalfToFloat(p)-XMConvertHalfToFloat(q)));
                }
                if (most>.13f)
                    throw std::runtime_error(std::format("Reduced reuse {}x{} motion=({},{}) ramp={} detached={}: {} levels",
                                                        mw,mh,dx,dy,ramp,mode==Synthesis::Reuse::Detached,most));
            }
        }
    }
    std::cout<<"Reduced captures, whole and fractional motion at every confidence OK\n";
}

void motionSequence(Gpu& gpu,Synthesis& synth) {
    // A translated bright stripe has no overlap with its original position.
    // A simple blend, the wrong vector sign or a missing scale cannot pass.
    constexpr unsigned w=86,h=38,shift=12;
    auto prev=gpu.make(w,h,rgba,true);
    auto current=gpu.make(w,h,rgba);
    auto field=gpu.make(w/2,h/2,flow);
    auto result=gpu.make(w,h,rgba,true);
    std::vector<uint8_t> a(4*w*h,255),b(4*w*h,255);
    std::vector<HALF> v(2*(w/2)*(h/2));
    for (size_t i=0;i<v.size();i+=2) v[i]=XMConvertFloatToHalf(-float(shift)/2);
    const auto stripe=[](unsigned x) { return uint8_t(x>=17 && x<26 ? 240 : 12); };
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
        const auto p=4*(y*w+x);
        a[p]=stripe(x);
        b[p]=stripe(x-shift);
        a[p+1]=uint8_t(50+2*x);
        b[p+1]=uint8_t(50+2*x-2*shift);
        // A fixed HUD and a newly appeared, high-contrast foreground.
        a[p+2]=uint8_t(y<5 ? 210 : 45);
        b[p+2]=uint8_t(y<5 ? 120 : y>=h-4 ? 235 : 45);
    }
    gpu.upload(prev.Get(),a);
    gpu.upload(current.Get(),b);
    gpu.upload(field.Get(),bytes(v));
    const HudRegion hud[]{ {0,0,1,5.f/h} };
    for (unsigned factor=2;factor<=6;++factor) {
        int previous=0;
        for (unsigned step=1;step<factor;++step) {
            const float t=float(step)/float(factor);
            synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),t,hud,step>1);
            const auto pixels=gpu.read(result.Get());
            require(!std::memcmp(pixels.data(),a.data(),5*w*4),"HUD was warped or interpolated");
            const float shiftAt=t*float(shift);
            const auto p=4*(15*w+43);
            require(std::abs(float(pixels[p+1])-(50+2*(43-shiftAt)))<.7f,
                    "Wrong intermediate sample position");
            const int displacement=int(a[p+1])-pixels[p+1];
            require(displacement>previous,"Generated frames repeated or out of order");
            previous=displacement;
            for (unsigned x=shift;x<w-shift;++x) {
                const float sourceX=float(x)-shiftAt;
                const auto lo=unsigned(sourceX);
                const auto expected=std::lerp(float(stripe(lo)),float(stripe(lo+1)),sourceX-float(lo));
                const auto value=pixels[4*(15*w+x)];
                require(std::abs(float(value)-expected)<1.6f,"Stripe split, shifted or ghosted");
            }
            require(pixels[4*((h-1)*w+43)+2]==(t<.5f ? 45 : 235),"Occlusion double exposure");
        }
    }
    require(gpu.read(prev.Get())==a && gpu.read(current.Get())==b,"Endpoint changed");
    require(!std::memcmp(gpu.read(field.Get()).data(),v.data(),bytes(v).size()),"Motion changed");
    for (const float t:{0.f,1.f,-.5f,std::numeric_limits<float>::quiet_NaN()})
        reject([&]{synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),t);});
    const HudRegion invalid[]{{0,0,1,0}};
    reject([&]{synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),.5f,invalid);});
    reject([&]{synth.interpolate(prev.Get(),current.Get(),field.Get(),prev.Get(),.5f);});
    std::cout<<"2x to 6x, scaled flow, subpixel motion, occlusion and HUD OK\n";
}

void movingForeground(Gpu& gpu,Synthesis& synth) {
    // Unlike a camera pan, the current field only covers the moving object.
    // At halfway the thin bar crosses pixels which are background in BOTH
    // captures. No crossfade or nearest-endpoint fallback can recreate it.
    constexpr int side=94; // Partial dispatch tiles on the right and bottom.
    auto prev=gpu.make(side,side,rgba), current=gpu.make(side,side,rgba);
    auto result=gpu.make(side,side,rgba,true);
    const HudRegion hud[]{ {0,0,1,4.f/side} };
    auto test=[&](int ratio,int dx,int dy,int width) {
        const int grid=side/ratio;
        auto field=gpu.make(grid,grid,flow);
        std::vector<uint8_t> a(4*side*side,255),b=a;
        std::vector<HALF> v(2*grid*grid);
        const auto color=[&](int x,int y) {
            return uint8_t((!dx || (x>=26 && x<26+width)) && (!dy || (y>=26 && y<26+width)) ? 236 : 14);
        };
        for (int y=0;y<side;++y) for (int x=0;x<side;++x) {
            const int i=4*(y*side+x);
            a[i]=color(x,y);
            b[i]=color(x-dx,y-dy);
            if (b[i]==236) {
                const int cell=2*((y/ratio)*grid+x/ratio);
                v[cell]=XMConvertFloatToHalf(-float(dx)/ratio);
                v[cell+1]=XMConvertFloatToHalf(-float(dy)/ratio);
            }
            if (y<4) { a[i+1]=40; b[i+1]=180; }
        }
        gpu.upload(prev.Get(),a);
        gpu.upload(current.Get(),b);
        gpu.upload(field.Get(),bytes(v));
        for (int factor=2;factor<=6;++factor) for (int step=1;step<factor;++step) {
            synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),float(step)/factor,hud,step>1);
            const auto pixels=gpu.read(result.Get());
            require(!std::memcmp(pixels.data(),a.data(),4*side*4),"Moving foreground changed protected HUD");
            // Compare only integral positions with a crisp integer reference.
            // A shift of 20 also exercises every phase of 5x.
            if (dx*step%factor || dy*step%factor) continue;
            for (int y=4;y<side;++y) for (int x=0;x<side;++x) {
                const auto expected=color(x-dx*step/factor,y-dy*step/factor);
                if (pixels[4*(y*side+x)]!=expected)
                    throw std::runtime_error(std::format("Foreground {}px at ({},{}), motion ({},{}), grid {}, phase {}/{}",
                                                        width,x,y,dx,dy,grid,step,factor));
            }
        }
    };
    for (int shift : {-12,12}) for (int width : {8,26}) {
        test(2,shift,0,width);
        test(2,0,shift,width);
        test(2,shift,shift,width);
    }
    // On the 1.4 review build a 16px diagonal jump erased all 64 square
    // pixels at the midpoint on both grids, even with exact endpoint flow.
    for (int ratio : {1,2}) for (int shift : {4,8,12,16,20})
        for (int dx : {-shift,shift}) for (int dy : {-shift,shift}) test(ratio,dx,dy,8);
    std::cout<<"Discontinuous flow, diagonal 8x8 movers on full and half grids, HUD and background OK\n";
}

void staticDetails(Gpu& gpu,Synthesis& synth) {
    constexpr int w=64,h=8;
    auto prev=gpu.make(w,h,rgba), current=gpu.make(w,h,rgba);
    auto field=gpu.make(w,h,flow), result=gpu.make(w,h,rgba,true);
    std::vector<uint8_t> a(4*w*h,255),b=a;
    std::vector<HALF> v(2*w*h);
    for (int i=0;i<w*h;++i) {
        // A bad vector on identical frames must not erase a fine static line.
        a[4*i]=b[4*i]=uint8_t(i%w==33 ? 253 : 8);
        v[2*i]=XMConvertFloatToHalf(-7.f);
    }
    gpu.upload(prev.Get(),a);
    gpu.upload(current.Get(),b);
    gpu.upload(field.Get(),bytes(v));
    synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),.5f);
    require(gpu.read(result.Get())==a,"Static detail shimmered under a stale motion field");

    // Both sides of a single-pixel mask intersect the bilinear footprint
    // at a half pixel. No protected value may escape through a motion sample.
    for (int i=0;i<w*h;++i) {
        const bool hud=i%w==33;
        a[4*i]=hud ? 253 : 8;
        b[4*i]=hud ? 220 : 135;
    }
    gpu.upload(prev.Get(),a);
    gpu.upload(current.Get(),b);
    const HudRegion region[]{ {33.f/w,0,34.f/w,1} };
    synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),.5f,region);
    const auto pixels=gpu.read(result.Get());
    for (int y=0;y<h;++y) for (int x : {29,30,33,36,37}) {
        require(pixels[4*(y*w+x)]==(x==33 ? 253 : 135),"Protected edges bled or double exposed");
    }
    for (float invalid : {std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),65504.f}) {
        for (int i=0;i<w*h;++i) v[2*i]=XMConvertFloatToHalf(invalid);
        gpu.upload(field.Get(),bytes(v));
        synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),.75f,region);
        const auto fallback=gpu.read(result.Get());
        for (int i=0;i<w*h;++i)
            require(fallback[4*i]==(i%w==33 ? 253 : 135),"Unusable motion smeared a protected pixel");
    }
    // Force a false perfect match. At x=29 the old tap at 25.5 and new
    // tap at 32.5 have identical colors, but the latter crosses the HUD.
    for (int i=0;i<w*h;++i) {
        a[4*i]=i%w==33 ? 253 : i%w==26 ? 220 : 8;
        b[4*i]=i%w==33 ? 220 : i%w==40 ? 253 : 8;
        v[2*i]=XMConvertFloatToHalf(-7.f);
    }
    gpu.upload(prev.Get(),a);
    gpu.upload(current.Get(),b);
    gpu.upload(field.Get(),bytes(v));
    synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),.5f);
    const auto unmasked=gpu.read(result.Get());
    require(unmasked[4*29]>100 && unmasked[4*37]>100,"HUD leak fixture does not challenge the mask");
    synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),.5f,region);
    const auto masked=gpu.read(result.Get());
    require(masked[4*29]==8 && masked[4*37]==8,"Matched colors leaked through a HUD boundary");
    std::cout<<"Static details, single-pixel HUD edges and invalid-vector fallback OK\n";
}

// A 4 px foreground can cross many tiles without touching either endpoint
// of the resulting pixel. The fixed, one-pixel overlay is deliberately NOT
// declared as HUD. Every reference position is integral, even at 6x.
void rapidCrossings(Gpu& gpu,Synthesis& synth) {
    constexpr int w=192,h=112,side=4,dx=60,line=68;
    auto prev=gpu.make(w,h,rgba), current=gpu.make(w,h,rgba), result=gpu.make(w,h,rgba,true);
    auto field=gpu.make(w/2,h/2,flow);
    int lost=0,ghosts=0,shimmer=0,visible=0,frames=0;
    const HudRegion hud[]{ {0,0,1,6.f/h} };
    for (int dy : {60,-60,0}) {
        std::vector<uint8_t> a(4*w*h,255),b=a;
        std::vector<HALF> v(2*(w/2)*(h/2));
        const auto color=[&](int x,int y,int tx,int ty) {
            if (x==line) return 116;
            const int rx=x-38-tx, ry=y-(dy<0 ? 80 : 20)-ty;
            if (rx>=0 && ry>=0 && rx<side && ry<side) return 225;
            return 15;
        };
        for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
            const int i=4*(y*w+x);
            a[i]=uint8_t(color(x,y,0,0));
            b[i]=uint8_t(color(x,y,dx,dy));
            if (y<6) b[i+1]=17;
            if (b[i]!=225) continue;
            const int j=2*((y/2)*(w/2)+x/2);
            v[j]=XMConvertFloatToHalf(-float(dx)/2);
            v[j+1]=XMConvertFloatToHalf(-float(dy)/2);
        }
        gpu.upload(prev.Get(),a);
        gpu.upload(current.Get(),b);
        gpu.upload(field.Get(),bytes(v));
        // The same texture objects hold a new pair each time. Phase numbers
        // can keep increasing when a prior pair was interrupted early.
        synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),.5f,hud);
        const auto check=gpu.read(result.Get());
        const int cy=(dy<0 ? 81 : 21)+dy/2;
        require(check[4*(cy*w+69)]==225,"A new pair reused stale trajectories");
        synth.releasePair();
        for (int factor=2;factor<=6;++factor) for (int step=1;step<factor;++step) {
            synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),float(step)/factor,hud,step>1);
            const auto pixels=gpu.read(result.Get());
            ++frames;
            require(!std::memcmp(pixels.data(),a.data(),6*w*4),"Rapid crossing warped the HUD");
            for (int y=6;y<h;++y) for (int x=0;x<w;++x) {
                const int ref=color(x,y,dx*step/factor,dy*step/factor);
                visible+=ref==225;
                if (pixels[4*(y*w+x)]==ref) continue;
                if (x==line) ++shimmer;
                else if (ref==225) ++lost;
                else ++ghosts;
            }
        }
        synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),1.f/6,hud);
    }
    std::cout<<"60px crossings frames="<<frames<<" lost="<<lost<<"/"<<visible
             <<" ghosts="<<ghosts<<" fixed_line_errors="<<shimmer<<'\n';
    require(!lost && !ghosts && !shimmer,"Rapid motion lost foreground, doubled it or crossed a static line");
}

// Optional microbenchmark. Include trajectory clear and construction on
// the first of five phases. Capture, field estimation, model, Present and
// pacing are excluded.
void timing(Gpu& gpu,Synthesis& synth,int w,int h) {
    auto prev=gpu.make(w,h,rgba), current=gpu.make(w,h,rgba);
    auto field=gpu.make(w/2,h/2,flow), result=gpu.make(w,h,rgba,true);
    std::vector<uint8_t> a(4*w*h,255),b=a;
    std::vector<HALF> v(w*h/2);
    const auto bar=[](int x) { return x%80<32; };
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
        const int i=4*(y*w+x);
        const auto color=[&](int origin) { return uint8_t(bar(origin) ? 128+(origin+y)%128 : (x+y)%128); };
        a[i]=color(x+12);
        b[i]=color(x);
        if (bar(x)) v[2*((y/2)*(w/2)+x/2)]=XMConvertFloatToHalf(-6.f);
    }
    gpu.upload(prev.Get(),a);
    gpu.upload(current.Get(),b);
    gpu.upload(field.Get(),bytes(v));
    const HudRegion hud[]{ {0,0,.2f,.15f} };
    constexpr int warmup=20,n=120;
    std::vector<double> samples,first,later;
    for (int i=0;i<warmup+n;++i) {
        const double before=gpu.elapsedMs();
        synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),float(1+i%5)/6.f,hud,i%5!=0);
        if (i>=warmup) {
            samples.push_back(gpu.elapsedMs()-before);
            (i%5==0 ? first : later).push_back(samples.back());
        }
    }
    std::sort(samples.begin(),samples.end());
    const auto median=[](auto& values) {
        std::sort(values.begin(),values.end());
        return (values[values.size()/2-1]+values[values.size()/2])*.5;
    };
    std::cout<<w<<'x'<<h<<" interpolation only, "<<samples.size()<<" frames, GPU ms median "
             <<(samples[n/2-1]+samples[n/2])*.5<<" p95 "<<samples[n*95/100-1]
             <<" first p50 "<<median(first)<<" later p50 "<<median(later)<<'\n';

    // Alternate the two reuse policies on the same pair. The model grid
    // has half the capture width and height in this benchmark.
    auto processed=gpu.make(w/2,h/2,fp16,true),reused=gpu.make(w/2,h/2,fp16,true);
    std::vector<HALF> effect(w*h,XMConvertFloatToHalf(.75f));
    gpu.upload(processed.Get(),bytes(effect));
    std::vector<double> elapsed[2];
    for (int i=0;i<warmup+n;++i) for (int pass:{0,1}) {
        const double before=gpu.elapsedMs();
        synth.reuse(prev.Get(),processed.Get(),current.Get(),field.Get(),reused.Get(),
                    pass ? Synthesis::Reuse::Detached : Synthesis::Reuse::HalfRate);
        if (i>=warmup) elapsed[pass].push_back(gpu.elapsedMs()-before);
    }
    for (int pass:{0,1}) {
        const double p50=median(elapsed[pass]);
        std::cout<<w<<'x'<<h<<" reuse only at "<<w/2<<'x'<<h/2<<(pass ? " detached" : " baseline")
                 <<" GPU ms median "<<p50<<" p95 "<<elapsed[pass][n*95/100-1]<<'\n';
    }
}
} // namespace

int main(int argc,char** argv) {
    try {
        lens::Gpu gpu(false);
        lens::Synthesis synth(gpu);
        halfRate(gpu,synth);
        halfRateRange(gpu,synth);
        detachedReconstruction(gpu,synth,false);
        detachedReconstruction(gpu,synth,true);
        reducedCaptures(gpu,synth);
        motionSequence(gpu,synth);
        movingForeground(gpu,synth);
        staticDetails(gpu,synth);
        rapidCrossings(gpu,synth);
        if (argc==2 && std::string_view(argv[1])=="--timing") {
            std::cout<<gpu.info()<<'\n';
            timing(gpu,synth,1920,1080);
            timing(gpu,synth,3840,2160);
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
