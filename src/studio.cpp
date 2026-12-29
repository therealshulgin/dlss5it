#include "studio.hpp"
#include "nr_size.hpp"
#include "depth.hpp"
#include "neural_stream.hpp"
#include "anchor_motion.hpp"
#include "frame_costs.hpp"
#include "synthesis.hpp"
#include "cadence.hpp"
#include "../third_party/MFG-Unlocker/cadence_stats.h"
#include "capture.hpp"
#include "motion.hpp"
#include "stabilizer.hpp"
#ifdef LENS_OPTICAL
#include "optical.hpp"
#endif
#include "clip_counter.hpp"
#include <psapi.h>
#include "presenter.hpp"
#include "slot_timer.hpp"
#ifdef LENS_DLSSG
#include "texture_fg.hpp"
#include "native_output.hpp"
#ifdef LENS_STUDIO_PROBES
#include "../tests/fg_pixels.hpp"
#endif
#endif
#include "blend.hpp"
#include <roapi.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <fstream>
#include <stdexcept>
#include <sstream>
#include <utility>
#include <cmath>

namespace lens {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr auto rgba = DXGI_FORMAT_R8G8B8A8_UNORM;

void verify(HRESULT hr, const char* text) {
    if (FAILED(hr)) throw std::runtime_error(std::format("{} (0x{:08X})", text, unsigned(hr)));
}

bool different(const Settings& a, const Settings& b) {
    return a.model.intensity != b.model.intensity || a.model.structure != b.model.structure
        || a.model.tone != b.model.tone || a.model.style != b.model.style || a.model.mask != b.model.mask
        || a.temporal != b.temporal || a.feedback != b.feedback;
}

bool liveChanged(const Settings& a, const Settings& b) {
    return different(a,b) || a.scale != b.scale || a.effect != b.effect || a.livePasses != b.livePasses
#ifdef LENS_DLSSG
        || (!a.liveLoop && (a.nativeMultiplier != b.nativeMultiplier ||
            a.nativeParallel != b.nativeParallel || a.nativeAdaptive != b.nativeAdaptive ||
            (a.nativeMultiplier>1 && a.compareLive!=b.compareLive)))
#endif
        || a.estimatedDepth!=b.estimatedDepth
        || (!a.liveLoop && (a.autoScale != b.autoScale || (a.autoScale && a.targetFps != b.targetFps)))
        // A loop never runs Half Rate or MFG. Changing presentation while
        // paused must not restart it because of a dormant cadence setting.
        || (!a.liveLoop && (a.halfRate != b.halfRate || a.mfg != b.mfg || a.decoupled!=b.decoupled ||
            ((a.halfRate || a.mfg!=1 || a.decoupled) && a.compareLive!=b.compareLive)))
        || a.motion != b.motion || a.liveLoop != b.liveLoop || a.liveBeta != b.liveBeta
        || a.optical != b.optical || (a.optical && a.opticalQuality!=b.opticalQuality)
        || a.stabilize != b.stabilize || (a.stabilize && a.stability!=b.stability);
}

unsigned memoryMiB() {
    PROCESS_MEMORY_COUNTERS_EX c{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c),sizeof(c)))
        return 0;
    return unsigned(c.WorkingSetSize>>20);
}

void resizeTexture(Gpu& gpu, Texture& t, unsigned w, unsigned h, DXGI_FORMAT fmt) {
    if (!t || t->GetDesc().Width != w || t->GetDesc().Height != h)
        t = gpu.make(w,h,fmt,true);
}

double ageMs(int64_t captured) {
    LARGE_INTEGER tick{}, freq{};
    QueryPerformanceCounter(&tick);
    QueryPerformanceFrequency(&freq);
    // Keep the sign. On some WGC sources the presentation stamp can
    // already be later than our QPC reading at acquisition.
    return 1000.*double(tick.QuadPart)/double(freq.QuadPart) - double(captured)/10000.;
}

double refreshHz(HWND window) {
    MONITORINFOEXW info{};
    info.cbSize=sizeof(info);
    DEVMODEW mode{};
    mode.dmSize=sizeof(mode);
    if (GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&info) &&
        EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode) && mode.dmDisplayFrequency>=20)
        return mode.dmDisplayFrequency;
    return 60.;
}

} // namespace

// The worker owns the entire capture/compute graph. The UI sees immutable
// previews and sends commands. No window message handler waits for inference.
struct Studio::Worker {
    Studio& host;
    Status s;
    Settings config, used;
    Viewport port;
#ifdef LENS_DLSSG
    // Keep SL alive until both queues, the output and NR session are gone.
    std::string nativeFailure;
    fg::Issue issue=fg::Issue::none;
    bool communityLoaded=false;
    void failNative(const std::exception& e) {
        nativeFailure=e.what();
        const auto* detail=dynamic_cast<const NativeFg::Error*>(&e);
        issue=detail ? detail->issue : fg::Issue::other;
    }
    const fs::path plugins=host.root_/"local/streamline-2.14.16/bin/x64";
    fg::Community community;
    std::unique_ptr<NativeFg> startStreamline() {
        try {
            if (host.fgPath_==FgPath::textures) return {};
            return std::make_unique<NativeFg>(plugins);
        } catch (const std::exception& e) {
            failNative(e);
            return {};
        }
    }
    std::unique_ptr<NativeFg> native=startStreamline();
    Gpu gpu{false,[this](ID3D12Device* device) {
        if (!native) return device;
        try {
            return native->attach(device);
        } catch (const std::exception& e) {
            failNative(e);
            native.reset();
            return device;
        }
    },[this](const DXGI_ADAPTER_DESC1& adapter) {
        // NGX can wait for DXGI selection. Streamline must start before DXGI.
        if (host.fgPath_!=FgPath::textures) return;
        try { community=NativeFg::prepareRuntime(plugins,&adapter); }
        catch (const std::exception& e) { failNative(e); }
    }};
    std::unique_ptr<TextureFg> textures;
    unsigned maximum() const {
        return textures ? textures->maximum() : native ? native->maximum() : 1;
    }
    unsigned minimumDimension() const {
        return textures ? TextureFg::minimumDimension : native ? native->minimumDimension() : 0;
    }
    DepthEstimator nativeDepth{gpu};
    // A proxy queue must always be paired with a proxy swap chain, even in Off.
    unsigned nativeMode=1;
    Clock::time_point nativeDue{};
#ifdef LENS_STUDIO_PROBES
    FgPixels fgPixels;
#endif
#else
    Gpu gpu{false};
#endif
    Blend mixer{gpu};
    DepthEstimator depth{gpu};
    Motion motion{gpu};
    Stabilizer stabilizer{gpu};
    AdaptiveScale adaptive;
    Synthesis synthesis{gpu};
    Texture neuralInput, reprojected;
    Texture previousOutput, intermediate;
    Cadence cadence;
    SlotTimer slotTimer;
    cadence_stats::Window<240> submissionIntervals;
    Clock::time_point lastSubmission{}, refreshAfter{}, lastSourceAt{};
    double displayHz=60;
    uint64_t droppedAtCapture=0;
#ifdef LENS_OPTICAL
    OpticalFlow optical{gpu};
#endif
    ClipCounter clip;
    Clock::time_point retryAfter{}, nextLoop{}, retryPresentAt{};
    unsigned presentRetries=0;
    unsigned failures = 0;
    uint64_t discarded = 0;
    FrameCosts costs;
    bool single = false;
    std::ofstream log, modelLog;
    fs::path cache;
    std::unique_ptr<ModelFile> file;
    std::unique_ptr<Engine> nr;
    std::unique_ptr<NeuralStream> neural;
    NeuralStream::Frame anchor, spare;
    AnchorMotion anchorMotion{gpu};
    void invalidateAnchor() {
        if (neural) neural->invalidate();
        anchor.serial=0;
        s.decoupled=s.corrected=false;
        s.correctionAgeMs=0;
    }
    void stopNeural(bool keepSession=false) {
        invalidateAnchor();
        if (neural && keepSession) neural->restore(gpu,mixer,file,nr);
        neural.reset();
        anchor=spare={};
        anchorMotion.clear();
    }
    // The worker never submits crop reads through a raw command queue.
    CaptureContext bridge{gpu,true};
    std::unique_ptr<Capture> grab;
    std::unique_ptr<Presenter> output;
#ifdef LENS_DLSSG
    std::unique_ptr<NativeOutput> stage;
    NativeOutput::Surfaces available;
    struct PendingOutput {
        FrameSample sample{};
        bool changed=false;
        Clock::time_point acquired{},start{};
        double scaleInterval=0;
        bool resetStats=false;
    } pendingOutput;
    ~Worker() {
        // Join before any state captured by the stop callback can disappear.
        if (stage && stage->pending()) {
            stage->cancel();
            try { stage->take(); } catch (...) {}
        }
    }
#endif
    HMONITOR display = nullptr;
    HWND targetWindow = nullptr;
    bool preferDirect = true;
    uint64_t generation = 0;
    RECT last{};
    Texture monitor, reference;
    int cachedPass = 0;
    bool resetLive = true, redraw = false, previewPending = false;
    int64_t lastTime = 0;
    uint64_t lastContent = 0;
    void forgetInput(bool keepLastRun=false,const char* message="Reconnexion à la source…") {
#ifdef LENS_DLSSG
        if (stage) pauseNative();
#endif
        invalidateAnchor();
        lastTime=0;
        lastContent=0;
        retryPresentAt={};
        presentRetries=0;
        s.presentRejected=false;
        if (!keepLastRun) {
            // Hide the previous source immediately, including while waiting
            // for the first frame. Preserve the benchmark reader's queue.
            badgeUntil={};
            previewPending=false;
            s.generation=port.generation;
            s.firstFrame=s.reused=s.hasVectors=s.stabilized=s.optical=false;
            s.image.reset();
            s.presentedWidth=s.presentedHeight=s.width=s.height=0;
            s.livePasses=s.passesDone=s.passesTarget=0;
            s.ms=s.age=s.postAcquireMs=s.frameMs=s.gpuMs=s.p95=0;
            s.motionMs=s.stabilityMs=0;
            s.sizeBlocked=s.scaleLimited=false;
            s.activeMultiplier=1;
            resetRates();
            s.message=message;
            // Atomically retire the preview and the series. A new target can
            // remain silent indefinitely, so the loop may skip publish().
            std::scoped_lock lock(host.mutex_);
            host.firstSourceSeries_=++host.series_;
            host.state_=s;
        }
    }
    Clock::time_point stats{}, mini{}, badgeUntil{};
    unsigned sampled = 0, sampledNeural = 0, sampledPresents = 0;

    void resetRates() {
        stats=Clock::now();
        sampled=sampledNeural=sampledPresents=0;
        s.fps=s.presentedFps=s.neuralFps=0;
    }

    void publishRates(Clock::time_point now) {
        const auto dt=std::chrono::duration<double>(now-stats).count();
        s.fps=sampled/dt;
        s.presentedFps=sampledPresents/dt;
        s.neuralFps=sampledNeural/dt;
        stats=now;
        sampled=sampledNeural=sampledPresents=0;
    }

    void submitted(bool measured,Clock::time_point now=Clock::now()) {
        ++sampledPresents;
        if (!measured) return;
        if (lastSubmission!=Clock::time_point{} &&
            submissionIntervals.Add(std::chrono::duration<double,std::milli>(now-lastSubmission).count()))
            log << "cadence " << cadence_stats::Json("present_interval_ms",submissionIntervals.Take()) << '\n';
        lastSubmission=now;
    }

    void clearPair() {
        previousOutput.Reset();
        intermediate.Reset();
        cadence={};
        submissionIntervals={};
        lastSubmission=refreshAfter={};
        s.activeMultiplier=1;
    }

#ifdef LENS_STUDIO_PROBES
#include "offline_worker.hpp"
#endif

    explicit Worker(Studio& owner, Picture previous, std::string name) : host(owner) {
        cache = host.root_ / "local" / "cache";
        fs::create_directories(cache);
        log.open(cache / std::format("studio-{}-{}.log", GetCurrentProcessId(), GetTickCount64()));
        modelLog.open(cache / std::format("neural-{}-{}.log", GetCurrentProcessId(), GetTickCount64()));
        log << std::unitbuf << gpu.info() << '\n';
#ifdef LENS_DLSSG
        if (host.fgPath_==FgPath::textures && nativeFailure.empty()) {
            try { textures=std::make_unique<TextureFg>(gpu,plugins,cache/"fg",community.generatedLimit); }
            catch(const std::exception& e) { failNative(e); }
        }
        communityLoaded=NativeFg::communityLoaded();
        if (textures) log<<"dlssg.path=ngx-textures max="<<maximum()<<" runtime_extra_max="
                         <<textures->reportedExtraLimit()<<'\n';
        log<<"dlssg.sm86_backend="<<communityLoaded<<'\n';
        if (native) log<<"dlssg.max="<<native->maximum()<<" runtime_extra_max="<<native->reportedExtraLimit()
                       <<" dynamic="<<native->dynamic()
                       <<" min="<<native->minimumDimension()<<'\n';
        else if (!textures) log<<"dlssg.unavailable "<<nativeFailure<<'\n';
#endif
#ifdef LENS_STUDIO_PROBES
        if (previous) load(*previous,std::move(name));
        else load(makeScene(512,512,2),"Canal");
#else
        (void)previous;
        (void)name;
#endif
    }

    void publish() {
#ifdef LENS_DLSSG
        s.nativeReady=true;
        s.nativeIssue=issue;
        s.nativeCommunity=communityLoaded;
        s.nativeActive=nativeMode;
        s.nativeTextures=bool(textures);
        s.nativeAdaptive=nativeMode>1 && stage && config.nativeAdaptive;
        s.nativeParallel=nativeMode>1 && stage && config.nativeParallel;
        s.nativeReportedExtraLimit=textures ? textures->reportedExtraLimit() : native ? native->reportedExtraLimit() : 0;
        s.nativeDynamic=native && native->dynamic();
        s.nativeMax=nativeFailure.empty() ? maximum() : 1;
        s.nativeMinSize=minimumDimension();
        s.nativeError=nativeFailure;
#endif
        std::scoped_lock lock(host.mutex_);
        host.state_ = s;
    }

    void ensure(unsigned w, unsigned h, unsigned capacityW=0, unsigned capacityH=0) {
        if (neural) stopNeural(true);
        if (!nr) {
            s.busy = true;
            s.message = "Initialisation du modèle…";
            publish();
            try { file = std::make_unique<ModelFile>(host.model_); }
            catch (const std::exception& e) {
                throw std::runtime_error(std::string("Vérifier local/model/nvngx_dlssnr.dll. ") + e.what());
            }
            log << file->info() << '\n';
            nr = std::make_unique<Engine>(gpu,mixer,*file,cache,modelLog);
            s.busy = false;
        }
        if (capacityW) nr->resizeWithin(w,h,capacityW,capacityH);
        else nr->resize(w,h);
    }

    Picture pixels(ID3D12Resource* t) {
        const auto d = t->GetDesc();
        return std::make_shared<Image>(Image{unsigned(d.Width),d.Height,gpu.read(t)});
    }

#ifdef LENS_DLSSG
    // Only the capture worker publishes results. A queued frame is not a
    // presentation, and its own acquisition stamp follows it until Present.
    void collectOutput(Clock::time_point nextAcquired={},Clock::time_point nextReady={}) {
        if (!stage || !stage->pending()) return;
        auto& pending=pendingOutput;
        auto& sample=pending.sample;
        auto r=stage->take();
        available=std::move(r.spare);
        const auto ms=[](auto d){return std::chrono::duration<double,std::milli>(d).count();};
        s.generated+=r.generated;
        // Keep the cadence log on the producer, using the original Present
        // completion times even if we only collect this group a frame later.
        for (unsigned i=0;i<r.generated;++i) submitted(true,r.intermediateEnds[i]);
        if (r.presented) submitted(true,r.ended);
        s.nativePresented+=r.generated+unsigned(r.presented);
        sample.copyMs=r.copyMs;
        sample.generated=int(r.generated);
        sample.cancelledGenerated=int(r.factor-1-r.generated);
        s.cancelledGenerated+=sample.cancelledGenerated;
        sample.synthesisMs+=r.gpuMs;
        sample.fenceMs+=r.waitMs;
        sample.submissions+=r.submissions;
        sample.presented=r.presented;
        sample.tick=r.tick;
        sample.presentQpc=r.qpc;
        sample.completedMs=ms((r.presented ? r.ended : Clock::now()).time_since_epoch());
        if (!r.presented) {
            sample.interrupted=true;
            s.activeMultiplier=1;
            s.nativeLast=0;
            if (r.failure) ++s.nativeInvalid;
            else if (!r.cancelled) {
                ++s.nativeInvalid;
                s.presentRejected=true;
                retryPresentAt=Clock::now()+50ms;
                resetLive=true;
            }
        } else {
            sample.afterAcquireMs=ms(r.flip-pending.acquired);
            sample.frameMs=ms(r.ended-pending.start);
            sample.flipMs=ms(r.ended-r.flip);
            sample.age=sample.acquireMs+sample.afterAcquireMs;
            s.nativeLast=1+r.generated;
            s.activeMultiplier=int(s.nativeLast);
            s.nativeExact+=(s.nativeLast==nativeMode);
            ++s.nativeFrames;
            s.presentRejected=false;
            s.firstFrame=true;
            s.postAcquireMs=sample.afterAcquireMs;
            s.age=sample.age;
#ifdef LENS_STUDIO_PROBES
            s.nativeCompletedFrame=sample.frame;
            if (r.gameFocus) ++s.nativePeerFrames;
            sample.nativeFactor=r.factor;
            sample.nativeOnWorker=r.onWorker;
            sample.nativeMidId=r.midId;
            sample.nativeRealId=r.realId;
            sample.nativeRefreshStart=r.refreshStart;
            sample.nativeRefreshBeforeMid=r.refreshBeforeMid;
            sample.nativeRefreshBeforeReal=r.refreshBeforeReal;
            sample.nativeObservedStart=r.observedStart;
            sample.nativeObservedBeforeMid=r.observedBeforeMid;
            sample.nativeObservedBeforeReal=r.observedBeforeReal;
            sample.fgMinDifference=r.difference;
            if (r.generated) {
                sample.nativeFirstMs=ms(r.firstIntermediate-pending.acquired);
                sample.nativeGapMs=ms(r.flip-r.lastIntermediate);
            }
            if (nextAcquired!=Clock::time_point{})
                sample.nativeOverlapMs=std::max(0.,ms(std::min(r.ended,nextReady)-std::max(r.started,nextAcquired)));
#else
            (void)nextAcquired; (void)nextReady;
#endif
        }
        costs.complete(s,adaptive,sample,r.gpuMs,pending.scaleInterval,pending.resetStats);
        record(sample,pending.changed);
        if (r.failure) std::rethrow_exception(r.failure);
    }

    void pauseNative() noexcept {
        if (stage && stage->pending()) {
            stage->cancel();
            try { collectOutput(); }
            catch(const std::exception& e) { failNative(e); log<<"dlssg.drain "<<e.what()<<'\n'; }
        }
        if (nativeMode>1) {
            try {
                // A fence before Present only covers our own copy. Drain the
                // presenting queue again before releasing SL's input textures.
                auto& queue=stage ? stage->gpu : gpu;
                if (queue.retired()) {
                    queue.begin();
                    queue.finish();
                }
                if (native) native->disable();
            }
            catch(const std::exception& e) {
                failNative(e);
                log<<"dlssg.off "<<nativeFailure<<'\n';
                output.reset();
                resetLive=true;
            }
            nativeMode=1;
        }
        s.nativeLast=0;
        nativeDue={};
    }
    void releaseGeneration() {
        if (textures) {
            try { textures->clear(); }
            catch(const NativeFg::Error& e) {
                failNative(e);
                log<<"dlssg.close "<<e.what()<<'\n';
            }
        }
        available={};
        nativeDepth.clear();
    }
#endif
    void endLive() {
#ifdef LENS_DLSSG
        pauseNative();
        releaseGeneration();
        if (s.nativeFrames) log<<"dlssg.frames="<<s.nativeFrames<<" reported="<<s.nativePresented<<'\n';
#endif
        if (s.live) log << "live end frames=" << s.frames << '\n';
        stopNeural();
        if (nr) nr->setDepth(nullptr);
        depth.clear();
        grab.reset();
        motion.clear();
        stabilizer.clear();
#ifdef LENS_OPTICAL
        optical.clear();
#endif
        costs.clear();
        failures = 0;
        retryAfter = nextLoop = {};
        single = false;
        output.reset();
#ifdef LENS_DLSSG
        stage.reset();
#endif
        display = nullptr;
        targetWindow = nullptr;
        generation = 0;
        monitor.Reset();
        neuralInput.Reset();
        reprojected.Reset();
        clearPair();
        reference.Reset();
        cachedPass = 0;
        resetLive = true;
        forgetInput(true);
        badgeUntil = {};
        previewPending = false;
#ifdef LENS_STUDIO_PROBES
        {
            std::scoped_lock lock(host.mutex_);
            host.sample_={};
            host.probe_.reset();
        }
#endif
        if (s.live) {
#ifdef LENS_STUDIO_PROBES
            rewind();
#else
            s = Status{};
#endif
        }
    }

    // Hold the GPU input in place. The frame pool can still drain while
    // presentation, NR settings and the floating window remain interactive.
    void freeze() {
        if (!s.live || !grab || !grab->texture() || !lastContent || !s.firstFrame) return;
        s.frozen = !s.frozen;
        resetRates();
        redraw = true;
        if (!s.frozen || s.decoupled) resetLive = true;
    }

    bool interrupted() { return interrupted(port,config); }
    bool interrupted(const Viewport& expected,const Settings& options) {
        std::scoped_lock lock(host.mutex_);
        const auto& pending = host.settings_;
        const auto& view = host.viewport_;
        return host.quit_ || view.dragging || view.window != expected.window || view.display != expected.display
            || view.target != expected.target || view.paused || view.generation != expected.generation
            || (expected.target && view.preferDirect!=expected.preferDirect)
            || (!expected.target && !EqualRect(&view.rect,&expected.rect)) || liveChanged(pending,options)
            // Native groups own a snapshot of their budget. A slider edit
            // applies to the next group, even during an intermediate flip.
#ifdef LENS_DLSSG
            || (options.nativeMultiplier<=1 && pending.generationBudgetMs!=options.generationBudgetMs)
#else
            || pending.generationBudgetMs!=options.generationBudgetMs
#endif
            || std::any_of(host.requests_.begin(),host.requests_.end(),[](const Request& r) {
                return r.task == Task::ResetLive || r.task == Task::CloseLive || r.task == Task::Freeze || r.task == Task::Live;
            });
    }

    void syncDropped() {
        const auto count=grab->dropped();
        s.dropped+=count-discarded;
        discarded=count;
    }

#ifdef LENS_DLSSG
    // Each index is a separate NGX evaluation. Never present uninitialized
    // history, and never let a slow producer build a backlog of overdue flips.
    bool presentTextures(ID3D12Resource* target,ID3D12Resource* vectors,ID3D12Resource* map,
                         int& generated,double& synthesisMs) {
        const auto start=Clock::now();
        if (start>=refreshAfter) {
            displayHz=refreshHz(port.window);
            refreshAfter=start+2s;
        }
        const auto spacing=std::chrono::ceil<Clock::duration>(std::chrono::duration<double>(1./displayHz));
        const auto waitSlot=[&] {
            // Anchor to the refresh grid, not the completion time of each
            // flip. Bound any catch-up to a quarter of a refresh period.
            nativeDue=std::max(nativeDue+spacing,lastSubmission+spacing*3/4);
            const auto deadline=nativeDue;
            while (Clock::now()<deadline) {
                if (interrupted()) return false;
                slotTimer.waitUntil(std::min(deadline,Clock::now()+4ms));
            }
            return !interrupted();
        };
        const bool seed=!s.nativeLast;
        if (seed || nativeDue==Clock::time_point{}) nativeDue=start;
        const double before=gpu.elapsedMs();
        for (unsigned index=1;index<nativeMode;++index) {
            if (interrupted()) return false;
            auto* frame=textures->interpolate(target,vectors,map,nativeMode,index,seed,
                                              nullptr,nullptr,config.regions());
            if (seed) continue;
            auto* copy=gpu.begin();
#ifdef LENS_STUDIO_PROBES
            if (port.testFgPixels) fgPixels.record(gpu,copy,frame,index);
#endif
            output->copy(copy,frame);
            if (!waitSlot()) return false;
            if (!output->flip()) {
                ++s.nativeInvalid;
                return false;
            }
            submitted(true);
            ++generated;
            ++s.generated;
            ++s.nativePresented;
        }
        synthesisMs+=gpu.elapsedMs()-before;
        return seed || waitSlot();
    }
#endif

    // Both endpoints have finished rendering. Pace the intermediate frames
    // here on the worker, never on the panel thread or the game's thread.
    bool presentBetween(ID3D12Resource* target,ID3D12Resource* vectors,Cadence::Plan plan,
                        int& generated,double& synthesisMs,Clock::time_point limit) {
        resizeTexture(gpu,intermediate,s.presentedWidth,s.presentedHeight,rgba);
        const auto start=Clock::now();
        const auto spacing=std::chrono::ceil<Clock::duration>(
            std::chrono::duration<double,std::milli>(plan.spacingMs));
        const auto before=gpu.elapsedMs();
        const bool preempt=s.decoupled || config.generationBudgetMs>0;
        const auto yield=[&] {
            return Clock::now()>=limit || (preempt && grab->framePending());
        };
        auto waitSlot=[&](Clock::time_point deadline) {
            // Short interruptible waits only when latency control is enabled.
            while (Clock::now()<deadline) {
                if (yield() || interrupted()) return false;
                slotTimer.waitUntil(std::min({deadline,limit,Clock::now()+(preempt ? 2ms : 50ms)}));
            }
            return !yield();
        };
        bool complete=true;
        for (int i=1;i<plan.frames;i++) {
            if (interrupted()) return false;
            const auto deadline=start+spacing*(i-1);
            if (yield() || deadline+spacing>limit) { complete=false; break; }
            if (Clock::now()>=deadline+spacing) continue;
            synthesis.interpolate(previousOutput.Get(),target,vectors,intermediate.Get(),
                                  float(i)/float(plan.frames),config.regions());
            output->copy(gpu.begin(),intermediate.Get());
            if (!waitSlot(deadline)) { complete=false; break; }
            if (interrupted()) return false;
            if (Clock::now()>=deadline+spacing) continue;
            if (!output->flip()) { complete=false; break; }
            submitted(true);
            ++generated;
            ++s.generated;
        }
        synthesisMs+=gpu.elapsedMs()-before;
        if (complete && generated) waitSlot(start+spacing*(plan.frames-1));
        return !interrupted();
    }

    // Keep the published crop immutable for the whole chain. A long chain
    // can fill the WGC pool before we present. Retain the newest pending
    // frame and return superseded surfaces to the producer between passes.
    bool evaluateFrame(ID3D12Resource* raw, int passes, ID3D12Resource* vectors,
                       ID3D12GraphicsCommandList*& finalBatch) {
        double total = 0;
        const auto start = Clock::now();
        auto report = start + 50ms;
        auto refresh = start + 8ms;
        for (int i=0; i<passes; ++i) {
            if (interrupted()) {
                resetLive = true;
                s.passesDone = s.passesTarget = 0;
                publish();
                return false;
            }
            // A multipass frame starts like T2/T4, never with the tail of
            // the previous frame. Single-pass temporal mode stays continuous.
            const bool dedicated=config.optical && passes>1 && !config.liveLoop;
            // After a Half Rate reuse the motion field spans one capture,
            // whereas NR history spans two. Do not mix those time bases.
            const bool restart = i == 0 && (resetLive || s.reused || (passes > 1 && !config.liveLoop && !dedicated));
            const float beta = i ? config.feedback : (config.liveLoop ? config.liveBeta : 0.f);
            const bool useHistory=config.temporal || (config.optical && !i);
            // The very last pass can share its submission with compositing
            // and the back-buffer copy unless stabilization needs the result.
            const bool combine=i+1==passes && !config.stabilize;
            const bool keep=config.reference()==i+1;
            ID3D12GraphicsCommandList* list=nullptr;
            if (keep) resizeTexture(gpu,reference,s.width,s.height,colorFormat);
            total += nr->step(raw,config.model,beta,useHistory,restart,i ? nullptr : vectors,
                              dedicated && !i,dedicated && i==1,combine ? &finalBatch : keep ? &list : nullptr,
                              !i && config.estimatedDepth ? &depth : nullptr);
            ++s.inferences;
            if (i+1 == passes) break;
            // Copy only the selected pass before NR reuses the result. Append
            // it to that pass so comparison needs no extra queue submission.
            if (keep) {
                constexpr auto idle = D3D12_RESOURCE_STATE_COMMON;
                auto* result = nr->output();
                transition(list,result,idle,D3D12_RESOURCE_STATE_COPY_SOURCE);
                transition(list,reference.Get(),idle,D3D12_RESOURCE_STATE_COPY_DEST);
                list->CopyResource(reference.Get(),result);
                transition(list,result,D3D12_RESOURCE_STATE_COPY_SOURCE,idle);
                transition(list,reference.Get(),D3D12_RESOURCE_STATE_COPY_DEST,idle);
                total+=gpu.finish();
            }
            const auto now=Clock::now();
            if (now >= refresh) {
                try { grab->refreshPending(); }
                catch (const std::exception& e) {
                    s.passesDone = s.passesTarget = 0;
                    if (!recover(e)) throw;
                    return false;
                }
                syncDropped();
                refresh=now+8ms;
            }
            if (now >= report) {
                s.passesDone = i+1;
                s.passesTarget = passes;
                publish();
                report = now + 50ms;
            }
        }
        s.passesDone = s.passesTarget = 0;
        s.ms = total;
        return true;
    }

    void readPreview(unsigned w,unsigned h) {
        const float scale = std::min({1.f, 640.f / float(w), 420.f / float(h)});
        resizeTexture(gpu,monitor,std::max(1u,unsigned(w*scale)),std::max(1u,unsigned(h*scale)),rgba);
        auto* target=output->target(w,h);
        mixer.mix(target,target,monitor.Get(),0.f);
        s.image=pixels(monitor.Get());
        mini=Clock::now()+250ms;
        previewPending=false;
    }

    void record(FrameSample& sample,bool changedSeries) {
        std::scoped_lock lock(host.mutex_);
        auto& timeline=host.measurements_;
        if (changedSeries || (!timeline.empty() && sample.frozen!=timeline.back().frozen))
            ++host.series_;
        sample.series=host.series_;
        if (timeline.size()>=1024) timeline.pop_front();
        timeline.push_back(sample);
    }

    bool recover(const std::exception& e) {
        s.frozen=false;
        if (FAILED(gpu.device()->GetDeviceRemovedReason())) return false;
        // A destroyed HWND cannot be re-opened. Let the UI stop tracking
        // or reselect the underlay before tearing the session down, rather
        // than recycling the entire D3D11 bridge during window destruction.
        if (port.target && !IsWindow(port.target)) {
            if (s.firstFrame || lastContent || s.generation!=port.generation) forgetInput();
            retryAfter=Clock::now()+50ms;
            return true;
        }
        if (++failures>3) {
            if (!port.streaming || !port.display || port.full) return false;
            // In floating mode the UI pauses this crop after the startup
            // timeout, while keeping the independent native window open.
            failures=4;
        }
        log << "capture retry " << failures << " " << e.what() << '\n';
        grab.reset();
        bridge.reset();
        resetLive=true;
        forgetInput();
        retryAfter=Clock::now()+250ms*failures;
        return true;
    }

#ifdef LENS_STUDIO_PROBES
#include "worker_checks.hpp"
#endif

    // Display the latest capture even while a long NR chain is running.
    // Never use an adjacent-frame field to move an older correction.
    ID3D12Resource* detachedResult(ID3D12Resource* raw,uint64_t serial,int64_t stamp,
                                  const MotionResult& adjacent,bool update,bool& cut,double& synthesisMs) {
        s.corrected=s.reused=false;
        s.correctionAgeMs=0;
        ID3D12Resource* result=nullptr;
        if (anchor.serial && anchor.serial==serial && anchor.stamp==stamp) {
            result=anchor.result.Get();
        } else if (anchor.serial) {
            const double age=double(stamp-anchor.stamp)/10000.;
            if (age>0 && age<=150) {
                const auto pair=anchorMotion.analyze(anchor.raw.Get(),raw,s.width,s.height,
                                                     config.optical,config.opticalQuality);
                s.motionMs+=pair.ms;
                if (pair.cut) {
                    if (!cut) ++s.cuts;
                    cut=true;
                } else if (pair.vectors) {
                    s.hasVectors=true;
                    resizeTexture(gpu,reprojected,s.width,s.height,colorFormat);
                    const double before=gpu.elapsedMs();
                    synthesis.reuse(anchor.raw.Get(),anchor.result.Get(),raw,pair.vectors,reprojected.Get());
                    synthesisMs+=gpu.elapsedMs()-before;
                    s.reused=true;
                    s.correctionAgeMs=age;
                    result=reprojected.Get();
                }
            }
            if (!result) anchor.serial=0;
        }
        if (!result) {
            stabilizer.clear();
            return raw;
        }
        s.corrected=true;
        if (!config.stabilize) return result;
        if (update || !stabilizer.output()) {
            const auto before=gpu.elapsedMs();
            stabilizer.resolve(raw,result,adjacent.vectors,config.stability);
            s.stabilityMs=gpu.elapsedMs()-before;
            s.stabilized=adjacent.vectors && config.stability>0;
        }
        return stabilizer.output();
    }

#ifdef LENS_DLSSG
    bool hasPresentationFocus() const {
        // NGX returns textures to us. The game keeps the real foreground
        // window and input. Visibility and capture policy still apply.
        if (textures) return true;
        const auto foreground=GetForegroundWindow();
#ifdef LENS_STUDIO_PROBES
        if (port.full && port.testFocusPeer && foreground==port.testFocusPeer) return true;
#endif
        return foreground && foreground==port.window;
    }
#endif

    void capture() {
#ifdef LENS_DLSSG
        if (!port.window || port.dragging || port.paused || !hasPresentationFocus())
            pauseNative();
#endif
        if (!port.window || port.dragging) { resetLive = true; return; }
        if (port.paused) {
            if (!s.paused) {
                grab.reset();
                resetLive=true;
                s.paused=true;
                s.frozen=false;
                s.directGpu=false;
                clearPair();
                forgetInput(false,port.streaming && port.display ? "En attente d’une fenêtre" : "Suivi en pause");
                log << "window capture paused\n";
            }
            return;
        }
        // A shared overlay is visible to screen recorders. Never capture the
        // monitor (or ourselves) on this path, even during a source change.
        if (port.streaming) {
            DWORD pid=0;
            if (!port.target || !GetWindowThreadProcessId(port.target,&pid) || pid==GetCurrentProcessId())
                return;
        }
        if ((!port.target && !port.display) || Clock::now()<retryAfter) return;
        const bool changedInput=port.target && port.preferDirect!=preferDirect;
        if (!grab || display != port.display || targetWindow != port.target || generation != port.generation || changedInput) {
            const bool cropWindow=port.streaming && port.display;
            // A new crop on the same window can reuse its last GPU frame,
            // even if the application has stopped repainting (e.g. a photo).
            if (!cropWindow || !grab || display!=port.display || targetWindow!=port.target || changedInput) {
                grab.reset();
                preferDirect=port.preferDirect;
                try {
                    if (port.target) grab = std::make_unique<Capture>(bridge,port.target,cropWindow,preferDirect);
                    else grab = std::make_unique<Capture>(bridge,port.display);
                } catch (const std::exception& e) {
                    if (!recover(e)) throw;
                    return;
                }
            }
            display = port.display;
            targetWindow = port.target;
            generation = port.generation;
            s.paused = false;
            s.frozen = false;
            s.directGpu=grab->directGpu();
            discarded = grab->dropped();
            last = {};
            resetLive = true;
            forgetInput();
            log << (targetWindow ? "window" : "monitor") << " capture " << port.rect.right-port.rect.left
                << 'x' << port.rect.bottom-port.rect.top << " generation=" << generation
                << " input=" << (s.directGpu ? "shared-gpu" : "windows") << '\n';
        }
        const RECT box = port.rect;
        const auto w = unsigned(box.right - box.left), h = unsigned(box.bottom - box.top);
        if (!w || !h) return;
        const bool changed = !EqualRect(&box, &last);
        if (changed) s.frozen = false;
        // A presentation change must not step a held loop. Retain the last
        // reference until the next evaluation, even when temporarily hidden.
        const auto capacity=workingSize(w,h,config.scale);
        const bool blocked=config.effect && capacity.blocked();
        const bool effect=config.effect && !blocked;
        if (effect && config.reference() && config.reference()!=cachedPass) resetLive=true;
        const int passes = effect ? std::clamp(config.livePasses,1,maxLivePasses) : 0;
        const bool countChanged = passes != s.livePasses;
        const bool resized = w!=s.presentedWidth || h!=s.presentedHeight;
        if ((changed && !port.target) || resized || countChanged || liveChanged(config,used)) resetLive = true;
        if (badgeUntil != Clock::time_point{} && (Clock::now() >= badgeUntil || port.preview || !passes)) {
            badgeUntil = {};
            redraw = true;
        }
        const bool loop = config.liveLoop && passes;
        if (effect && !loop && !s.frozen && !config.compareLive &&
            (config.mfg!=1 || config.halfRate || config.decoupled))
            synthesis.prepare();
        if (!loop) single=false;
        // A temporary size fallback must not resume a user-paused loop.
        if (!config.liveLoop || !config.effect) s.loopPaused=false;
        const auto start=Clock::now();
#ifdef LENS_DLSSG
        const bool fixedPair=config.nativeParallel && !config.nativeAdaptive && config.nativeMultiplier==2;
        const bool lateCapture=stage && stage->pending() && !resetLive && !changed &&
            stage->waitCapture(*output,[this]{ return interrupted(); });
        const auto pollStart=Clock::now();
        (void)lateCapture;
#endif
        const bool advance=loop && (single || (!s.loopPaused && start>=nextLoop));
        // Keep both textures intact during pause. Continue draining the
        // WGC pool so a single step sees a new scene even after a long hold.
        const bool pollNow=!s.frozen && (!loop || advance || resetLive || changed);
        bool fresh=false;
        {
            DWORD affinity=0;
            if (!GetWindowDisplayAffinity(port.window,&affinity) ||
                affinity!=DWORD(port.streaming ? WDA_NONE : WDA_EXCLUDEFROMCAPTURE)) {
                // Never poll after exclusion ends. A queued freeze can still
                // consume the last valid crop before the session is closed.
                if (interrupted()) { resetLive=true; return; }
                throw std::runtime_error("Le mode de capture a changé. Capture arrêtée.");
            }
            try {
#ifdef LENS_STUDIO_PROBES
                if (host.interrupt_.exchange(false)) throw std::runtime_error("Simulated WGC interruption");
#endif
                if (pollNow) {
                    fresh = grab->poll(box);
                    // A gesture can end on exactly the previous crop. An
                    // idle photo viewer need not submit a replacement frame.
                    if (!lastContent && grab->texture()) fresh=true;
                } else grab->refreshPending();
            }
            catch (const std::exception& e) {
                if (!recover(e)) throw;
                return;
            }
            syncDropped();
            const bool switched=s.directGpu!=grab->directGpu();
            if (switched) {
                s.frozen=false;
                s.directGpu=grab->directGpu();
                resetLive=true;
                forgetInput();
                log << "input=" << (s.directGpu ? "shared-gpu" : "windows") << '\n';
            }
        }
        // A still source need not emit a second frame when its NR result arrives.
        const bool completion=neural && s.decoupled && neural->ready() &&
            start-lastSourceAt>=(config.mfg==1 ? 40ms : 150ms);
        // A still source need not publish again. Redraw its retained result
        // through the normal path without advancing NR or sleeping the worker.
        if (!fresh && !resetLive && !changed && lastContent &&
            retryPresentAt!=Clock::time_point{} && start>=retryPresentAt) redraw=true;
        if (!fresh && (!lastContent || changed || !(redraw || resetLive || advance || completion))) {
#ifdef LENS_DLSSG
            if (stage && stage->ready()) {
                collectOutput();
                publish();
            }
#endif
            if (!s.presentRejected && previewPending && port.preview && !changed && !resetLive &&
                Clock::now()>=mini && output && s.firstFrame) {
                readPreview(w,h);
                publish();
            }
            if (start-stats>=1s && (s.fps || sampled || s.presentedFps || sampledPresents)) {
                publishRates(start);
                publish();
            }
            return;
        }
        auto* raw = grab->texture();
        if (!raw || raw->GetDesc().Width != w || raw->GetDesc().Height != h) return;
        failures=0;
        const int64_t stamp = grab->time100ns();
        const auto content=grab->contentSerial();
        const bool distinct = !lastContent || stamp!=lastTime;
        const bool changedSeries=!lastContent || stamp<lastTime || resized || countChanged ||
            liveChanged(config,used) || config.asyncGpu!=used.asyncGpu ||
            config.compareLive!=used.compareLive || config.gain!=used.gain ||
            config.generationBudgetMs!=used.generationBudgetMs ||
            config.protectHud!=used.protectHud || config.hud!=used.hud || config.hudCount!=used.hudCount;
        // WGC can replace the pixels of a frame without changing its time.
        // A translation alone leaves the serial intact. Neither adds to FPS.
        const bool newInput = distinct || content!=lastContent;
        const double acquired = ageMs(stamp);
        const auto acquiredAt=Clock::now();
        if (newInput) lastSourceAt=acquiredAt;
        if (lastContent && stamp<lastTime) resetLive=true;
        const auto gpuStart=gpu.elapsedMs();
        const auto waitsAtStart=gpu.waitMs();
        const auto listsAtStart=gpu.submissions();
        const bool autoScale=config.autoScale && effect && !loop;
        const bool moving=effect && !loop && !s.frozen && !config.compareLive;
        const bool detached=moving && config.decoupled;
        const bool half=moving && config.halfRate && !detached;
#ifdef LENS_DLSSG
        const bool selected=config.nativeMultiplier>1;
        const bool eligible=selected && moving && config.nativeMultiplier<=maximum()
            && minimumDimension()<=std::min(w,h) && hasPresentationFocus();
        if (!eligible || resized || resetLive || config.nativeMultiplier!=nativeMode) pauseNative();
        if (textures && (!selected || !nativeFailure.empty()) && textures->configured()) releaseGeneration();
        const bool wantNative=eligible && nativeFailure.empty();
        const bool useStage=wantNative && textures && (config.nativeParallel || config.nativeAdaptive);
        if (useStage!=bool(stage)) {
            pauseNative();
            output.reset();
            available={};
            if (useStage) stage=std::make_unique<NativeOutput>(gpu);
            else stage.reset();
        }
        ID3D12Resource* fgMap=nullptr;
#else
        constexpr bool selected=false, wantNative=false;
#endif
        const bool interpolate=moving && !selected && config.mfg!=1;
        const bool needFlow=half || interpolate || wantNative;
        if (!half || resetLive) neuralInput.Reset();
        const double intervalMs=double(stamp-lastTime)/10000.;
        const auto missed=s.dropped>=droppedAtCapture ? s.dropped-droppedAtCapture : 0;
        if (distinct) droppedAtCapture=s.dropped;
        if (resetLive) adaptive.reset(config.scale, config.targetFps);
        // Do not resize a frozen image or a presentation-only redraw.
        if (!autoScale) s.effectiveScale=effect ? config.scale : 1.f;
        else if (resetLive || distinct) {
            const float scale=safeAutoScale(w,h,adaptive.scale(),config.scale);
            if (s.effectiveScale!=scale) {
                resetLive=true;
                log << "auto scale=" << scale << " target=" << config.targetFps << '\n';
            }
            s.effectiveScale=scale;
        }
        s.scaleLimited=autoScale && (adaptive.limited() || s.effectiveScale>adaptive.scale());
        // A long gap invalidates motion history, not the scale controller.
        // With many passes the worker can take over 500 ms on every capture.
        const bool setup=resetLive;
        const bool repeatedStamp=lastContent && newInput && !loop && !distinct;
        if (repeatedStamp || (lastContent && distinct && !loop && intervalMs>500)) resetLive=true;
        last = box;
        if (!effect || !config.stabilize) stabilizer.clear();
#ifdef LENS_OPTICAL
        if (!effect || !config.optical) optical.clear();
#endif
        if (blocked && !s.sizeBlocked)
            log << "nr.bypass 64x64 source=" << w << 'x' << h << " scale=" << config.scale << '\n';
        s.sizeBlocked=blocked;
        if (setup)
            log << "options optical=" << config.optical << " quality=" << config.opticalQuality
                << " stabilization=" << config.stabilize << " strength=" << config.stability
                << " hud=" << config.regions().size() << '\n';
        used = config;
        ID3D12Resource* result = raw;
        ID3D12GraphicsCommandList* finalBatch = nullptr;
        s.width = w;
        s.height = h;
        bool cut=false;
        bool evaluated=false;
        MotionResult analysis;
        bool batchMotion=false;
        double synthesisMs=0;
        const auto beforeDepth=gpu.preparationMs();
        s.motionMs=s.stabilityMs=0;
        s.hasVectors=s.stabilized=false;
        s.optical=config.optical && effect;
        // Equal-stamp WGC replacements reset consecutive history, but must
        // not perpetually cancel longer jobs. detachedResult rejects a
        // different serial at the same timestamp and tests older pairs.
        if (!detached || setup || (resetLive && !repeatedStamp)) invalidateAnchor();
        if (!config.decoupled && neural) stopNeural(true);
        const bool hadCorrection=s.corrected;
        bool snapshot=false;
        s.decoupled=detached;
        if (effect) {
            const auto size=workingSize(w,h,s.effectiveScale);
            s.width = size.width;
            s.height = size.height;
            if (detached && !neural) {
                // NGX is device-scoped. Never open a second model session.
                depth.clear();
                neural=std::make_unique<NeuralStream>(gpu,host.model_,cache,modelLog,file,nr);
            }
            if (newInput || resetLive || advance) {
                if (!detached) ensure(s.width,s.height,capacity.width,capacity.height);
                cachedPass=0;
                if (!config.reference()) reference.Reset();
#ifdef LENS_DLSSG
                // A spatial pass consumes neither motion nor the cut decision.
                // Keep the original fence if any upstream operation needs them.
                batchMotion=useStage && (config.nativeAdaptive || fixedPair) &&
                    distinct && !resetLive &&
                    !half && !detached && !config.temporal && !config.motion &&
                    !config.optical && !config.stabilize &&
                    std::min(s.width,s.height)>=minimumDimension() &&
                    motion.canAppend(raw,s.width,s.height);
#endif
                if (!batchMotion && (detached || loop || (passes==1 && config.temporal) || config.stabilize ||
                    config.optical || needFlow) && (newInput || resetLive)) {
                    if (config.optical && (!detached || config.stabilize || needFlow)) {
#ifdef LENS_OPTICAL
                        analysis=optical.analyze(raw,s.width,s.height,resetLive,
                                                 config.stabilize && config.stability>0,config.opticalQuality);
#else
                        throw std::runtime_error("Optical Flow indisponible dans cette compilation. Désactiver l’option.");
#endif
                    } else {
                        analysis=motion.analyze(raw,s.width,s.height,resetLive,
                                                config.stabilize || needFlow || (!detached && config.motion && config.temporal));
                    }
                    if (analysis.cut) {
                        cut=resetLive=true;
                        if (detached) {
                            neural->invalidate();
                            anchor.serial=0;
                        }
                        ++s.cuts;
                    }
                    s.motionMs=analysis.ms;
                    s.hasVectors=analysis.vectors!=nullptr;
                }
            }
#ifdef LENS_DLSSG
            // Optical flow and depth are estimates from the current capture.
            // Never reuse another queue's map or a previous source's motion.
            if (wantNative && distinct && (analysis.vectors || batchMotion) && !cut && !resetLive &&
                std::min(s.width,s.height)>=minimumDimension()) {
                // The consumer borrows the NGX feature until its final fence.
                // A scale change must drain it before reconfiguring textures.
                if (textures && !textures->matches(w,h,s.width,s.height)) {
                    if (stage) pauseNative();
                    textures->configure(w,h,s.width,s.height);
                }
                fgMap=nativeDepth.prepare(raw,s.width,s.height);
            } else pauseNative();
#endif
            if (detached) {
                evaluated=neural->take(anchor,spare);
                s.ms=evaluated ? anchor.nrMs : 0.;
                if (evaluated) s.inferences+=passes;
                result=detachedResult(raw,content,stamp,analysis,newInput || evaluated,cut,synthesisMs);
#ifdef LENS_DLSSG
                if (fgMap && (cut || hadCorrection!=s.corrected)) {
                    fgMap=nullptr;
                    pauseNative();
                }
#endif
                snapshot=neural->idle() && (!anchor.serial || anchor.serial!=content || anchor.stamp!=stamp);
                s.iterations=0;
            } else if (newInput || resetLive || advance) {
                const bool reuse=half && !resetLive && distinct && intervalMs<=150 && !s.reused &&
                                 neuralInput && analysis.vectors;
                if (reuse) {
                    resizeTexture(gpu,reprojected,s.width,s.height,colorFormat);
                    const double before=gpu.elapsedMs();
                    synthesis.reuse(neuralInput.Get(),nr->output(),raw,analysis.vectors,reprojected.Get());
                    synthesisMs=gpu.elapsedMs()-before;
                    s.ms=0;
                } else {
                    if (config.estimatedDepth) {
                        nr->setDepth(depth.prepare(raw,s.width,s.height));
                    } else {
                        nr->setDepth(nullptr);
                        depth.clear();
                    }
                    if (!evaluateFrame(raw,passes,config.optical || config.motion ? analysis.vectors : nullptr,
                                       finalBatch)) return;
                    evaluated=true;
                    cachedPass=config.reference();
                    if (!half) reprojected.Reset();
                }
                s.reused=reuse;
                if (config.stabilize) {
                    const auto before=gpu.elapsedMs();
                    stabilizer.resolve(raw,reuse ? reprojected.Get() : nr->output(),analysis.vectors,config.stability);
                    s.stabilityMs=gpu.elapsedMs()-before;
                    s.stabilized=s.hasVectors && config.stability>0;
                }
                if (loop) {
                    if (resetLive) s.iterations=0;
                    ++s.iterations;
                    single=false;
                    nextLoop=start+std::chrono::microseconds(1000000/std::clamp(config.hz,1,60));
                } else s.iterations=0;
            }
            if (!detached)
                result = config.stabilize ? stabilizer.output() : (s.reused ? reprojected.Get() : nr->output());
        } else {
            if (nr) nr->setDepth(nullptr);
            depth.clear();
            reference.Reset();
            reprojected.Reset();
            s.reused=false;
            cachedPass=0;
            s.ms = 0;
            s.iterations=0;
        }
        if (countChanged) {
            log << "live passes=" << passes << " scale=" << config.scale << " temporal=" << config.temporal << '\n';
            resetRates();
            if (passes && s.firstFrame && !port.preview) badgeUntil = Clock::now() + 1400ms;
        }
        if (interrupted()) {
            if (finalBatch) gpu.finish();
            resetLive=true;
            return;
        }
#ifdef LENS_DLSSG
        if (!output) output=std::make_unique<Presenter>(stage ? stage->gpu : gpu,port.window,native.get());
#else
        if (!output) output = std::make_unique<Presenter>(gpu, port.window);
#endif
        auto* target = output->target(w,h);
        auto* batch = finalBatch ? finalBatch : gpu.begin();
#ifdef LENS_DLSSG
        if (fgMap) {
            if (nativeMode==1) {
                if (native) native->enable(config.nativeMultiplier,autoScale);
                nativeMode=config.nativeMultiplier;
#ifdef LENS_STUDIO_PROBES
                ++s.nativeStarts;
#endif
            }
            if (native) native->begin();
            if (batchMotion) analysis.vectors=motion.append(batch,raw);
            nativeDepth.record(batch,raw,fgMap);
        }
#endif
        mixer.recordShow(batch,raw,result,target,effect && (!detached || s.corrected) ? config.gain : 0.f,
                         effect && config.compareLive ? config.split : 0.f,
                         badgeUntil > Clock::now() ? unsigned(passes) : 0u,config.regions(),
                         effect && config.compareLive ? config.comparison : Comparison{},
                         effect && config.reference() ? reference.Get() : nullptr);
        if (half && evaluated) remember(gpu,batch,neuralInput,raw);
#ifdef LENS_DLSSG
        if (fgMap && native) native->tag(batch,target,analysis.vectors,fgMap,!s.nativeLast);
#endif
        if (snapshot) remember(gpu,batch,spare.raw,raw);
        const auto video=host.measureClip_.load();
        if (video) {
            POINT offset{};
            if (!port.target) {
                if (!ClientToScreen(video,&offset)) throw std::runtime_error("Video marker lost");
                offset.x-=box.left;
                offset.y-=box.top;
            }
            if (offset.x<0 || offset.y<0) throw std::runtime_error("Video marker outside lens");
            clip.record(gpu,batch,raw,UINT(offset.x),UINT(offset.y)+host.markerY_.load());
        }
        const auto beforeCopy=Clock::now();
        if (resetLive || redraw || !interpolate || cut || (detached && (!newInput || hadCorrection!=s.corrected))) {
            if (previousOutput || intermediate) clearPair();
        }
        Cadence::Plan plan;
        const auto budget=std::chrono::milliseconds(std::clamp(config.generationBudgetMs,0,100));
        const auto limit=budget.count() ? acquiredAt+budget : Clock::time_point::max();
        if (interpolate && previousOutput && analysis.vectors && distinct) {
            if (beforeCopy>=refreshAfter) {
                displayHz=refreshHz(port.window);
                refreshAfter=beforeCopy+2s;
            }
            const double elapsed=std::chrono::duration<double,std::milli>(beforeCopy-acquiredAt).count();
            const double gpuEstimate=finalBatch ? s.gpuMs : gpu.elapsedMs()-gpuStart;
            plan=cadence.next(config.mfg,double(stamp)/10000.,intervalMs,displayHz,double(missed),
                              budget.count() ? std::max(elapsed,gpuEstimate)+.5 : gpuEstimate,
                              double(budget.count()));
        }
#ifdef LENS_DLSSG
        const bool staged=fgMap && stage;
        if (staged) {
            // The producer may replace all three inputs on its next iteration.
            // Copy them once in the render list, then transfer ownership.
            remember(gpu,batch,available.color,target);
            remember(gpu,batch,available.vectors,analysis.vectors);
            remember(gpu,batch,available.depth,fgMap);
        }
        if (fgMap && textures && !staged) plan.frames=int(nativeMode);
        const bool seedTextures=fgMap && textures && !s.nativeLast;
#else
        constexpr bool seedTextures=false,staged=false;
#endif
        int generated=0;
        double timed=0;
        // A command can arrive after an accepted intermediate. Keep the work
        // with the original pair even if the next iteration starts a new series.
        // Do not advance the capture, manufacture a Present, or reuse its QPC.
        auto abandonPair=[&] {
            FrameSample event{};
            event.interrupted=true;
            event.frame=s.frames;
            event.completedMs=std::chrono::duration<double,std::milli>(Clock::now().time_since_epoch()).count();
            event.directGpu=s.directGpu;
            event.sourceWidth=w;
            event.sourceHeight=h;
            event.width=s.width;
            event.height=s.height;
            event.passes=passes;
            event.decoupled=detached;
            event.estimatedDepth=effect && config.estimatedDepth;
            event.evaluations=evaluated ? passes : 0;
            event.generated=generated;
            event.cancelledGenerated=seedTextures ? 0 : plan.frames-1-generated;
            event.submissions=gpu.submissions()-listsAtStart;
            event.lossDelta=distinct ? missed : 0;
            record(event,changedSeries);
            log<<"mfg.interrupted series="<<event.series<<" generated="<<generated
               <<" cancelled="<<event.cancelledGenerated<<" evaluations="<<event.evaluations<<'\n';
        };
        if (plan.frames>1) {
            timed=gpu.finish();
            if (snapshot) {
                neural->submit(spare,config,s.width,s.height,capacity.width,capacity.height,passes,content,stamp);
                snapshot=false;
            }
            bool current;
#ifdef LENS_DLSSG
            if (fgMap && textures) {
                try {
                    current=presentTextures(target,analysis.vectors,fgMap,generated,synthesisMs);
                } catch (...) {
                    ++s.nativeInvalid;
                    if (!seedTextures) s.cancelledGenerated+=plan.frames-1-generated;
                    abandonPair();
                    throw;
                }
                if (!current) pauseNative();
            } else
#endif
                current=presentBetween(target,analysis.vectors,plan,generated,synthesisMs,limit);
            if (!seedTextures) s.cancelledGenerated+=plan.frames-1-generated;
            if (!current) {
                abandonPair();
                resetLive=true;
                return;
            }
            batch=gpu.begin();
        }
#if defined(LENS_STUDIO_PROBES) && defined(LENS_DLSSG)
        const bool inspectPixels=fgMap && textures && !staged && port.testFgPixels;
        if (inspectPixels) fgPixels.record(gpu,batch,target,nativeMode);
#endif
        if (interpolate) remember(gpu,batch,previousOutput,target);
        if (finalBatch && setup) log << "nr.submit " << s.width << 'x' << s.height << std::endl;
        // A single outstanding batch. Only inspect CPU state or drain WGC
        // into its separate pending slot. Never poll into the current crop,
        // change targets or call Present before the fence has completed.
        const auto copyStart=Clock::now();
        const bool async=config.asyncGpu && !loop && !s.frozen && plan.frames==1 && !wantNative;
        double copyMs=0, overlapMs=0, bypassGpuMs=0, bypassWaitMs=0;
        uint64_t bypassLists=0;
        bool superseded=false;
        if (async) {
            std::exception_ptr captureFailure;
            {
                auto pending=output->submit(batch);
                if (!pending.ready()) {
                    const auto overlapStart=Clock::now();
                    superseded=interrupted();
                    if (!superseded && !s.directGpu) {
                        try { grab->refreshPending(); }
                        catch (const std::exception&) { captureFailure=std::current_exception(); }
                    }
                    overlapMs=std::chrono::duration<double,std::milli>(Clock::now()-overlapStart).count();
                }
                copyMs=pending.wait();
            }
            if (captureFailure) {
                try { std::rethrow_exception(captureFailure); }
                catch (const std::exception& e) {
                    if (!recover(e)) throw;
                    return;
                }
            }
        }
#ifdef LENS_DLSSG
        else if (stage) {
            copyMs=gpu.finish();
            // The first real frame and cuts bypass interpolation.
            if (!staged) {
                const auto before=stage->gpu.elapsedMs(),wait=stage->gpu.waitMs();
                const auto lists=stage->gpu.submissions();
                output->copy(stage->gpu.begin());
                bypassGpuMs=stage->gpu.elapsedMs()-before;
                bypassWaitMs=stage->gpu.waitMs()-wait;
                bypassLists=stage->gpu.submissions()-lists;
            }
        }
#endif
        else copyMs=output->copy(batch);
        if (finalBatch && setup) log << "nr.submit.complete" << std::endl;
        if (plan.frames==1) timed=copyMs;
        if (finalBatch) s.ms+=timed;
        if (superseded || ((finalBatch || async || detached || plan.frames>1) && interrupted())) {
            if (plan.frames>1) abandonPair();
#ifdef LENS_DLSSG
            if (fgMap) pauseNative();
#endif
            resetLive=true;
            return;
        }
        if (snapshot)
            neural->submit(spare,config,s.width,s.height,capacity.width,capacity.height,passes,content,stamp);
#ifdef LENS_DLSSG
        NativeOutput::Input handoff;
        if (staged) {
            const auto ready=Clock::now();
            if (batchMotion) {
                analysis=motion.resolve();
                s.hasVectors=analysis.vectors!=nullptr;
                if (analysis.cut) {
                    cut=true;
                    ++s.cuts;
                }
            }
            handoff.frame=std::move(available);
            collectOutput(acquiredAt,ready);
            if (interrupted()) { resetLive=true; pauseNative(); return; }
            if (ready>=refreshAfter) {
                displayHz=refreshHz(port.window);
                refreshAfter=ready+2s;
            }
            handoff.pollStart=pollStart;
            if (fixedPair && !s.directGpu)
                handoff.phaseMs=pairAdjustmentMs(1000./displayHz,intervalMs,acquired);
            handoff.acquired=acquiredAt;
            handoff.ready=ready;
            handoff.hz=displayHz;
            handoff.interval=intervalMs;
            handoff.missed=double(missed);
            handoff.change=analysis.score;
            handoff.activity=analysis.activity;
            handoff.ceiling=nativeMode;
            handoff.budget=config.generationBudgetMs;
            handoff.adaptive=config.nativeAdaptive;
            handoff.hud=config.hud;
            handoff.hudCount=unsigned(config.regions().size());
            // A late cut has no effect on the spatial NR pass. Invalidate the
            // output history before planning this pair and send the real only.
            handoff.reset=cut || !s.nativeLast;
#ifdef LENS_STUDIO_PROBES
            handoff.pixels=port.testFgPixels;
            handoff.peer=port.testFocusPeer;
#endif
        }
#endif
        if (!staged) s.age = s.frozen ? 0. : ageMs(stamp);
        const auto tick=GetTickCount64();
        LARGE_INTEGER qpc{};
        QueryPerformanceCounter(&qpc);
        const auto flipStart=Clock::now();
        if (!staged) s.postAcquireMs=s.frozen ? 0. : std::chrono::duration<double,std::milli>(flipStart-acquiredAt).count();
#ifdef LENS_DLSSG
        if (fgMap && native) native->beforePresent();
#endif
        const bool presented=!staged && output->flip();
#ifdef LENS_DLSSG
        if (fgMap && !staged) {
            const auto report=native ? native->afterPresent()
                : NativeFg::State{unsigned(generated)+unsigned(presented),0};
            if (report.status) throw NativeFg::Error(std::format("DLSS-G status 0x{:X}",report.status));
            s.nativeLast=presented ? report.presented : 0;
            // Keep per-input evidence. An average can hide a lower multiplier
            // or cancel out missing and oversized presentation counts.
            if (presented) {
                ++s.nativeFrames;
#ifdef LENS_STUDIO_PROBES
                s.nativeCompletedFrame=s.frames+1;
                if (port.testFocusPeer && GetForegroundWindow()==port.testFocusPeer) ++s.nativePeerFrames;
#endif
                // The texture path publishes each successful intermediate immediately.
                s.nativePresented+=native ? report.presented : 1u;
                s.nativeExact+=(report.presented==nativeMode);
            }
            s.nativeInvalid+=(!presented || !report.presented || report.presented>nativeMode);
        }
#endif
        const auto flipped=Clock::now();
        if (presented || newInput || setup || evaluated) presentRetries=0;
        retryPresentAt={};
        if (!presented && !staged) {
            if (!s.presentRejected)
                log<<std::format("present status=0x{:08X} generation={}\n",unsigned(output->lastStatus()),generation);
            if (presentRetries<3) {
                retryPresentAt=flipped+50ms*(1<<presentRetries);
                ++presentRetries;
            }
        }
        if (!staged) s.presentRejected=!presented;
        if (presented && !s.frozen) submitted(interpolate || wantNative);
        if (!presented && interpolate) clearPair();
        if (!staged) s.activeMultiplier=presented ? 1+generated : 1;
        const double renderMs=gpu.elapsedMs()-gpuStart+bypassGpuMs;
        const double scaleInterval=autoScale && distinct && !s.frozen && !setup && !cut &&
                                   (!detached || evaluated) ? intervalMs : 0.;
        const auto frameMs=std::chrono::duration<double,std::milli>(flipped-start).count();
        // Replacing pixels at the same instant invalidates motion, but keep
        // the rolling cost window and normal preview readback rate.
        const bool resetStats = setup || cut || (resetLive && !repeatedStamp);
        const bool updatePreview = resetStats || redraw || (detached && evaluated && !newInput);
        resetLive = redraw = false;
        lastTime=stamp;
        lastContent=content;
        s.firstFrame = s.firstFrame || presented;
        s.presentedWidth=w;
        s.presentedHeight=h;
        s.generation = generation;
        s.livePasses = passes;
        s.message = effect ? "Direct · DLSS 5" : "Direct · Témoin";
        ++s.frames;
        if (evaluated) ++sampledNeural;
        if (distinct) { ++sampled; ++s.distinct; }
        const auto now = Clock::now();
        if (now - stats >= 500ms || !s.ram || updatePreview) {
            if (now - stats >= 500ms) {
                publishRates(now);
            }
            s.vram = unsigned(gpu.memoryUsed() >> 20);
            s.ram = memoryMiB();
        }
        FrameSample sample{s.frames,s.dropped,tick,qpc.QuadPart,stamp,s.ms,s.motionMs,renderMs,s.age,
                frameMs,acquired,video ? clip.read() : -1,s.vram,s.ram,s.width,s.height,passes,cut,
                std::chrono::duration<double,std::milli>(beforeCopy-acquiredAt).count(),
                std::chrono::duration<double,std::milli>(flipped-flipStart).count(),s.directGpu,
                generated,evaluated ? passes : 0,s.reused,synthesisMs};
        const auto ms=[](auto duration){return std::chrono::duration<double,std::milli>(duration).count();};
        sample.completedMs=ms(flipped.time_since_epoch());
        sample.captureMs=ms(acquiredAt-start);
        sample.afterAcquireMs=ms(flipStart-acquiredAt);
        sample.copyMs=ms(flipStart-copyStart);
        sample.fenceMs=gpu.waitMs()-waitsAtStart+bypassWaitMs;
        sample.submissions=gpu.submissions()-listsAtStart+bypassLists;
        sample.overlapMs=overlapMs;
        sample.depthMs=detached ? (evaluated ? anchor.depthMs : 0.) : gpu.preparationMs()-beforeDepth;
        sample.decoupled=detached;
        sample.corrected=s.corrected;
        sample.correctionAgeMs=s.correctionAgeMs;
        sample.cancelledGenerated=seedTextures ? 0 : plan.frames-1-generated;
        sample.neuralQueueMs=detached && evaluated ? anchor.gpuMs : 0.;
        sample.stabilityMs=s.stabilityMs;
        sample.presented=presented;
        sample.fresh=distinct && !s.frozen;
        sample.frozen=s.frozen;
        sample.loop=loop;
        sample.lossDelta=distinct ? missed : 0;
        sample.asyncGpu=async;
        sample.estimatedDepth=config.estimatedDepth && effect;
        sample.sourceWidth=w;
        sample.sourceHeight=h;
#ifdef LENS_STUDIO_PROBES
        if (analysis.vectors && distinct && !cut) {
            sample.sourceChange=analysis.score;
            sample.sourceActivity=analysis.activity;
            sample.batchedMotion=batchMotion;
        }
#ifdef LENS_DLSSG
        if (fgMap && !staged) sample.nativeFactor=nativeMode;
        if (inspectPixels) sample.fgMinDifference=fgPixels.minimumDifference(nativeMode,!generated);
#endif
        checkProbe(raw,target);
#endif
        previewPending=port.preview && (presented || (staged && s.firstFrame));
        if (previewPending && (now >= mini || updatePreview)) {
            const auto before=Clock::now();
            readPreview(w,h);
            sample.previewMs=ms(Clock::now()-before);
        }
#ifdef LENS_DLSSG
        if (staged) {
#ifdef LENS_STUDIO_PROBES
            sample.nativeLateCapture=lateCapture;
#endif
            pendingOutput={sample,changedSeries,acquiredAt,start,scaleInterval,resetStats};
            stage->submit(*textures,*output,std::move(handoff),config.nativeParallel,
                [this,view=port,options=config]{ return interrupted(view,options); });
            if (!config.nativeParallel) collectOutput();
        } else
#endif
        {
            costs.complete(s,adaptive,sample,0.,scaleInterval,resetStats);
            record(sample,changedSeries);
        }
    }

    void command(const Request& r) {
        s.error.clear();
        if (r.task==Task::SaveLive) {
            s.savedAt=0;
            s.exportError.clear();
            if (!s.live || !s.firstFrame || s.presentRejected || !output || port.paused || port.dragging ||
                s.generation!=port.generation || !EqualRect(&port.rect,&last)) {
                s.exportError="Aucune capture disponible.";
                s.exportErrorAt=GetTickCount64();
                return;
            }
            auto image=pixels(output->target(s.presentedWidth,s.presentedHeight));
            try {
                savePng(*image,r.file);
                s.savedAt=GetTickCount64();
            } catch (const std::exception& e) {
                s.exportError=e.what(); // An export error must not hide a valid Live indicator.
                s.exportErrorAt=GetTickCount64();
            }
            return;
        }
        if (r.task==Task::PauseLive || r.task==Task::StepLive || r.task==Task::ResetLive) {
            if (s.live && config.liveLoop && !s.sizeBlocked) {
                if (r.task==Task::ResetLive) {
                    resetLive=true;
                    s.iterations=0;
                } else {
                    single=r.task==Task::StepLive;
                    s.loopPaused=single || !s.loopPaused;
                    nextLoop={};
                }
            }
            return;
        }
        if (s.live && r.task != Task::CloseLive && r.task != Task::Freeze &&
            r.task != Task::Refresh && r.task != Task::Live) return;
        switch (r.task) {
        case Task::SaveLive: case Task::Reinitialize: break;
        case Task::PauseLive: case Task::StepLive: case Task::ResetLive: break;
        case Task::Live:
            endLive();
#ifdef LENS_STUDIO_PROBES
            rewind();
#endif
            s = Status{};
            s.live = true;
            forgetInput(false,"Connexion à l’écran…");
            resetLive = true;
            redraw = true;
            mini = {};
            last = {};
            break;
        case Task::Freeze: freeze(); break;
        case Task::CloseLive: endLive(); break;
        case Task::Refresh: redraw = true; break;
#ifdef LENS_STUDIO_PROBES
        default: offlineCommand(r); break;
#endif
        }
    }

    void loop() {
        publish();
        for (;;) {
            std::deque<Request> todo;
            {
                std::unique_lock lock(host.mutex_);
                auto ready = [&] { return host.quit_ || !host.requests_.empty()
                    || (s.live && port.paused && !host.viewport_.paused)
                    || (!s.live && s.step && config.gain != host.settings_.gain); };
                if (s.live && port.paused) host.changed_.wait(lock,ready);
                else if (s.live && s.frozen && !config.liveLoop) host.changed_.wait_for(lock,16ms,ready);
                else if (s.live && grab && !port.dragging && !config.liveLoop) {
                    if (!ready()) {
                        lock.unlock();
                        grab->waitForFrame(8);
                        lock.lock();
                    }
                }
                else if (s.live) host.changed_.wait_for(lock,1ms,ready);
#ifdef LENS_STUDIO_PROBES
                else if (s.running) host.changed_.wait_until(lock,next,ready);
#endif
                else host.changed_.wait(lock,ready);
                if (host.quit_) break;
                todo.swap(host.requests_);
                if (s.live && (config.gain != host.settings_.gain || config.split != host.settings_.split ||
                    config.asyncGpu!=host.settings_.asyncGpu ||
                    config.comparison != host.settings_.comparison || config.reference()!=host.settings_.reference() ||
                    config.compareLive != host.settings_.compareLive || port.preview != host.viewport_.preview ||
                    config.protectHud!=host.settings_.protectHud || config.hudCount!=host.settings_.hudCount ||
                    config.hud!=host.settings_.hud))
                    redraw = true;
                config = host.settings_;
                port = host.viewport_;
            }
            bool saveOnly = false;
            HRESULT failure=S_OK;
            try {
#ifdef LENS_STUDIO_PROBES
                if (host.simulatedLoss_.exchange(false)) {
                    failure=DXGI_ERROR_DEVICE_REMOVED;
                    throw std::runtime_error("Simulated DXGI device removal");
                }
#endif
#ifdef LENS_DLSSG
                if (stage && stage->pending() && !todo.empty()) {
                    if (std::any_of(todo.begin(),todo.end(),[](auto& r) {
                        return r.task==Task::CloseLive || r.task==Task::Live || r.task==Task::Freeze;
                    })) pauseNative();
                    else collectOutput();
                }
#endif
                for (const auto& r : todo) {
#ifdef LENS_STUDIO_PROBES
                    saveOnly = r.task == Task::Export;
#endif
                    command(r);
                    saveOnly = false;
                }
                if (s.live) {
                    const auto before = s.frames;
                    capture();
                    if (s.frames == before && todo.empty()) continue;
                }
#ifdef LENS_STUDIO_PROBES
                else if (s.running && Clock::now() >= next) step();
                else if (s.step && offlineGain != config.gain) inspect(s.step);
#endif
#ifdef LENS_DLSSG
            } catch (const NativeFg::Error& e) {
                gpu.discard();
                log<<"dlssg.error "<<e.what()<<'\n';
                const bool canRetry=output && nativeFailure.empty();
                failNative(e);
                pauseNative();
                output.reset();
                resetLive=true;
                const bool lost=FAILED(gpu.device()->GetDeviceRemovedReason());
                if (lost || !canRetry) {
                    endLive();
                    s.deviceLost=lost;
                    s.error=e.what();
                    publish();
                    if (lost) return;
                    continue;
                }
#endif
            } catch (const std::exception& e) {
                log << "error " << e.what() << '\n';
                gpu.discard();
                endLive();
                s.busy = s.loop = s.running = false;
                s.error = e.what();
                s.message = "Arrêt";
                if (!saveOnly) {
                    nr.reset();
                    file.reset();
                }
                if (SUCCEEDED(failure)) failure=gpu.device()->GetDeviceRemovedReason();
                if (FAILED(failure)) {
                    s.deviceLost=true;
                    s.error=std::format("Périphérique graphique indisponible (0x{:08X}).",unsigned(failure));
                    publish();
                    log<<"closed after device loss\n";
                    return;
                }
            }
            publish();
        }
        endLive();
        log << "closed\n";
    }
};

Studio::Studio(fs::path root, fs::path model, FgPath path)
    : root_(std::move(root)), model_(std::move(model)), fgPath_(path), thread_(&Studio::execute,this) {}
Studio::~Studio() {
    shutdown();
    thread_.join();
}
void Studio::shutdown() {
    {
        std::scoped_lock lock(mutex_);
        quit_ = true;
    }
    changed_.notify_one();
}
void Studio::send(Request request) {
    {
        std::scoped_lock lock(mutex_);
        if (quit_) return;
        if (state_.deviceLost) {
            if (request.task!=Task::Reinitialize) return;
            // The failed worker no longer drains the queue. Drop stale work
            // so the wake-up for a manual reset can never be rejected.
            requests_.clear();
        } else if (request.task==Task::Reinitialize) return;
        if (request.task == Task::Live) state_.error.clear();
#ifdef LENS_STUDIO_PROBES
        if (request.task == Task::Review && !requests_.empty() && requests_.back().task == Task::Review)
            requests_.back() = std::move(request);
        else if (request.task == Task::Stop || request.task == Task::Reset) {
            std::erase_if(requests_,[](const Request& r) {
                return r.task != Task::CloseLive && r.task != Task::Freeze;
            });
            requests_.push_back(std::move(request));
        } else
#endif
        if (request.task == Task::CloseLive) {
            requests_.clear();
            requests_.push_back(std::move(request));
        } else if (requests_.size() < 12) requests_.push_back(std::move(request));
    }
    changed_.notify_one();
}
void Studio::update(const Settings& settings, const Viewport& port) {
    std::scoped_lock lock(mutex_);
    settings_ = settings;
    viewport_ = port;
    changed_.notify_one();
}
Status Studio::state() {
    std::scoped_lock lock(mutex_);
    return state_;
}
std::deque<FrameSample> Studio::takeMeasurements() {
    std::deque<FrameSample> result;
    std::scoped_lock lock(mutex_);
    result.swap(measurements_);
    return result;
}
std::vector<FrameSample> Studio::recentMeasurements(std::vector<FrameSample>* earlierInterruptions) {
    std::scoped_lock lock(mutex_);
    auto first=measurements_.end();
    while (first!=measurements_.begin() && (first-1)->series==series_) --first;
    // Sample the chart and its companion export under the same lock. Never
    // include an earlier capture target or duplicate an event in both files.
    if (earlierInterruptions) {
        earlierInterruptions->clear();
        for (auto i=measurements_.begin();i!=first;++i)
            if (i->interrupted && i->series>=firstSourceSeries_) earlierInterruptions->push_back(*i);
    }
    return {first,measurements_.end()};
}
#ifdef LENS_STUDIO_PROBES
Studio::Studio(fs::path root, fs::path model, unsigned initialRefreshes)
    : root_(std::move(root)), model_(std::move(model)) {
    // Exercise the real queue limit without racing worker initialization.
    for (unsigned i=0;i<initialRefreshes;++i) send(Task::Refresh);
    thread_=std::thread(&Studio::execute,this);
}
size_t Studio::pendingRequests() {
    std::scoped_lock lock(mutex_);
    return requests_.size();
}
void Studio::probe(RECT region, bool refresh) {
    {
        std::scoped_lock lock(mutex_);
        sample_=region;
        probe_.reset();
    }
    if (refresh) send(Task::Refresh);
}
std::shared_ptr<const TestProbe> Studio::probe() {
    std::scoped_lock lock(mutex_);
    return probe_;
}
#endif
void Studio::execute() {
    const HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    try {
        verify(hr,"WinRT");
        Picture previous;
        std::string name;
        for (;;) {
            try {
                Worker(*this,previous,name).loop();
            } catch (const std::exception& e) {
                std::scoped_lock lock(mutex_);
                state_={};
                state_.error=e.what();
                state_.deviceLost=true;
                state_.original=previous;
                state_.source=name;
            }
            std::unique_lock lock(mutex_);
            if (quit_ || !state_.deviceLost) break;
            previous=state_.original;
            name=state_.source;
            changed_.wait(lock,[&] { return quit_ ||
                std::any_of(requests_.begin(),requests_.end(),[](const auto& r) {
                    return r.task==Task::Reinitialize;
                }); });
            if (quit_) break;
            requests_.clear();
            measurements_.clear();
            state_={};
            state_.busy=true;
            state_.message="Réinitialisation du moteur…";
        }
    } catch (const std::exception& e) {
        std::scoped_lock lock(mutex_);
        state_ = {};
        state_.error = e.what();
    }
    if (SUCCEEDED(hr)) RoUninitialize();
    done_ = true;
}
} // namespace lens
