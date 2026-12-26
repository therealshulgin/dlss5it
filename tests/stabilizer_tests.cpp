#include "stabilizer.hpp"
#include "frames.hpp"

#include <DirectXPackedVector.h>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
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
        auto* output=resolver.resolve(raw.Get(),fresh.Get(),withMotion ? vectors.Get() : nullptr,amount);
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

int main() {
    try {
        lens::Gpu gpu(false);
        lens::Stabilizer resolver(gpu);
        require(!resolver.output(),"Unseeded stabilizer exposed history");
        translation(gpu,resolver,129,83,1);
        translation(gpu,resolver,113,79,2);
        rejection(gpu,resolver);
        invalid(gpu,resolver);
        std::cout<<"Temporal resolve, integrity and invalid inputs OK\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
