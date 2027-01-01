#pragma once
#include "nr.hpp"
#ifdef LENS_DLSSG
#include "fg_compat.hpp"
#endif
#include "blend.hpp"
#include <array>
#include <algorithm>
#include <thread>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace lens {
namespace fs = std::filesystem;
using Picture = std::shared_ptr<const Image>;
inline constexpr int maxLivePasses = 100;

struct Settings {
    Experiment model;
    float feedback = 1.f;
    float gain = 1.f;
    float split = 0.5f;
    float scale = 1.f;
    bool autoScale = false, halfRate = false;
    bool superResolution = false;
    bool preferDuplication = false, adaptiveCadence = false, autoCalibrate = false;
    bool motionPriority = false;
    bool asyncGpu = false, estimatedDepth = false;
    int targetFps = 60;
    int mfg = 1; // 0 follows monitor refresh, 1 bypasses, 2..6 fixed.
    bool fsr = false; // Live profiles opt in by default. See Profile and applyGeneratorSelection.
#ifdef LENS_DLSSG
    // Experimental, session-only. Never encoded as local interpolation in profiles.
    unsigned nativeMultiplier = 1;
    bool nativeAdaptive = false, nativeParallel = false;
#endif
    int count = 10;
    int livePasses = 1;
    int hz = 5;
    bool temporal = false;
    bool compareLive = false;
    Comparison comparison{};
    int referencePass = 0;
    int reference() const {
        return effect && compareLive && livePasses > 1
            ? std::clamp(referencePass,0,std::min(livePasses,maxLivePasses)-1) : 0;
    }
    bool effect = true;
    bool motion = false, liveLoop = false;
    float liveBeta = .5f;
    bool optical = false, stabilize = false, protectHud = false, opticalQuality = false;
    bool autoHud = false;
    float stability = .6f;
    unsigned hudCount = 1;
    std::array<HudRegion,maxHudRegions> hud{{{0.f,0.f,1.f,.12f}}};
    bool decoupled = false;
    int generationBudgetMs = 0;
    std::span<const HudRegion> regions() const {
        return protectHud && effect && hudCount<=hud.size()
            ? std::span<const HudRegion>(hud.data(),hudCount) : std::span<const HudRegion>{};
    }
};

enum class Task {
    Live, Freeze, SaveLive, CloseLive, Refresh, PauseLive, StepLive, ResetLive, Reinitialize,
#ifdef LENS_STUDIO_PROBES
    Load, Demo, Restart, Step, Run, Loop, Stop, Reset, Review, Export,
#endif
};
struct Request {
    Task task;
    int number = 0;
    fs::path file;
    Request(Task t, int i = 0, fs::path path = {}) : task(t), number(i), file(std::move(path)) {}
};
struct Viewport {
    HWND window = nullptr;
    HMONITOR display = nullptr;
    RECT rect{};
    bool dragging = false;
    bool panelVisible = false; // Show the pass-change badge when controls are hidden.
    HWND target = nullptr;
    uint64_t generation = 0;
    bool paused = false;
    bool full = false;
    bool streaming = false;
    bool preferDirect = true;
#if defined(LENS_STUDIO_PROBES) && defined(LENS_DLSSG)
    // The full-screen probe verifies the identity of this specific game window.
    HWND testFocusPeer = nullptr;
    bool testFgPixels=false;
#endif
#ifdef LENS_STUDIO_PROBES
    // Explicit, small fixture comparisons only. No desktop readback in normal Live.
    bool testReadback = false;
    bool testAutoHud=false, testHudCrop=false;
    bool testSample30=false, testPresentation=false;
#endif
};
enum class SrMode { Off, Unavailable, Native, Unsupported, Paused, Active, Failed };
struct FrameSample {
    uint64_t frame, dropped, tick;
    int64_t presentQpc;
    int64_t stamp;
    double ms, motionMs, gpuMs, age, frameMs, acquireMs;
    int clip;
    unsigned vram, ram, width, height;
    int passes;
    bool cut;
    double beforeCopyMs=0, flipMs=0;
    bool directGpu=false;
    int generated=0, evaluations=0;
    bool reused=false;
    double synthesisMs=0;
    // Wall times are exclusive slices of the worker iteration. GPU time
    // and fence waits overlap them and must not be added to them again.
    uint64_t series=0, submissions=0;
    double captureMs=0, copyMs=0, fenceMs=0, overlapMs=0, depthMs=0;
    double stabilityMs=0, afterAcquireMs=0;
    bool fresh=false, presented=false, asyncGpu=false, estimatedDepth=false;
    uint32_t sourceWidth=0, sourceHeight=0;
    uint64_t lossDelta=0;
    double completedMs=0;
    bool frozen=false, loop=false;
    bool decoupled=false, corrected=false;
    double correctionAgeMs=0, neuralQueueMs=0;
    int cancelledGenerated=0;
    // Work on an interrupted pair, without a final Present or a new frame.
    bool interrupted=false;
    bool desktopDuplication=false, calibrating=false, memoryLimited=false;
    int neuralStride=1, calibratedFps=0;
    int correctionPasses=0;
    bool motionPriority=false;
    bool srRequested=false, srActive=false;
    bool fsrRequested=false, fsrEvaluated=false;
    double fsrMs=0;
    double srMs=0;
#ifdef LENS_STUDIO_PROBES
    float sourceChange=-1, sourceActivity=-1;
    bool batchedMotion=false;
    double fgMinDifference=-1, nativeOverlapMs=0;
    double nativeFirstMs=-1, nativeGapMs=-1;
    bool nativeLateCapture=false, nativeOnWorker=false;
    uint32_t nativeMidId=0,nativeRealId=0,nativeObservedStart=0,nativeObservedBeforeMid=0,nativeObservedBeforeReal=0;
    uint32_t nativeRefreshStart=0,nativeRefreshBeforeMid=0,nativeRefreshBeforeReal=0;
    unsigned nativeFactor=0;
#endif
};
#ifdef LENS_STUDIO_PROBES
struct TestProbe {
    unsigned features=0;
    bool hasVectors=false, stabilized=false;
    RECT screen{};
    int passes=0;
    float split=0;
    uint64_t frame=0;
    unsigned width=0, height=0;
    std::vector<uint8_t> original, displayed;
};
#endif
enum class FrameGenerator { Off, Local, Nvidia, Fsr };
struct Status {
    Picture original, image;
    bool srAvailable=false, srActive=false;
    bool fsrAvailable=false;
    std::string fsrError;
    bool fastAvailable=false; // The model file holds a second network and it was not refused.
    SrMode srMode=SrMode::Off;
    std::string srError;
    double srMs=0;
    bool frozen = false, directGpu = false;
    bool desktopDuplication=false, calibrating=false, memoryLimited=false;
    int neuralStride=1, calibratedFps=0;
    uint64_t savedAt = 0, exportErrorAt = 0;
    std::string source, message, error, exportError;
    bool showExportError(uint64_t now) const { return !exportError.empty() && now-exportErrorAt<6000; }
    bool sizeBlocked = false;
    bool live = false, running = false, loop = false, busy = false, firstFrame = false;
    int step = 0, oldest = 0, latest = 0, goal = 0;
    int livePasses = 0; // Requested pass count, 0 for bypass.
    int correctionPasses = 0; // Actual passes on the displayed detached correction.
    int suggestedPasses = 0; // Consecutive expired results, advisory only.
    int passesDone = 0, passesTarget = 0; // Progress within a slow frame.
    unsigned width = 0, height = 0;
    double ms = 0, fps = 0, age = 0, postAcquireMs = 0;
    float effectiveScale = 1.f;
    bool scaleLimited = false, reused = false;
    // Last complete group reported, independent of the requested generator.
    FrameGenerator activeGenerator = FrameGenerator::Off;
    int activeMultiplier = 1;
    double presentedFps = 0, neuralFps = 0;
    uint64_t generated = 0, inferences = 0;
#ifdef LENS_DLSSG
    bool nativeReady = false, nativeCommunity = false;
    fg::Issue nativeIssue = fg::Issue::none;
    unsigned nativeMax = 1, nativeLast = 0, nativeMinSize = 0;
    unsigned nativeActive = 1, nativeReportedExtraLimit = 0;
    bool nativeDynamic = false, nativeTextures = false;
    bool nativeAdaptive = false, nativeParallel = false;
    uint64_t nativeFrames = 0, nativePresented = 0, nativeExact = 0, nativeInvalid = 0;
#ifdef LENS_STUDIO_PROBES
    uint64_t nativePeerFrames = 0, nativeStarts = 0, nativeCompletedFrame = 0;
#endif
    std::string nativeError;
#endif
    unsigned vram = 0;
    uint64_t frames = 0;
    uint64_t dropped = 0, distinct = 0, iterations = 0, cuts = 0;
    double motionMs = 0, frameMs = 0, gpuMs = 0, p95 = 0;
    bool optical = false, hasVectors = false, stabilized = false;
    double stabilityMs = 0;
    unsigned ram = 0;
    unsigned presentedWidth = 0, presentedHeight = 0;
    bool loopPaused = false;
    bool deviceLost = false;
    uint64_t generation = 0;
    bool paused = false;
    bool decoupled = false, corrected = false;
    bool presentRejected = false;
    double correctionAgeMs = 0;
    uint64_t cancelledGenerated = 0;
};

class Studio {
public:
    enum class FgPath { textures, streamline };
    Studio(fs::path root, fs::path model, FgPath path=FgPath::textures);
    ~Studio();
    void shutdown();
    bool done() const { return done_.load(); }
    void send(Request);
    void update(const Settings&, const Viewport&);
    Status state();
    std::deque<FrameSample> takeMeasurements();
    std::vector<FrameSample> recentMeasurements(std::vector<FrameSample>* earlierInterruptions=nullptr);
    void measureClip(HWND video, UINT markerOffsetY=0) {
        if (video) markerY_=markerOffsetY;
        measureClip_=video;
    }
#ifdef LENS_STUDIO_PROBES
    Studio(fs::path root, fs::path model, unsigned initialRefreshes);
    size_t pendingRequests();
    void probe(RECT region, bool refresh=true);
    std::shared_ptr<const TestProbe> probe();
    void interruptCapture() { interrupt_=true; }
    void simulateDeviceLoss() { simulatedLoss_=true; send(Task::Refresh); }
#endif
private:
    struct Worker;
    void execute();
    fs::path root_, model_;
    const FgPath fgPath_=FgPath::textures;
    std::mutex mutex_;
    std::condition_variable changed_;
    Settings settings_;
    Viewport viewport_;
    Status state_;
    std::deque<Request> requests_;
    std::deque<FrameSample> measurements_;
    uint64_t series_=0, firstSourceSeries_=0;
    bool quit_ = false;
    std::atomic<bool> done_ = false;
    std::atomic<HWND> measureClip_ = nullptr;
    std::atomic<UINT> markerY_ = 0;
#ifdef LENS_STUDIO_PROBES
    RECT sample_{};
    std::shared_ptr<const TestProbe> probe_;
    std::atomic<bool> interrupt_ = false;
    std::atomic<bool> simulatedLoss_ = false;
#endif
    std::thread thread_;
};

} // namespace lens
