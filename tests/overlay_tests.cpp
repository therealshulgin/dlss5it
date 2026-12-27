// Opt-in Windows geometry probe. Use real HWNDs with an empty list of
// candidate windows, no visible shell, no hotkeys and no screen capture.
#include "live_controls.hpp"
#include <iostream>
#include <windowsx.h>
#include <dwmapi.h>

namespace {
BOOL hiddenPosition(HWND w,HWND after,int x,int y,int width,int height,UINT flags) {
    return SetWindowPos(w,after,x,y,width,height,flags & ~UINT(SWP_SHOWWINDOW));
}
BOOL emptyDesktop(WNDENUMPROC,LPARAM) { return TRUE; }
BOOL ignoreKey(HWND,int,UINT,UINT) { return TRUE; }
BOOL releaseKey(HWND,int) { return TRUE; }
}
#define RegisterHotKey ignoreKey
#define UnregisterHotKey releaseKey
#define SetWindowPos hiddenPosition
#define EnumWindows emptyDesktop
#include "overlay.hpp"
#undef EnumWindows
#undef SetWindowPos
#undef UnregisterHotKey
#undef RegisterHotKey

int main() try {
    using namespace lens;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HWND panel=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"",WS_POPUP,0,0,10,10,
                                nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if (!panel) throw std::runtime_error("Hidden owner unavailable");
    {
        Overlay lens(panel);
        lens.open(nullptr,true,true);
        const auto initial=lens.manualRect();
        if (IsRectEmpty(&initial)) throw std::runtime_error("Missing floating rectangle");
        for (int i=0;i<3;i++) {
            lens.fullscreen();
            lens.syncUnderlay();
            Status state;
            const LiveControls controls(ViewMode::Monitor,lens.current(state));
            if (!lens.full() || !lens.suspended() || lens.view().target || !controls.switchFullscreen ||
                controls.freeze || controls.lockOrHide || lens.action(712)!=2)
                throw std::runtime_error("Back unavailable while waiting for a source");
            lens.fullscreen();
            RECT physical{};
            const auto restored=lens.manualRect();
            if (!GetWindowRect(lens.handle(),&physical) || !EqualRect(&physical,&initial) ||
                !EqualRect(&restored,&initial) || lens.full() || lens.following() ||
                IsIconic(panel) || IsWindowVisible(lens.handle()))
                throw std::runtime_error("Back failed to restore the floating window");
        }
        std::cout<<"B3 suspended full screen -> Back restored "
                 <<initial.right-initial.left<<" x "<<initial.bottom-initial.top<<" three times\n";
    }
    DestroyWindow(panel);
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
