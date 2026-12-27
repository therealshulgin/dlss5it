#include "synthesis.hpp"

#include <DirectXPackedVector.h>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>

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
            synth.interpolate(prev.Get(),current.Get(),field.Get(),result.Get(),t,hud);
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
} // namespace

int main() {
    try {
        lens::Gpu gpu(false);
        lens::Synthesis synth(gpu);
        halfRate(gpu,synth);
        halfRateRange(gpu,synth);
        motionSequence(gpu,synth);
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
