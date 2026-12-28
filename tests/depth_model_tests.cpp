// Opt-in only. Fixed 512x512 inputs, no desktop, no real game.
// Compare identical temporal sequences, including a known horizontal pan.
#include "blend.hpp"
#include "depth.hpp"
#include "nr.hpp"
#include <DirectXPackedVector.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace {
using namespace lens;
using namespace DirectX::PackedVector;
namespace fs=std::filesystem;
constexpr unsigned side=512,shift=3;

struct Com {
    Com() {
        if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) throw std::runtime_error("COM initialization");
    }
    ~Com() { CoUninitialize(); }
};

Image visualize(Gpu& gpu,ID3D12Resource* map) {
    auto data=gpu.read(map);
    Image preview{side,side,std::vector<uint8_t>(4*side*side,255)};
    if (data.size()!=preview.rgba.size()) throw std::runtime_error("Invalid R32F map");
    float low=1.f,high=0.f;
    for (size_t i=0;i<data.size();i+=4) {
        float v;
        std::memcpy(&v,&data[i],sizeof(v));
        if (!std::isfinite(v) || v<0 || v>1) throw std::runtime_error("Invalid depth value");
        low=std::min(low,v);
        high=std::max(high,v);
        std::fill_n(preview.rgba.data()+i,3,uint8_t(std::lround(255*v)));
    }
    if (high-low<.1f) throw std::runtime_error("Unexpected neutral depth on the test scene");
    std::cout<<"depth range="<<low<<".."<<high<<'\n';
    return preview;
}

// An occluder moving over the canal reveals 32 x 192 stationary pixels
// per frame. In addition to estimated depth, provide the exact two-plane
// geometry to separate estimator quality from model sensitivity.
void occlusion(Gpu& gpu,Engine& engine,DepthEstimator& estimator,const Image& background,
               const fs::path& folder) {
    constexpr unsigned count=6,step=32,extent=192;
    std::array<Texture,count> frames,flow,truth;
    const auto front=makeScene(side,side,0);
    for (unsigned n=0;n<count;++n) {
        Image scene=background;
        std::vector<HALF> movement(2*side*side);
        std::vector<float> z(side*side,.25f);
        const unsigned left=64+n*step;
        for (unsigned y=0;y<extent;++y) for (unsigned x=0;x<extent;++x) {
            const auto i=(y+160)*side+x+left;
            std::copy_n(front.rgba.data()+4*(y*side+x),4,scene.rgba.data()+4*i);
            movement[2*i]=XMConvertFloatToHalf(-float(step));
            z[i]=.75f;
        }
        frames[n]=gpu.make(side,side,DXGI_FORMAT_R8G8B8A8_UNORM);
        flow[n]=gpu.make(side,side,DXGI_FORMAT_R16G16_FLOAT);
        truth[n]=gpu.make(side,side,DXGI_FORMAT_R32_FLOAT);
        gpu.upload(frames[n].Get(),scene.rgba);
        gpu.upload(flow[n].Get(),{reinterpret_cast<const uint8_t*>(movement.data()),sizeof(HALF)*movement.size()});
        gpu.upload(truth[n].Get(),{reinterpret_cast<const uint8_t*>(z.data()),sizeof(float)*z.size()});
        if (!folder.empty() && n==count-1) {
            savePng(scene,folder/"occlusion-source.png");
            savePng(visualize(gpu,truth[n].Get()),folder/"occlusion-known-depth.png");
        }
    }

    enum class Mode { Constant, Estimated, Known };
    auto render=[&](Mode mode) {
        std::array<Frame,count> results;
        for (unsigned n=0;n<count;++n) {
            auto* input=frames[n].Get();
            auto* map=mode==Mode::Known ? truth[n].Get() :
                      mode==Mode::Estimated ? estimator.estimate(input,side,side) : nullptr;
            if (!folder.empty() && mode==Mode::Estimated && n==count-1)
                savePng(visualize(gpu,map),folder/"occlusion-estimated-depth.png");
            engine.setDepth(map);
            engine.expectDepthForTest(map);
            engine.step(input,{},0.f,true,n==0,n ? flow[n].Get() : nullptr);
            results[n]=readFrame(gpu,engine.output());
        }
        return results;
    };
    const auto baseline=render(Mode::Constant);
    const auto report=[&](Mode mode,const std::string& name){
        const auto images=render(mode);
        double mean=0,maximum=0;
        uint64_t changed=0;
        for (unsigned n=0;n<count;++n) {
            const auto diff=compare(baseline[n],images[n]);
            mean+=diff.mae;
            maximum=std::max(maximum,diff.maximum);
            changed+=diff.changedPixels;
            if (mode==Mode::Constant && diff.mae>1e-6)
                throw std::runtime_error("Depth restoration failed on occlusions");
            if (!folder.empty() && n==count-1 && mode!=Mode::Constant) {
                savePng(images[n].png,folder/("occlusion-"+name+".png"));
                savePng(diff.heatmap,folder/("occlusion-"+name+"-difference-x8.png"));
            }
        }
        std::cout<<"occlusion "<<name<<"-vs-flat frames="<<count<<" MAE="<<mean/count
                 <<" max="<<maximum<<" changed_RGB8="<<changed<<'/'<<count*side*side<<'\n';
    };
    if (!folder.empty()) savePng(baseline.back().png,folder/"occlusion-constant.png");
    report(Mode::Estimated,"estimated");
    report(Mode::Known,"known");
    report(Mode::Constant,"restored");
}

// Camera translation across three fronto-parallel planes. Motion in both
// axes is proportional to inverse distance. Preserve every input except
// depth across variants, including identical history resets. Reversing the
// known depth is a sensitivity probe, not a plausible reconstruction.
void parallax(Gpu& gpu,Engine& engine,DepthEstimator& estimator,const Image& background,
              const fs::path& folder) {
    constexpr unsigned count=8;
    constexpr unsigned speed[]{1,4,8};
    const std::array<Image,3> surfaces{background,makeScene(side,side,1),makeScene(side,side,0)};
    std::array<Texture,count> color,flow,truth,reverse;
    for (unsigned n=0;n<count;++n) {
        Image scene=background;
        std::vector<HALF> movement(2*side*side);
        std::vector<float> z(side*side);
        for (unsigned y=0;y<side;++y) for (unsigned x=0;x<side;++x) {
            unsigned plane=0;
            for (unsigned k=1;k<=2;++k) {
                const int u=int(x)-int(n*3*speed[k]), v=int(y)-int(n*speed[k]);
                const bool inside=k==1 ? u>=136 && u<392 && v>=92 && v<364 :
                    (u-128)*(u-128)+(v-246)*(v-246)<96*96;
                if (inside) plane=k;
            }
            const auto dx=3*speed[plane],dy=speed[plane];
            const auto i=y*side+x;
            const auto j=((y+side-n*dy)%side)*side+(x+side-n*dx)%side;
            std::copy_n(surfaces[plane].rgba.data()+4*j,4,scene.rgba.data()+4*i);
            movement[2*i]=XMConvertFloatToHalf(-float(dx));
            movement[2*i+1]=XMConvertFloatToHalf(-float(dy));
            z[i]=speed[plane]/9.f;
        }
        color[n]=gpu.make(side,side,DXGI_FORMAT_R8G8B8A8_UNORM);
        flow[n]=gpu.make(side,side,DXGI_FORMAT_R16G16_FLOAT);
        gpu.upload(color[n].Get(),scene.rgba);
        gpu.upload(flow[n].Get(),{reinterpret_cast<const uint8_t*>(movement.data()),sizeof(HALF)*movement.size()});
        auto upload=[&](Texture& map) {
            map=gpu.make(side,side,DXGI_FORMAT_R32_FLOAT);
            const auto bytes=sizeof(float)*z.size();
            gpu.upload(map.Get(),{reinterpret_cast<const uint8_t*>(z.data()),bytes});
            const auto check=gpu.read(map.Get());
            if (check.size()!=bytes || std::memcmp(check.data(),z.data(),bytes))
                throw std::runtime_error("Incorrect GPU depth data");
        };
        upload(truth[n]);
        for (auto& value : z) value=1.f-value;
        upload(reverse[n]);
        if (!folder.empty() && n==count-1) {
            savePng(scene,folder/"parallax-source.png");
            savePng(visualize(gpu,truth[n].Get()),folder/"parallax-known-depth.png");
        }
    }

    enum class Mode { Flat, Known, Reversed, Estimated, NoHistory };
    for (int style : {0,1,2}) for (int mask : {1,0}) {
        Experiment config;
        config.style=style;
        config.mask=mask;
        std::array<Frame,count> reference;
        auto run=[&](Mode mode,const char* name,bool baseline=false) {
            double mean=0,maximum=0;
            uint64_t changed=0;
            for (unsigned n=0;n<count;++n) {
                auto* input=color[n].Get();
                auto* map=mode==Mode::Known ? truth[n].Get() :
                          mode==Mode::Reversed ? reverse[n].Get() :
                          mode==Mode::Estimated ? estimator.estimate(input,side,side) : nullptr;
                engine.setDepth(map);
                engine.expectDepthForTest(map);
                engine.step(input,config,0.f,mode!=Mode::NoHistory,n==0,n ? flow[n].Get() : nullptr);
                auto result=readFrame(gpu,engine.output());
                if (!folder.empty() && style==0 && mask==1 && n==count-1) {
                    savePng(result.png,folder/(std::string("parallax-")+name+".png"));
                    if (mode==Mode::Estimated)
                        savePng(visualize(gpu,map),folder/"parallax-estimated-depth.png");
                }
                if (baseline) {
                    reference[n]=std::move(result);
                    continue;
                }
                const auto diff=compare(reference[n],result);
                if (mode==Mode::Flat && diff.mae>1e-6)
                    throw std::runtime_error("Depth restoration failed on parallax");
                mean+=diff.mae;
                maximum=std::max(maximum,diff.maximum);
                changed+=diff.changedPixels;
            }
            if (!baseline)
                std::cout<<"parallax style="<<style<<" mask="<<mask<<' '<<name<<"-vs-flat frames="<<count
                         <<" MAE="<<mean/count<<" max="<<maximum<<" changed_RGB8="<<changed<<'/'<<count*side*side<<'\n';
            if (mode==Mode::NoHistory && !changed)
                throw std::runtime_error("Parallax temporal control produced no detectable change");
        };
        run(Mode::Flat,"constant",true);
        run(Mode::Known,"known");
        run(Mode::Reversed,"reversed");
        run(Mode::Estimated,"estimated");
        run(Mode::NoHistory,"no-history");
        run(Mode::Flat,"restored");
    }
}
} // namespace

int wmain(int argc,wchar_t** argv) try {
    if (argc!=2 && argc!=3)
        throw std::invalid_argument("Usage: depth-model-tests <local model DLL> [new PNG directory]");
    const Com com;
    const auto cache=fs::absolute("local/cache");
    fs::create_directories(cache);
    const auto folder=argc==3 ? fs::absolute(argv[2]) : fs::path{};
    if (!folder.empty() && !fs::create_directories(folder))
        throw std::runtime_error("Choose a new PNG directory");
    Gpu gpu(false);
    ModelFile file(fs::absolute(argv[1]));
    Blend blend(gpu);
    DepthEstimator estimator(gpu);
    Engine engine(gpu,blend,file,cache,std::cout);
    engine.resize(side,side);

    const auto source=makeScene(side,side,2);
    Image pan=source;
    std::vector<HALF> movement(2*side*side);
    for (unsigned y=0;y<side;++y) for (unsigned x=0;x<side;++x) {
        const auto i=y*side+x;
        const auto back=std::min(x,shift);
        std::copy_n(source.rgba.data()+4*(i-back),4,pan.rgba.data()+4*i);
        movement[2*i]=XMConvertFloatToHalf(-float(back));
    }
    const std::array<Texture,2> frames{prepare(gpu,source,std::cout),prepare(gpu,pan,std::cout)};
    auto flow=gpu.make(side,side,DXGI_FORMAT_R16G16_FLOAT);
    gpu.upload(flow.Get(),{reinterpret_cast<const uint8_t*>(movement.data()),sizeof(HALF)*movement.size()});
    bool rejected=false;
    try { engine.setDepth(flow.Get()); }
    catch (const std::invalid_argument&) { rejected=true; }
    if (!rejected) throw std::runtime_error("Accepted a non-R32F depth map");

    constexpr std::array names{"reset","pan"};
    auto render=[&](bool estimated) {
        std::array<Frame,2> outputs;
        for (size_t i=0;i<frames.size();++i) {
            auto* input=frames[i].Get();
            auto* depth=estimated ? estimator.estimate(input,side,side) : nullptr;
            if (depth) {
                const auto preview=visualize(gpu,depth);
                if (!folder.empty()) savePng(preview,folder/(std::string(names[i])+"-depth.png"));
            }
            engine.setDepth(depth);
            engine.expectDepthForTest(depth);
            engine.step(input,{},0.f,true,i==0,i ? flow.Get() : nullptr);
            outputs[i]=readFrame(gpu,engine.output());
        }
        return outputs;
    };
    const auto constant=render(false);
    const auto estimated=render(true);
    const auto restored=render(false);
    for (size_t i=0;i<frames.size();++i) {
        const auto effect=compare(constant[i],estimated[i]);
        const auto noise=compare(constant[i],restored[i]);
        std::cout<<names[i]<<" estimated-vs-flat MAE="<<effect.mae<<" max="<<effect.maximum
                 <<" changed_RGB8="<<effect.changedPixels<<" restored-vs-flat MAE="<<noise.mae<<'\n';
        if (!folder.empty()) {
            const std::string prefix=names[i];
            savePng(i ? pan : source,folder/(prefix+"-source.png"));
            savePng(constant[i].png,folder/(prefix+"-constant.png"));
            savePng(estimated[i].png,folder/(prefix+"-estimated.png"));
            savePng(effect.heatmap,folder/(prefix+"-difference-x8.png"));
        }
        // A zero response is a valid experiment. Only the return to the
        // original depth and identical input must agree with the baseline.
        if (noise.mae>1e-6) throw std::runtime_error("Constant-depth restoration failed");
    }
    // Keep the 1.4 split implementation as a control. Exercise both a full
    // range with deferred submission and one which ends at list completion.
    for (size_t i=0;i<frames.size();++i) {
        auto* input=frames[i].Get();
        const auto count=gpu.submissions();
        const auto prep=gpu.preparationMs();
        auto* map=estimator.prepare(input,side,side);
        engine.setDepth(map);
        engine.expectDepthForTest(map);
        ID3D12GraphicsCommandList* batch=nullptr;
        const auto ms=engine.step(input,{},0.f,true,i==0,i ? flow.Get() : nullptr,
                                  false,false,i ? &batch : nullptr,&estimator);
        const auto nrMs=batch ? gpu.submit().wait() : ms;
        if (gpu.submissions()!=count+1 || nrMs<=0 || gpu.preparationMs()<=prep)
            throw std::runtime_error("Expected one submission with two measured stages");
        const auto result=compare(estimated[i],readFrame(gpu,engine.output()));
        const auto fused=gpu.read(map);
        const auto reference=gpu.read(estimator.estimate(input,side,side));
        if (fused!=reference || result.maximum!=0)
            throw std::runtime_error("Combining depth and NR changed the map or the output");
        std::cout<<names[i]<<" combined depth + NR: one submission, identical map and FP16 output\n";
    }
    occlusion(gpu,engine,estimator,source,folder);
    parallax(gpu,engine,estimator,source,folder);
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
