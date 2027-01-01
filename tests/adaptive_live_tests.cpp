// Headless regression by default. LENS_ADAPTIVE_DESKTOP builds the opt-in
// timing probe using the actual Windows capture, model and swap chain.
#include <iostream>
#include <stdexcept>
#include <format>

#ifndef LENS_ADAPTIVE_DESKTOP
#include "neural_policy.hpp"
namespace lens {
// Inject a deterministic cost into the feedback loop only. Capture and
// presentation remain live, and the controller still makes every decision.
struct MeasuredPolicy : NeuralPolicy {
    static inline bool costly=false;
    static inline bool tight=false;
    static float memoryCeiling(unsigned w,unsigned h,float cap,uint64_t budget,uint64_t usage) {
        return NeuralPolicy::memoryCeiling(w,h,cap,budget,tight ? budget : usage);
    }
    void sample(double displayMs,double nrMs,double intervalMs,AdaptiveScale& scale) {
        NeuralPolicy::sample(displayMs,costly && nrMs>0 ? 12. : nrMs,intervalMs,scale);
    }
};
}
#define NeuralPolicy MeasuredPolicy
#include "live_worker_fixture.hpp"
#undef NeuralPolicy

namespace {
void run(const fs::path& root, bool cadence, bool calibration) {
    Settings c;
    c.adaptiveCadence=cadence;
    c.autoCalibrate=calibration;
    c.halfRate=true; // Must stay dormant while detached.
    c.preferDuplication=true; // Never enable it for a window source.
    c.targetFps=120;
    c.scale=.875f;
    MeasuredPolicy::costly=cadence && !calibration;
    const auto v=viewport();
    controlled=true;
    started=permitted=0;
    allowed=1;
    Studio studio(root,{});
    struct Release { ~Release(){ permitted=10000; } } release;
    studio.update(c,v);
    studio.send(Task::Live);
    wait(studio,[](auto x){return x.firstFrame && started==1;});

    // Hold the first model job and keep submitting real captures. The
    // controller may reduce neural work, never the number of real frames.
    allowed=4;
    auto held=wait(studio,[](auto x){return x.distinct==4;});
    require(held.decoupled && !held.corrected && !held.inferences && color==67 &&
            !held.desktopDuplication && started==1,"Capture waited for neural work");
    permitted=10000;
    const auto still=wait(studio,[](auto x){return x.corrected && !x.reused && x.correctionAgeMs==0;});
    require(still.distinct==4 && still.inferences>=1,"Missing exact still correction");

    allowed=120;
    const auto active=wait(studio,[](auto x){return x.distinct==120;});
    require(active.decoupled && !active.calibrating && !active.dropped &&
            active.effectiveScale<=c.scale && active.inferences>3,"Controller did not settle");
    require(calibration ? active.calibratedFps>0 && active.calibratedFps<=120 :
                          active.calibratedFps==0 && active.effectiveScale==c.scale,
            "Incorrect calibration target or manual scale");
    unsigned fresh=0,updates=0;
    for (const auto& f:studio.takeMeasurements()) {
        require(f.presented && f.decoupled && !f.desktopDuplication && !f.directGpu &&
                f.neuralStride>=1 && f.neuralStride<=4,"Unexpected path, stride or skipped real frame");
        if (f.fresh) ++fresh;
        if (f.evaluations) ++updates;
    }
    require(fresh==120 && updates>3,"Missing real frames or neural completions");
    int lastInput=120;
    if (MeasuredPolicy::costly) {
        require(active.neuralStride>=2 && updates<90,"Injected NR cost had no effect on submissions");
        // The last real may have fallen between two scheduled model jobs.
        // It must receive its own correction even if capture stops here.
        wait(studio,[](auto x){return x.corrected && !x.reused && x.correctionAgeMs==0;});
        // A single new input immediately after an exact correction is
        // deliberately deferred. Its presentation must still be immediate.
        const auto settled=studio.state();
        allowed=++lastInput;
        const auto idle=wait(studio,[&](auto x){
            return x.distinct==uint64_t(lastInput) && x.corrected && !x.reused && x.correctionAgeMs==0;
        });
        const auto events=studio.takeMeasurements();
        const auto first=std::find_if(events.begin(),events.end(),[](auto& f){return f.fresh;});
        require(first!=events.end() && first->presented && first->reused && !first->evaluations &&
                idle.inferences==settled.inferences+1 && idle.frames>settled.frames+1,
                "Deferred still did not present immediately then settle exactly once");
    }
    std::cout<<"cadence="<<cadence<<" calibration="<<calibration<<" fresh="<<fresh
             <<" updates="<<updates<<" stride="<<active.neuralStride
             <<" injected_nr_ms="<<(MeasuredPolicy::costly ? 12 : 0)
             <<" target="<<active.calibratedFps<<" scale="<<active.effectiveScale<<'\n';

    // On the held image no new source event can hide a missed transition.
    const auto inactive=[](const Status& x) {
        return !x.decoupled && !x.calibrating && !x.memoryLimited &&
               !x.calibratedFps && x.neuralStride==1;
    };
    studio.send(Task::Freeze);
    const auto frozen=wait(studio,[](auto x){return x.frozen && !x.decoupled && !x.busy;});
    require(inactive(frozen) && frozen.distinct==uint64_t(lastInput),"Freeze retained automatic state");
    studio.send(Task::Freeze);
    wait(studio,[](auto x){return !x.frozen && x.decoupled && x.corrected;});
    auto change=[&](auto predicate) {
        const auto before=studio.state().frames;
        studio.update(c,v);
        return wait(studio,[&](auto x){return x.frames>before && predicate(x);});
    };
    c.compareLive=true;
    require(inactive(change([](auto x){return !x.decoupled;})),"Comparison did not suspend adaptation");
    c.compareLive=false;
    c.liveLoop=true;
    require(inactive(change([](auto x){return x.iterations>0;})),"Loop did not suspend adaptation");
    c.liveLoop=false;
    change([](auto x){return x.decoupled && x.corrected;});
    c.effect=false;
    require(inactive(change([](auto x){return x.livePasses==0;})),"Bypass retained automatic state");
    c.effect=true;
    // At 128x96 the minimum size would be exactly 64x64. Exercise the
    // quarantine exclusively with ProbeEngine, which rejects that call.
    c.scale=.125f;
    const auto blocked=change([](auto x){return x.sizeBlocked;});
    require(inactive(blocked) && !blocked.livePasses,"Automatic mode bypassed size quarantine");
    c.scale=.875f;
    change([](auto x){return x.decoupled && x.corrected;});
    c.adaptiveCadence=c.autoCalibrate=false;
    const auto manual=change([](auto x){return !x.decoupled;});
    require(inactive(manual) && manual.effectiveScale==c.scale,"Manual settings not restored");
    allowed=++lastInput;
    const auto next=wait(studio,[&](auto x){return x.distinct==uint64_t(lastInput);});
    require(next.reused && next.inferences==manual.inferences,"Manual Half Rate not restored");
}

void panAndStop(const fs::path& root,int maximum) {
    Settings c;
    c.adaptiveCadence=c.motionPriority=true;
    c.targetFps=120;
    c.livePasses=maximum;
    controlled=false;
    MeasuredPolicy::costly=true;
    panFixture=true;
    period=166667;
    allowed=48;
    Studio studio(root,{});
    const auto v=viewport();
    studio.update(c,v);
    studio.send(Task::Live);
    const auto end=wait(studio,[maximum](const auto& x) {
        return x.distinct==48 && x.corrected && !x.reused && x.correctionPasses==maximum;
    });
    unsigned shortJobs=0,actual=0;
    for (const auto& f:studio.takeMeasurements()) {
        require(f.passes==maximum && f.motionPriority && f.evaluations<=maximum &&
            (!f.corrected || f.correctionPasses>0),"Motion priority lost the requested maximum");
        actual+=f.evaluations;
        if (f.evaluations && f.evaluations<maximum) ++shortJobs;
    }
    require(shortJobs>5 && actual==end.inferences && !end.cuts && end.livePasses==maximum,
            "Short pan chains missing or counted as full");
    c.motionPriority=false;
    studio.update(c,v);
    wait(studio,[&](auto x){ return x.inferences>end.inferences && x.corrected && !x.reused; });
    allowed=64;
    wait(studio,[](auto x){return x.distinct==64 && x.corrected && !x.reused;});
    for (const auto& f:studio.takeMeasurements())
        require(!f.motionPriority && (!f.evaluations || f.evaluations==maximum),"Manual pass count not restored");
    panFixture=false;
    MeasuredPolicy::costly=false;
    std::cout<<"pan_short_jobs="<<shortJobs<<" still_passes="<<end.correctionPasses
             <<" actual_calls="<<actual<<'\n';
}

// Force every NR completion onto an idle redraw. The warm-up must still
// converge, without treating those redraws as extra capture timestamps.
void slowSource(const fs::path& root) {
    Settings c;
    c.autoCalibrate=true;
    MeasuredPolicy::tight=true;
    controlled=false;
    period=833333;
    allowed=1;
    Studio studio(root,{});
    const auto v=viewport();
    studio.update(c,v);
    studio.send(Task::Live);
    for (int i=1;i<=16;i++) {
        allowed=i;
        const auto st=wait(studio,[&](auto x) {
            return x.distinct==uint64_t(i) && x.corrected && !x.reused && x.correctionAgeMs==0;
        });
        require(st.memoryLimited && st.width==65 && modelCapacityWidth==65,
                "Invalid memory cap or quarantined size");
        if (i==16) require(!st.calibrating && st.inferences==16,"Slow capture did not calibrate");
    }
    studio.send(Task::Freeze);
    const auto frozen=wait(studio,[](auto x){ return x.frozen && !x.decoupled; });
    require(frozen.width==65 && modelCapacityWidth==65,"Full allocation on freeze under pressure");
    c.compareLive=true;
    studio.update(c,v);
    studio.send(Task::Freeze);
    const auto compared=wait(studio,[](auto x){return !x.frozen && !x.decoupled;});
    require(compared.width==65 && modelCapacityWidth==65,"Full allocation on compare under pressure");
    std::cout<<"slow_source=16 calibrated=1 guarded_width="<<compared.width<<'\n';
}
}

int main() try {
    using namespace lens;
    const auto root=fs::canonical(fs::current_path())/
        std::format("adaptive-test-{}-{}",GetCurrentProcessId(),GetTickCount64());
    require(fs::create_directory(root),"Test directory exists");
    run(root,true,false);
    run(root,false,true);
    run(root,true,true);
    panAndStop(root,5);
    panAndStop(root,10);
    slowSource(root);
    require(fs::canonical(root)==root,"Unexpected test directory");
    fs::remove_all(root);
} catch (const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1;}

#else
#include "studio.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <string_view>

namespace {
using namespace lens;
using Clock=std::chrono::steady_clock;
using namespace std::chrono_literals;
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
struct Options {
    int width=960,height=540,seconds=3,passes=1;
    float scale=1.f;
    bool strict=false, rapid=false, bursts=false, onlyDxgiAuto=false, motionPriority=false;
    bool sr=false,sync=false,native=false,local=false,fsr=false,transitions=false;
    bool optical=false,autoHud=false;
    bool generating() const { return native || local || fsr; }
};
int64_t tick() {
    LARGE_INTEGER t{};
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}
void pump() {
    MSG m{};
    while (PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}
struct Window {
    HWND hwnd;
    Window(const RECT& box,bool output) {
        const DWORD flags=WS_EX_TOPMOST|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW;
        hwnd=CreateWindowExW(flags|(output ? WS_EX_LAYERED|WS_EX_TRANSPARENT : 0),
            L"DLSS5IT.AdaptiveTest",output ? L"DLSS5IT test output" : L"DLSS5IT test source",
            WS_POPUP|WS_DISABLED,box.left,box.top,box.right-box.left,box.bottom-box.top,
            nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        require(hwnd!=nullptr,"Cannot create test window");
        if (output && (!SetLayeredWindowAttributes(hwnd,0,255,LWA_ALPHA) ||
                       !SetWindowDisplayAffinity(hwnd,WDA_EXCLUDEFROMCAPTURE))) {
            DestroyWindow(hwnd);
            throw std::runtime_error("Cannot protect output window");
        }
        ShowWindow(hwnd,SW_SHOWNOACTIVATE);
        UpdateWindow(hwnd);
    }
    ~Window() { DestroyWindow(hwnd); }
    Window(const Window&)=delete;
};

// Draw a moving patch and a 16-bit source ID in a single GDI submission.
// Only the ID is read back. No snapshots, files or input events.
struct Source {
    HWND hwnd;
    int w,h;
    BITMAPINFO dib{};
    std::vector<uint32_t> pixels, pano;
    std::vector<int64_t> times{0};
    bool bursts;
    int offset=0, episode=-1;
    std::chrono::microseconds interval;
    Clock::time_point next{};
    Source(HWND window,const Options& opt):hwnd(window),w(opt.width),h(opt.height),
        pixels(size_t(w)*h),bursts(opt.bursts),interval(opt.generating() ? 33333us : 16667us) {
        dib.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
        if (!opt.rapid) return;
        // Precompute a single texture with three spatial frequencies. The
        // camera scrolls continuously, never replacing the whole scene.
        pano.resize(pixels.size());
        const auto tile=[](unsigned x,unsigned y) {
            unsigned v=(x*0x9e3779b9u)^(y*0x85ebca6bu);
            v=(v^(v>>16))*0x7feb352du;
            return v^(v>>15);
        };
        const unsigned unit=w/960;
        for (unsigned y=0;y<unsigned(h);++y) for (unsigned x=0;x<unsigned(w);++x) {
            const auto u=x/unit,v=y/unit;
            pano[size_t(y)*w+x]=0xff303030u+(tile(u/27,v/23)&0x005f5f5fu)
                +(tile(u/9,v/7)&0x003f3f3fu)+(tile(u/3,v/3)&0x001f1f1fu);
        }
    }
    void paint() {
        const auto now=Clock::now();
        if (now<next) return;
        // Leave an intermediate slot on a 60 Hz display during 2x tests.
        next=(now-next>interval ? now : next)+interval;
        const auto code=unsigned(times.size());
        require(code<65536,"Marker overflow");
        const int center=w/2+int(std::sin(code*.035)*.34*w);
        // Warm up slowly, then repeat two seconds slow, four fast, two
        // slow at 60 Hz. Keep the camera continuous across rate changes.
        const bool rapid=!bursts || (episode>=120 && episode<360);
        offset=(offset+(rapid ? w/96 : 1))%w;
        if (episode>=0) episode=(episode+1)%480;
        for (int y=0;y<h;++y) {
            auto* row=pixels.data()+size_t(y)*w;
            if (!pano.empty()) {
                const auto* src=pano.data()+size_t(y)*w;
                std::copy_n(src+offset,w-offset,row);
                std::copy_n(src,offset,row+w-offset);
                continue;
            }
            std::fill_n(row,w,0xff183043u+unsigned(y*130/h)*0x10100u);
            if (y>h/4 && y<3*h/4)
                std::fill_n(row+center-40,80,0xffff8860u);
        }
        for(int y=8;y<32;++y) for(int x=0;x<128;++x)
            pixels[size_t(y)*w+16+x]=(code>>(x/8))&1 ? 0xffffffffu : 0xff000000u;
        auto dc=GetDC(hwnd);
        require(dc!=nullptr,"Lost test source");
        times.push_back(tick());
        const auto rows=SetDIBitsToDevice(dc,0,0,w,h,0,0,0,h,pixels.data(),&dib,DIB_RGB_COLORS);
        GdiFlush();
        ReleaseDC(hwnd,dc);
        require(rows==h,"Incomplete GDI update");
    }
};

void printTimes(const char* label,std::vector<double>& values) {
    if (values.empty()) return;
    std::sort(values.begin(),values.end());
    const size_t n=values.size();
    std::cout<<std::format(" {}_p50_p95_ms={:.3f}/{:.3f}",label,
        (values[(n-1)/2]+values[n/2])*.5,values[(95*n-1)/100]);
}
void phase(Studio& studio, Source& source, const Viewport& v, const Options& opt,
           bool dxgi,bool automatic) {
    source.episode=-1;
    Settings c;
    c.livePasses=opt.passes;
    c.scale=opt.scale;
    c.preferDuplication=dxgi;
    c.optical=opt.optical;
    c.autoHud=opt.autoHud;
    c.superResolution=opt.sr;
    c.fsr=opt.fsr;
    c.mfg=opt.local ? 2 : 1;
#ifdef LENS_DLSSG
    c.nativeMultiplier=opt.native ? 2u : 1u;
#endif
    c.decoupled=!automatic && !opt.sync;
    c.adaptiveCadence=c.autoCalibrate=automatic;
    c.motionPriority=automatic && opt.motionPriority;
    const auto previous=studio.state();
    studio.update(c,v);
    if (!previous.live) studio.send(Task::Live);
    const auto deadline=Clock::now()+30s;
    LARGE_INTEGER freq{};
    QueryPerformanceFrequency(&freq);
    int64_t first=0,begin=0,end=0;
    std::vector<FrameSample> rows;
    int produced=0;
    for (;;) {
        pump();
        source.paint();
        const auto now=tick();
        const auto status=studio.state();
        if (status.deviceLost || !status.error.empty()) throw std::runtime_error(status.error);
        if (opt.sr && (status.srMode==SrMode::Failed || status.srMode==SrMode::Unavailable ||
                       status.srMode==SrMode::Unsupported))
            throw std::runtime_error("DLSS SR unavailable or unsupported at this resolution: "+status.srError);
        if (opt.fsr && (!status.fsrError.empty() || (status.firstFrame && !status.fsrAvailable)))
            throw std::runtime_error("FSR 3.1 FG unavailable: "+status.fsrError);
#ifdef LENS_DLSSG
        if (opt.native && status.nativeReady && (status.nativeMax<2 || !status.nativeError.empty()))
            throw std::runtime_error("DLSS-G 2x unavailable: "+status.nativeError);
#endif
        if (!begin) {
            if (status.firstFrame && status.frames>previous.frames && status.decoupled!=opt.sync &&
                (opt.sync || status.corrected) && (status.calibratedFps>0)==automatic &&
                (!opt.sr || (status.srAvailable && status.srActive))) {
                if (!first) first=now;
                if (now-first>=2*freq.QuadPart && !status.calibrating) {
                    begin=now;
                    end=begin+opt.seconds*freq.QuadPart;
                    source.episode=0;
                }
            }
            require(Clock::now()<deadline,"No live input, correction or calibration");
        }
        for (const auto& f:studio.takeMeasurements()) {
            if (!begin || f.presentQpc<begin || f.presentQpc>=end) continue;
            rows.push_back(f);
        }
        // Drain the presentation that may have started before the end.
        if (end && now>=end && !rows.empty() && status.frames>rows.back().frame &&
            now>end+freq.QuadPart/10) break;
        if (end && now>end+freq.QuadPart) break;
        Sleep(1);
    }

    std::vector<double> after,age,marker,correction,fastAge,calmAge,srCosts,fsrCosts;
    int extras=0,srExtras=0,fsrExtras=0,cancelled=0;
    int observed=0,fast=0,cuts=0;
    int minPasses=opt.passes,maxPasses=0,totalPasses=0;
    int fresh=0,accepted=0,updates=0,dda=0,last=-1,matched=0,stride=0,limited=0;
    unsigned vram=0;
    uint64_t dropped=0;
    for (auto qpc:source.times) if (qpc>=begin && qpc<end) ++produced;
    for (const auto& f:rows) {
        require(f.decoupled!=opt.sync && !f.directGpu && f.passes==opt.passes &&
                (f.calibratedFps>0)==automatic,"Unexpected active configuration");
        require(dxgi || !f.desktopDuplication,"Failed to restore WGC");
        require(f.fsrRequested==opt.fsr,"Unexpected FSR FG setting");
        if (f.fsrEvaluated) {
            require(opt.fsr && std::isfinite(f.fsrMs) && f.fsrMs>0,"Unexpected FSR evaluation or GPU time");
            fsrCosts.push_back(f.fsrMs);
        }
        if (f.desktopDuplication) ++dda;
        vram=std::max(vram,f.vram);
        stride=std::max(stride,f.neuralStride);
        limited+=int(f.memoryLimited);
        if (f.evaluations>0) {
            require(f.evaluations<=f.passes && (c.motionPriority || f.evaluations==f.passes),
                    "Unexpected completed pass count");
            ++updates;
            totalPasses+=f.evaluations;
            minPasses=std::min(minPasses,f.evaluations);
            maxPasses=std::max(maxPasses,f.evaluations);
        }
        dropped+=f.lossDelta;
        cancelled+=f.cancelledGenerated;
        if (f.presented) ++accepted;
        if (!f.fresh) continue;
        ++fresh;
        if (!f.presented) continue;
        require(f.srRequested==opt.sr,"Unexpected SR setting");
        const bool processed=opt.sync || f.corrected;
        require(f.srActive==(opt.sr && processed),"Unexpected SR fallback or SR applied to a raw frame");
        if (f.srActive) {
            // Calibration may lower the working scale below the requested ceiling.
            require(f.sourceWidth==unsigned(opt.width) && f.sourceHeight==unsigned(opt.height) &&
                    (automatic ? f.width*2<=f.sourceWidth && f.height*2<=f.sourceHeight
                               : f.width*2==f.sourceWidth && f.height*2==f.sourceHeight),
                    "Unexpected SR dimensions for the half-scale preset");
            require(std::isfinite(f.srMs) && f.srMs>0,"Invalid SR GPU time");
            srCosts.push_back(f.srMs);
            srExtras+=f.generated;
        }
        require(f.generated>=0 && f.generated<=int(opt.generating()),"Unexpected FG count");
        if (f.generated) {
            require(f.nativeFactor==(opt.native ? 2u : 0u) && f.fsrEvaluated==opt.fsr,
                    "Generated by the wrong backend");
            if (f.fsrEvaluated) fsrExtras+=f.generated;
        }
        extras+=f.generated;
        after.push_back(f.afterAcquireMs);
        // Signed backend timestamp age. WGC stamps can lead the local QPC.
        age.push_back(f.age);
        if (processed) correction.push_back(f.correctionAgeMs);
        if (f.cut) ++cuts;
        else if (f.sourceChange>=0 && f.sourceActivity>=0) {
            ++observed;
            // Same thresholds for both revisions, independent of stride.
            if (f.sourceChange>=.04f || f.sourceActivity>=.085f) {
                ++fast;
                if (processed) fastAge.push_back(f.correctionAgeMs);
            } else if (processed) calmAge.push_back(f.correctionAgeMs);
        }
        if (f.clip<=0 || size_t(f.clip)>=source.times.size()) continue;
        const auto submitted=source.times[f.clip];
        if (submitted>f.presentQpc || f.clip==last) continue;
        last=f.clip;
        ++matched;
        marker.push_back(1000.*double(f.presentQpc-submitted)/double(freq.QuadPart));
    }
    require(!rows.empty(),"No measured rows");
    const auto& tail=rows.back();
    const auto hz=[&](int n){ return double(n)/opt.seconds; };
    std::cout<<std::format("requested={} active={} automatic={} target={} stride_max={} working={}x{} "
        "vram_peak_MiB={} limited_samples={} seconds={} producer_hz={:.2f} fresh_hz={:.2f} "
        "nr_chains_hz={:.2f} accepted_hz={:.2f} markers={} fresh={} corrected={} dropped={}",
        dxgi ? "DXGI" : "WGC",!dda ? "WGC" : size_t(dda)==rows.size() ? "DXGI" : "mixed",
        automatic,tail.calibratedFps,stride,tail.width,tail.height,vram,limited,opt.seconds,
        hz(produced),hz(fresh),hz(updates),hz(accepted),matched,fresh,correction.size(),dropped);
    std::cout<<std::format(" motion_priority={} passes_min={} passes_max={} passes_mean={:.2f}",
        c.motionPriority,updates ? minPasses : 0,maxPasses,updates ? double(totalPasses)/updates : 0.);
    printTimes("gdi_to_present",marker);
    printTimes("acquired_to_present",after);
    printTimes("backend_stamp_to_present",age);
    if (!opt.sync) printTimes("correction_age",correction);
    std::cout<<std::format(" sync={} sr_active={} generated={} sr_generated={}",
                           opt.sync,srCosts.size(),extras,srExtras);
    printTimes("sr_gpu",srCosts);
    std::cout<<std::format(" fsr_evaluated={} fsr_generated={} generated_hz={:.2f}",
                           fsrCosts.size(),fsrExtras,hz(extras));
    printTimes("fsr_gpu",fsrCosts);
    std::cout<<" cancelled="<<cancelled;
    std::cout<<std::format(" fresh_presented={} coverage_pct={:.2f} motion_samples={} fast={} fast_hz={:.2f} "
        "fast_corrected={} cuts={} cuts_hz={:.2f}",after.size(),
        after.empty() ? 0. : 100.*double(correction.size())/double(after.size()),
        observed,fast,hz(fast),fastAge.size(),cuts,hz(cuts));
    if (fast) std::cout<<std::format(" fast_coverage_pct={:.2f}",100.*double(fastAge.size())/fast);
    if (!opt.sync) {
        printTimes("fast_correction_age",fastAge);
        printTimes("calm_correction_age",calmAge);
    }
    std::cout<<'\n';
    require(!dda || size_t(dda)==rows.size(),"Capture switched mid-sample");
    require(!opt.strict || !dxgi || dda,"Requested duplication fell back to WGC");
    require(matched>=12 && matched*2>=std::min(fresh,produced) && updates>0 && !correction.empty(),
            "Too few identifiable source changes or neural results");
    require(!opt.sr || srCosts.size()>=12,"Too few fresh SR presentations");
    require(!opt.fsr || (!fsrCosts.empty() && fsrExtras>0),"No FSR evaluation with an accepted intermediate");
    require(!opt.generating() || (opt.sr ? srExtras : extras)>0,
            "No generated intermediate accepted for a processed 2x pair");
}

// State changes on a single live stream exercise NGX history and resource
// lifetime across presets. Run from a test root with or without the SR DLL.
void transitions(Studio& studio,Source& source,const Viewport& v,const Options& opt) {
    Settings c;
    c.superResolution=true;
    c.fsr=opt.fsr;
    c.scale=.5f;
    const bool installed=fs::exists("local/streamline-2.14.16/bin/x64/nvngx_dlss.dll");
    const auto step=[&](const char* name,SrMode expected,FrameGenerator verify=FrameGenerator::Off) {
        const auto initial=studio.state();
        studio.update(c,v);
        if (!initial.live) studio.send(Task::Live);
        const auto deadline=Clock::now()+15s;
        for (;;) {
            pump();
            source.paint();
            auto state=studio.state();
            if (state.deviceLost || !state.error.empty()) throw std::runtime_error(state.error);
            if (c.fsr && !state.fsrError.empty()) throw std::runtime_error(state.fsrError);
            if (state.frames>=initial.frames+8 && state.firstFrame && state.srMode==expected &&
                (verify==FrameGenerator::Off || (state.activeGenerator==verify && state.activeMultiplier==2)) &&
                state.srActive==(expected==SrMode::Active) && (!c.halfRate || state.reused)) {
                if (state.srActive) require(state.srMs>0,"Expected a timed SR evaluation");
                if (!c.effect || c.compareLive || (!c.fsr && c.mfg==1 && !opt.native))
                    require(state.activeGenerator==FrameGenerator::Off && state.activeMultiplier==1,
                            "Generator stayed active during bypass");
                if (!installed && c.superResolution)
                    require(!state.srAvailable && !state.srError.empty(),"Missing DLL not reported");
                std::cout<<name<<" working="<<state.width<<"x"<<state.height
                         <<" sr_active="<<state.srActive<<" gpu_ms="<<state.srMs<<'\n';
                return;
            }
            if (Clock::now()>=deadline)
                throw std::runtime_error(std::format("{} failed, mode={} {}",name,int(state.srMode),state.srError));
            Sleep(1);
        }
    };
    if (!installed) {
        step("missing",SrMode::Unavailable);
        c.superResolution=false;
        return step("original detail",SrMode::Off);
    }
    step("performance",SrMode::Active);
    c.scale=2.f/3;
    c.estimatedDepth=true;
    step("quality + shared depth",SrMode::Active);
    c.halfRate=true;
    step("half rate reuse",SrMode::Active);
    c.halfRate=false;
    c.scale=.58f;
    c.stabilize=c.protectHud=true;
    step("balanced + stabilization + HUD",SrMode::Active);
    c.compareLive=true;
    step("comparison",SrMode::Paused);
    c.compareLive=c.stabilize=c.protectHud=false;
    c.scale=1.f/3;
    c.livePasses=2;
    step("ultra performance + two passes",SrMode::Active);
    c.livePasses=1;
    c.scale=1.f;
    step("native",SrMode::Native);
    c.scale=.125f;
    step("out of range",SrMode::Unsupported);
    c.scale=.5f;
    c.effect=false;
    step("bypass",SrMode::Paused);
    c.effect=true;
    c.superResolution=false;
    step("original detail",SrMode::Off);
    c.superResolution=c.asyncGpu=true;
    step("resume + async",SrMode::Active);
    if (opt.fsr) {
        c.asyncGpu=false;
        step("FSR 3.1 + SR",SrMode::Active,FrameGenerator::Fsr);
        c.fsr=false;
        c.mfg=2;
        step("local after FSR",SrMode::Active,FrameGenerator::Local);
        c.mfg=1;
        step("generation off",SrMode::Active);
        c.fsr=true;
        step("FSR resumed",SrMode::Active,FrameGenerator::Fsr);
        // Detaching moves NR to its own queue. On close the SR handle
        // must be released before its device-wide NGX context can retire.
        c.decoupled=true;
        for (int i=0;i<3;i++) {
            c.fsr=i!=1;
            c.mfg=c.fsr ? 1 : 2;
            step(c.fsr ? "detached FSR + SR" : "detached local + SR",SrMode::Active,
                 c.fsr ? FrameGenerator::Fsr : FrameGenerator::Local);
            studio.send(Task::CloseLive);
            const auto deadline=Clock::now()+10s;
            while (studio.state().live && Clock::now()<deadline) { pump(); Sleep(1); }
            const auto closed=studio.state();
            require(!closed.live && !closed.deviceLost && closed.error.empty(),"Detached stop failed");
            if (!closed.srAvailable || !closed.srError.empty())
                throw std::runtime_error("Lost SR during detached shutdown: "+closed.srError);
            std::cout<<"close cycle="<<i+1<<" SR available\n";
        }
        step("reopened FSR + SR",SrMode::Active,FrameGenerator::Fsr);
    }
#ifdef LENS_DLSSG
    if (opt.native) {
        c.nativeMultiplier=2;
        c.nativeParallel=true;
        const auto before=studio.state().nativePresented;
        step("parallel generation",SrMode::Active);
        require(studio.state().nativePresented>before,"No parallel NVIDIA presentation");
        c.scale=2.f/3;
        step("resize during parallel generation",SrMode::Active);
    }
#else
    (void)opt;
#endif
}

void desktop(const fs::path& model,const Options& opt) {
    require(fs::is_regular_file(model),"Expected the path of a compatible local model");
    require(SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)!=0,"DPI setup");
    const auto display=MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{};
    info.cbSize=sizeof(info);
    require(GetMonitorInfoW(display,&info)!=FALSE,"Missing monitor");
    const auto area=info.rcMonitor;
    const auto x=area.left+(area.right-area.left-opt.width)/2;
    const auto y=area.top+(area.bottom-area.top-opt.height)/2;
    require(area.right-area.left>=opt.width && area.bottom-area.top>=opt.height,"Test area too large");
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpszClassName=L"DLSS5IT.AdaptiveTest";
    cls.lpfnWndProc=DefWindowProcW;
    require(RegisterClassW(&cls)!=0,"RegisterClass failed");
    Viewport v;
    v.display=display;
    v.rect={x,y,x+opt.width,y+opt.height};
    Window source(v.rect,false);
    Source painter(source.hwnd,opt);
    painter.paint();
    Window output(v.rect,true);
    v.window=output.hwnd;
    const auto root=(opt.sr || opt.fsr) ? fs::current_path() : fs::absolute("build")/
        std::format("adaptive-desktop-{}-{}",GetCurrentProcessId(),GetTickCount64());
    Studio studio(root,model);
    struct Shutdown {
        Studio& studio;
        ~Shutdown() {
            studio.shutdown();
            while (!studio.done()) { pump(); Sleep(1); }
        }
    } stop{studio};
    studio.measureClip(source.hwnd);
    std::cout<<"monitor_crop="<<opt.width<<'x'<<opt.height<<" passes="<<opt.passes
             <<" scene="<<(opt.bursts ? "bursts" : opt.rapid ? "rapid" : "patch")<<" scale_cap="<<opt.scale
             <<" fg="<<(opt.native ? "native2x" : opt.local ? "local2x" : opt.fsr ? "fsr2x" : "off")
             <<" dlss_sr="<<opt.sr<<" optical="<<opt.optical<<" auto_hud="<<opt.autoHud
             <<" GDI marker timestamp before SetDIBitsToDevice, Present start, no scanout measurement\n";
    if (opt.transitions) return transitions(studio,painter,v,opt);
    if (opt.onlyDxgiAuto) return phase(studio,painter,v,opt,true,!opt.sync);
    phase(studio,painter,v,opt,false,false);
    phase(studio,painter,v,opt,true,false);
    if (opt.sync) return;
    phase(studio,painter,v,opt,true,true);
    phase(studio,painter,v,opt,false,true);
}
} // namespace

int wmain(int argc,wchar_t** argv) try {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    std::cout<<std::unitbuf;
    constexpr auto usage="adaptive-desktop-tests <model.dll> [--1080p] [--passes 1..10] "
                         "[--seconds 2..60] [--require-dxgi] [--rapid|--bursts] [--only-dxgi-auto] "
                         "[--motion-priority] [--scale 0.125..1] [--sync] [--dlss-sr] [--native-2x|--local-2x|--fsr-2x] "
                         "[--sr-transitions] [--optical] [--auto-hud]";
    require(argc>=2,usage);
    Options opt;
    bool explicitScale=false;
    for (int i=2;i<argc;++i) {
        const std::wstring_view arg=argv[i];
        if (arg==L"--1080p") { opt.width=1920; opt.height=1080; }
        else if (arg==L"--require-dxgi") opt.strict=true;
        else if (arg==L"--rapid") opt.rapid=true;
        else if (arg==L"--bursts") opt.rapid=opt.bursts=true;
        else if (arg==L"--only-dxgi-auto") opt.onlyDxgiAuto=opt.strict=true;
        else if (arg==L"--motion-priority") opt.motionPriority=true;
        else if (arg==L"--optical") opt.optical=true;
        else if (arg==L"--auto-hud") opt.autoHud=true;
        else if (arg==L"--dlss-sr") opt.sr=true;
        else if (arg==L"--sr-transitions") opt.transitions=opt.sr=true;
        else if (arg==L"--sync") opt.sync=true;
        else if (arg==L"--native-2x") opt.native=true;
        else if (arg==L"--local-2x") opt.local=true;
        else if (arg==L"--fsr-2x") opt.fsr=true;
        else if (arg==L"--scale" && i+1<argc) { opt.scale=std::stof(argv[++i]); explicitScale=true; }
        else if (arg==L"--passes" && i+1<argc) opt.passes=std::stoi(argv[++i]);
        else if (arg==L"--seconds" && i+1<argc) opt.seconds=std::stoi(argv[++i]);
        else throw std::runtime_error(usage);
    }
    require(opt.seconds>=2 && opt.seconds<=60 && opt.passes>=1 && opt.passes<=10,usage);
    require(int(opt.native)+int(opt.local)+int(opt.fsr)<=1 && !(opt.sync && opt.motionPriority),usage);
    require(!opt.native || opt.sr,"--native-2x requires --dlss-sr");
    require(!opt.transitions || !opt.local,"Use --sr-transitions --fsr-2x to switch between local and AMD");
    require(!opt.transitions || (!opt.optical && !opt.autoHud),"Use --optical and --auto-hud with the measured phases");
#ifndef LENS_OPTICAL
    require(!opt.optical,"--optical requires LENS_OPTICAL");
#endif
#ifndef LENS_DLSSG
    require(!opt.native,"--native-2x requires LENS_DLSSG");
#endif
    if (opt.sr) {
        require(!explicitScale || opt.scale==.5f,"--dlss-sr tests half-scale input");
        opt.scale=.5f;
    }
    require(opt.scale>=.125f && opt.scale<=1.f,usage);
    desktop(std::filesystem::absolute(argv[1]),opt);
} catch (const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1;}
#endif
