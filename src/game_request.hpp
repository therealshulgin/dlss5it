#pragma once

#include "gpu_feed.hpp"

namespace lens::feed {
// A lifetime hint for opt-in producers. The reader owns the only persistent
// handle. Closing the capture or exiting the process withdraws its request.
// The existing feed identity and same-user checks still apply to every image.
inline std::wstring requestName(HWND window, LUID gpu, UINT width, UINT height) {
    return std::format(L"Local\\DLSS5IT.Request.1.{}.{}.{:08x}{:08x}.{}x{}",
                       detail::owner(window),uintptr_t(window),UINT(gpu.HighPart),gpu.LowPart,width,height);
}

class GameRequest {
    detail::Handle event_;
    HWND window_=nullptr;
    UINT width_=0, height_=0;
public:
    void clear() noexcept {
        if (event_.value) CloseHandle(std::exchange(event_.value,nullptr));
    }
    // Each Capture has a fixed D3D11 device. A game rendering at another
    // resolution or on another adapter need not convert or copy any pixels.
    void update(HWND window, ID3D11Device* device, UINT width, UINT height) noexcept {
        if (event_.value && window_==window && width_==width && height_==height) return;
        clear();
        window_=window;
        width_=width;
        height_=height;
        try {
            const auto name=requestName(window,detail::adapter(device),width,height);
            event_.value=CreateEventW(nullptr,TRUE,FALSE,name.c_str());
        } catch (...) {
            // A failed hint must never prevent ordinary Windows capture.
        }
    }
};

inline bool requested(HWND window, LUID gpu, UINT width, UINT height) {
    detail::Handle event;
    event.value=OpenEventW(SYNCHRONIZE,FALSE,requestName(window,gpu,width,height).c_str());
    return event.value!=nullptr;
}
} // namespace lens::feed
