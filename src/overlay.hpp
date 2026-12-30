#pragma once
#include "resource.h"
#include "shortcut.hpp"
#include "studio.hpp"
#include <windowsx.h>
#include <dwmapi.h>
#include <algorithm>
#include <stdexcept>

namespace lens {
// Load the matching artwork for each monitor. User32 owns the shared handles.
inline void setAppIcons(HWND window,UINT dpi) {
    const auto instance=GetModuleHandleW(nullptr);
    auto apply=[&](WPARAM kind,int metric) {
        const auto size=GetSystemMetricsForDpi(metric,dpi);
        const auto icon=LoadImageW(instance,MAKEINTRESOURCEW(IDI_DLSS5IT),IMAGE_ICON,size,size,LR_SHARED);
        if (icon) SendMessageW(window,WM_SETICON,kind,reinterpret_cast<LPARAM>(icon));
    };
    apply(ICON_SMALL,SM_CXSMICON);
    apply(ICON_BIG,SM_CXICON);
}

class Overlay {
    HWND panel = nullptr;
    HWND hwnd = nullptr;
    HWND shell = nullptr;
    BYTE alpha = 255;
    LONG inset = 0;
    bool movingShell = false;
    HWND target = nullptr;
    HWND previousTarget = nullptr;
    RECT restored{};
    RECT tracked{};
    // In a screen share, the native window may extend beyond the single
    // application being captured. Keep its size independent of the renderer.
    bool shared = false;
    HWND underneath = nullptr;
    RECT floatingBox{}, cropBox{}, sourceBox{};
    ULONGLONG nextScan = 0;
    bool paused = false;
    uint64_t generation = 0;
    ULONGLONG settle = 0;
    bool dragging = false;
    bool active_ = false, locked_ = false, full_ = false;
    bool passKeys_ = false, effectKey_ = false;
    static constexpr int stopKey = 710, lockKey = 711, fullKey = 712, freezeKey = 713;
    static constexpr int moreKey = 714, fewerKey = 715, toggleKey = 716;
    static constexpr int alternateToggle = 717;
    int toggleId = toggleKey;
    Shortcut bound{};

    static RECT monitorRect(HMONITOR screen) {
        MONITORINFO m{};
        m.cbSize = sizeof(m);
        if (!GetMonitorInfoW(screen,&m)) return {};
        return m.rcMonitor;
    }

    // Keep the OS caption and resize borders separate from the DXGI client.
    // Alpha zero must leave the title and close button operable. Colour-key
    // only this empty GDI client, never pixels in a game or the NR output.
    static constexpr COLORREF shellKey=RGB(1,2,3);
    static LRESULT CALLBACK shellProc(HWND window,UINT msg,WPARAM w,LPARAM l) {
        auto* p=reinterpret_cast<Overlay*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if (msg==WM_NCCREATE) {
            p=static_cast<Overlay*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));
        }
        if (!p) return DefWindowProcW(window,msg,w,l);
        switch (msg) {
        case WM_DPICHANGED: setAppIcons(window,LOWORD(w)); break;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_CLOSE: PostMessageW(p->panel,WM_HOTKEY,stopKey,0); return 0;
        case WM_NCLBUTTONDBLCLK: if (w==HTCAPTION) return 0; break;
        case WM_NCHITTEST: {
            const auto part=DefWindowProcW(window,msg,w,l);
            return part==HTCLIENT ? HTTRANSPARENT : part;
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            const auto dc=BeginPaint(window,&ps);
            SetDCBrushColor(dc,shellKey);
            FillRect(dc,&ps.rcPaint,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            EndPaint(window,&ps);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* m=reinterpret_cast<MINMAXINFO*>(l);
            RECT r{0,0,192,144};
            AdjustWindowRectExForDpi(&r,shellStyle,FALSE,shellEx,GetDpiForWindow(window));
            m->ptMinTrackSize={r.right-r.left,r.bottom-r.top};
            return 0;
        }
        case WM_ENTERSIZEMOVE:
            if (p->editing()) {
                p->movingShell=p->dragging=true;
                SetLayeredWindowAttributes(p->hwnd,0,0,LWA_ALPHA);
                SendMessageW(p->panel,geometryChanged,0,0);
            }
            break;
        case WM_EXITSIZEMOVE:
            if (p->movingShell) {
                p->movingShell=false;
                if (p->editing()) {
                    auto r=clientOnScreen(window);
                    r.top-=p->inset;
                    p->position(r);
                    p->finishMove();
                }
            }
            break;
        }
        return DefWindowProcW(window,msg,w,l);
    }

    static RECT clientOnScreen(HWND win) {
        RECT r{};
        GetClientRect(win,&r);
        MapWindowPoints(win,nullptr,reinterpret_cast<POINT*>(&r),2);
        return r;
    }
    static constexpr DWORD shellStyle=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME;
    static constexpr DWORD shellEx=WS_EX_TOPMOST|WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_APPWINDOW;
    bool editing() const { return active_ && !target && !full_ && !locked_; }
    void alignShell() {
        if (!editing() || movingShell) return;
        const auto crop=manualRect();
        RECT r=crop;
        AdjustWindowRectExForDpi(&r,shellStyle,FALSE,shellEx,GetDpiForWindow(hwnd));
        // At the top edge, allow the caption to overlap the image rather
        // than changing the user's crop or putting the controls off-screen.
        const auto screen=monitorRect(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST));
        inset=std::max(0L,screen.top-r.top);
        r.top+=inset;
        SetWindowPos(shell,HWND_TOPMOST,r.left,r.top,r.right-r.left,r.bottom-r.top,
                     SWP_NOACTIVATE|SWP_SHOWWINDOW);
    }
    void finishMove() {
        dragging=false;
        fit();
        if (shared) resetCrop();
        // Do not stretch the previous result over the new background.
        ++generation;
        ShowWindow(hwnd,SW_HIDE);
        SetLayeredWindowAttributes(hwnd,0,alpha,LWA_ALPHA);
        alignShell();
        SendMessageW(panel,geometryChanged,0,0);
    }

    static LRESULT CALLBACK proc(HWND window, UINT msg, WPARAM w, LPARAM l) {
        auto* p = reinterpret_cast<Overlay*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            p = static_cast<Overlay*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));
        }
        if (!p) return DefWindowProcW(window,msg,w,l);
        switch (msg) {
        case WM_NCCALCSIZE: return 0;
        case WM_DPICHANGED:
            // Screen coordinates always describe an unscaled physical crop.
            if (p->active_) PostMessageW(p->panel,WM_DISPLAYCHANGE,0,0);
            return 0;
        case WM_ERASEBKGND: return 1;
        case WM_CLOSE: PostMessageW(p->panel,WM_HOTKEY,stopKey,0); return 0;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_ENTERSIZEMOVE:
            if (p->editing()) {
                p->dragging = true;
                SetLayeredWindowAttributes(window,0,0,LWA_ALPHA);
                SendMessageW(p->panel,geometryChanged,0,0);
            }
            break;
        case WM_WINDOWPOSCHANGED:
            if (p->dragging && !p->movingShell) p->alignShell();
            break;
        case WM_EXITSIZEMOVE:
            if (p->dragging && p->editing()) p->finishMove();
            break;
        case WM_GETMINMAXINFO: {
            auto* m = reinterpret_cast<MINMAXINFO*>(l);
            m->ptMinTrackSize = p->target ? POINT{64,64} : POINT{192,144};
            return 0;
        }
        case WM_NCHITTEST: {
            if (p->locked_ || p->target || p->full_ || p->shared) return HTTRANSPARENT;
            RECT r{};
            GetWindowRect(window,&r);
            const int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
            const bool left = x < r.left+12, right = x >= r.right-12;
            const bool top = y < r.top+12, bot = y >= r.bottom-12;
            if (left) return top ? HTTOPLEFT : bot ? HTBOTTOMLEFT : HTLEFT;
            if (right) return top ? HTTOPRIGHT : bot ? HTBOTTOMRIGHT : HTRIGHT;
            return top ? HTTOP : bot ? HTBOTTOM : HTCAPTION;
        }
        case WM_NCLBUTTONDBLCLK: return 0;
        }
        return DefWindowProcW(window,msg,w,l);
    }

    void position(RECT r) {
        SetWindowPos(hwnd,HWND_TOPMOST,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE);
    }
    // The title and the rendered image are two independent, non-activating
    // windows. An app with its own always-on-top mode can rise above both.
    // Repair their order only when necessary, without changing input focus.
    void pinFloating(bool opening=false) {
        constexpr UINT flags=SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE;
        auto topmost=[](HWND w) { return (GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0; };
        if (topmost(panel)) SetWindowPos(panel,HWND_NOTOPMOST,0,0,0,0,flags);
        const bool image=IsWindowVisible(hwnd)!=FALSE;
        if (!image && !editing()) return;
        const auto front=GetForegroundWindow();
        bool raise=opening || (image && !topmost(hwnd)) || (editing() && !topmost(shell));
        if (!raise && ((front && front!=shell && front!=hwnd && topmost(front)) ||
                       (underneath && topmost(underneath)))) {
            struct Order { HWND lens, app, source; bool covered=false; };
            Order order{image ? hwnd : shell,front,underneath};
            EnumWindows([](HWND w,LPARAM data)->BOOL {
                auto& z=*reinterpret_cast<Order*>(data);
                if (w==z.app || w==z.source) z.covered=true;
                return w!=z.lens && !z.covered;
            },reinterpret_cast<LPARAM>(&order));
            raise=order.covered;
        }
        if (!raise) return;
        if (image) SetWindowPos(hwnd,HWND_TOPMOST,0,0,0,0,flags);
        if (opening) alignShell();
        else if (editing()) SetWindowPos(shell,HWND_TOPMOST,0,0,0,0,flags);
    }
    void orderForEditing() {
        if (target || full_) {
            // These overlays are click-through and can cover the entire panel.
            SetWindowPos(panel,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        } else pinFloating(true);
    }
    void fit() {
        RECT r{};
        GetWindowRect(hwnd,&r);
        const auto m = monitorRect(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST));
        const auto w = std::min(r.right-r.left,m.right-m.left);
        const auto h = std::min(r.bottom-r.top,m.bottom-m.top);
        const auto x = std::clamp(r.left,m.left,m.right-w);
        const auto y = std::clamp(r.top,m.top,m.bottom-h);
        position({x,y,x+w,y+h});
    }
    void resetCrop() {
        GetWindowRect(hwnd,&floatingBox);
        underneath=nullptr;
        cropBox=sourceBox={};
        paused=true;
        nextScan=0;
    }
    void placeBesidePanel() {
        RECT r{},controls{},overlap{};
        if (!GetWindowRect(hwnd,&r) || !GetWindowRect(panel,&controls) ||
            !IntersectRect(&overlap,&r,&controls)) return;
        const auto m=monitorRect(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST));
        const auto gap=MulDiv(16,GetDpiForWindow(hwnd),96);
        const LONG width=r.right-r.left;
        if (controls.left-m.left>=width+gap*2) OffsetRect(&r,controls.left-gap-r.right,0);
        else if (m.right-controls.right>=width+gap*2) OffsetRect(&r,controls.right+gap-r.left,0);
        else return;
        position(r);
    }
    struct Underlay {
        RECT area;
        HWND controls, current;
        HWND window=nullptr;
        RECT frame{}, crop{};
        bool behindControls=false;
    };
    static BOOL CALLBACK findUnderlay(HWND win,LPARAM data) {
        auto& hit=*reinterpret_cast<Underlay*>(data);
        DWORD pid=0, cloaked=0;
        const POINT center{(hit.area.left+hit.area.right)/2,(hit.area.top+hit.area.bottom)/2};
        if (win==hit.controls && !IsIconic(win) && IsWindowVisible(win)) {
            RECT r{};
            // Moving the controls under an active lens must not blank its
            // source. Never discover a new window hidden behind the controls.
            if (GetWindowRect(win,&r) && PtInRect(&r,center)) {
                hit.behindControls=true;
                return hit.current && !hit.window;
            }
        }
        if (hit.behindControls && win!=hit.current) return TRUE;
        if (!IsWindowVisible(win) || IsIconic(win) || !GetWindowThreadProcessId(win,&pid) ||
            pid==GetCurrentProcessId() || win==GetShellWindow() ||
            (GetWindowLongPtrW(win,GWL_EXSTYLE)&(WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE)))
            return TRUE;
        RECT frame{},crop{};
        if (FAILED(DwmGetWindowAttribute(win,DWMWA_EXTENDED_FRAME_BOUNDS,&frame,sizeof(frame))) ||
            !IntersectRect(&crop,&hit.area,&frame) || crop.right-crop.left<64 || crop.bottom-crop.top<64 ||
            (SUCCEEDED(DwmGetWindowAttribute(win,DWMWA_CLOAKED,&cloaked,sizeof(cloaked))) && cloaked))
            return TRUE;
        wchar_t kind[256]{};
        if (!GetClassNameW(win,kind,256)) return TRUE;
        for (auto ignored : {L"DLSS5IT.Studio",L"DLSS5IT.Floating",L"DLSS5IT.Lens",L"Progman",
                             L"WorkerW",L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd"})
            if (!wcscmp(kind,ignored)) return TRUE;
        // Prefer the top application at the center. A partial overlap with
        // the desktop still works, leaving the rest of the client clear.
        const bool centered=PtInRect(&crop,center)!=FALSE;
        if (centered || !hit.window) {
            hit.window=win;
            hit.frame=frame;
            hit.crop=crop;
        }
        return !centered && !hit.behindControls;
    }
public:
    static constexpr UINT geometryChanged = WM_APP + 1;
    explicit Overlay(HWND owner) : panel(owner) {
        const auto instance = GetModuleHandleW(nullptr);
        WNDCLASSW cls{};
        cls.lpfnWndProc = proc;
        cls.hCursor = LoadCursorW(nullptr,IDC_SIZEALL);
        cls.hInstance = instance;
        cls.lpszClassName = L"DLSS5IT.Lens";
        RegisterClassW(&cls);
        const auto m = monitorRect(MonitorFromWindow(panel,MONITOR_DEFAULTTONEAREST));
        int size = std::min({640L,m.bottom-m.top-80,m.right-m.left-80});
        hwnd = CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_LAYERED,
              cls.lpszClassName,L"DLSS5IT",WS_POPUP|WS_THICKFRAME,
              m.left+40, m.top+48,size,size,nullptr,nullptr,instance,this);
        if (!hwnd) throw std::runtime_error("Fenêtre de lentille indisponible");
        SetLayeredWindowAttributes(hwnd,0,255,LWA_ALPHA);
        const DWM_WINDOW_CORNER_PREFERENCE corner=DWMWCP_DONOTROUND;
        const COLORREF border=DWMWA_COLOR_NONE;
        DwmSetWindowAttribute(hwnd,DWMWA_WINDOW_CORNER_PREFERENCE,&corner,sizeof(corner));
        DwmSetWindowAttribute(hwnd,DWMWA_BORDER_COLOR,&border,sizeof(border));
        cls.lpfnWndProc=shellProc;
        cls.lpszClassName=L"DLSS5IT.Floating";
        cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        RegisterClassW(&cls);
        shell=CreateWindowExW(shellEx,cls.lpszClassName,L"DLSS5IT",shellStyle,
              m.left,m.top,size,size,nullptr,nullptr,instance,this);
        if (!shell || !SetLayeredWindowAttributes(shell,shellKey,255,LWA_COLORKEY)) {
            if (shell) DestroyWindow(shell);
            DestroyWindow(hwnd);
            throw std::runtime_error("Fenêtre flottante indisponible");
        }
        setAppIcons(shell,GetDpiForWindow(shell));
        const BOOL useDark=TRUE;
        const COLORREF outline=RGB(249,153,246);
        const COLORREF caption=RGB(11,14,16);
        DwmSetWindowAttribute(shell,DWMWA_USE_IMMERSIVE_DARK_MODE,&useDark,sizeof(useDark));
        DwmSetWindowAttribute(shell,DWMWA_CAPTION_COLOR,&caption,sizeof(caption));
        DwmSetWindowAttribute(shell,DWMWA_BORDER_COLOR,&outline,sizeof(outline));
        DwmSetWindowAttribute(shell,DWMWA_WINDOW_CORNER_PREFERENCE,&corner,sizeof(corner));
    }
    ~Overlay() { hide(); DestroyWindow(shell); DestroyWindow(hwnd); }
    void setOpacity(int percent) {
        const auto value=BYTE((std::clamp(percent,0,100)*255+50)/100);
        if (alpha==value) return;
        alpha=value;
        if (!dragging) SetLayeredWindowAttributes(hwnd,0,value,LWA_ALPHA);
    }
#ifdef LENS_UI_TEST
    HWND shellHandle() const { return shell; }
#endif
    bool active() const { return active_; }
    bool locked() const { return locked_; }
    bool full() const { return full_; }
    bool fromWindow() const { return full_ && previousTarget; }
    bool passKeys() const { return passKeys_; }
    bool effectKey() const { return effectKey_; }
    bool captureSafe() const {
        for (auto win : {panel,hwnd,shell}) {
            DWORD affinity=0;
            if (!GetWindowDisplayAffinity(win,&affinity) ||
                affinity!=DWORD(shared ? WDA_NONE : WDA_EXCLUDEFROMCAPTURE)) return false;
        }
        return true;
    }
    RECT manualRect() const {
        if (target || full_) return restored;
        if (shared) return floatingBox;
        RECT r{};
        GetWindowRect(hwnd,&r);
        return r;
    }
    void restoreManual(RECT box) {
        if (active_ || IsRectEmpty(&box)) return;
        position(box);
        fit();
    }
    void displayChanged() {
        if (!active_) return;
        ++generation;
        ShowWindow(shell,SW_HIDE);
        ShowWindow(hwnd,SW_HIDE);
        if (target) { tracked={}; paused=true; }
        else {
            if (full_) position(monitorRect(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST)));
            else {
                if (shared) position(floatingBox);
                fit();
            }
            if (shared) resetCrop();
            alignShell();
        }
    }
    void syncUnderlay() {
        if (!active_ || target || dragging || GetTickCount64()<nextScan) return;
        nextScan=GetTickCount64()+33;
        if (!full_) pinFloating();
        if (!shared) return;
        Underlay hit{floatingBox,full_ ? nullptr : panel,paused ? nullptr : underneath};
        EnumWindows(findUnderlay,reinterpret_cast<LPARAM>(&hit));
        if (underneath==hit.window && EqualRect(&cropBox,&hit.crop)) {
            if (EqualRect(&sourceBox,&hit.frame)) return;
            // A translation under a fixed crop only changes the texture
            // offset. Recompute it without hiding either topmost window.
            if (!paused && !full_ && sourceBox.right-sourceBox.left==hit.frame.right-hit.frame.left &&
                sourceBox.bottom-sourceBox.top==hit.frame.bottom-hit.frame.top) {
                sourceBox=hit.frame;
                ++generation;
                return;
            }
        }
        ShowWindow(hwnd,SW_HIDE);
        ++generation;
        underneath=hit.window;
        sourceBox=hit.frame;
        cropBox=hit.crop;
        paused=!underneath;
        if (!paused) position(cropBox);
        alignShell();
    }
    // Keep the caption usable if the application underneath cannot deliver
    // frames. A different window or a placement change will retry capture.
    void pauseCrop() {
        paused=true;
        ++generation;
        ShowWindow(hwnd,SW_HIDE);
        alignShell();
    }
    bool following() const { return target != nullptr; }
    bool suspended() const { return paused; }
    bool current(const Status& s) const {
        return active_ && !paused && s.live && s.firstFrame && !s.paused && generation==s.generation;
    }
    HWND handle() const { return hwnd; }

    // Reserve the new combination before releasing the old one. When idle,
    // only probe availability, so typing in another app is unaffected.
    bool bindEffect(Shortcut choice) {
        if (!choice.valid()) return false;
        if (effectKey_ && bound==choice) return true;
        const auto id=effectKey_ && toggleId==toggleKey ? alternateToggle : toggleKey;
        if (!RegisterHotKey(panel,id,choice.mods|MOD_NOREPEAT,choice.key)) return false;
        if (!active_) {
            UnregisterHotKey(panel,id);
            return true;
        }
        if (effectKey_) UnregisterHotKey(panel,toggleId);
        toggleId=id;
        bound=choice;
        effectKey_=true;
        return true;
    }

    void open(HWND follow,bool floating,bool forStream,Shortcut choice={}) {
        if (active_) return;
        const UINT mods = MOD_CONTROL|MOD_ALT|MOD_NOREPEAT;
        auto reserve = [&](int id, UINT code, const char* name) {
            if (RegisterHotKey(panel,id,mods,code)) return;
            hide();
            throw std::runtime_error(std::string("Raccourci déjà utilisé. Libérer Ctrl + Alt + ")+name+".");
        };
        reserve(stopKey,'X',"X");
        reserve(lockKey,'L',"L");
        reserve(fullKey,'F',"F");
        reserve(freezeKey,'C',"C");
        // These shortcuts are optional. A conflict must not block opening
        // the lens or prevent use of the panel slider.
        passKeys_ = RegisterHotKey(panel,moreKey,mods,VK_PRIOR)
                 && RegisterHotKey(panel,fewerKey,mods,VK_NEXT);
        if (!passKeys_) UnregisterHotKey(panel,moreKey);
        shared=forStream;
        for (auto win : {panel,hwnd,shell})
            SetWindowDisplayAffinity(win,shared ? WDA_NONE : WDA_EXCLUDEFROMCAPTURE);
        if (!captureSafe()) {
            hide();
            throw std::runtime_error("Windows n’a pas confirmé le mode de capture.");
        }
        active_ = true;
        bindEffect(choice);
        ++generation;
        if (!follow) {
            fit();
            if (shared) {
                if (floating) placeBesidePanel();
                resetCrop();
                SetWindowLongPtrW(hwnd,GWL_EXSTYLE,GetWindowLongPtrW(hwnd,GWL_EXSTYLE)|WS_EX_TRANSPARENT);
            }
            // A visible, draggable title immediately acknowledges the click
            // even while the first neural frame is still being computed.
            if (floating) alignShell();
            return;
        }
        GetWindowRect(hwnd,&restored);
        target=follow;
        tracked={};
        paused=true;
        settle=0;
        SetWindowLongPtrW(hwnd,GWL_EXSTYLE,GetWindowLongPtrW(hwnd,GWL_EXSTYLE)|WS_EX_TRANSPARENT);
        SetWindowPos(hwnd,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_FRAMECHANGED);
    }

    // Position changes need no new texture. During a resize, follow the
    // geometry immediately but wait for a stable size and a matching frame
    // before showing the overlay. Never stretch an old frame over a new area.
    void track(const RECT& box,bool ready) {
        if (!target) return;
        const auto now=GetTickCount64();
        const bool resized=ready && (box.right-box.left!=tracked.right-tracked.left ||
                                     box.bottom-box.top!=tracked.bottom-tracked.top);
        if (!ready || resized) {
            if (!paused) ++generation;
            paused=true;
            if (IsWindowVisible(hwnd)) {
                ShowWindow(hwnd,SW_HIDE);
                if (!ready && !locked_) SetWindowPos(panel,HWND_NOTOPMOST,0,0,0,0,
                    SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
            }
            if (!ready) return;
            if (!IsRectEmpty(&tracked)) settle=now+100;
        }
        if (!EqualRect(&box,&tracked)) {
            if (!SetWindowPos(hwnd,nullptr,box.left,box.top,box.right-box.left,box.bottom-box.top,
                              SWP_NOACTIVATE|SWP_NOZORDER)) {
                paused=true;
                ++generation;
                ShowWindow(hwnd,SW_HIDE);
                return;
            }
            tracked=box;
        }
        if (now>=settle) paused=false;
    }
    void show() {
        if (!active_ || paused || IsWindowVisible(hwnd)) return;
        if (!captureSafe()) {
            PostMessageW(panel,WM_HOTKEY,stopKey,0);
            return;
        }
        ShowWindow(hwnd,SW_SHOWNOACTIVATE);
        if (!locked_) orderForEditing();
    }
    void hide() {
        ShowWindow(shell,SW_HIDE);
        ShowWindow(hwnd,SW_HIDE);
        if (full_ || target) position(restored);
        else if (active_ && shared) position(floatingBox);
        shared=false;
        underneath=nullptr;
        target=nullptr;
        previousTarget=nullptr;
        paused=false;
        full_ = locked_ = active_ = dragging = false;
        movingShell=false;
        alpha=255;
        SetLayeredWindowAttributes(hwnd,0,255,LWA_ALPHA);
        SetWindowLongPtrW(hwnd,GWL_EXSTYLE,GetWindowLongPtrW(hwnd,GWL_EXSTYLE) & ~WS_EX_TRANSPARENT);
        SetWindowPos(panel,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        for (auto win : {panel,hwnd,shell}) SetWindowDisplayAffinity(win,WDA_NONE);
        for (int id = stopKey; id <= fewerKey; ++id) UnregisterHotKey(panel,id);
        if (effectKey_) UnregisterHotKey(panel,toggleId);
        toggleId=toggleKey;
        passKeys_ = effectKey_ = false;
    }
private:
    // Pointer transparency belongs to the output mode. Only a deliberate
    // Hide / Lock action may minimize the panel.
    void interactionStyle() {
        if (locked_ || target || full_) ShowWindow(shell,SW_HIDE);
        LONG_PTR flags = GetWindowLongPtrW(hwnd,GWL_EXSTYLE);
        flags = locked_ || target || full_ || shared ? flags|WS_EX_TRANSPARENT : flags & ~WS_EX_TRANSPARENT;
        SetWindowLongPtrW(hwnd,GWL_EXSTYLE,flags);
        SetWindowPos(hwnd,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_FRAMECHANGED);
    }
public:
    void lock(bool enabled) {
        if (!active_ || dragging) return;
        locked_ = enabled;
        interactionStyle();
        if (enabled) {
            if (target) {
                if (IsIconic(target)) ShowWindowAsync(target,SW_RESTORE);
                SetForegroundWindow(target);
            }
            ShowWindow(panel,target ? SW_SHOWMINNOACTIVE : SW_MINIMIZE);
        }
        else {
            if (IsIconic(panel)) ShowWindow(panel,SW_RESTORE);
            orderForEditing();
        }
    }
    void fullscreen() {
        if (!active_ || dragging) return;
        ShowWindow(shell,SW_HIDE);
        ShowWindow(hwnd,SW_HIDE);
        ++generation;
        if (full_) {
            full_=false;
            target=previousTarget;
            previousTarget=nullptr;
            if (target) {
                paused=true;
                tracked={};
                settle=0;
            } else {
                position(restored);
                fit();
                if (shared) resetCrop();
            }
            interactionStyle();
            if (!locked_) orderForEditing();
            return;
        }
        previousTarget=target;
        if (!target) restored=manualRect();
        target=nullptr;
        paused=false;
        position(monitorRect(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST)));
        full_ = true;
        if (shared) resetCrop();
        interactionStyle();
        if (!locked_) orderForEditing();
    }
    bool preferDirect=true;
    Viewport view() const {
        if (!active_) return {};
        const bool panelVisible=!locked_ && !IsIconic(panel);
        if (target) return {hwnd,nullptr,tracked,false,panelVisible,target,generation,paused,false,shared,preferDirect};
        auto screen = MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST);
        if (shared) return {hwnd,screen,cropBox,dragging,panelVisible,underneath,generation,paused,full_,true,preferDirect};
        const auto rect=clientOnScreen(hwnd);
        return {hwnd,screen,rect,dragging,panelVisible,nullptr,generation,false,full_};
    }
    int action(WPARAM key) const {
        if (key==WPARAM(toggleId)) return 6;
        return key >= stopKey && key <= fewerKey ? int(key)-stopKey : -1;
    }
};
} // namespace lens
