// Hardware regression for f55fa91 A1. Read NGX output directly, without
// a window, swap chain, game or DLSS-NR model.
#include "motion.hpp"
#include "depth.hpp"
#include "texture_fg.hpp"
#include "native_fg.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

using namespace lens;
namespace {
constexpr unsigned width=960,height=540;
using Pixels=std::vector<uint8_t>;
constexpr HudRegion box{.125f,.25f,.625f,.5f};
constexpr unsigned x0=width/8,x1=5*width/8,y0=height/4,y1=height/2;
enum class Path { control, direct, deferred };

void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
int delta(const Pixels& a,const Pixels& b,unsigned p) {
    int diff=0;
    for (unsigned k=0;k<3;k++) diff=std::max(diff,std::abs(int(a[p+k])-int(b[p+k])));
    return diff;
}

// Optional microbenchmark, not a latency or throughput claim. Alternate
// empty lists and one region on the same pair of preallocated textures.
void copyCost() {
    Gpu gpu(false);
    constexpr HudRegion strip{0,0,1,.12f};
    for (unsigned w:{1920u,3840u}) {
        const auto h=w*9/16;
        auto src=gpu.make(w,h,DXGI_FORMAT_R8G8B8A8_UNORM,true);
        auto dst=gpu.make(w,h,DXGI_FORMAT_R8G8B8A8_UNORM,true);
        gpu.upload(src.Get(),Pixels(w*h*4,192));
        gpu.upload(dst.Get(),Pixels(w*h*4,24));
        std::vector<double> samples[2];
        for (int i=0;i<144;i++) for (unsigned n:{0u,1u}) {
            Blend::restoreHud(gpu.begin(),src.Get(),dst.Get(),{&strip,n});
            const double us=gpu.finish()*1000.;
            if (i>=16) samples[n].push_back(us);
        }
        for (unsigned n:{0u,1u}) {
            auto& v=samples[n];
            std::sort(v.begin(),v.end());
            std::cout<<w<<"x"<<h<<" regions="<<n<<" n="<<v.size()
                     <<" p50_us="<<v[63]<<" p95_us="<<v[121]<<'\n';
        }
    }
}

void trial(Gpu& gpu,Gpu& output,TextureFg& fg,unsigned factor,int step,Path path) {
    Motion motion(gpu);
    DepthEstimator depth(gpu);
    Blend mixer(gpu);
    auto rgba=[&]{return gpu.make(width,height,DXGI_FORMAT_R8G8B8A8_UNORM,true);};
    auto raw=rgba(),processed=rgba(),endpoint=rgba();
    fg.configure(width,height,width,height);
    Pixels src(width*height*4,255),result(src),previous;
    const bool protect=path!=Path::control,deferred=path==Path::deferred;
    // Keep the real endpoints identical in all three trials. Only the control
    // passes an empty list to NGX interpolation, as in the original review.
    const std::span<const HudRegion> regions{&box,protect?1u:0u};
    unsigned checked=0,frames=0,altered=0,foreign=0,worst=0,errors=0;
    for (int i=0;i<16;++i) {
        const int center=step<0 ? 500+i*step : 200+i*step;
        for (unsigned y=0;y<height;++y) for (unsigned x=0;x<width;++x) {
            const unsigned p=4*(width*y+x);
            const bool bar=std::abs(int(x)-center)<40 && y>=158 && y<248;
            const int value=bar ? ((int(x)+80-center)%16<6 ? 176 : 242)
                                : (x%80 && y%40 ? 24 : 38);
            for (unsigned k=0;k<3;++k) {
                src[p+k]=uint8_t(value);
                result[p+k]=uint8_t(value/2+12*k);
            }
        }
        gpu.upload(raw.Get(),src);
        gpu.upload(processed.Get(),result);
        auto mv=motion.analyze(raw.Get(),width,height,i==0,true);
        require(!mv.cut || i==0,"Unexpected cut");
        auto* map=depth.estimate(raw.Get(),width,height);
        mixer.show(raw.Get(),processed.Get(),endpoint.Get(),1.f,0.f,0,{&box,1});
        auto real=gpu.read(endpoint.Get());
        for (unsigned y=y0;y<y1;++y) for (unsigned x=x0;x<x1;++x)
            require(!delta(real,src,4*(width*y+x)),"Real frame lost protected pixels");
        require(!delta(real,result,0) && delta(real,src,0)>0,"Missing effect outside HUD");
        if (i) {
            require(mv.vectors,"Missing vectors");
            for (unsigned k=1;k<factor;++k) {
                const bool seed=i==1;
                ID3D12GraphicsCommandList* batch=nullptr;
                auto* image=fg.interpolate(endpoint.Get(),mv.vectors,map,factor,k,seed,
                    deferred?&output:nullptr,deferred && !seed?&batch:nullptr,regions);
                if (deferred && !seed) {
                    require(batch,"Missing deferred command list");
                    output.finish();
                }
                if (seed) continue; // Only the real frame is submitted when priming.
                require(image && image!=endpoint.Get(),"Expected a separate generated texture");
                const auto pixels=(deferred?output:gpu).read(image);
                unsigned current=0,both=0;
                for (unsigned y=y0;y<y1;++y) for (unsigned x=x0;x<x1;++x) {
                    const unsigned p=4*(width*y+x);
                    const int d=delta(pixels,real,p);
                    current+=d!=0;
                    both+=d>=8 && delta(pixels,previous,p)>=8;
                }
                ++checked;
                errors+=current;
                // Report the same 12 intervals as the archived review. Driver
                // changes can eliminate differences even without restoration.
                if (i>=4) {
                    ++frames;
                    altered+=current>0;
                    foreign+=both>0;
                    worst=std::max(worst,both);
                }
            }
        }
        previous=std::move(real);
    }
    fg.clear();
    std::cout<<"factor="<<factor<<" step="<<step<<" restore="<<protect<<" deferred="<<deferred
             <<" checked="<<checked<<" mismatch_px="<<errors<<" frames="<<frames
             <<" changed_vs_current="<<altered<<" different_from_both="<<foreign
             <<" foreign_px_max="<<worst<<'\n';
    require(checked==14*(factor-1) && frames==12*(factor-1),"Incomplete intermediate coverage");
    require(!protect || !errors,"Generated frame lost protected pixels");
}
}

int wmain(int argc,wchar_t** argv) try {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    if (argc==2 && std::wstring_view(argv[1])==L"--copy-cost") {
        copyCost();
        return 0;
    }
    const auto path=argc>1 ? std::filesystem::absolute(argv[1]) : NativeFg::directory()/L"local/streamline-2.14.16/bin/x64";
    fg::Community community;
    Gpu gpu(false,{},[&](const DXGI_ADAPTER_DESC1& adapter) {
        community=NativeFg::prepareRuntime(path,&adapter);
    });
    Gpu output(gpu,Gpu::SeparateQueue{});
    TextureFg fg(gpu,path,NativeFg::directory()/L"fg-cache",community.generatedLimit);
    std::cout<<std::unitbuf<<"960x540 roi=480x135 threshold=8 max="<<fg.maximum()
             <<" community="<<NativeFg::communityLoaded()<<'\n';
    require(fg.maximum()>=2,"NGX unavailable");
    for (unsigned n:{2u,6u}) if (n<=fg.maximum())
        for (int step:{0,16,-12})
            for (auto mode:{Path::control,Path::direct,Path::deferred})
                trial(gpu,output,fg,n,step,mode);
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
