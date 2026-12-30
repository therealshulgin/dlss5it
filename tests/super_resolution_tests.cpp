// Headless D3D12 probe. No desktop capture, DLSS NR, or presentation.
// The signed Super Resolution runtime is supplied separately by the operator.
#include "super_resolution.hpp"
#include "blend.hpp"
#include "depth.hpp"
#include "motion.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace lens;
namespace fs = std::filesystem;
constexpr unsigned width=1920, height=1080;
constexpr auto rgba=DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr auto fp16=DXGI_FORMAT_R16G16B16A16_FLOAT;

void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}

// A textured bright box on a dark grid. Move six output pixels per frame
// (3 or 4 input pixels), then jump to the opposite side and reset history.
void paint(std::vector<uint8_t>& image,unsigned center) {
    for (unsigned y=0;y<height;++y) for (unsigned x=0;x<width;++x) {
        const bool box=x>=center-108 && x<center+108 && y>=height/2-90 && y<height/2+90;
        const bool line=(x+2*y)%53<3 || x%79<2 || y%67<2;
        const unsigned base=box ? 167+((x-(center-108)+2*y)%17)*3 : (line ? 62 : 24);
        auto* pixel=image.data()+4*(y*width+x);
        pixel[0]=uint8_t(base);
        pixel[1]=uint8_t(base+17);
        pixel[2]=uint8_t(base+35);
        pixel[3]=255;
    }
}

void checkRgb(const std::vector<uint8_t>& pixels) {
    require(pixels.size()==8*width*height,"Wrong FP16 readback size");
    // Test the exponent of each half-float RGB channel before SDR clamping.
    // Alpha belongs to the final display shader.
    for (size_t i=0;i<pixels.size();i+=8)
        for (size_t j=1;j<6;j+=2)
            require((pixels[i+j]&0x7c)!=0x7c,"Non-finite SR output");
}

void sequence(Gpu& gpu,SuperResolution& sr,unsigned w,unsigned h) {
    require(sr.configure(w,h,width,height),"Unsupported 1080p SR test size");
    Blend blend(gpu);
    Motion motion(gpu);
    DepthEstimator depth(gpu);
    auto raw=gpu.make(width,height,rgba);
    auto input=gpu.make(w,h,fp16,true);
    auto output=gpu.make(width,height,rgba,true);
    std::vector<uint8_t> scene(4*width*height);
    unsigned motionFrames=0;
    double minChanged=100.,maxOffset=0,gpuMs=0;
    for (unsigned i=0;i<10;++i) {
        const bool reset=i==0 || i==5;
        const unsigned center=i<5 ? 480+i*6 : 1440-(i-5)*6;
        paint(scene,center);
        gpu.upload(raw.Get(),scene);
        // Same model-resolution FP16 input for both reconstruction methods.
        blend.mix(raw.Get(),raw.Get(),input.Get(),1.f);
        const auto analysis=motion.analyze(raw.Get(),w,h,reset,true);
        require(!analysis.cut && ((analysis.vectors==nullptr)==reset),"Unexpected motion history");
        auto* map=depth.estimate(raw.Get(),w,h);
        const auto before=gpu.elapsedMs();
        auto* result=sr.evaluate(input.Get(),analysis.vectors,map,reset,1000.f/60.f);
        if (!reset) {
            gpuMs+=gpu.elapsedMs()-before;
            ++motionFrames;
        }
        require(result && gpu.retired(),"SR did not return a completed image");
        const auto desc=result->GetDesc();
        require(desc.Width==width && desc.Height==height && desc.Format==fp16,"Unexpected SR layout");
        checkRgb(gpu.read(result));
        blend.show(raw.Get(),input.Get(),output.Get(),1.f,0.f);
        const auto baseline=gpu.read(output.Get());
        blend.show(raw.Get(),result,output.Get(),1.f,0.f);
        const auto actual=gpu.read(output.Get());
        require(actual.size()==scene.size() && baseline.size()==scene.size(),"Wrong SDR readback size");
        uint64_t sumX=0;
        unsigned bright=0,changed=0;
        for (unsigned p=0;p<width*height;++p) {
            const auto* a=&actual[4*p];
            const auto* b=&baseline[4*p];
            if (a[0]+a[1]+a[2]>420) {
                sumX+=p%width;
                ++bright;
            }
            if (a[0]!=b[0] || a[1]!=b[1] || a[2]!=b[2]) ++changed;
        }
        require(bright>30000 && bright<48000,"Missing or distorted SR test object");
        const double offset=std::abs(double(sumX)/bright+.5-center);
        maxOffset=std::max(maxOffset,offset);
        require(offset<5.,"SR object did not track the movement or reset");
        if (!reset) minChanged=std::min(minChanged,100.*changed/(width*height));
    }
    std::cout<<"input="<<w<<'x'<<h<<" output=1920x1080 resets=2 moving="<<motionFrames
             <<" max_center_error_px="<<maxOffset<<" min_changed_rgb_pct="<<minChanged
             <<" mean_moving_sr_gpu_ms="<<gpuMs/motionFrames<<'\n';
    require(minChanged>.1,"SR indistinguishable from bilinear interpolation");
}
}

int wmain(int argc,wchar_t** argv) try {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    std::cout<<std::unitbuf;
    require(argc==2 || (argc==3 && std::wstring_view(argv[2])==L"--missing"),
            "Usage: super-resolution-tests.exe <root> [--missing]");
    const auto root=fs::absolute(argv[1]);
    const auto plugins=root/"local/streamline-2.14.16/bin/x64";
    const auto cache=root/"local/cache/sr-test";
    Gpu gpu(false);
    if (argc==3) {
        require(!fs::exists(plugins/"nvngx_dlss.dll"),"Use a test root without nvngx_dlss.dll");
        try {
            SuperResolution unavailable(gpu,plugins,cache);
        } catch (const std::runtime_error& error) {
            if (std::string_view(error.what())!="Missing nvngx_dlss.dll") throw;
            require(SUCCEEDED(gpu.device()->GetDeviceRemovedReason()),"GPU lost after missing DLL");
            std::cout<<"PASS missing nvngx_dlss.dll\n";
            return 0;
        }
        throw std::runtime_error("Missing runtime accepted");
    }
    SuperResolution sr(gpu,plugins,cache);
    sequence(gpu,sr,960,540);
    sequence(gpu,sr,1280,720);
    sr.clear();
    require(SUCCEEDED(gpu.device()->GetDeviceRemovedReason()),"GPU lost after SR");
    std::cout<<"PASS\n";
    return 0;
} catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
