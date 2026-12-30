#include "optical.hpp"
#include "image.hpp"
#include <DirectXPackedVector.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace lens;
using namespace DirectX::PackedVector;
constexpr auto bgra = DXGI_FORMAT_B8G8R8A8_UNORM;
constexpr auto rgba = DXGI_FORMAT_R8G8B8A8_UNORM;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Image shifted(const Image& src, int dx, int dy) {
    Image image = src;
    const int w = int(src.width), h = int(src.height);
    for (int y=0; y<h; ++y) {
        for (int x=0; x<w; ++x) {
            const int pos = ((y+h-dy)%h)*w + ((x+w-dx)%w);
            std::memcpy(&image.rgba[4*(y*w+x)], &src.rgba[4*pos], 4);
        }
    }
    return image;
}

void upload(Gpu& gpu, const Texture& raw, Image frame) {
    if (raw->GetDesc().Format==bgra) {
        for (size_t i=0; i<frame.rgba.size(); i+=4) std::swap(frame.rgba[i],frame.rgba[i+2]);
    }
    gpu.upload(raw.Get(),frame.rgba);
}

size_t verify(Gpu& gpu, const MotionResult& result, unsigned w, unsigned h, float dx, float dy) {
    require(!result.cut && result.vectors && result.ms>0,"Expected valid optical flow");
    const auto d = result.vectors->GetDesc();
    require(d.Width==w && d.Height==h && d.Format==DXGI_FORMAT_R16G16_FLOAT,"Wrong field layout");
    const auto data = gpu.read(result.vectors);
    std::vector<float> errors;
    size_t exact = 0;
    for (unsigned y=0; y<h; ++y) {
        for (unsigned x=0; x<w; ++x) {
            HALF v[2];
            std::memcpy(v,&data[4*(y*w+x)],sizeof(v));
            const float vx = XMConvertHalfToFloat(v[0]), vy = XMConvertHalfToFloat(v[1]);
            require(x+vx>=0 && x+vx<w && y+vy>=0 && y+vy<h,"Invalid or uncovered vector escaped");
            if (x<24 || y<24 || x+24>=w || y+24>=h) continue;
            const float error = std::hypot(vx+dx,vy+dy);
            errors.push_back(error);
            exact += error==0;
        }
    }
    std::sort(errors.begin(),errors.end());
    const auto median = errors[errors.size()/2];
    std::cout << std::format("{}x{} shift {},{} median {:.3f}, p95 {:.3f}, exact {}/{}, score {:.4f}, wall {:.3f} ms\n",
                             w,h,dx,dy,median,errors[errors.size()*95/100],exact,errors.size(),result.score,result.ms);
    require(median<0.5f,"Translation median exceeds tolerance");
    return exact;
}

void exercise(Gpu& gpu, OpticalFlow& flow, bool quality) {
    constexpr unsigned w=512,h=384;
    const auto base = makeScene(w,h,2);
    auto raw = gpu.make(w,h,bgra);
    using History=OpticalFlow::History;
    for (unsigned scale : {1u,4u}) {
        const auto step=[&](const Image& image,History history,bool reset=false) {
            upload(gpu,raw,image);
            return flow.analyze(raw.Get(),w/scale,h/scale,reset,false,quality,history);
        };
        auto data=base;
        require(!step(data,History::Prime,true).unchanged,"Suppressed initial frame");
        data.rgba.back()^=1; // alpha alone is invisible
        const auto duplicate=step(data,History::Compare);
        require(duplicate.unchanged && !duplicate.vectors && !duplicate.cut,"Missed exact repeat");
        require(step(data,History::Compare).unchanged,"Repeated input advanced OF history");
        data.rgba[data.rgba.size()-4]^=1; // hidden from the reduced OF input
        const auto single=step(data,History::Compare);
        require(!single.unchanged && single.vectors,"Lost single-pixel change at source resolution");
        require(step(data,History::Compare).unchanged,"Last changed frame not retained");
        require(!step(data,History::Prime).unchanged,"Suppressed forced redraw");
        const auto delta=step(shifted(data,4,0),History::Compare);
        verify(gpu,delta,w/scale,h/scale,4.f/scale,0);
        require(!step(data,History::Compare,true).unchanged,"Reset used stale history");
    }
    auto seed = [&](bool reset, bool stable) {
        upload(gpu,raw,base);
        const auto first = flow.analyze(raw.Get(),w,h,reset,stable,quality);
        require(!first.vectors && !first.cut,"Invalid history on first frame or reset");
    };
    for (const auto& [dx,dy] : {std::pair{0,0},{4,1},{-4,1},{13,-3}}) {
        size_t plain = 0;
        for (bool stable : {false,true}) {
            seed(true,stable);
            upload(gpu,raw,shifted(base,dx,dy));
            const auto delta = flow.analyze(raw.Get(),w,h,false,stable,quality);
            const auto exact = verify(gpu,delta,w,h,float(dx),float(dy));
            if (!stable) plain = exact;
            else require(exact>plain,"Exact neighbourhood correction did not improve integer matches");
            verify(gpu,flow.analyze(raw.Get(),w,h,false,stable,quality),w,h,0,0);
        }
    }
    // Test a fractional shift with and without integer locking. Only
    // strictly identical neighbourhoods qualify for the correction.
    auto fractional = shifted(base,3,-1);
    auto other = shifted(base,4,-1);
    for (size_t i=0; i<fractional.rgba.size(); ++i)
        fractional.rgba[i] = uint8_t((unsigned(fractional.rgba[i])+other.rgba[i]+1)/2);
    for (bool stable : {false,true}) {
        seed(true,stable);
        upload(gpu,raw,fractional);
        verify(gpu,flow.analyze(raw.Get(),w,h,false,stable,quality),w,h,3.5f,-1.f);
    }
    seed(true,false);
    upload(gpu,raw,makeScene(w,h,0));
    const auto cut = flow.analyze(raw.Get(),w,h,false,false,quality);
    std::cout << std::format("Cut score {:.5f}\n",cut.score);
    require(cut.cut && !cut.vectors,"Flow across hard cut");
    const auto still = flow.analyze(raw.Get(),w,h,false,false,quality);
    std::cout << std::format("Still score {} vectors {}\n",still.score,bool(still.vectors));
    require(still.vectors && !still.cut && still.score==0.f,"History after cut");
    upload(gpu,raw,base);
    require(!flow.analyze(raw.Get(),w/2,h/2,false,true,quality).vectors,"Scale change retained vectors");
    upload(gpu,raw,shifted(base,-10,6));
    verify(gpu,flow.analyze(raw.Get(),w/2,h/2,false,true,quality),w/2,h/2,-5,3);
    auto odd = gpu.make(513,333,rgba);
    const auto chart = makeScene(513,333,2);
    upload(gpu,odd,chart);
    require(!flow.analyze(odd.Get(),513,333,false,true,quality).vectors,"Resize retained vectors");
    upload(gpu,odd,shifted(chart,8,-2));
    verify(gpu,flow.analyze(odd.Get(),513,333,false,true,quality),513,333,8,-2);
    require(!flow.analyze(odd.Get(),64,64,false,false,quality).vectors,"Tiny grid retained vectors");
    verify(gpu,flow.analyze(odd.Get(),64,64,false,false,quality),64,64,0,0);
    require(!flow.analyze(odd.Get(),64,64,false,false,!quality).vectors,"Grid change retained vectors");
    flow.clear();
    seed(false,true);
    flow.clear();
    std::cout << "Cuts, reduced scale, odd and tiny sizes, release and restart OK\n";
}

void benchmark(Gpu& gpu, OpticalFlow& flow, unsigned w, unsigned h, bool quality) {
    auto a = gpu.make(w,h,bgra), b = gpu.make(w,h,bgra);
    const auto base = makeScene(w,h,2);
    upload(gpu,a,base);
    upload(gpu,b,shifted(base,4,1));
    const auto first = flow.analyze(a.Get(),w,h,true,true,quality);
    std::vector<double> samples, d3d;
    for (int i=0; i<65; ++i) {
        const auto start = gpu.elapsedMs();
        const auto result = flow.analyze((i%2 ? a : b).Get(),w,h,false,true,quality);
        require(result.vectors && !result.cut,"Unexpected interruption");
        if (i>=5) {
            samples.push_back(result.ms);
            d3d.push_back(gpu.elapsedMs()-start);
        }
    }
    std::sort(samples.begin(),samples.end());
    std::sort(d3d.begin(),d3d.end());
    std::cout << std::format("{}x{} seed {:.3f} ms, 60 stable pairs wall median {:.3f} ms p95 {:.3f} ms, D3D12 median {:.3f} ms, VRAM {:.1f} MiB\n",
                            w,h,first.ms,(samples[29]+samples[30])*0.5,samples[56],
                            (d3d[29]+d3d[30])*0.5,gpu.memoryUsed()/1048576.);
}

void lifecycle(Gpu& gpu, OpticalFlow& flow) {
    constexpr unsigned w=513,h=333;
    auto a = gpu.make(w,h,bgra), b = gpu.make(w,h,bgra);
    auto base = makeScene(w,h,2);
    upload(gpu,a,base);
    upload(gpu,b,shifted(base,4,1));
    for (unsigned i=0; i<12; ++i) {
        flow.clear();
        const bool quality = i%2==1;
        require(!flow.analyze(a.Get(),w,h,false,true,quality).vectors,"Stale frame after clear");
        require(flow.analyze(b.Get(),w,h,false,true,quality).vectors,"No vectors after restart");
        flow.clear();
        DWORD handles = 0;
        require(GetProcessHandleCount(GetCurrentProcess(),&handles),"GetProcessHandleCount");
        std::cout << std::format("Release {} handles {}, VRAM {:.2f} MiB\n",i+1,handles,
                                 gpu.memoryUsed()/1048576.);
    }
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        bool timings = false, debug = false, cycles = false;
        for (int i=1;i<argc;++i) {
            if (std::wstring_view(argv[i])==L"--bench") timings = true;
            else if (std::wstring_view(argv[i])==L"--debug") debug = true;
            else if (std::wstring_view(argv[i])==L"--cycles") cycles = true;
            else throw std::invalid_argument("Usage: optical-tests [--bench] [--debug] [--cycles]");
        }
        Gpu gpu(debug);
        OpticalFlow flow(gpu);
        std::cout << gpu.info() << '\n';
        for (bool quality : {false,true}) {
            std::cout << (quality ? "SLOW 1x1\n" : "MEDIUM 4x4\n");
            exercise(gpu,flow,quality);
            if (timings) {
                benchmark(gpu,flow,1280,720,quality);
                benchmark(gpu,flow,1920,1080,quality);
                benchmark(gpu,flow,3840,2160,quality);
            }
        }
        if (cycles) lifecycle(gpu,flow);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
