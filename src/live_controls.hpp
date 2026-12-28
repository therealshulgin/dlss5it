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
