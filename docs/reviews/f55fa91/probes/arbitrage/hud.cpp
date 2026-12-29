// Compare the protected RGB pixels before and after the real NGX interpolation.
// No DLSSNR model, injection, capture or display. See ../../README.md for scope.
#include "blend.hpp"
#include "motion.hpp"
#include "depth.hpp"
#include "texture_fg.hpp"
#include "native_fg.hpp"
#include <iostream>
#include <stdexcept>
#include <algorithm>
#include <array>
#include <cstdlib>

using namespace lens;
namespace {
constexpr unsigned W=960,H=540;
using Pixels=std::vector<uint8_t>;
void require(bool ok,const char* msg) { if (!ok) throw std::runtime_error(msg); }
constexpr HudRegion box{.125f,.25f,.625f,.5f};
constexpr unsigned x0=W/8,x1=5*W/8,y0=H/4,y1=H/2;
bool inside(unsigned x,unsigned y) { return x>=x0 && x<x1 && y>=y0 && y<y1; }

int delta(const Pixels& a,const Pixels& b,unsigned p) {
    int diff=0;
    for (unsigned k=0;k<3;k++) diff=std::max(diff,std::abs(int(a[p+k])-int(b[p+k])));
    return diff;
}

void trial(Gpu& gpu,TextureFg& fg,unsigned factor,int step) {
    Motion motion(gpu);
    DepthEstimator depth(gpu);
    Blend mixer(gpu);
    auto rgba=[&]{return gpu.make(W,H,DXGI_FORMAT_R8G8B8A8_UNORM,true);};
    auto raw=rgba(),processed=rgba(),endpoint=rgba(),restored=rgba();
    fg.configure(W,H,W,H);
    Pixels src(W*H*4,255),result(src),previous;
    unsigned mid=0,altered=0,worst=0,errors=0,changedPixels=0,outside=0;
    unsigned actual=0,frames=0;
    for (int i=0;i<16;i++) {
        const int center=step<0 ? 500+i*step : 200+i*step;
        for (unsigned y=0;y<H;++y) for(unsigned x=0;x<W;++x) {
            unsigned p=4*(W*y+x);
            bool bar=std::abs(int(x)-center)<40 && y>=158 && y<248;
            int value=bar ? ((int(x)+80-center)%16<6 ? 176 : 242)
                          : (x%80 && y%40 ? 24 : 38);
            for (unsigned k=0;k<3;k++) {
                src[p+k]=uint8_t(value);
                result[p+k]=uint8_t(value/2+12*k);
            }
        }
        gpu.upload(raw.Get(),src);
        gpu.upload(processed.Get(),result);
        auto mv=motion.analyze(raw.Get(),W,H,i==0,true);
        require(!mv.cut || i==0,"scene cut");
        auto* map=depth.estimate(raw.Get(),W,H);
        mixer.show(raw.Get(),processed.Get(),endpoint.Get(),1.f,0.f,0,{&box,1});
        auto real=gpu.read(endpoint.Get());
        for (unsigned y=y0;y<y1;y++) for(unsigned x=x0;x<x1;x++)
            actual+=delta(real,src,4*(W*y+x))!=0;
        require(!delta(real,result,0) && delta(real,src,0)>0,"no effect outside HUD");
        if (!i) {previous=std::move(real);continue;}
        require(mv.vectors,"motion unavailable");
        for (unsigned k=1;k<factor;k++) {
            auto* image=fg.interpolate(endpoint.Get(),mv.vectors,map,factor,k,i==1);
            if (i<4) continue;
            const auto pixels=gpu.read(image);
            // Counterfactual only. Repeat the existing compositing operation
            // against the current endpoint, then verify every RGB channel.
            mixer.show(endpoint.Get(),image,restored.Get(),1.f,0.f,0,{&box,1});
            auto fixed=gpu.read(restored.Get());
            unsigned count=0,current=0;
            for (unsigned y=0;y<H;y++) for(unsigned x=0;x<W;x++) {
                const auto p=4*(W*y+x);
                if (inside(x,y)) {
                    const auto d=delta(pixels,real,p);
                    current+=d!=0;
                    count+=d>=8 && delta(pixels,previous,p)>=8;
                    errors+=delta(real,fixed,p)!=0;
                } else outside+=delta(pixels,fixed,p)!=0;
            }
            mid+=count>0;
            changedPixels+=count;
            worst=std::max(worst,count);
            altered+=current>0;
            ++frames;
        }
        previous=std::move(real);
    }
    fg.clear();
    std::cout<<"factor="<<factor<<" step="<<step<<" real_bad_px="<<actual
             <<" frames="<<frames<<" changed_vs_current="<<altered
             <<" different_from_both="<<mid<<" foreign_px_total="<<changedPixels
             <<" foreign_px_max="<<worst<<" patch_hud_bad_px="<<errors
             <<" patch_outside_bad_px="<<outside<<'\n';
    require(actual==0 && !errors && !outside && frames==12*(factor-1),"control failed");
    require(mid==(step ? frames : 0),"Comparison with both endpoints changed");
}
}
int wmain(int argc,wchar_t** argv) try {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    require(argc==2,"pass the local Streamline x64 directory");
    const auto path=std::filesystem::absolute(argv[1]);
    const auto community=NativeFg::prepareRuntime(path);
    Gpu gpu(false);
    TextureFg fg(gpu,path,NativeFg::directory()/L"fg-cache",community.generatedLimit);
    std::cout<<std::unitbuf<<"960x540 roi=480x135 threshold=8 max="<<fg.maximum()
             <<" community="<<NativeFg::communityLoaded()<<'\n';
    require(fg.maximum()>=2,"NGX unavailable");
    for (unsigned n:{2u,6u}) if (n<=fg.maximum())
        for (int step:{0,16,-12}) trial(gpu,fg,n,step);
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
