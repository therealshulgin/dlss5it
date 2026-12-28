// Real D3D12 dispatches with synthetic input. No model or desktop access.
#include "depth.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace {
using namespace lens;
constexpr auto rgba=DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr unsigned w=321,h=181;

void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
void reject(auto call) {
    try { call(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Invalid depth input accepted");
}

std::vector<float> sample(Gpu& gpu,DepthEstimator& estimator,ID3D12Resource* input,
                          unsigned width=w,unsigned height=h) {
    auto* out=estimator.estimate(input,width,height);
    auto d=out->GetDesc();
    require(d.Format==DXGI_FORMAT_R32_FLOAT && d.Width==width && d.Height==height,
            "Incorrect depth map format or size");
    const auto bytes=gpu.read(out);
    std::vector<float> values(width*height);
    require(bytes.size()==values.size()*sizeof(float),"Incorrect depth map pitch");
    std::memcpy(values.data(),bytes.data(),bytes.size());
    for (float v : values)
        require(std::isfinite(v) && v>=.21999f && v<=.78001f,"Depth outside bounds");
    return values;
}

// Three adjacent planes with identical checker texture. Fog attenuates
// contrast by a factor of .2, .5 or 1. The ordering is independent of Y.
void planes(Gpu& gpu,DepthEstimator& estimator) {
    constexpr unsigned pitch=w/3;
    constexpr std::array<int,3> amplitude{11,27,54};
    constexpr std::array<double,3> truth{.30,.50,.70};
    std::vector<uint8_t> pixels(4*w*h,255);
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
        const auto i=4*(y*w+x);
        const int offset=amplitude[x/pitch]*((x+y)%2 ? 1 : -1);
        pixels[i]=uint8_t(176+offset);
        pixels[i+1]=uint8_t(129+offset);
        pixels[i+2]=uint8_t(73+offset);
    }
    auto image=gpu.make(w,h,rgba);
    gpu.upload(image.Get(),pixels);
    const auto z=sample(gpu,estimator,image.Get());
    require(sample(gpu,estimator,image.Get())==z,"Depth estimate not repeatable");
    require(gpu.read(image.Get())==pixels,"Depth shader changed the capture");
    std::array<double,3> means{};
    double error=0, baseline=0, reversed=0;
    unsigned n=0;
    for (unsigned y=4;y<h-4;++y) for (unsigned x=0;x<w;++x) {
        if (x%pitch<4 || x%pitch>=pitch-4) continue;
        const auto k=x/pitch;
        const double v=z[y*w+x];
        means[k]+=v;
        error+=std::abs(v-truth[k]);
        baseline+=std::abs(.5-truth[k]);
        // Same pixels can also describe near flat paint and far fine
        // detail. Record the ambiguity instead of claiming real geometry.
        reversed+=std::abs(v-truth[2-k]);
        ++n;
    }
    for (auto& m : means) m/=n/3;
    require(means[0]+.10<means[1] && means[1]+.10<means[2],"Wrong inverted depth ordering");
    require(error<baseline*.5,"No improvement over neutral plane on the fog fixture");
    require(z[(h-10)*w+w/2]>z[9*w+w/2],"Upright scene prior inverted");
    std::cout<<"Ordered planes "<<means[0]<<' '<<means[1]<<' '<<means[2]
             <<" MAE="<<error/n<<" flat="<<baseline/n<<" reversed="<<reversed/n<<" pixels="<<n<<'\n';

    // Non-integer scale and reallocation after a size change. Common UV
    // centres must sample the same source footprint at both resolutions.
    const auto down=sample(gpu,estimator,image.Get(),107,91);
    require(std::abs(z[w*(h/2)+w/2]-down[107*45+53])<.001f,"Centre shifted on resize");
    estimator.clear();
    require(sample(gpu,estimator,image.Get())==z,"Recreation changed depth");

    reject([&]{estimator.estimate(nullptr,w,h);});
    reject([&]{estimator.estimate(image.Get(),0,h);});
    reject([&]{estimator.estimate(image.Get(),w,8193);});
    reject([&]{estimator.estimate(image.Get(),64,64);}); // CPU guard, never submitted.
    auto wrong=gpu.make(w,h,DXGI_FORMAT_R32_FLOAT);
    reject([&]{estimator.estimate(wrong.Get(),w,h);});
}

void pan(Gpu& gpu,DepthEstimator& estimator) {
    std::vector<uint8_t> pixels(4*w*h,255);
    for (unsigned i=0;i<w*h;++i) {
        pixels[4*i]=uint8_t(i*37);
        pixels[4*i+1]=uint8_t(100+i%37);
        pixels[4*i+2]=uint8_t(10+i%7);
    }
    auto image=gpu.make(w,h,rgba);
    gpu.upload(image.Get(),pixels);
    const auto z=sample(gpu,estimator,image.Get());
    for (unsigned i=0;i<w*h;++i) {
        std::swap(pixels[4*i],pixels[4*i+2]);
        pixels[4*i+3]=0; // Ignore capture alpha.
    }
    auto bgra=gpu.make(w,h,DXGI_FORMAT_B8G8R8A8_UNORM);
    gpu.upload(bgra.Get(),pixels);
    require(sample(gpu,estimator,bgra.Get())==z,"BGRA mismatch");
    constexpr unsigned dx=3;
    for (unsigned y=0;y<h;++y) {
        auto* row=pixels.data()+4*y*w;
        std::memmove(row+4*dx,row,4*(w-dx));
    }
    gpu.upload(bgra.Get(),pixels);
    const auto shifted=sample(gpu,estimator,bgra.Get());
    float error=0;
    for (unsigned y=0;y<h;++y) for (unsigned x=4;x<w-4-dx;++x) {
        const auto i=y*w+x;
        error=std::max(error,std::abs(shifted[i+dx]-z[i]));
    }
    require(error<.001f,"Horizontal translation changed relative depth");
    std::cout<<"3 px pan max error="<<error<<'\n';
}

// A change of internal resolution should not remove the texture evidence
// in the original capture. Measure both the plane error and the change
// relative to the native map, ignoring the discontinuities at strip edges.
void scaleStability(Gpu& gpu,DepthEstimator& estimator) {
    constexpr unsigned width=768,height=360;
    constexpr int amplitude[]{11,27,54};
    constexpr double truth[]{.30,.50,.70};
    std::vector<uint8_t> pixels(4*width*height,255);
    uint32_t rng=103;
    for (unsigned y=0;y<height;++y) for (unsigned x=0;x<width;++x) {
        rng=rng*1664525u+1013904223u;
        const unsigned zone=y/(height/3);
        const bool bright=zone==0 ? (x+y)%2==0 : zone==1 ? x%2==0 : rng>>31!=0;
        const auto tone=uint8_t(128+(bright ? 1 : -1)*amplitude[x/(width/3)]);
        std::fill_n(&pixels[4*(y*width+x)],3,tone);
    }
    auto image=gpu.make(width,height,rgba);
    gpu.upload(image.Get(),pixels);
    const auto full=sample(gpu,estimator,image.Get(),width,height);
    for (const unsigned scale : {4u,5u,6u,7u}) {
        const unsigned cols=width*scale/8, rows=height*scale/8;
        const auto scaled=sample(gpu,estimator,image.Get(),cols,rows);
        double error=0,drift=0;
        unsigned count=0;
        for (unsigned y=0;y<rows;++y) for (unsigned x=0;x<cols;++x) {
            const auto sx=(2*x+1)*width/(2*cols), sy=(2*y+1)*height/(2*rows);
            if (sx%(width/3)<4 || sx%(width/3)>=width/3-4 ||
                sy%(height/3)<4 || sy%(height/3)>=height/3-4) continue;
            const auto v=scaled[y*cols+x];
            error+=std::abs(v-truth[sx/(width/3)]);
            drift+=std::abs(v-full[sy*width+sx]);
            ++count;
        }
        std::cout<<"Scale "<<scale<<"/8 MAE="<<error/count<<" drift="<<drift/count<<" pixels="<<count<<'\n';
        require(error/count<.07 && drift/count<.01,"Dynamic scale lost source contrast");
    }
}

void flatAndTiming(Gpu& gpu,DepthEstimator& estimator) {
    constexpr unsigned width=1920,height=1080;
    auto image=gpu.make(width,height,rgba);
    std::vector<uint8_t> pixels(width*height*4,128);
    gpu.upload(image.Get(),pixels);
    const auto neutral=sample(gpu,estimator,image.Get(),width,height);
    require(std::all_of(neutral.begin(),neutral.end(),[](float v){return v==.5f;}),
            "Flat source acquired false depth");
    for (unsigned i=0;i<width*height;++i)
        pixels[4*i+1]=uint8_t((i*37u+i/width*53u)&255);
    gpu.upload(image.Get(),pixels);
    std::array<double,40> times{};
    for (double& ms : times) {
        const auto before=gpu.elapsedMs();
        estimator.estimate(image.Get(),width,height);
        ms=gpu.elapsedMs()-before;
    }
    std::sort(times.begin(),times.end());
    std::cout<<"1080p depth GPU ms n=40 median="<<.5*(times[19]+times[20])<<" p95="<<times[37]<<'\n';
}
} // namespace

int main() try {
    Gpu gpu(false);
    DepthEstimator estimator(gpu);
    planes(gpu,estimator);
    pan(gpu,estimator);
    scaleStability(gpu,estimator);
    flatAndTiming(gpu,estimator);
    std::cout<<"D3D12 depth tests OK\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
