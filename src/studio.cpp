#include "studio.hpp"
#ifdef LENS_STUDIO_PROBES
#include "hud_probe.hpp"
#endif
#include "nr_size.hpp"
#include "live_upscaler.hpp"
#include "ngx_session.hpp"
#include "fsr_fg.hpp"
#include "depth.hpp"
#include "neural_stream.hpp"
#include "anchor_motion.hpp"
#include "frame_costs.hpp"
#include "neural_policy.hpp"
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
        || a.model.fast != b.model.fast
        || a.temporal != b.temporal || a.feedback != b.feedback;
}

bool useDetached(const Settings& settings) {
    return settings.decoupled || settings.adaptiveCadence || settings.autoCalibrate;
}

bool liveChanged(const Settings& a, const Settings& b) {
    return different(a,b) || a.scale != b.scale || a.effect != b.effect || a.livePasses != b.livePasses
#ifdef LENS_DLSSG
        || (!a.liveLoop && (a.nativeMultiplier != b.nativeMultiplier ||
            a.nativeParallel != b.nativeParallel || a.nativeAdaptive != b.nativeAdaptive ||
            (a.nativeMultiplier>1 && a.compareLive!=b.compareLive)))
#endif
        || a.estimatedDepth!=b.estimatedDepth
        || (!a.liveLoop && (a.fsr!=b.fsr || (a.fsr && a.compareLive!=b.compareLive)))
        || (!a.liveLoop && (a.superResolution!=b.superResolution ||
            (a.superResolution && a.compareLive!=b.compareLive)))
        || (!a.liveLoop && (a.autoScale!=b.autoScale || a.autoCalibrate!=b.autoCalibrate ||
            a.adaptiveCadence!=b.adaptiveCadence || (a.adaptiveCadence && a.motionPriority!=b.motionPriority) ||
            ((a.autoScale || a.adaptiveCadence) && !a.autoCalibrate && a.targetFps!=b.targetFps)))
        // A loop never runs Half Rate or MFG. Changing presentation while
        // paused must not restart it because of a dormant cadence setting.
        || (!a.liveLoop && (a.halfRate != b.halfRate || a.mfg != b.mfg || a.decoupled!=b.decoupled ||
            ((a.halfRate || a.mfg!=1 || useDetached(a)) && a.compareLive!=b.compareLive)))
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

// The worker owns the entire capture/compute graph. The UI reads status
// and sends commands. No window message handler waits for inference.
struct Studio::Worker {
    Studio& host;
    Status s;
    Settings config, used;
    Viewport port;
    const fs::path plugins=host.root_/"local/streamline-2.14.16/bin/x64";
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
    // A proxy queue must always be paired with a proxy swap chain, even in Off.
    unsigned nativeMode=1;
    Clock::time_point nativeDue{};
#ifdef LENS_STUDIO_PROBES
    FgPixels fgPixels;
#endif
#else
    Gpu gpu{false};
#endif
    // Joined once SR or DLSS-G run. Declared before every engine, so the
    // device-wide NGX shutdown comes last and only from this side.
    NgxSession ngx;
    Blend mixer{gpu};
#ifdef LENS_STUDIO_PROBES
    HudProbe hudProbe;
    FrameSample flipProbe{};
    Clock::time_point probeMid{};
#endif
    DepthEstimator depth{gpu}, outputDepth{gpu};
    Motion motion{gpu};
    Stabilizer stabilizer{gpu};
    AdaptiveScale adaptive;
    NeuralPolicy policy;
    Clock::time_point checkMemoryAfter{};
    Synthesis synthesis{gpu};
    Texture neuralInput, reprojected;
    Texture previousOutput, previousRaw, intermediate;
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
    std::unique_ptr<FsrFg> fsr;
    std::string fsrError;
    double fsrMs=0;
    bool fsrEvaluated=false;

    void failFsr(const std::exception& e) {
        if (FAILED(gpu.device()->GetDeviceRemovedReason())) throw;
        fsrError=e.what();
        log<<"fsr.failure "<<fsrError<<'\n';
    }
    void releaseFsr() {
        if (!fsr) return;
        try { fsr->clear(); fsrError.clear(); }
        catch (const std::exception& e) { failFsr(e); fsr.reset(); }
    }
    fs::path cache;
    std::unique_ptr<ModelFile> file;
    std::unique_ptr<Engine> nr;
    std::unique_ptr<NeuralStream> neural;
    NeuralStream::Frame anchor, spare;
    LiveUpscaler upscaler{gpu,log};
    AnchorMotion anchorMotion{gpu};
    void invalidateAnchor() {
        if (neural) neural->invalidate();
        anchor.serial=0;
        s.decoupled=s.corrected=false;
        s.correctionPasses=0;
        s.suggestedPasses=0;
        policy.clearSuggestion();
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
    bool preferDirect = true, preferDuplication = false;
    const char* inputName() const {
        return s.directGpu ? "shared-gpu" : s.desktopDuplication ? "dxgi" : "windows";
    }
    uint64_t generation = 0;
    RECT last{};
    Texture reference;
    int cachedPass = 0;
    bool resetLive = true, redraw = false;
    int64_t lastTime = 0;
    uint64_t lastContent = 0;
    void forgetInput(bool keepLastRun=false,const char* message="Reconnexion à la source…") {
#ifdef LENS_DLSSG
        if (stage) pauseNative();
#endif
        invalidateAnchor();
        upscaler.invalidate();
        s.srActive=false;
        s.srMs=0;
        s.srMode=SrMode::Off;
        upscaler.publish(s);
        lastTime=0;
        lastContent=0;
        s.desktopDuplication=grab && grab->desktopDuplication();
        s.calibrating=s.memoryLimited=false;
        s.calibratedFps=0;
        s.neuralStride=1;
        policy={};
        refreshAfter=checkMemoryAfter={};
        retryPresentAt={};
        presentRetries=0;
        s.presentRejected=false;
        if (!keepLastRun) {
            // Hide the previous source immediately, including while waiting
            // for the first frame. Preserve the benchmark reader's queue.
            badgeUntil={};
            s.generation=port.generation;
            s.firstFrame=s.reused=s.hasVectors=s.stabilized=s.optical=false;
            s.image.reset();
            s.presentedWidth=s.presentedHeight=s.width=s.height=0;
            s.livePasses=s.passesDone=s.passesTarget=0;
            s.ms=s.age=s.postAcquireMs=s.frameMs=s.gpuMs=s.p95=0;
            s.motionMs=s.stabilityMs=0;
            s.sizeBlocked=s.scaleLimited=false;
            reportGeneration();
            resetRates();
            s.message=message;
            // Atomically retire the source status and series. A new target can
            // remain silent indefinitely, so the loop may skip publish().
            std::scoped_lock lock(host.mutex_);
            host.firstSourceSeries_=++host.series_;
            host.state_=s;
        }
    }
    Clock::time_point stats{}, badgeUntil{};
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

    void reportGeneration(FrameGenerator engine=FrameGenerator::Off,unsigned factor=1) {
        s.activeMultiplier=int(factor);
        s.activeGenerator=factor>1 ? engine : FrameGenerator::Off;
    }

    void clearPair() {
        if (fsr) fsr->invalidate();
        previousOutput.Reset();
        previousRaw.Reset();
        intermediate.Reset();
        cadence={};
        submissionIntervals={};
        lastSubmission=refreshAfter={};
        reportGeneration();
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
        // The legacy Streamline focus probe owns its own NGX instance.
        if (host.fgPath_==FgPath::textures) upscaler.init(plugins,cache/"sr");
        ngx.join(gpu);
        try {
            fsr=std::make_unique<FsrFg>(gpu,host.root_);
            log<<"fsr.available=1\n";
        } catch (const std::exception& e) {
            fsrError=e.what();
            log<<"fsr.unavailable "<<fsrError<<'\n';
        }
    }

    // Checked again when Live starts, a model can be added with the panel open.
    bool fastOffered=ModelFile::offersFast(host.model_), fastNetwork=fastOffered;
    void publish() {
        upscaler.publish(s);
        s.fsrAvailable=bool(fsr);
        s.fsrError=fsrError;
        s.fastAvailable=fastNetwork;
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
            nr = std::make_unique<Engine>(gpu,mixer,*file,cache,modelLog,ngx.core());
            s.busy = false;
        }
        const bool fast=config.model.fast;
        if (capacityW) nr->resizeWithin(w,h,capacityW,capacityH,fast);
        else nr->resize(w,h,fast);
        // A refusal can pass. The next feature, or the full network, ends it.
        fastNetwork=fast ? nr->fast() : fastOffered;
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
            reportGeneration();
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
            reportGeneration(FrameGenerator::Nvidia,s.nativeLast);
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
        account(sample,r.gpuMs,pending.scaleInterval,pending.resetStats);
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
        if (s.activeGenerator==FrameGenerator::Nvidia) reportGeneration();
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
        if (!config.superResolution) outputDepth.clear();
    }
#endif
    void endLive() {
#ifdef LENS_DLSSG
        pauseNative();
        releaseGeneration();
        if (s.nativeFrames) log<<"dlssg.frames="<<s.nativeFrames<<" reported="<<s.nativePresented<<'\n';
#endif
        if (s.live) log << "live end frames=" << s.frames << '\n';
        // Join and return NR to the display queue, keeping the session warm
        // just like a synchronous close.
        try { stopNeural(true); }
        catch (const std::exception& e) {
            // restore() has joined the producer. On queue/device failure
            // retain its ownership until all display features are released.
            log<<"neural.restore "<<e.what()<<'\n';
        }
        upscaler.clear();
        if (neural) stopNeural();
        releaseFsr();
        synthesis.releasePair();
        outputDepth.clear();
        if (nr) nr->setDepth(nullptr);
        depth.clear();
        grab.reset();
        motion.clear();
        stabilizer.clear();
        mixer.clearAutoHud();
#ifdef LENS_OPTICAL
        optical.clear();
#endif
        costs.clear();
        fastNetwork = fastOffered;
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
        neuralInput.Reset();
        reprojected.Reset();
        clearPair();
        reference.Reset();
        cachedPass = 0;
        resetLive = true;
        forgetInput(true);
        badgeUntil = {};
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
            || (!expected.target && pending.preferDuplication!=options.preferDuplication)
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
                                              nullptr,nullptr,config.regions(),mixer.autoHudState());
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

    // Keep only the presentation itself on the deadline. The final GPU
    // copy can run during the FSR interval, without delaying a fresh input.
    bool yieldToInput(Clock::time_point limit) {
#ifdef LENS_STUDIO_PROBES
        // A controlled 30 Hz input on a 60 Hz desktop intentionally ignores
        // the intervening update. Keep the configured latency deadline.
        if (port.testSample30 && ageMs(grab->time100ns())<25.) return Clock::now()>=limit;
#endif
        return Clock::now()>=limit || ((s.decoupled || config.generationBudgetMs>0) && grab->framePending());
    }

    bool waitBetween(Clock::time_point deadline,Clock::time_point limit) {
        const bool preempt=s.decoupled || config.generationBudgetMs>0;
        while (Clock::now()<deadline) {
            if (yieldToInput(limit) || interrupted()) return false;
            slotTimer.waitUntil(std::min({deadline,limit,Clock::now()+(preempt ? 2ms : 50ms)}));
        }
        return !yieldToInput(limit);
    }

    // Both endpoints have finished rendering. Pace the intermediate frames
    // here on the worker, never on the panel thread or the game's thread.
    bool presentBetween(ID3D12Resource* raw,ID3D12Resource* target,ID3D12Resource* vectors,Cadence::Plan plan,
                        int& generated,double& synthesisMs,Clock::time_point limit,
                        ID3D12Resource* fsrDepth,double intervalMs,Clock::time_point& realDue) {
        if (!fsrDepth) resizeTexture(gpu,intermediate,s.presentedWidth,s.presentedHeight,rgba);
        const auto start=Clock::now();
        const auto spacing=std::chrono::ceil<Clock::duration>(
            std::chrono::duration<double,std::milli>(plan.spacingMs));
        const auto before=gpu.elapsedMs();
        const auto previousReal=lastSubmission;
        bool complete=true;
        for (int i=1;i<plan.frames;i++) {
            if (interrupted()) return false;
            const auto deadline=start+spacing*(i-1);
            if (deadline+spacing>limit || yieldToInput(limit)) { complete=false; break; }
            if (Clock::now()>=deadline+spacing) continue;
            auto* midpoint=intermediate.Get();
            if (fsrDepth) {
                try {
                    const auto begin=gpu.elapsedMs();
                    midpoint=fsr->interpolate(previousOutput.Get(),target,{previousRaw.Get(),raw},fsrDepth,
                                              intervalMs,config.regions(),config.autoHud ? &mixer : nullptr);
                    fsrMs=gpu.elapsedMs()-begin;
                    fsrEvaluated=true;
                } catch (const std::exception& e) {
                    if (FAILED(gpu.device()->GetDeviceRemovedReason())) throw;
                    releaseFsr();
                    failFsr(e);
                    complete=false;
                    break; // Always keep the real endpoint available.
                }
            } else {
                synthesis.interpolate(previousOutput.Get(),target,vectors,midpoint,
                                      float(i)/float(plan.frames),config.regions(),generated>0);
            }
            auto* copy=gpu.begin();
#if defined(LENS_STUDIO_PROBES) && defined(LENS_DLSSG)
            if (fsrDepth && port.testFgPixels) {
                fgPixels.record(gpu,copy,previousOutput.Get(),0);
                fgPixels.record(gpu,copy,midpoint,1);
                fgPixels.record(gpu,copy,target,2);
            }
#endif
            output->copy(copy,midpoint);
            if (!waitBetween(deadline,limit)) { complete=false; break; }
            if (interrupted()) return false;
            if (Clock::now()>=deadline+spacing) continue;
#ifdef LENS_STUDIO_PROBES
            if (port.testPresentation) {
                flipProbe.nativeObservedBeforeMid=output->observedId(&flipProbe.nativeRefreshBeforeMid);
                probeMid=Clock::now();
            }
#endif
            if (!output->flip()) { complete=false; break; }
#ifdef LENS_STUDIO_PROBES
            if (port.testPresentation) flipProbe.nativeMidId=output->lastPresentId();
#endif
            submitted(true);
            ++generated;
            ++s.generated;
        }
        synthesisMs+=gpu.elapsedMs()-before;
        if (complete && generated) {
            const auto nominal=start+spacing*(plan.frames-1);
            if (!fsrDepth) waitBetween(nominal,limit);
            else {
                realDue=nominal;
                // If this midpoint came late, recover at most a quarter
                // slot. Never extend the deadline or build up phase debt.
                if (previousReal!=Clock::time_point{} && s.activeMultiplier==2)
                    realDue=std::min(nominal,std::max(previousReal+spacing*2,lastSubmission+spacing*3/4));
            }
        }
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

    void annotate(FrameSample& sample) const {
        sample.desktopDuplication=s.desktopDuplication;
        sample.calibratedFps=s.calibratedFps;
        sample.neuralStride=s.neuralStride;
        sample.motionPriority=s.decoupled && config.adaptiveCadence && config.motionPriority;
        sample.correctionPasses=s.corrected ? s.correctionPasses : 0;
        sample.calibrating=s.calibrating;
        sample.memoryLimited=s.memoryLimited;
        sample.srRequested=config.superResolution;
        sample.srActive=s.srActive;
        sample.srMs=s.srMs;
        sample.fsrRequested=config.fsr;
        sample.fsrEvaluated=fsrEvaluated;
        sample.fsrMs=fsrMs;
    }

    void account(FrameSample& sample,double outputMs,double interval,bool reset) {
        // Pipeline depth is one group. Drain the previous group before
        // resetting this policy for a new source, target or setting.
        const bool automatic=sample.decoupled && (sample.calibratedFps || config.adaptiveCadence);
        costs.complete(s,adaptive,sample,outputMs,automatic ? 0. : interval,reset);
        if (automatic && sample.presented && !sample.interrupted) {
            // Estimate the full chain for the controller. Otherwise the next
            // sample would increase the pass count because we just reduced it.
            // Diagnostics always keep the real completed passes and GPU time.
            const double fullMs=sample.evaluations>0 ?
                sample.neuralQueueMs*sample.passes/sample.evaluations : 0.;
            if (interval>0) policy.sample(sample.gpuMs,fullMs,interval,adaptive);
            else if (!sample.fresh && !reset) policy.idleCompletion(fullMs);
        }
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
                                  const MotionResult& adjacent,bool update,MotionResult& drift,double& synthesisMs) {
        s.corrected=s.reused=false;
        s.correctionAgeMs=0;
        ID3D12Resource* result=nullptr;
        if (anchor.serial && anchor.serial==serial && anchor.stamp==stamp) {
            result=anchor.result.Get();
        } else if (anchor.serial) {
            const double age=double(stamp-anchor.stamp)/10000.;
            if (age>0 && age<=NeuralPolicy::validAgeMs) {
                drift=anchorMotion.analyze(anchor.raw.Get(),raw,s.width,s.height,
                                           config.optical,config.opticalQuality);
                s.motionMs+=drift.ms;
                // A stale correction can diverge during a continuous pan.
                // Discard it without counting a cut between adjacent inputs.
                if (!drift.cut && drift.vectors) {
                    s.hasVectors=true;
                    resizeTexture(gpu,reprojected,s.width,s.height,colorFormat);
                    const double before=gpu.elapsedMs();
                    synthesis.reuse(anchor.raw.Get(),anchor.result.Get(),raw,drift.vectors,reprojected.Get(),
                                    Synthesis::Reuse::Detached);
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
        s.correctionPasses=anchor.passes;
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
        const bool requestDuplication=!port.target && !port.streaming && config.preferDuplication;
        const bool changedInput=port.target ? port.preferDirect!=preferDirect : requestDuplication!=preferDuplication;
        if (!grab || display != port.display || targetWindow != port.target || generation != port.generation || changedInput) {
            const bool cropWindow=port.streaming && port.display;
            // A new crop can reuse the retained source even on a static
            // desktop. Keep the existing session (including a WGC fallback)
            // across move/resize and fullscreen changes on the same monitor.
            const bool recrop=cropWindow || (!port.target && port.display);
            if (!recrop || !grab || display!=port.display || targetWindow!=port.target || changedInput) {
                grab.reset();
                preferDirect=port.preferDirect;
                preferDuplication=requestDuplication;
                try {
                    if (port.target) grab = std::make_unique<Capture>(bridge,port.target,cropWindow,preferDirect);
                    else grab = std::make_unique<Capture>(bridge,port.display,requestDuplication);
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
                << " input=" << inputName() << " dxgi_requested=" << requestDuplication << '\n';
        }
        const RECT box = port.rect;
        const auto w = unsigned(box.right - box.left), h = unsigned(box.bottom - box.top);
        if (!w || !h) return;
        const bool changed = !EqualRect(&box, &last);
        if (changed) s.frozen = false;
        // A presentation change must not step a held loop. Retain the last
        // reference until the next evaluation, even when temporarily hidden.
        auto capacity=workingSize(w,h,config.scale);
        const bool blocked=config.effect && capacity.blocked();
        const bool effect=config.effect && !blocked;
        if (effect && config.reference() && config.reference()!=cachedPass) resetLive=true;
        const int passes = effect ? std::clamp(config.livePasses,1,maxLivePasses) : 0;
        const bool countChanged = passes != s.livePasses;
        const bool resized = w!=s.presentedWidth || h!=s.presentedHeight;
        if ((changed && !port.target) || resized || countChanged || liveChanged(config,used)) resetLive = true;
        if (badgeUntil != Clock::time_point{} && (Clock::now() >= badgeUntil || port.panelVisible || !passes)) {
            badgeUntil = {};
            redraw = true;
        }
        const bool loop = config.liveLoop && passes;
        if (effect && !loop && !s.frozen && !config.compareLive &&
            (config.mfg!=1 || config.halfRate || useDetached(config)))
            synthesis.prepare();
        if (!loop) single=false;
        // A temporary size fallback must not resume a user-paused loop.
        if (!config.liveLoop || !config.effect) s.loopPaused=false;
#ifdef LENS_STUDIO_PROBES
        // Test the same game and real capture timestamps with a slower
        // input. Never touch the game's settings or sleep after acquisition.
        if (port.testSample30 && !resetLive && lastTime && ageMs(lastTime)<30.) {
            slotTimer.waitUntil(Clock::now()+1ms);
            return;
        }
#endif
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
#ifdef LENS_STUDIO_PROBES
            if (port.testSample30 && !resetLive && grab->time100ns()>lastTime &&
                grab->time100ns()-lastTime<250000) return;
#endif
            const bool switched=s.directGpu!=grab->directGpu() ||
                                s.desktopDuplication!=grab->desktopDuplication();
            if (switched) {
                s.frozen=false;
                s.directGpu=grab->directGpu();
                resetLive=true;
                forgetInput();
                log << "input=" << inputName() << '\n';
            }
        }
        // A still source need not emit a second frame when its NR result arrives.
        // A deliberately skipped input may be the last one before a pause.
        // Submit it once after the quiet period even when no job is pending.
        // A redraw resets the interpolation pair. Leave room for slow
        // sources (e.g. 15 Hz) on both local and NVIDIA frame generation.
        bool generating=config.mfg!=1 || config.fsr;
#ifdef LENS_DLSSG
        generating=generating || config.nativeMultiplier>1;
#endif
        const bool partial=s.corrected && s.correctionPasses<passes;
        const bool stillQuiet=start-lastSourceAt>=(generating ? 150ms : 120ms);
        const bool settle=neural && s.decoupled && (policy.deferred() || partial) && !fresh &&
                          neural->idle() && (partial ? stillQuiet : start-lastSourceAt>=(generating ? 150ms : 80ms));
        const bool completion=settle || (neural && s.decoupled && neural->ready() &&
            start-lastSourceAt>=(generating ? 150ms : 40ms));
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
            config.autoHud!=used.autoHud || config.protectHud!=used.protectHud ||
            config.hud!=used.hud || config.hudCount!=used.hudCount;
        // WGC can replace the pixels of a frame without changing its time.
        // A translation alone leaves the serial intact. Neither adds to FPS.
        const bool newInput = distinct || content!=lastContent;
#ifdef LENS_DLSSG
        // A late correction or a gain/HUD repaint is not a new source.
        // Finish the queued real endpoint before the redraw suspends FG.
        // The output worker still checks for a stop, freeze or source change.
        if (!newInput && !resetLive && stage && stage->pending()) collectOutput();
#endif
        const double acquired = ageMs(stamp);
        const auto acquiredAt=Clock::now();
        if (lastContent && stamp<lastTime) resetLive=true;
        const auto gpuStart=gpu.elapsedMs();
        const auto waitsAtStart=gpu.waitMs();
        const auto listsAtStart=gpu.submissions();
        const bool moving=effect && !loop && !s.frozen && !config.compareLive;
        const bool detached=moving && useDetached(config);
        const bool calibrate=moving && config.autoCalibrate;
        const bool adaptiveRate=moving && config.adaptiveCadence;
        const bool autoScale=calibrate || (config.autoScale && effect && !loop);
        const bool half=moving && config.halfRate && !detached;
#ifdef LENS_DLSSG
        const bool selected=!config.fsr && config.nativeMultiplier>1;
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
        bool fgDepthReady=false;
#else
        constexpr bool selected=false, wantNative=false;
#endif
        fsrMs=0;
        fsrEvaluated=false;
        if (used.fsr && (!config.fsr || resized || config.scale!=used.scale)) releaseFsr();
        if (config.fsr && fsr && moving && std::min(w,h)<128)
            fsrError="FSR 3.1 FG requires at least 128 x 128 output pixels";
        const bool wantFsr=moving && config.fsr && fsr && fsrError.empty();
        const bool localFg=moving && !selected && !config.fsr && config.mfg!=1;
        const bool interpolate=localFg || wantFsr;
        if (!localFg) synthesis.releasePair();
        if (!half || resetLive) neuralInput.Reset();
        const double intervalMs=double(stamp-lastTime)/10000.;
        const auto missed=s.dropped>=droppedAtCapture ? s.dropped-droppedAtCapture : 0;
        // Read the budget at most every two seconds. A shrinking budget may
        // lower the NR allocation ceiling during a session. Only a new setup
        // can raise that ceiling, avoiding repeated model reallocation.
        // Freeze/Compare/Loop suspend adaptation, but must not immediately
        // reallocate the full manual resolution under memory pressure.
        const bool guardMemory=config.autoCalibrate && effect;
        const bool retainCap=guardMemory && s.memoryLimited && !resized && config.scale==used.scale;
        float ceiling=resetLive && !retainCap ? config.scale : policy.ceiling();
        if (guardMemory && (resetLive || (calibrate && start>=checkMemoryAfter))) {
            displayHz=refreshHz(port.window);
            refreshAfter=checkMemoryAfter=start+2s;
            const auto memory=gpu.memory();
            const auto cap=NeuralPolicy::memoryCeiling(w,h,config.scale,memory.Budget,memory.CurrentUsage);
            ceiling=safeAutoScale(w,h,std::min(ceiling,cap),config.scale);
            if (policy.target()!=NeuralPolicy::displayTarget(displayHz) || ceiling!=policy.ceiling())
                resetLive=true;
        }
        if (resetLive) {
#ifdef LENS_DLSSG
            if (stage && stage->pending()) pauseNative();
#endif
            const int target=calibrate ? NeuralPolicy::displayTarget(displayHz) : config.targetFps;
            policy.reset(adaptiveRate,calibrate,autoScale,target,ceiling);
            adaptive.reset(ceiling,target);
            if (calibrate || adaptiveRate)
                log << "tuning target=" << target << " auto=" << calibrate << " max=" << ceiling
                    << " cadence=" << adaptiveRate << '\n';
        }
        if (guardMemory) capacity=workingSize(w,h,ceiling);
        s.memoryLimited=guardMemory && ceiling<config.scale;
        s.calibrating=calibrate && policy.calibrating();
        s.calibratedFps=calibrate ? policy.target() : 0;
        s.neuralStride=1;
        // Do not resize a frozen image or a presentation-only redraw.
        if (!autoScale) s.effectiveScale=effect ? ceiling : 1.f;
        else if (resetLive || distinct) {
            const float scale=safeAutoScale(w,h,adaptive.scale(),config.scale);
            if (s.effectiveScale!=scale) {
                resetLive=true;
                log << "auto scale=" << scale << " target=" << policy.target() << '\n';
            }
            s.effectiveScale=scale;
        }
        s.scaleLimited=autoScale && (s.memoryLimited || adaptive.limited() || s.effectiveScale>adaptive.scale());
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
                << " hud=" << config.regions().size() << " auto_hud=" << config.autoHud << '\n';
        used = config;
        ID3D12Resource* result = raw;
        ID3D12GraphicsCommandList* finalBatch = nullptr;
        s.width = w;
        s.height = h;
        bool cut=false;
        MotionResult drift{};
        bool evaluated=false, fsrPair=false;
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
        if (!useDetached(config) && neural) stopNeural(true);
        const bool hadCorrection=s.corrected;
        bool snapshot=false;
        int jobPasses=passes;
        s.decoupled=detached;
        const auto size=workingSize(w,h,s.effectiveScale);
        auto srPlan=upscaler.prepare(config.superResolution,effect && !loop && !config.compareLive,
                                     size.width,size.height,w,h);
        ID3D12Resource* displayMap=nullptr;
        bool shareDepth=false, displayDepthRecorded=false;
        // FSR estimates its own long motion, and only for the pairs it draws.
        const bool needFlow=half || localFg || wantNative || srPlan==SrMode::Active;
        if (srPlan!=SrMode::Active && !wantNative && !wantFsr) outputDepth.clear();
        if (effect) {
            s.width = size.width;
            s.height = size.height;
            if (detached && !neural) {
                // NGX is device-scoped. Never open a second model session.
                depth.clear();
                neural=std::make_unique<NeuralStream>(gpu,host.model_,cache,modelLog,file,nr,ngx.core());
            }
            if (newInput || resetLive || advance) {
                if (!detached) ensure(s.width,s.height,capacity.width,capacity.height);
                cachedPass=0;
                if (!config.reference()) reference.Reset();
#ifdef LENS_DLSSG
                // A spatial pass consumes neither motion nor the cut decision.
                // Keep the original fence if any upstream operation needs them.
                batchMotion=srPlan!=SrMode::Active && useStage && (config.nativeAdaptive || fixedPair) &&
                    distinct && !resetLive &&
                    !half && !detached && !config.temporal && !config.motion &&
                    !config.optical && !config.stabilize && !config.autoHud &&
                    std::min(s.width,s.height)>=minimumDimension() &&
                    motion.canAppend(raw,s.width,s.height);
#endif
                if (!batchMotion && (detached || loop || (passes==1 && config.temporal) || config.stabilize ||
                    config.optical || config.autoHud || interpolate || needFlow) && (newInput || resetLive)) {
                    // A desktop timestamp can advance with no change in RGB.
                    // Keep the last endpoint for both motion engines, except
                    // on a forced repaint, a retry or a late neural result.
                    const bool coalesce=interpolate && previousOutput && distinct && !changedSeries &&
                        !resetLive && !redraw && !changed && !completion && !s.presentRejected &&
                        (!detached || (hadCorrection && !(stillQuiet && (policy.deferred() || partial))));
                    if (config.optical && (!detached || config.stabilize || needFlow)) {
#ifdef LENS_OPTICAL
                        using History=OpticalFlow::History;
                        analysis=optical.analyze(raw,s.width,s.height,resetLive,
                            config.stabilize && config.stability>0,config.opticalQuality,
                            coalesce ? History::Compare : interpolate ? History::Prime : History::Off);
#else
                        throw std::runtime_error("Optical Flow indisponible dans cette compilation. Désactiver l’option.");
#endif
                    } else {
                        analysis=motion.analyze(raw,s.width,s.height,resetLive,
                            config.stabilize || needFlow || (!detached && config.motion && config.temporal),
                            localFg,coalesce);
                    }
                    if (analysis.unchanged) return;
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
            s.correctionPasses=0;
            const bool reuse=half && !resetLive && distinct && intervalMs<=150 && !s.reused &&
                             neuralInput && analysis.vectors;
            // Only reuse a map that NR is going to fill on this queue for
            // this capture. Half Rate reuse and decoupled NR need a fresh map.
            fsrPair=wantFsr && distinct && previousOutput && previousRaw && !resetLive && !cut;
            shareDepth=(srPlan==SrMode::Active || fsrPair) && !detached && !reuse && config.estimatedDepth &&
                       (newInput || resetLive || advance);
#ifdef LENS_DLSSG
            const bool generate=wantNative && distinct && (analysis.vectors || batchMotion) &&
                                !cut && !resetLive && std::min(s.width,s.height)>=minimumDimension();
#else
            constexpr bool generate=false;
#endif
            if (shareDepth) {
                displayMap=depth.prepare(raw,s.width,s.height);
                if (!half) outputDepth.clear();
            } else if (srPlan==SrMode::Active || generate || fsrPair) {
                try { displayMap=outputDepth.prepare(raw,s.width,s.height); }
                catch (const std::exception& e) {
                    if (FAILED(gpu.device()->GetDeviceRemovedReason())) throw;
                    if (fsrPair) { releaseFsr(); failFsr(e); }
                    if (srPlan==SrMode::Active) {
                        upscaler.fail(e);
                        srPlan=SrMode::Failed;
                    }
#ifdef LENS_DLSSG
                    if (generate) failNative(e);
#endif
                }
            }
#ifdef LENS_DLSSG
            if (generate && displayMap) {
                // The consumer borrows the NGX feature until its final fence.
                // A scale change must drain it before reconfiguring textures.
                if (textures && !textures->matches(w,h,s.width,s.height)) {
                    if (stage) pauseNative();
                    textures->configure(w,h,s.width,s.height);
                }
                fgMap=displayMap;
            } else pauseNative();
#endif
            if (detached) {
                evaluated=neural->take(anchor,spare);
                if (evaluated) fastNetwork=anchor.fast.value_or(fastOffered);
                s.ms=evaluated ? anchor.nrMs : 0.;
                if (evaluated) s.inferences+=anchor.passes;
                const bool current=anchor.serial && anchor.serial==content && anchor.stamp==stamp;
                result=detachedResult(raw,content,stamp,analysis,newInput || evaluated,drift,synthesisMs);
                s.suggestedPasses=policy.suggestPasses(passes,evaluated ? anchor.passes : 0,
                    stamp,anchor.stamp,anchor.gpuMs,distinct && !resetLive && !cut && !drift.cut &&
                    !(evaluated && s.corrected));
#ifdef LENS_DLSSG
                // The staged path can seed the new image without cancelling
                // the previous real frame that the output queue still owns.
                if (fgMap && !stage && (cut || drift.cut || hadCorrection!=s.corrected)) {
                    fgMap=nullptr;
                    pauseNative();
                }
#endif
                const bool due=!adaptiveRate || policy.due(distinct,settle || cut || resetLive || !s.corrected,
                    intervalMs,s.correctionAgeMs,analysis.score,analysis.activity,drift.score,drift.activity,
                    config.motionPriority && passes>1 && !cut);
                s.neuralStride=adaptiveRate ? policy.stride() : 1;
                const bool finishStill=current && anchor.passes<passes && !fresh && stillQuiet;
                if (current) policy.submitted();
                snapshot=(finishStill || (!current && due)) && neural->idle();
                if (snapshot)
                    jobPasses=policy.passBudget(passes,config.motionPriority,distinct && !cut && !resetLive);
                s.iterations=0;
            } else if (newInput || resetLive || advance) {
                if (reuse) {
                    resizeTexture(gpu,reprojected,s.width,s.height,colorFormat);
                    const double before=gpu.elapsedMs();
                    synthesis.reuse(neuralInput.Get(),nr->output(),raw,analysis.vectors,reprojected.Get());
                    synthesisMs=gpu.elapsedMs()-before;
                    s.ms=0;
                } else {
                    if (config.estimatedDepth) {
                        nr->setDepth(shareDepth ? displayMap : depth.prepare(raw,s.width,s.height));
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
        // Reconstruct once, after NR and stabilization, before gain, HUD,
        // comparison and interpolation. A simple redisplay of the same pixels
        // must not advance the temporal history a second time.
        const bool previousSr=s.srActive;
        s.srActive=false;
        s.srMode=srPlan;
        s.srMs=0;
        if (srPlan==SrMode::Active) {
            if (detached && !s.corrected) {
                upscaler.invalidate();
                s.srMode=SrMode::Paused;
            } else if (!newInput && !resetLive && !evaluated && upscaler.retained()) {
                result=upscaler.retained();
                s.srActive=true;
            } else {
                // NR's timing range ends before this map. Use the same inverted
                // depth estimate for SR and generation on the display queue.
                if (!shareDepth) {
                    outputDepth.record(finalBatch ? finalBatch : gpu.begin(),raw,displayMap);
                    displayDepthRecorded=true;
                    if (!finalBatch) gpu.finish();
                }
                if (finalBatch) {
                    s.ms+=gpu.finish();
                    finalBatch=nullptr;
                }
#ifdef LENS_DLSSG
                fgDepthReady=fgMap!=nullptr;
#endif
                const auto before=gpu.elapsedMs();
                try {
                    result=upscaler.reconstruct(result,analysis.vectors,displayMap,
                                resetLive || cut || !distinct || !previousSr,intervalMs);
                    s.srActive=true;
                    s.srMs=gpu.elapsedMs()-before;
                } catch (const std::exception& e) {
                    upscaler.fail(e);
                    s.srMode=SrMode::Failed;
                }
            }
        }
        const bool srChanged=previousSr!=s.srActive;
#ifdef LENS_DLSSG
        if (fgMap && srChanged && !stage) {
            fgMap=nullptr;
            pauseNative();
        }
#endif
        if (countChanged) {
            log << "live passes=" << passes << " scale=" << config.scale << " temporal=" << config.temporal << '\n';
            resetRates();
            if (passes && s.firstFrame && !port.panelVisible) badgeUntil = Clock::now() + 1400ms;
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
#ifdef LENS_STUDIO_PROBES
        if (port.testPresentation) {
            flipProbe={};
            flipProbe.nativeObservedStart=output->observedId(&flipProbe.nativeRefreshStart);
        }
#endif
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
            if (!fgDepthReady) outputDepth.record(batch,raw,fgMap);
        }
#endif
        const auto hudMode=!config.autoHud || !moving ? AutoHud::Off :
            (resetLive || cut || drift.cut) ? AutoHud::Reset : newInput ? AutoHud::Update : AutoHud::Hold;
        mixer.recordShow(batch,raw,result,target,effect && (!detached || s.corrected) ? config.gain : 0.f,
                         effect && config.compareLive ? config.split : 0.f,
                         badgeUntil > Clock::now() ? unsigned(passes) : 0u,config.regions(),
                         effect && config.compareLive ? config.comparison : Comparison{},
                         effect && config.reference() ? reference.Get() : nullptr,hudMode,effect && !loop);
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
        if (resetLive || redraw || srChanged || !interpolate || cut || drift.cut ||
            (detached && (!newInput || hadCorrection!=s.corrected))) {
            if (previousOutput || intermediate) clearPair();
        }
        Cadence::Plan plan;
        const auto budget=std::chrono::milliseconds(std::clamp(config.generationBudgetMs,0,100));
        const auto limit=budget.count() ? acquiredAt+budget : Clock::time_point::max();
        if (previousOutput && (wantFsr ? fsrPair && displayMap : localFg && analysis.vectors && distinct)) {
            if (beforeCopy>=refreshAfter) {
                displayHz=refreshHz(port.window);
                refreshAfter=beforeCopy+2s;
            }
            const double elapsed=std::chrono::duration<double,std::milli>(beforeCopy-acquiredAt).count();
            const double gpuEstimate=finalBatch ? s.gpuMs : gpu.elapsedMs()-gpuStart;
            double unexpected=double(missed);
#ifdef LENS_STUDIO_PROBES
            // One update per pair was deliberately excluded. Preserve the
            // full duplication loss counter in the CSV, including this one.
            if (port.testSample30 && unexpected>=1.) --unexpected;
#endif
            plan=cadence.next(wantFsr ? 2 : config.mfg,double(stamp)/10000.,intervalMs,displayHz,unexpected,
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
            if (auto* mask=mixer.autoHudState()) remember(gpu,batch,available.autoHud,mask);
            else available.autoHud.Reset();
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
            reportGeneration();
            FrameSample event{};
            event.interrupted=true;
            event.frame=s.frames;
            event.completedMs=std::chrono::duration<double,std::milli>(Clock::now().time_since_epoch()).count();
            event.directGpu=s.directGpu;
            annotate(event);
            event.sourceWidth=w;
            event.sourceHeight=h;
            event.width=s.width;
            event.height=s.height;
            event.passes=passes;
            event.decoupled=detached;
            event.estimatedDepth=effect && config.estimatedDepth;
            event.evaluations=evaluated ? (detached ? anchor.passes : passes) : 0;
            event.generated=generated;
            event.cancelledGenerated=seedTextures ? 0 : plan.frames-1-generated;
            event.submissions=gpu.submissions()-listsAtStart;
            event.lossDelta=distinct ? missed : 0;
            record(event,changedSeries);
            log<<"mfg.interrupted series="<<event.series<<" generated="<<generated
               <<" cancelled="<<event.cancelledGenerated<<" evaluations="<<event.evaluations<<'\n';
        };
        Clock::time_point realDue{};
        if (plan.frames>1) {
            // SR already populated the display map. Otherwise append depth to
            // this submission only when an AMD midpoint can actually fit.
            if (wantFsr && !shareDepth && !displayDepthRecorded)
                outputDepth.record(batch,raw,displayMap);
            timed=gpu.finish();
            if (snapshot) {
                neural->submit(spare,config,s.width,s.height,capacity.width,capacity.height,jobPasses,content,stamp);
                policy.submitted();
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
                current=presentBetween(raw,target,analysis.vectors,plan,generated,synthesisMs,limit,
                                       wantFsr ? displayMap : nullptr,intervalMs,realDue);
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
        if (fsr && !fsrEvaluated) fsr->invalidate();
        if (interpolate) remember(gpu,batch,previousOutput,target);
        if (wantFsr) remember(gpu,batch,previousRaw,raw);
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
        const auto copyEnd=Clock::now();
        if (realDue!=Clock::time_point{}) waitBetween(realDue,limit);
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
        if (snapshot) {
            neural->submit(spare,config,s.width,s.height,capacity.width,capacity.height,jobPasses,content,stamp);
            policy.submitted();
        }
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
            if (fixedPair && !s.directGpu && !s.desktopDuplication)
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
            handoff.reset=srChanged || cut || drift.cut || !s.nativeLast || (detached && hadCorrection!=s.corrected);
#ifdef LENS_STUDIO_PROBES
            handoff.pixels=port.testFgPixels;
            handoff.peer=port.testFocusPeer;
#endif
        }
#endif
        if (!staged) s.age = s.frozen ? 0. : ageMs(stamp);
#ifdef LENS_STUDIO_PROBES
        if (port.testPresentation && !staged)
            flipProbe.nativeObservedBeforeReal=output->observedId(&flipProbe.nativeRefreshBeforeReal);
#endif
        const auto tick=GetTickCount64();
        LARGE_INTEGER qpc{};
        QueryPerformanceCounter(&qpc);
        const auto flipStart=Clock::now();
        if (!staged) s.postAcquireMs=s.frozen ? 0. : std::chrono::duration<double,std::milli>(flipStart-acquiredAt).count();
#ifdef LENS_DLSSG
        if (fgMap && native) native->beforePresent();
#endif
        const bool presented=!staged && output->flip();
#ifdef LENS_STUDIO_PROBES
        if (port.testPresentation && presented) flipProbe.nativeRealId=output->lastPresentId();
#endif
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
        if (!staged) {
            // Streamline reports its total in afterPresent(). Local interpolation
            // counts each accepted intermediate before sending the real frame.
#ifdef LENS_DLSSG
            if (fgMap && presented && s.nativeLast && s.nativeLast<=nativeMode)
                reportGeneration(FrameGenerator::Nvidia,s.nativeLast);
            else
#endif
            if (interpolate && presented)
                reportGeneration(wantFsr ? FrameGenerator::Fsr : FrameGenerator::Local,1u+unsigned(generated));
            else reportGeneration();
        }
        const double renderMs=gpu.elapsedMs()-gpuStart+bypassGpuMs;
        const double scaleInterval=distinct && !s.frozen && !setup && !cut &&
            (calibrate || adaptiveRate || (autoScale && (!detached || evaluated))) ? intervalMs : 0.;
        const auto frameMs=std::chrono::duration<double,std::milli>(flipped-start).count();
        // Replacing pixels at the same instant invalidates motion, but keep
        // the rolling cost window.
        const bool resetStats = setup || cut || (resetLive && !repeatedStamp);
        const bool updateMemory = resetStats || redraw || (detached && evaluated && !newInput);
        resetLive = redraw = false;
        if (newInput) lastSourceAt=acquiredAt;
        if (distinct) droppedAtCapture=s.dropped;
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
        if (now - stats >= 500ms || !s.ram || updateMemory) {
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
                generated,evaluated ? (detached ? anchor.passes : passes) : 0,s.reused,synthesisMs};
        const auto ms=[](auto duration){return std::chrono::duration<double,std::milli>(duration).count();};
        annotate(sample);
        sample.completedMs=ms(flipped.time_since_epoch());
        sample.captureMs=ms(acquiredAt-start);
        sample.afterAcquireMs=ms(flipStart-acquiredAt);
        // Keep intentional FSR pacing out of final_batch_ms as before.
        sample.copyMs=ms((realDue==Clock::time_point{} ? flipStart : copyEnd)-copyStart);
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
        // Detached rendering and FSR measure change without the short vectors.
        if ((analysis.vectors || fsrPair || (detached && !resetStats && !repeatedStamp)) && distinct && !cut) {
            sample.sourceChange=analysis.score;
            sample.sourceActivity=analysis.activity;
            sample.batchedMotion=batchMotion;
        }
#ifdef LENS_DLSSG
        if (fgMap && !staged) sample.nativeFactor=nativeMode;
        if (inspectPixels) sample.fgMinDifference=fgPixels.minimumDifference(nativeMode,!generated);
        if (wantFsr && port.testFgPixels && generated)
            sample.fgMinDifference=fgPixels.minimumDifference(2,false,true);
#endif
        if (port.testPresentation && !staged) {
            sample.nativeMidId=flipProbe.nativeMidId;
            sample.nativeRealId=flipProbe.nativeRealId;
            sample.nativeObservedStart=flipProbe.nativeObservedStart;
            sample.nativeObservedBeforeMid=flipProbe.nativeObservedBeforeMid;
            sample.nativeObservedBeforeReal=flipProbe.nativeObservedBeforeReal;
            sample.nativeRefreshStart=flipProbe.nativeRefreshStart;
            sample.nativeRefreshBeforeMid=flipProbe.nativeRefreshBeforeMid;
            sample.nativeRefreshBeforeReal=flipProbe.nativeRefreshBeforeReal;
            if (generated && flipProbe.nativeMidId) sample.nativeFirstMs=ms(probeMid-acquiredAt);
        }
        checkProbe(raw,target);
        if (port.testAutoHud && sample.fresh && (presented || staged))
            hudProbe.sample(gpu,mixer.autoHudState(),raw,target,s.frames,cache,log,port.testHudCrop);
        // Only explicit RGB comparisons against small UI fixtures need a copy.
        // Keep full-size desktop output and normal Live frames on the GPU.
        if (port.testReadback && presented && w<=640 && h<=420) s.image=pixels(target);
        else s.image.reset();
#endif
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
            account(sample,0.,scaleInterval,resetStats);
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
            s.fastAvailable=fastNetwork=fastOffered=ModelFile::offersFast(host.model_);
            forgetInput(false,"Connexion à l’écran…");
            resetLive = true;
            redraw = true;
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
                    config.compareLive != host.settings_.compareLive ||
                    config.autoHud!=host.settings_.autoHud || config.protectHud!=host.settings_.protectHud ||
                    config.hudCount!=host.settings_.hudCount ||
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
#ifdef LENS_DISABLE_LOCAL_FG
    // A legacy request cannot turn on local frame generation in production.
    // Half Rate and detached NR still need the independent synthesis paths.
    settings_.mfg=1;
#endif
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
