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
} // namespace lens
