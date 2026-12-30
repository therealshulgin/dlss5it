#pragma once

#include "gpu.hpp"
#include <memory>

namespace lens {

// One worker, one interop device. No active session is retained on stop.
class CaptureContext {
    friend class Capture;
    struct Shared;
    Gpu& gpu_;
    const bool managedReads_;
    std::shared_ptr<Shared> device_;
    std::shared_ptr<Shared> acquire();
public:
    // Opt in only if every crop read is submitted with Gpu::submit/finish.
    // A caller using the native queue directly needs the full handshake.
    explicit CaptureContext(Gpu& gpu, bool managedReads=false) : gpu_(gpu),managedReads_(managedReads) {}
    CaptureContext(const CaptureContext&)=delete;
    CaptureContext& operator=(const CaptureContext&)=delete;
    void reset() { device_.reset(); }
};

// Create, poll and destroy on a single MTA thread. Coordinates are physical
// screen pixels. Gpu and its direct queue must outlive the capture session.
class Capture {
public:
    // Desktop Duplication is opt-in for a local monitor only. The caller
    // must keep its output excluded from capture whichever backend runs.
    Capture(CaptureContext& context, HMONITOR monitor, bool preferDuplication=false);
    Capture(CaptureContext& context, HWND target, bool cropFrame = false, bool preferDirect = true);
    ~Capture();

    // For a monitor supply a crop inside it. For a window supply its complete
    // client rectangle mapped to the screen, even if partially off-screen.
    // With cropFrame, supply any non-empty rectangle inside the visible
    // DWM frame instead. The title bar and visible borders are included.
    // True for a new crop or a valid change of placement. Monitor updates
    // known to lie outside the DXGI crop update its private snapshot only.
    // While a resize is pending, poll returns false, texture() is null
    // and time100ns() is zero.
    // Submit reads on gpu.queue() and return the resource to COMMON before
    // polling again. The borrowed pointer expires on next poll or destruction.
    bool poll(RECT screenRect);
    // Keep at most one recent frame pending without replacing the
    // frozen source texture being compared in a paused live loop.
    void refreshPending();
    // Nonblocking. Preserve the published crop and any arriving frame.
    bool framePending();
    ID3D12Resource* texture() const;
    int64_t time100ns() const;
    // Per Capture, zero before the first copy. Advances when the visible
    // texture is rewritten, even at the same timestamp. A placement-only
    // poll or a pending frame leaves it unchanged. Read with texture().
    uint64_t contentSerial() const;
    uint64_t dropped() const;
    bool directGpu() const;
    bool desktopDuplication() const;
#ifdef LENS_STUDIO_PROBES
    struct DesktopStats {
        uint64_t fullCopies=0,partialCopies=0,partialPixels=0,outside=0;
    };
    DesktopStats desktopStats() const;
    void simulateDuplicationLoss();
#endif
    void waitForFrame(DWORD ms) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lens
