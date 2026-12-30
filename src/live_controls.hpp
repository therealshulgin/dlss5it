#pragma once
#include "preferences.hpp"

namespace lens {
// Going back and stopping capture must still work while the underlay is
// minimized. Only lock and freeze depend on receiving usable pixels.
struct LiveControls {
    bool lockOrHide, switchFullscreen, freeze;
    constexpr LiveControls(ViewMode mode,bool ready)
        : lockOrHide(ready || mode==ViewMode::Track),
          switchFullscreen(ready || mode!=ViewMode::Free), freeze(ready) {}
};

// Keep the stored generator independent from session-only NVIDIA overrides
// and temporary AMD unavailability. Legacy developer profiles can carry a
// local factor even when the public panel has no local interpolation option.
inline FrameGenerator profileGenerator(const Settings& settings) {
    if (settings.fsr) return FrameGenerator::Fsr;
    if (settings.mfg==1) return FrameGenerator::Off;
#ifdef LENS_LOCAL_FG
    return FrameGenerator::Local;
#else
    return FrameGenerator::Fsr;
#endif
}

inline FrameGenerator selectedGenerator(const Settings& settings,bool fsrAvailable=true) {
#ifdef LENS_DLSSG
    if (settings.nativeMultiplier>1) return FrameGenerator::Nvidia;
#endif
    const auto engine=profileGenerator(settings);
    return engine==FrameGenerator::Fsr && !fsrAvailable ? FrameGenerator::Off : engine;
}

inline void selectGenerator(Settings& settings,FrameGenerator engine,[[maybe_unused]] unsigned nativeLimit,
                            bool fsrAvailable) {
#ifndef LENS_LOCAL_FG
    if (engine==FrameGenerator::Local) return;
#endif
    if (selectedGenerator(settings)==engine) return;
    if (engine==FrameGenerator::Nvidia) {
#ifdef LENS_DLSSG
        if (nativeLimit>=2) settings.nativeMultiplier=2;
#endif
        return;
    }
    if (engine==FrameGenerator::Fsr && !fsrAvailable) return;
#ifdef LENS_DLSSG
    settings.nativeMultiplier=1;
#endif
    settings.fsr=engine==FrameGenerator::Fsr;
    if (settings.fsr) return;
    if (engine==FrameGenerator::Off) settings.mfg=1;
    else if (settings.mfg==1) settings.mfg=0;
}

// Resolve exactly one generator on a copy. Missing AMD components must not
// erase the preference, enable NVIDIA, or revive the previous local factor.
inline void applyGeneratorSelection(Settings& active,bool fsrAvailable=true) {
    const auto engine=selectedGenerator(active,fsrAvailable);
    active.fsr=engine==FrameGenerator::Fsr;
    if (engine!=FrameGenerator::Local) active.mfg=1;
#ifdef LENS_DLSSG
    if (engine!=FrameGenerator::Nvidia) {
        active.nativeMultiplier=1;
        active.nativeAdaptive=active.nativeParallel=false;
    }
#endif
}

inline bool showIndicators(const Status& state,bool current,bool visible,bool dragging) {
    // Export failures do not affect either the render or its indicators.
    return current && visible && !dragging && !state.deviceLost && state.error.empty();
}

inline bool effectIndicator(ViewMode mode,const Settings& settings,const Status& state) {
    // A detached chain may still be running, or its last correction may
    // have expired. In both cases the current output is the raw source.
    return mode!=ViewMode::Free && settings.effect && state.livePasses>0 &&
           !state.sizeBlocked && !state.presentRejected && (!state.decoupled || state.corrected);
}
} // namespace lens
