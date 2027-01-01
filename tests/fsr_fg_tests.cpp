#include "fsr_fg.hpp"
#include "pan_scene.hpp"
#include <array>
#include <format>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace lens;
namespace fs=std::filesystem;
namespace {
void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }

// A textured bright panel on a dark background moves by 12 output pixels.
// The wrapper finds the motion itself. Unambiguous depth isolates SDK errors.
void sequence(Gpu& gpu,FsrFg& fg,unsigned w,unsigned h,unsigned down) {
    constexpr auto rgba=DXGI_FORMAT_R8G8B8A8_UNORM;
    const auto iw=w/down,ih=h/down;
    auto previous=gpu.make(w,h,rgba,true),current=gpu.make(w,h,rgba,true);
    auto depth=gpu.make(iw,ih,DXGI_FORMAT_R32_FLOAT);
    std::vector<uint8_t> rgb(size_t(w)*h*4);
    std::vector<float> z(size_t(iw)*ih);
    const std::array hud={HudRegion{0,0,.25f,.125f}};
    int distinct=0;
    double sum=0,worst=0;
    for (int i=0;i<18;i++) {
        const int center=int(w)/3+i*12;
        if (i==9) fg.invalidate();
        for (int y=0;y<int(h);y++) for (int x=0;x<int(w);x++) {
            const bool panel=std::abs(x-center)<80 && std::abs(y-int(h)/2)<65;
            const size_t p=4*(size_t(y)*w+x);
            rgb[p]=uint8_t(panel ? 190+((x-center+2*y+80)%53) : 14+((x+y*11)%23));
            rgb[p+1]=rgb[p+2]=rgb[p];
            if (x<int(w/4) && y<int(h/8)) rgb[p+1]=(i&1) ? 250 : 4;
            rgb[p+3]=255;
            if (x%down || y%down) continue;
            const size_t m=size_t(y/down)*iw+x/down;
            z[m]=panel ? .85f : .15f;
        }
        gpu.upload(current.Get(),rgb);
        if (i) {
            gpu.upload(depth.Get(),{reinterpret_cast<const uint8_t*>(z.data()),z.size()*4});
            const double before=gpu.elapsedMs();
            auto* generated=fg.interpolate(previous.Get(),current.Get(),{previous.Get(),current.Get()},depth.Get(),33.333,hud);
            const double cost=gpu.elapsedMs()-before;
            const auto pixels=gpu.read(generated);
            require(pixels.size()==rgb.size(),"Bad output dimensions");
            for (unsigned y=0;y<h/8;y++) {
                const auto p=size_t(y)*w*4;
                require(std::equal(rgb.begin()+p,rgb.begin()+p+w,pixels.begin()+p),"Generated HUD differs");
            }
            double sx=0,n=0;
            for (unsigned y=h/2-48;y<h/2+48;y++) for (unsigned x=0;x<w;x++) {
                if (pixels[4*(size_t(y)*w+x)]>120) { sx+=x; ++n; }
            }
            require(n>12000 && n<19000,"Panel missing or corrupted");
            const double error=std::abs(sx/n-(center-6));
            std::cout<<"phase="<<i<<" offset="<<sx/n-center<<" gpu_ms="<<cost<<'\n';
            if (i!=1 && i!=9) {
                sum+=cost;
                worst=std::max(worst,error);
                if (error<4.) ++distinct;
            }
        }
        std::swap(previous,current);
    }
    std::cout<<"fsr="<<iw<<"x"<<ih<<"->"<<w<<"x"<<h<<" midpoints="<<distinct
             <<"/15 worst_error_px="<<worst<<" warm_mean_gpu_ms="<<sum/15<<" hud=exact\n";
    require(distinct>=12 && worst<9,"FSR did not interpolate the moving panel");
    fg.clear();
}

Texture flat(Gpu& gpu,unsigned w,unsigned h) {
    auto t=gpu.make(w,h,DXGI_FORMAT_R32_FLOAT);
    const std::vector<float> z(size_t(w)*h,.5f);
    gpu.upload(t.Get(),{reinterpret_cast<const uint8_t*>(z.data()),z.size()*4});
    return t;
}

// The whole midpoint against the exact one. The test above follows the centre
// of one panel, and wrong vectors pass that too. Captures that lie about the
// motion, by zero, half, double or the opposite, must fail here.
void midpoints(Gpu& gpu,FsrFg& fg,int w,int h,int down) {
    constexpr int captures=4;
    const auto depth=flat(gpu,w/down,h/down);
    const auto make=[&] { return gpu.make(w,h,DXGI_FORMAT_R8G8B8A8_UNORM,true); };
    const auto previous=make(),current=make(),from=make(),to=make();
    const auto worst=[&](const Pan& pan,auto claimed) {
        fg.invalidate();
        double least=99;
        for (int n=1;n<=captures;++n) {
            gpu.upload(previous.Get(),pan.at(2*n-2));
            gpu.upload(current.Get(),pan.at(2*n));
            const auto [a,b]=claimed(n);
            gpu.upload(from.Get(),a);
            gpu.upload(to.Get(),b);
            const auto image=gpu.read(fg.interpolate(previous.Get(),current.Get(),{from.Get(),to.Get()},depth.Get(),16.667));
            least=std::min(least,pan.psnr(image,pan.at(2*n-1)));
        }
        return least;
    };
    for (int step:{4,16,40,w/16&~1}) {
        const Pan pan(w,h,step,0,captures);
        const double exact=worst(pan,[&](int n) { return std::pair{pan.at(2*n-2),pan.at(2*n)}; });
        std::cout<<std::format("{}x{} 1/{}, {} px per capture: worst midpoint {:.2f} dB\n",w,h,down,step,exact);
        require(exact>34,"The midpoint is a double image");
        if (step!=16) continue;
        const double zero=worst(pan,[&](int n) { return std::pair{pan.at(2*n),pan.at(2*n)}; });
        const double opposite=worst(pan,[&](int n) { return std::pair{pan.at(2*n),pan.at(2*n-2)}; });
        const double half=worst(pan,[&](int n) { return std::pair{pan.at(2*n-1),pan.at(2*n)}; });
        std::cout<<std::format("  wrong motion: none {:.2f} dB, opposite {:.2f} dB, half {:.2f} dB\n",zero,opposite,half);
        require(std::max({zero,opposite,half})<exact-12,"Wrong vectors pass for the right ones");
    }
}

// A crosshair of one pixel stays, once, from the first pair after a pause.
// Without protection, three pixels in four go missing at these speeds, and up
// to nine in ten come back as a pale copy, half a vector to each side.
void overlays(Gpu& gpu,FsrFg& fg,int w,int h,int down) {
    constexpr int captures=3;
    const auto depth=flat(gpu,w/down,h/down);
    const auto previous=gpu.make(w,h,DXGI_FORMAT_R8G8B8A8_UNORM,true),current=gpu.make(w,h,DXGI_FORMAT_R8G8B8A8_UNORM,true);
    for (int step:{6,16,40}) {
        Pan pan(w,h,step,0,captures);
        pan.overlay();
        int lost=0,copies=0,worst=0;
        for (int n=1;n<=captures;++n) {
            fg.invalidate();
            gpu.upload(previous.Get(),pan.at(2*n-2));
            gpu.upload(current.Get(),pan.at(2*n));
            const auto lists=gpu.submissions();
            auto* generated=fg.interpolate(previous.Get(),current.Get(),{previous.Get(),current.Get()},depth.Get(),16.667);
            require(gpu.submissions()-lists==2,"Extra submission for a first pair");
            const auto image=gpu.read(generated),truth=pan.at(2*n-1);
            const auto off=[&](size_t i) {
                return std::max({std::abs(image[i]-truth[i]),std::abs(image[i+1]-truth[i+1]),std::abs(image[i+2]-truth[i+2])});
            };
            const int before=copies;
            for (auto i:pan.ink) {
                lost+=off(i)>8;
                for (auto copy:{i-4*(step/2),i+4*(step/2)})
                    copies+=std::find(pan.ink.begin(),pan.ink.end(),copy)==pan.ink.end() && off(copy)>48;
            }
            worst=std::max(worst,copies-before);
        }
        const int ink=int(pan.ink.size());
        std::cout<<std::format("crosshair at 1/{}, {} px per capture: {} of {} pixels lost, {} of {} in copies, at most {} in one image\n",
                               down,step,lost,captures*ink,copies,2*captures*ink,worst);
        require(lost*100<=captures*ink && worst*100<=2*ink*18,"The generated image loses or doubles the crosshair");
    }
}

// Model output erases a two-colour reticle. The captures give the entire
// surface, even the static reticle, the same erroneous horizontal motion. The
// first confirmed endpoint differs from the preceding real at every marked pixel.
void automaticHud(Gpu& gpu,FsrFg& fg) {
    constexpr unsigned w=1280,h=720;
    constexpr auto rgba=DXGI_FORMAT_R8G8B8A8_UNORM;
    Blend mixer(gpu);
    auto raw=gpu.make(w,h,rgba),model=gpu.make(w,h,rgba);
    auto previous=gpu.make(w,h,rgba,true),current=gpu.make(w,h,rgba,true);
    auto from=gpu.make(w,h,rgba),to=gpu.make(w,h,rgba);
    const auto depth=flat(gpu,w,h);
    std::vector<uint8_t> rgb(w*h*4);
    const Pan pan(w,h,-12,0,1);
    gpu.upload(from.Get(),pan.at(0));
    gpu.upload(to.Get(),pan.at(2));
    unsigned protectedPixels=0;
    for (int i=0;i<9;++i) {
        std::fill(rgb.begin(),rgb.end(),uint8_t(i%2 ? 110 : 20));
        gpu.upload(model.Get(),rgb);
        std::vector<size_t> ink;
        for (int k=-9;k<=9;++k) {
            ink.push_back(4*((h/2)*w+w/2+k));
            if (k) ink.push_back(4*((h/2+k)*w+w/2));
        }
        for (auto p:ink) {
            rgb[p]=p<2*w*h ? 210 : 250;
            rgb[p+1]=253;
            rgb[p+2]=198;
        }
        gpu.upload(raw.Get(),rgb);
        mixer.recordShow(gpu.begin(),raw.Get(),model.Get(),current.Get(),1.f,0.f,0,{}, {},nullptr,
                         i ? AutoHud::Update : AutoHud::Reset);
        gpu.finish();
        if (i) {
            if (i==6) fg.invalidate();
            const auto before=gpu.submissions();
            auto* generated=fg.interpolate(previous.Get(),current.Get(),{from.Get(),to.Get()},depth.Get(),
                                           33.333,{},&mixer);
            require(gpu.submissions()-before==((i==1 || i==6) ? 2 : 1),"Extra FSR HUD submission");
            const auto actual=gpu.read(current.Get()),midpoint=gpu.read(generated);
            for (auto p:ink) {
                if (i<3) {
                    require(actual[p]!=rgb[p],"Automatic HUD activated before confirmation");
                    continue;
                }
                require(std::equal(rgb.begin()+p,rgb.begin()+p+3,actual.begin()+p),
                        "Automatic HUD missed a reticle pixel");
                require(std::equal(actual.begin()+p,actual.begin()+p+4,midpoint.begin()+p),
                        "FSR automatic HUD differs from current real");
                ++protectedPixels;
            }
        }
        std::swap(previous,current);
    }
    fg.clear();
    require(protectedPixels==222,"Reticle fixture coverage changed");
    std::cout<<"fsr_auto_hud=exact protected_pixels="<<protectedPixels<<" extra_submissions=0\n";
}
}
int wmain(int argc,wchar_t** argv) try {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    std::cout<<std::unitbuf;
    require(argc==2 || (argc==3 && std::wstring_view(argv[2])==L"--missing"),"Pass a root [--missing]");
    const auto root=fs::absolute(argv[1]);
    Gpu gpu(false);
    if (argc==3) {
        require(!fs::exists(root/"local/fsr/amd_fidelityfx_dx12.dll"),"Expected no AMD runtime");
        try { FsrFg unloaded(gpu,root); }
        catch (const std::runtime_error& e) {
            require(std::string_view(e.what()).find("amd_fidelityfx_dx12.dll")!=std::string_view::npos,"Wrong error");
            std::cout<<"PASS missing AMD runtime\n";
            return 0;
        }
        throw std::runtime_error("Missing runtime accepted");
    }
    FsrFg fg(gpu,root);
    sequence(gpu,fg,1280,720,1);
    sequence(gpu,fg,1920,1080,2);
    midpoints(gpu,fg,1280,720,1);
    midpoints(gpu,fg,1920,1080,2);
    for (int down:{1,2}) overlays(gpu,fg,1280,720,down);
    automaticHud(gpu,fg);
    require(SUCCEEDED(gpu.device()->GetDeviceRemovedReason()),"GPU lost");
    std::cout<<"PASS\n";
} catch(const std::exception& e){ std::cerr<<e.what()<<'\n';return 1;}
