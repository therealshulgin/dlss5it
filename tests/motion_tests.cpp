#include "anchor_motion.hpp"
#include "synthesis.hpp"
#include "nr.hpp"
#include "blend.hpp"
#ifdef LENS_FLOW_TEST
#include "nvof.hpp"
#include <chrono>
#endif

#include <DirectXPackedVector.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace lens;
namespace fs = std::filesystem;
using namespace DirectX::PackedVector;
constexpr auto bgra = DXGI_FORMAT_B8G8R8A8_UNORM;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Image shifted(const Image& base, int dx, int dy, int fixedRows = 0) {
    Image image = base;
    const int w = int(base.width), h = int(base.height);
    for (int y = fixedRows; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int pos = ((y+h-dy)%h)*w + ((x+w-dx)%w);
            std::memcpy(&image.rgba[4*(y*w+x)], &base.rgba[4*pos], 4);
        }
    }
    return image;
}

void upload(Gpu& gpu, const Texture& tex, Image image) {
    for (size_t i = 0; i < image.rgba.size(); i += 4) std::swap(image.rgba[i],image.rgba[i+2]);
    gpu.upload(tex.Get(),image.rgba);
}

void anchorTests(Gpu& gpu, const Image& base, bool optical, bool quality) {
    AnchorMotion motion(gpu);
    Synthesis synthesis(gpu);
    auto anchor = gpu.make(base.width,base.height,bgra);
    auto raw = gpu.make(base.width,base.height,bgra);
    upload(gpu,anchor,base);
    const auto original = gpu.read(anchor.Get());
    const auto match = [&](int dx,int dy,unsigned scale) {
        const auto width = base.width/scale, height = base.height/scale;
        upload(gpu,raw,shifted(base,dx*int(scale),dy*int(scale)));
        const auto before = gpu.submissions();
        const auto result = motion.analyze(anchor.Get(),raw.Get(),width,height,optical,quality);
        require(result.vectors && !result.cut,"Anchor pair lost after init, resize or cut");
        require(gpu.submissions()-before==(optical ? 2u : 1u),"Extra anchor submission");
        const auto desc = result.vectors->GetDesc();
        require(desc.Width==width && desc.Height==height && desc.Format==DXGI_FORMAT_R16G16_FLOAT,
                "Anchor field layout differs from model");
        const auto data = gpu.read(result.vectors);
        unsigned good=0, total=0;
        for (unsigned y=24; y+24<height; ++y) {
            for (unsigned x=24; x+24<width; ++x) {
                HALF v[2];
                std::memcpy(v,&data[4*(y*width+x)],sizeof(v));
                const float deviation = std::hypot(XMConvertHalfToFloat(v[0])+dx,XMConvertHalfToFloat(v[1])+dy);
                good += optical ? deviation<.5f : deviation==0;
                ++total;
            }
        }
        require(good*2>total && (optical || good==total),"Motion drifted from explicit anchor");
        if (!optical) {
            // Blue encodes the anchor's original x coordinate. The reused
            // correction must land at the translated pixel on the model grid.
            auto prior=gpu.make(width,height,colorFormat), output=gpu.make(width,height,colorFormat,true);
            std::vector<uint8_t> pixels(8*width*height);
            for (unsigned i=0; i<width*height; ++i) {
                const auto x=XMConvertFloatToHalf(float(i%width)/width);
                std::memcpy(&pixels[i*8+4],&x,sizeof(x));
            }
            gpu.upload(prior.Get(),pixels);
            synthesis.reuse(anchor.Get(),prior.Get(),raw.Get(),result.vectors,output.Get());
            const auto reused=gpu.read(output.Get());
            HALF blue;
            std::memcpy(&blue,&reused[8*((height/2)*width+width/2)+4],sizeof(blue));
            require(std::abs(XMConvertHalfToFloat(blue)-float(int(width/2)-dx)/width)<.001f,
                    "Reprojected correction sampled the wrong anchor coordinate");
        }
    };
    match(4,1,1);
    match(13,-3,1); // Same anchor. The adjacent-frame delta would be (9,-4).
    if (!optical) match(-15,15,1);
    match(-5,3,2);
    upload(gpu,raw,{base.width,base.height,std::vector<uint8_t>(original.size(),255)});
    const auto cut=motion.analyze(anchor.Get(),raw.Get(),base.width,base.height,optical,quality);
    require(cut.cut && !cut.vectors,"Anchor scene cut leaked motion");
    match(4,1,1);
    motion.clear();
    match(0,0,1);
    const auto still=motion.analyze(anchor.Get(),anchor.Get(),base.width,base.height,optical,quality);
    require(still.vectors && !still.cut && still.score==0 && still.activity==0,
            "Invalid aliasing of identical endpoints");
    const auto resized=gpu.make(base.width-1,base.height,bgra);
    const auto before=gpu.submissions();
    for (auto* bad : {resized.Get(),static_cast<ID3D12Resource*>(nullptr)}) {
        try {
            motion.analyze(bad,raw.Get(),base.width,base.height,optical,quality);
            throw std::runtime_error("Invalid anchor accepted");
        } catch (const std::invalid_argument&) {}
    }
    require(gpu.submissions()==before,"Invalid endpoints submitted work");
    require(gpu.read(anchor.Get())==original,"Anchor capture was overwritten");
    std::cout << std::format("Anchor motion, cut, resize and reset OK (optical={}, quality={})\n",optical,quality);
}

void activityTests(Gpu& gpu) {
    // At 512 x 384 each tap is centered inside an 8-pixel stripe. A shift
    // swaps red and black on half the image. Every 4x4 patch still averages
    // to the same color. The absolute per-tap activity must remain 0.5.
    constexpr unsigned w=512,h=384;
    Image base{w,h,std::vector<uint8_t>(4*w*h,0)};
    for (unsigned y=0;y<h/2;++y)
        for (unsigned x=0;x<w;++x) base.rgba[4*(y*w+x)]=(x/8)%2 ? 255 : 0;
    auto raw=gpu.make(w,h,bgra);
    auto verify=[&](auto& analyzer,unsigned submissions) {
        upload(gpu,raw,base);
        const auto first=analyzer.analyze(raw.Get(),w,h,true,true);
        require(first.activity==0 && !first.cut,"Activity leaked across reset");
        upload(gpu,raw,shifted(base,8,0));
        const auto before=gpu.submissions();
        const auto moved=analyzer.analyze(raw.Get(),w,h,false,true);
        require(gpu.submissions()-before==submissions,"Activity added GPU work submissions");
        require(!moved.cut && moved.vectors && moved.score<1e-5f,"Stripe swap mistaken for cut");
        require(std::abs(moved.activity-.5f)<1e-5f,"Missing or incorrectly normalized activity");
        const auto same=analyzer.analyze(raw.Get(),w,h,false,true);
        require(same.activity==0 && !same.cut,"Activity retained on a still frame");
    };
    Motion blocks(gpu);
    verify(blocks,1);
    require(blocks.canAppend(raw.Get(),w,h) && !blocks.canAppend(raw.Get(),w/2,h/2),
            "Motion batching history mismatch");
    auto append=[&] {
        const auto count=gpu.submissions();
        auto* list=gpu.begin();
        auto* field=blocks.append(list,raw.Get());
        bool guarded=false;
        try { (void)blocks.resolve(); } catch (const std::logic_error&) { guarded=true; }
        require(guarded && field && count==gpu.submissions(),"Motion completed before the owning fence");
        gpu.finish();
        const auto result=blocks.resolve();
        try { (void)blocks.resolve(); } catch (const std::logic_error&) { return result; }
        throw std::logic_error("Batched motion returned a stale score twice");
    };
    upload(gpu,raw,base);
    const auto batched=append();
    require(batched.vectors && !batched.cut && batched.score<1e-5f && std::abs(batched.activity-.5f)<1e-5f,
            "Batched motion readback mismatch");
    upload(gpu,raw,{w,h,std::vector<uint8_t>(4*w*h,255)});
    const auto cut=append();
    require(!cut.vectors && cut.cut && cut.score>.5f,"Batched motion missed cut");
    const auto still=append();
    require(still.vectors && !still.cut && still.activity==0,"Batched motion retained pre-cut history");
    blocks.clear();
    require(!blocks.canAppend(raw.Get(),w,h),"Motion batching retained previous frame after clear");
#ifdef LENS_OPTICAL
    OpticalFlow optical(gpu);
    verify(optical,2);
#endif
}

// Compare the optional local generator search with the regular matcher
// on exactly the same raw frames, including a change of search mode
// between seed and estimate. Ignore the wrapping edges of the fixture.
void wideTests(Gpu& gpu, Motion& motion, const Image& base) {
    auto raw=gpu.make(base.width,base.height,bgra);
    for (unsigned scale : {1u,2u}) {
        const auto w=base.width/scale,h=base.height/scale;
        const auto measure=[&](int dx,int dy,bool wide) {
            upload(gpu,raw,base);
            const auto first=motion.analyze(raw.Get(),w,h,true,true,!wide);
            require(!first.vectors && !first.cut,"Wide search leaked motion on reset");
            upload(gpu,raw,shifted(base,dx*int(scale),dy*int(scale)));
            const auto before=gpu.submissions();
            const auto r=motion.analyze(raw.Get(),w,h,false,true,wide);
            require(gpu.submissions()==before+1,"Wide search added a GPU submission");
            require(r.vectors && !r.cut,"Search mode switch discarded sequential history");
            const auto data=gpu.read(r.vectors);
            unsigned right=0;
            for (unsigned y=32;y+32<h;++y) for (unsigned x=32;x+32<w;++x) {
                HALF v[2];
                std::memcpy(v,&data[4*(y*w+x)],sizeof(v));
                right+=XMConvertHalfToFloat(v[0])==-dx && XMConvertHalfToFloat(v[1])==-dy;
            }
            return right;
        };
        const unsigned total=(w-64)*(h-64);
        for (auto [dx,dy] : {std::pair{0,0},{3,-1},{-7,7},{12,0},{-15,13},{14,-15}}) {
            const auto narrow=measure(dx,dy,false);
            const auto wide=measure(dx,dy,true);
            const bool rapid=std::max(std::abs(dx),std::abs(dy))>7;
            std::cout<<std::format("sequential delta=({},{}) scale=1/{} exact narrow={}/{} wide={}/{}\n",
                                    dx,dy,scale,narrow,total,wide,total);
            require(narrow==(rapid ? 0u : total) && wide==total,"Wrong sequential motion offset");
        }
        // The last texel is outside all 64 x 64 activity taps and outside
        // the rounded-down motion grid at half size. It must still be kept.
        upload(gpu,raw,base);
        require(!motion.analyze(raw.Get(),w,h,true,true,true,true).unchanged,"Suppressed seed");
        const auto before=gpu.submissions();
        require(motion.analyze(raw.Get(),w,h,false,true,true,true).unchanged,"Missed identical RGB");
        require(gpu.submissions()==before+1,"Duplicate check added a GPU submission");
        auto corner=base;
        corner.rgba[corner.rgba.size()-4]^=1;
        upload(gpu,raw,corner);
        const auto tiny=motion.analyze(raw.Get(),w,h,false,true,false,true);
        require(!tiny.activity && !tiny.unchanged,"Suppressed a one-level change at the last pixel");
        require(!motion.analyze(raw.Get(),w,h,false,true).unchanged,"Unexpected duplicate suppression");
        require(motion.canAppend(raw.Get(),w,h),"Wide search discarded batching history");
        upload(gpu,raw,base);
        auto* list=gpu.begin();
        motion.append(list,raw.Get());
        gpu.finish();
        const auto batched=motion.resolve();
        require(batched.vectors && !batched.cut,"Lost default batch after wide search");
        const auto data=gpu.read(batched.vectors);
        for (size_t i=0;i<data.size();i+=2) {
            HALF v;
            std::memcpy(&v,&data[i],2);
            require(std::abs(XMConvertHalfToFloat(v))<=7,"Wide search leaked into the default batch");
        }
        upload(gpu,raw,{base.width,base.height,std::vector<uint8_t>(base.rgba.size(),255)});
        const auto cut=motion.analyze(raw.Get(),w,h,false,true,true);
        require(cut.cut && !cut.vectors,"Wide search leaked motion across a cut");
    }
}

void vectorTests(Gpu& gpu, Motion& motion) {
    constexpr unsigned w = 322, h = 194;
    auto raw = gpu.make(w,h,bgra);
    Image base{w,h,std::vector<uint8_t>(4*w*h,255)};
    unsigned seed = 41;
    for (size_t i=0; i<base.rgba.size(); i+=4) {
        seed = 1664525u * seed + 1013904223u;
        for (int c=0; c<3; ++c) base.rgba[i+c] = uint8_t(32 + (seed >> 25));
    }
    const auto test = [&](int dx,int dy,unsigned scale) {
        const auto width = w / scale, height = h / scale;
        upload(gpu,raw,base);
        const auto first = motion.analyze(raw.Get(),width,height,true,true);
        require(!first.vectors && !first.cut, "Vectors leaked across reset");
        upload(gpu,raw,shifted(base,dx*int(scale),dy*int(scale),32*int(scale)));
        const auto second = motion.analyze(raw.Get(),width,height,false,true);
        require(second.vectors && !second.cut, "Translation mistaken for cut");
        const auto data = gpu.read(second.vectors);
        const auto expect = [&](size_t i, int value) {
            HALF v;
            std::memcpy(&v,&data[2*i],2);
            require(XMConvertHalfToFloat(v)==float(value), "Incorrect motion offset");
        };
        for (unsigned y=0; y<height; ++y) {
            for (unsigned x=0; x<width; ++x) {
                if (y>=32 && (y<48 || x<16 || x+16>=width || y+16>=height)) continue;
                expect(2*(y*width+x),y<32 ? 0 : -dx);
                expect(2*(y*width+x)+1,y<32 ? 0 : -dy);
            }
        }
        std::cout << std::format("translation {},{} scale 1/{} cut score {:.4f} vectors OK\n",
                                 dx*int(scale),dy*int(scale),scale,second.score);
    };
    test(0,0,1);
    test(1,-2,1);
    test(7,-7,1);
    wideTests(gpu,motion,base);
    test(-5,3,2);
    anchorTests(gpu,base,false,false);
#ifdef LENS_OPTICAL
    for (bool quality : {false,true}) anchorTests(gpu,makeScene(512,384,2),true,quality);
#endif
    // Cut detection is also needed by feedback with zero vectors.
    upload(gpu,raw,{w,h,std::vector<uint8_t>(4*w*h,255)});
    const auto cut = motion.analyze(raw.Get(),w/2,h/2,false,false);
    require(cut.cut && !cut.vectors && cut.activity>=.16f && cut.activity<=1.f, "Bright cut missed");
    const auto still = motion.analyze(raw.Get(),w/2,h/2,false,false);
    require(!still.cut && !still.vectors && still.score==0, "Previous shot retained after cut");
    const auto resize = motion.analyze(raw.Get(),w,h,false,true);
    require(!resize.vectors, "Vectors retained after resize");
    motion.clear();
    require(!motion.analyze(raw.Get(),w,h,false,true).vectors,"History retained after clear");
    activityTests(gpu);
    std::cout << "Cut, static frame, reset and resize OK\n";
}

// Changing captures must remain independent of the model's grid. Build the
// expected FP16 input explicitly and compare against internal feedback.
void feedbackTests(Gpu& gpu, Engine& engine, Blend& blender) {
    constexpr unsigned w = 512, h = 384;
    auto raw = gpu.make(w,h,bgra);
    auto mixed = gpu.make(w/2,h/2,colorFormat,true);
    auto a = makeScene(w,h,1), b = makeScene(w,h,2);
    engine.resize(w/2,h/2);
    for (float beta : {0.f, 0.5f, 1.f}) {
        upload(gpu,raw,a);
        engine.step(raw.Get(),{},0,false,true);
        upload(gpu,raw,b);
        blender.mix(raw.Get(),engine.output(),mixed.Get(),beta);
        engine.step(raw.Get(),{},beta,false,false);
        const auto actual = gpu.read(engine.output());
        engine.step(mixed.Get(),{},0,false,true);
        require(gpu.read(engine.output())==actual, "Live feedback changed at reduced resolution");
        std::cout << "BGRA8 half-size feedback beta=" << beta << " exact FP16\n";
    }
}

constexpr unsigned w = 512, h = 384, frames = 10;

// Compare the actual NR and display output, including the combination of
// a half-resolution model, split view, pass badge and protected pixels.
void presentationTests(Gpu& gpu, Engine& engine, Blend& blender) {
    auto raw=gpu.make(w,h,bgra);
    auto ref=gpu.make(w,h,DXGI_FORMAT_R8G8B8A8_UNORM,true);
    auto shown=gpu.make(w,h,DXGI_FORMAT_R8G8B8A8_UNORM,true);
    constexpr std::array hud{HudRegion{.5f,.5f,.7f,.85f}};
    upload(gpu,raw,makeScene(w,h,2));
    for (unsigned scale : {1u,2u}) {
        engine.resize(w/scale,h/scale);
        for (int n : {1,3,10}) {
            for (int i=0;i<n;++i)
                engine.step(raw.Get(),{},i ? 1.f : 0.f,false,!i);
            blender.show(raw.Get(),engine.output(),ref.Get(),1.25f,.2f,n,hud);
            const auto fp16=gpu.read(engine.output());
            ID3D12GraphicsCommandList* batch=nullptr;
            for (int i=0;i<n;++i)
                engine.step(raw.Get(),{},i ? 1.f : 0.f,false,!i,nullptr,false,false,
                            i+1==n ? &batch : nullptr);
            require(batch!=nullptr,"Missing final batch");
            blender.recordShow(batch,raw.Get(),engine.output(),shown.Get(),1.25f,.2f,n,hud);
            const auto before=gpu.elapsedMs();
            const auto duration=gpu.finish();
            require(duration>0 && duration<=gpu.elapsedMs()-before+1e-8,"Invalid NR duration");
            require(gpu.read(engine.output())==fp16,"Final batch changed model output");
            require(gpu.read(shown.Get())==gpu.read(ref.Get()),"Final batch changed displayed pixels");
        }
    }
    std::cout << "NR and presentation exact at 1/3/10 passes, native and half resolution\n";
}

#ifdef LENS_FLOW_TEST
void checkOpticalFlow(Gpu& gpu) {
    test::OpticalFlow flow(gpu,w,h);
    auto image = makeScene(w,h,2);
    for (const auto& [dx,dy] : {std::pair{0,0}, {4,1}, {-4,1}, {13,-3}}) {
        flow.estimate(shifted(image,dx,dy),image);
        const auto data = gpu.read(flow.vectors());
        std::vector<float> errors;
        for (unsigned y=32; y<h-32; ++y) {
            for (unsigned x=32; x<w-32; ++x) {
                HALF v[2];
                std::memcpy(v,&data[4*(y*w+x)],sizeof(v));
                errors.push_back(std::hypot(XMConvertHalfToFloat(v[0])+dx,XMConvertHalfToFloat(v[1])+dy));
            }
        }
        std::sort(errors.begin(),errors.end());
        std::cout << std::format("NVOF translation {},{} pixel error median {:.3f}, p95 {:.3f}\n",
                                 dx,dy,errors[errors.size()/2],errors[errors.size()*95/100]);
        require(errors[errors.size()/2] < 0.5f,"Optical Flow sign or amplitude invalid");
    }
}
#endif
constexpr int cutAt = 5, banner = 64;
struct Clip {
    const char* name;
    int dx,dy;
    bool hud = false, cut = false;
};

struct Metrics {
    double sum = 0;
    unsigned count = 0;
    void add(double v) { sum += v; ++count; }
    double mean() const { return count ? sum/count : 0; }
};

// Each strip follows a known rigid translation. Ignore the seams and the
// newly uncovered edges. Difference compares two outputs in 8-bit RGB levels.
double aligned(const Image& current, const Image& previous, int dx, int dy, int top, int bottom) {
    uint64_t sum = 0;
    for (int y=top; y<bottom; ++y) {
        for (int x=16; x<int(w)-16; ++x) {
            for (int c=0; c<3; ++c) {
                const auto a = current.rgba[4*(y*w+x)+c], b = previous.rgba[4*((y-dy)*w+x-dx)+c];
                sum += std::abs(int(a)-int(b));
            }
        }
    }
    return double(sum) / (3*(w-32)*(bottom-top));
}

void compareClip(Gpu& gpu, Engine& engine, Motion& motion, const fs::path& out,
                 std::ostream& csv, Clip clip) {
    auto raw = gpu.make(w,h,bgra);
    auto control = gpu.make(w,h,DXGI_FORMAT_R16G16_FLOAT);
    const auto canal = makeScene(w,h,2), chart = makeScene(w,h,0);
    const auto text = makeScene(w,w,0);
    std::array<Frame,frames> clean, zero;
    double zeroBackground = 0, zeroHud = 0;
    engine.resize(w,h);
    struct Path {
        const char* name;
        int factor;
        bool history = true, detect = true, optical = false, lockExact = false;
        bool zeroReference() const { return history && factor==0 && detect && !optical; }
    };
#ifdef LENS_FLOW_TEST
    test::OpticalFlow flow(gpu,w,h);
#endif
    for (const auto path : {Path{"clean",0,false}, Path{"zero",0}, Path{"estimated",1},
#ifdef LENS_FLOW_TEST
                            Path{"nvof",0,true,true,true},
                            Path{"locked",0,true,true,true,true},
#endif
                            Path{"inverse",-1}, Path{"double",2}, Path{"uncut",0,true,false}}) {
        if (!clip.cut && !path.detect) continue;
        Metrics background, hud, delta;
        Frame last;
#ifdef LENS_FLOW_TEST
        Image previous;
        Metrics wall;
#endif
        for (int i=0; i<int(frames); ++i) {
            const bool cut = clip.cut && i==cutAt;
            auto current = clip.cut && i>=cutAt ? chart : shifted(canal,i*clip.dx,i*clip.dy);
            if (clip.hud) {
                const auto layer = shifted(text,5*i,0);
                std::copy_n(layer.rgba.data(),banner*w*4,current.rgba.data());
            }
            upload(gpu,raw,current);
            const auto mv = motion.analyze(raw.Get(),w,h,i==0,path.factor!=0);
            require(mv.cut==cut,"Unexpected cut decision");
            auto* vectors = mv.vectors;
#ifdef LENS_FLOW_TEST
            if (path.optical) {
                if (i && !mv.cut) {
                    const auto start = std::chrono::steady_clock::now();
                    flow.estimate(current,previous,path.lockExact);
                    wall.add(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
                    vectors = flow.vectors();
                }
                previous = current;
            }
#endif
            if (vectors && !path.optical && path.factor!=1) {
                // Invert or stretch the measured field as a negative control.
                auto data = gpu.read(vectors);
                for (size_t j=0; j<data.size(); j+=2) {
                    HALF v;
                    std::memcpy(&v,&data[j],2);
                    v = XMConvertFloatToHalf(XMConvertHalfToFloat(v)*path.factor);
                    std::memcpy(&data[j],&v,2);
                }
                gpu.upload(control.Get(),data);
                vectors = control.Get();
            }
            const bool reset = i==0 || !path.history || (path.detect && mv.cut);
            const double ms = engine.step(raw.Get(),{},0,path.history,reset,vectors);
            auto result = readFrame(gpu,engine.output());
            if (!path.history) clean[i] = result;
            if (path.zeroReference()) zero[i] = result;
            if (reset) require(result.half==clean[i].half,"Cut or reset differed from clean FP16");
            const auto cleanMae = compare(result,clean[i]).mae;
            const auto zeroMae = path.history ? compare(result,zero[i]).mae : 0.;
            double bg = 0, textMae = 0;
            if (i && !cut) {
                const auto first = clip.hud ? banner+16 : 16;
                bg = aligned(result.png,last.png,clip.dx,clip.dy,first,h-16);
                background.add(bg);
                if (clip.hud) {
                    textMae = aligned(result.png,last.png,5,0,8,banner-8);
                    hud.add(textMae);
                }
            }
            if (i) delta.add(zeroMae);
            if (cut) {
                if (!path.detect) require(cleanMae>0, "Cut fixture did not exercise history");
                std::cout << std::format("cut {} score {:.4f} clean MAE {:.7f}\n",
                                         path.name,mv.score,cleanMae);
            }
            if (cut || i==int(frames)-1 || (clip.cut && i==cutAt-1)) {
                if (!path.history) savePng(current,out/std::format("{}-raw-{}.png",clip.name,i));
                savePng(result.png,out/std::format("{}-{}-{}.png",clip.name,path.name,i));
            }
            csv << std::format("{},{},{},{},{},{},{},{},{},{},{},{}\n",clip.name,path.name,i,
                               int(reset),int(mv.cut),mv.score,mv.ms,ms,bg,textMae,cleanMae,
                               path.history ? std::format("{}",zeroMae) : "");
            last = std::move(result);
        }
        std::cout << std::format("{} {} aligned {:.5f} HUD {:.5f} zero MAE {:.7f}\n",
                                 clip.name,path.name,background.mean(),hud.mean(),delta.mean());
#ifdef LENS_FLOW_TEST
        if (path.optical) {
            std::cout << std::format("NVOF offline including CPU roundtrip: {:.4f} ms mean over {} pairs\n",
                                     wall.mean(),wall.count);
            if (!clip.cut) require(delta.mean()>0,"Model ignored Optical Flow");
        }
#endif
        if (path.zeroReference()) {
            zeroBackground = background.mean();
            zeroHud = hud.mean();
        }
        if (!clip.cut && path.factor==1 && std::abs(clip.dx)<=7) {
            require(delta.mean()>0, "Model ignored the supplied vector field");
            require(background.mean()<zeroBackground, "Pan regression vs zero vectors");
            require(!clip.hud || hud.mean()<zeroHud, "Scrolling HUD regression vs zero vectors");
        }
    }
}

void experiment(Gpu& gpu, Motion& motion, const fs::path& dll, const fs::path& out) {
    if (!fs::create_directories(out)) throw std::runtime_error("Choose a new experiment folder");
    std::ofstream log(out/"motion.log"), csv(out/"metrics.csv");
    log.exceptions(std::ios::badbit | std::ios::failbit);
    csv.exceptions(std::ios::badbit | std::ios::failbit);
    Blend blend(gpu);
    ModelFile file(fs::absolute(dll));
    log << gpu.info() << '\n' << file.info() << '\n';
    csv << "clip,path,frame,reset,cut,score,motion_ms,nr_ms,aligned_rgb,hud_rgb,mae_clean,mae_zero\n";
    {
        Engine engine(gpu,blend,file,fs::absolute(out),log);
        feedbackTests(gpu,engine,blend);
        presentationTests(gpu,engine,blend);
        for (const auto clip : {Clip{"pan",4,1}, Clip{"hud",-4,1,true}, Clip{"cut",0,0,false,true}})
            compareClip(gpu,engine,motion,out,csv,clip);
#ifdef LENS_FLOW_TEST
        compareClip(gpu,engine,motion,out,csv,Clip{"fast",13,-3});
#endif
    }
    log.close();
    csv.close();
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        Gpu gpu(false);
        Motion motion(gpu);
        vectorTests(gpu,motion);
#ifdef LENS_FLOW_TEST
        checkOpticalFlow(gpu);
#endif
        require(argc==1 || argc==3, "Usage: motion-tests [nvngx_dlssnr.dll new-directory]");
        if (argc==3) {
            require(SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)), "COM unavailable");
            experiment(gpu,motion,argv[1],argv[2]);
            CoUninitialize();
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
