#include "stabilizer.hpp"
#include "frames.hpp"

#include <DirectXPackedVector.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {
using namespace lens;
using namespace DirectX::PackedVector;
constexpr auto flowFormat=DXGI_FORMAT_R16G16_FLOAT;

void require(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void reject(auto operation) {
    try { operation(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Invalid stabilizer input accepted");
}

std::span<const uint8_t> bytes(const std::vector<HALF>& data) {
    return {reinterpret_cast<const uint8_t*>(data.data()),data.size()*sizeof(HALF)};
}

// Coordinates and displacements are in model pixels. Each underlying source
// pixel covers scale x scale samples in the full-size BGRA capture.
struct Fixture {
    Gpu& gpu;
    unsigned w,h,scale;
    Texture raw,fresh,vectors;
    std::vector<uint8_t> capture;
    std::vector<HALF> result,field;

    Fixture(Gpu& device,unsigned width,unsigned height,unsigned factor)
        : gpu(device),w(width),h(height),scale(factor),
          raw(gpu.make(w*scale,h*scale,DXGI_FORMAT_B8G8R8A8_UNORM)),
          fresh(gpu.make(w,h,colorFormat)),vectors(gpu.make(w,h,flowFormat)),
          capture(4*w*h*scale*scale),result(4*w*h),field(2*w*h) {}

    void pixel(unsigned x,unsigned y,int level,int jitter,float dx,float dy) {
        const auto i=y*w+x;
        const auto flow=2*i;
        field[flow]=XMConvertFloatToHalf(dx);
        field[flow+1]=XMConvertFloatToHalf(dy);
        for (unsigned c=0;c<3;++c) {
            const int code=level+int(c)*7;
            result[4*i+c]=XMConvertFloatToHalf(float(code+jitter)/255.f);
            for (unsigned sy=0;sy<scale;++sy) for (unsigned sx=0;sx<scale;++sx) {
                const auto p=(y*scale+sy)*(w*scale)+x*scale+sx;
                capture[4*p+2-c]=uint8_t(code);
            }
        }
        result[4*i+3]=XMConvertFloatToHalf(float(i%4)*.25f);
    }

    Frame run(Stabilizer& resolver,float amount,bool withMotion=true,bool expectExact=false) {
        gpu.upload(raw.Get(),capture);
        gpu.upload(fresh.Get(),bytes(result));
        gpu.upload(vectors.Get(),bytes(field));
        const auto submissions=gpu.submissions();
        auto* output=resolver.resolve(raw.Get(),fresh.Get(),withMotion ? vectors.Get() : nullptr,amount);
        require(gpu.submissions()==submissions+1,"Resolve added a second GPU submission");
        require(output && output==resolver.output() && output!=fresh.Get(),"Invalid borrowed output");
        auto frame=readFrame(gpu,output);
        require(frame.png.width==w && frame.png.height==h,"Resolve dimensions changed");
        require(gpu.read(raw.Get())==capture,"Raw capture modified");
        require(std::memcmp(gpu.read(fresh.Get()).data(),result.data(),bytes(result).size())==0,
                "Rendered input modified");
        require(std::memcmp(gpu.read(vectors.Get()).data(),field.data(),bytes(field).size())==0,
                "Motion field modified");
        if (expectExact)
            require(std::memcmp(frame.half.data(),result.data(),bytes(result).size())==0,
                    "History leaked across reset, cut, resize or zero strength");
        for (size_t i=3;i<result.size();i+=4)
            require(std::memcmp(&frame.half[2*i],&result[i],2)==0,"Presentation alpha changed");
        return frame;
    }
};

// A striped panel scrolls twelve model pixels per frame. A stripe's centre
// has the *same* raw colour as the revealed background, but a different NR
// correction. A centre-only check leaks that correction onto the background.
// The top strip is a faint animation, the bottom one is static with NR jitter.
void reveal(Gpu& gpu,Stabilizer& resolver,unsigned scale,bool baseline) {
    constexpr unsigned w=160,h=48,step=12;
    Fixture f(gpu,w,h,scale);
    uint64_t exposed=0,ghosts=0,error=0,animationError=0,animated=0,shimmer=0,steady=0;
    Image last;
    for (unsigned t=0;t<=8;++t) {
        const unsigned left=24+t*step;
        const int ramp=100+3*int(t);
        for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
            const bool panel=x>=left && x<left+step;
            if (y<8) f.pixel(x,y,ramp,10,0,0);
            else if (y>=h-8) f.pixel(x,y,125,t%2 ? 3 : -3,0,0);
            else f.pixel(x,y,x%3==1 ? 100 : (panel ? 40 : 164),
                         panel && x%3==1 ? 18 : 0,panel ? -float(step) : 0,0);
        }
        auto out=f.run(resolver,1.f,t!=0,t==0).png;
        if (t) {
            for (unsigned y=9;y<h-9;++y) for (unsigned x=left-step+1;x<left;x+=3) {
                const int level=out.rgba[4*(y*w+x)];
                ++exposed;
                ghosts+=level!=100;
                error+=std::abs(level-100);
                require(out.rgba[4*(y*w+x+step)]==118,"Aligned moving detail was lost");
            }
            for (unsigned y=1;y<7;++y) for (unsigned x=0;x<w;++x) {
                const auto top=4*(y*w+x);
                const auto bottom=4*((h-1-y)*w+x);
                animationError+=std::abs(int(out.rgba[top])-(ramp+10));
                ++animated;
                shimmer+=std::abs(int(out.rgba[bottom])-last.rgba[bottom]);
                ++steady;
            }
        }
        last=std::move(out);
    }
    std::cout<<"reveal scale="<<scale<<"x exposed="<<exposed<<" trailing="<<ghosts
             <<" reveal_mae="<<double(error)/exposed<<" ramp_mae="<<double(animationError)/animated
             <<" static_variation="<<double(shimmer)/steady<<" raw_jitter=6\n";
    require(exposed==960 && animated==7680 && steady==7680,"Incomplete reveal fixture");
    require(shimmer<4*steady,"Stationary detail no longer stabilized");
    if (baseline) require(ghosts && animationError,"Expected the pre-change resolve");
    else require(!ghosts && !animationError,"Trailing edge or low-contrast animation smeared");
}

void mixedFootprint(Gpu& gpu,Stabilizer& resolver,bool baseline) {
    // At a half-pixel translation both the centre and adjacent bilinear
    // samples average to the new background, masking two different surfaces.
    constexpr unsigned w=128,h=64;
    Fixture f(gpu,w,h,1);
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x)
        f.pixel(x,y,x%2 ? 148 : 52,24,0,0);
    f.run(resolver,1.f,false,true);
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x)
        f.pixel(x,y,100,0,-10.5f,0);
    const auto out=f.run(resolver,1.f);
    unsigned stale=0,checked=0;
    for (unsigned y=0;y<h;++y) for (unsigned x=12;x<w;++x) {
        ++checked;
        stale+=out.png.rgba[4*(y*w+x)]!=100;
    }
    std::cout<<"subpixel reveal checked="<<checked<<" trailing="<<stale<<'\n';
    require(baseline ? stale==checked : !stale,"Subpixel disocclusion regression");
    // Same geometry, now with compatible corrections. Subpixel motion in
    // itself is not a reason to forfeit denoising on a moving surface.
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x)
        f.pixel(x,y,x%2 ? 148 : 52,-3,0,0);
    f.run(resolver,1.f,false,true);
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x)
        f.pixel(x,y,100,3,-10.5f,0);
    const auto aligned=f.run(resolver,1.f);
    for (unsigned y=0;y<h;++y) for (unsigned x=12;x<w;++x) {
        const int level=aligned.png.rgba[4*(y*w+x)];
        require(level>97 && level<103,"Subpixel smoothing control lost");
    }
    if (!baseline) {
        for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
            const float bad=x%2 ? std::numeric_limits<float>::quiet_NaN() :
                                  std::numeric_limits<float>::infinity();
            f.pixel(x,y,100,3,y%2 ? bad : 0,y%2 ? 0 : bad);
        }
        f.run(resolver,1.f,true,true);
    }
}

void staticDownsample(Gpu& gpu,Stabilizer& resolver) {
    Fixture f(gpu,96,60,2);
    for (unsigned y=0;y<f.h;++y) for (unsigned x=0;x<f.w;++x) {
        f.pixel(x,y,100,3,0,0);
        // The 2x2 mean is a quarter-level above the representable raw
        // history colour. It must not be added as motion every frame.
        const auto p=(2*y)*(2*f.w)+2*x;
        ++f.capture[4*p+2];
    }
    for (unsigned t=0;t<8;++t) f.run(resolver,1.f,t!=0,true);
    std::cout<<"Static downsample, eight frames exact FP16\n";
}

void timing(Gpu& gpu,Stabilizer& resolver) {
    // Repeat a periodic texture at a matching twelve-pixel displacement.
    // Upload and CPU readback are outside the timed interval.
    Fixture f(gpu,1920,1080,1);
    for (unsigned y=0;y<f.h;++y) for (unsigned x=0;x<f.w;++x)
        f.pixel(x,y,60+int((x*11+y*5)%12)*10,3,-12,0);
    gpu.upload(f.raw.Get(),f.capture);
    gpu.upload(f.fresh.Get(),bytes(f.result));
    gpu.upload(f.vectors.Get(),bytes(f.field));
    std::vector<double> samples;
    for (int i=-8;i<60;++i) {
        const double start=gpu.elapsedMs();
        resolver.resolve(f.raw.Get(),f.fresh.Get(),f.vectors.Get(),.6f);
        if (i>=0) samples.push_back(gpu.elapsedMs()-start);
    }
    std::sort(samples.begin(),samples.end());
    std::cout<<"1920x1080 temporal GPU_ms n=60 p50="<<(samples[29]+samples[30])*.5
             <<" p95="<<samples[56]<<'\n';
}

void translation(Gpu& gpu,Stabilizer& resolver,unsigned w,unsigned h,unsigned scale) {
    Fixture test(gpu,w,h,scale);
    constexpr unsigned dx=3,dy=1;
    uint64_t variation=0,control=0,channels=0;
    Image last,prior;
    for (unsigned t=0;t<10;++t) {
        for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
            const auto u=(x+w-dx*t)%w,v=(y+h-dy*t)%h;
            const int level=48+int((u*37+v*73)%144);
            test.pixel(x,y,level,t%2 ? 3 : -3,-float(dx),-float(dy));
        }
        // Even with a field, first use and a change of dimensions must seed.
        auto current=test.run(resolver,.6f,true,t==0).png;
        auto fresh=readFrame(gpu,test.fresh.Get()).png;
        if (t) {
            for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
                const auto i=4*(y*w+x);
                if (x<dx || y<dy) {
                    require(!std::memcmp(&current.rgba[i],&fresh.rgba[i],4),"Uncovered edge reused history");
                    continue;
                }
                const auto j=4*((y-dy)*w+x-dx);
                for (unsigned c=0;c<3;++c) {
                    control+=std::abs(int(fresh.rgba[i+c])-prior.rgba[j+c]);
                    variation+=std::abs(int(current.rgba[i+c])-last.rgba[j+c]);
                    ++channels;
                }
            }
        }
        last=std::move(current);
        prior=std::move(fresh);
    }
    require(channels && control==6*channels,"Oscillation control invalid");
    std::cout<<"Aligned RGB variation over 9 pairs "<<w<<'x'<<h<<" capture scale "<<scale
             <<"x: "<<double(control)/channels<<" -> "<<double(variation)/channels<<" levels\n";
    require(variation<control,"Temporal resolve did not reduce variation");
}

void rejection(Gpu& gpu,Stabilizer& resolver) {
    Fixture test(gpu,101,67,2);
    const auto fill=[&](int jitter) {
        for (unsigned y=0;y<test.h;++y) for (unsigned x=0;x<test.w;++x)
            test.pixel(x,y,100,jitter,0,0);
    };
    fill(-3);
    for (unsigned y=0;y<test.h;++y) for (unsigned x=0;x<25;++x)
        test.pixel(x,y,130,-3,0,0);
    test.run(resolver,1.f,false,true);
    fill(3);
    for (unsigned y=0;y<test.h;++y) for (unsigned x=0;x<test.w;++x) {
        if (x<25) test.pixel(x,y,155,3,0,0); // New foreground in the raw capture.
        else if (x<50) test.pixel(x,y,100,3,101,0); // Reprojection outside the source.
        else if (x<75) test.pixel(x,y,100,3,-50,0); // In bounds, but on a different surface.
    }
    auto output=test.run(resolver,1.f);
    for (unsigned y=0;y<test.h;++y) for (unsigned x=0;x<test.w;++x) {
        const auto i=4*(y*test.w+x);
        const bool same=!std::memcmp(&output.half[2*i],&test.result[i],8);
        require(same==(x<75),"Occlusion or motion rejection disagrees with active control");
    }
    // Same raw colour in the right half: the cut cannot pass by rejection alone.
    fill(-3);
    test.run(resolver,1.f,false,true);
    fill(3);
    test.run(resolver,0.f,true,true);
    resolver.clear();
    require(!resolver.output(),"Output remained available after clear");
    fill(-3);
    test.run(resolver,1.f,true,true);
    // A large change in the rendered colour alone should be limited by the
    // local RGB envelope, even when the source matches the previous frame.
    fill(70);
    const auto bounded=test.run(resolver,1.f);
    for (size_t i=0;i<bounded.png.rgba.size();i+=4)
        require(bounded.png.rgba[i]>=165 && bounded.png.rgba[i]<=170,"Excessive trailing colour");
    std::cout<<"Cut, zero strength, occlusion, invalid motion and clear exact FP16\n";
}

void invalid(Gpu& gpu,Stabilizer& resolver) {
    Fixture test(gpu,91,65,1);
    auto* a=test.raw.Get();
    auto* b=test.fresh.Get();
    auto* v=test.vectors.Get();
    auto wrongWidth=gpu.make(test.w-1,test.h,flowFormat);
    auto wrongHeight=gpu.make(test.w,test.h+1,flowFormat);
    const auto before=resolver.output();
    reject([&]{ resolver.resolve(nullptr,b,v,.5f); });
    reject([&]{ resolver.resolve(a,nullptr,v,.5f); });
    reject([&]{ resolver.resolve(v,b,nullptr,.5f); });
    reject([&]{ resolver.resolve(a,before,nullptr,.5f); });
    reject([&]{ resolver.resolve(a,v,nullptr,.5f); });
    reject([&]{ resolver.resolve(a,b,a,.5f); });
    reject([&]{ resolver.resolve(a,b,wrongWidth.Get(),.5f); });
    reject([&]{ resolver.resolve(a,b,wrongHeight.Get(),.5f); });
    for (const float amount : {-0.01f,1.01f,std::numeric_limits<float>::quiet_NaN(),
                              std::numeric_limits<float>::infinity()})
        reject([&]{ resolver.resolve(a,b,v,amount); });
    require(before==resolver.output(),"Invalid calls replaced the last output");
}
} // namespace

int main(int argc,char** argv) {
    try {
        const bool baseline=argc==2 && std::string_view(argv[1])=="--baseline";
        const bool measure=argc==2 && std::string_view(argv[1])=="--timing";
        require(argc==1 || baseline || measure,"Usage: stabilizer-tests [--baseline|--timing]");
        lens::Gpu gpu(false);
        lens::Stabilizer resolver(gpu);
        require(!resolver.output(),"Unseeded stabilizer exposed history");
        translation(gpu,resolver,129,83,1);
        translation(gpu,resolver,113,79,2);
        for (unsigned scale : {1u,2u}) reveal(gpu,resolver,scale,baseline);
        mixedFootprint(gpu,resolver,baseline);
        staticDownsample(gpu,resolver);
        rejection(gpu,resolver);
        invalid(gpu,resolver);
        if (baseline || measure) timing(gpu,resolver);
        std::cout<<"Temporal resolve, integrity and invalid inputs OK\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
