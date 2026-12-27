#include "adaptive_scale.hpp"
#include "cadence.hpp"
#include "synthesis.hpp"
#include "blend.hpp"
#include <DirectXPackedVector.h>
#include <iostream>
#include <cstring>

namespace {
using namespace lens;
using namespace DirectX::PackedVector;
void residual() {
    Gpu gpu(false);
    std::cout << gpu.info() << '\n';
    Synthesis synth(gpu);
    Blend blend(gpu);
    constexpr unsigned w=128,h=96,n=w*h;
    constexpr auto raw=DXGI_FORMAT_B8G8R8A8_UNORM, fp16=DXGI_FORMAT_R16G16B16A16_FLOAT;
    auto old=gpu.make(w,h,raw), fresh=gpu.make(w,h,raw);
    auto nr=gpu.make(w,h,fp16,true), warped=gpu.make(w,h,fp16,true);
    auto mv=gpu.make(w,h,DXGI_FORMAT_R16G16_FLOAT);
    auto screen=gpu.make(w,h,DXGI_FORMAT_R8G8B8A8_UNORM,true);
    std::vector<uint8_t> rgb(4*n,96), flow(4*n,0);
    std::vector<HALF> values(4*n,XMConvertFloatToHalf(96.f/255.f));
    for (unsigned i=0;i<4*n;i+=4) {
        rgb[i+3]=255;
        values[i]=XMConvertFloatToHalf(1.25f);
        values[i+3]=XMConvertFloatToHalf(1.f);
    }
    gpu.upload(old.Get(),rgb);
    gpu.upload(nr.Get(),{reinterpret_cast<const uint8_t*>(values.data()),8*n});
    gpu.upload(mv.Get(),flow);
    for (unsigned blue:{96,97,96}) {
        for (unsigned i=0;i<4*n;i+=4) rgb[i]=uint8_t(blue);
        gpu.upload(fresh.Get(),rgb);
        synth.reuse(old.Get(),nr.Get(),fresh.Get(),mv.Get(),warped.Get());
        auto out=gpu.read(warped.Get());
        HALF value;
        std::memcpy(&value,out.data(),2);
        blend.show(fresh.Get(),warped.Get(),screen.Get(),.5f,0.f);
        auto pixels=gpu.read(screen.Get());
        unsigned same=0;
        for (unsigned i=0;i<4*n;i+=4) if (pixels[i]==pixels[0]) ++same;
        std::cout << "raw R=96 B=" << blue << " confidence=1 prior R=1.25 reused R=" << XMConvertHalfToFloat(value)
                  << " RGB8 R at gain .5=" << int(pixels[0]) << " same=" << same << "/" << n << "\n";
    }
}
void policies() {
    for (auto [cost, interval]: {std::pair{480.,500.}, {480.,501.}, {499.,550.}, {500.,550.},{15.,2000.}}) {
        AdaptiveScale a;
        a.reset(1.f,60);
        for (int i=0; i<120; ++i) a.sample(cost,interval);
        std::cout<<"120 samples gpu="<<cost<<"ms dt="<<interval<<"ms scale="<<a.scale()<<" limited="<<a.limited()<<'\n';
    }
    for (double period: {29.99,30.,1000./32.,1000./30.}) {
        for (int setting: {0,6}) {
            Cadence c;
            int total=0;
            for(int i=0;i<1800;++i) {
                auto p=c.next(setting,period*i,period,60.);
                if(i>=800) total+=p.frames;
            }
            std::cout<<"setting="<<setting<<" dt="<<period<<"ms display=60Hz avg requested="<<total/period<<"/s\n";
        }
    }
}
}
int main() try { policies(); residual(); }
catch (const std::exception& e) {std::cerr<<e.what()<<'\n'; return 1;}
