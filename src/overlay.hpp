#pragma once
#include "studio.hpp"
#include <windowsx.h>
#include <algorithm>
#include <stdexcept>

namespace lens {
class Overlay {
    HWND panel = nullptr;
    HWND hwnd = nullptr;
    RECT restored{};
    bool dragging = false;
    bool active_ = false, locked_ = false, full_ = false;
    bool passKeys_ = false;
    static constexpr int stopKey = 710, lockKey = 711, fullKey = 712, freezeKey = 713;
    static constexpr int moreKey = 714, fewerKey = 715;

    static RECT monitorRect(HMONITOR screen) {
        MONITORINFO m{};
        m.cbSize = sizeof(m);
        if (!GetMonitorInfoW(screen,&m)) return {};
        return m.rcMonitor;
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
        case WM_ERASEBKGND: return 1;
        case WM_CLOSE: PostMessageW(p->panel,WM_HOTKEY,stopKey,0); return 0;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_ENTERSIZEMOVE:
            p->dragging = true;
            SendMessageW(p->panel,geometryChanged,0,0);
            break;
        case WM_EXITSIZEMOVE:
            p->dragging = false;
            p->fit();
            SendMessageW(p->panel,geometryChanged,0,0);
            break;
        case WM_GETMINMAXINFO: {
            auto* m = reinterpret_cast<MINMAXINFO*>(l);
            m->ptMinTrackSize = {192,144};
            return 0;
        }
        case WM_NCHITTEST: {
            if (p->locked_) return HTTRANSPARENT;
            RECT r{};
            GetWindowRect(window,&r);
            const int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
            const bool left = x < r.left+12, right = x >= r.right-12;
            const bool top = y < r.top+12, bot = y >= r.bottom-12;
            if (left) return top ? HTTOPLEFT : bot ? HTBOTTOMLEFT : HTLEFT;
            if (right) return top ? HTTOPRIGHT : bot ? HTBOTTOMRIGHT : HTRIGHT;
            return top ? HTTOP : bot ? HTBOTTOM : HTCAPTION;
        }
        case WM_NCLBUTTONDBLCLK: PostMessageW(p->panel,WM_HOTKEY,lockKey,0); return 0;
        }
        return DefWindowProcW(window,msg,w,l);
    }

    void position(RECT r) {
        SetWindowPos(hwnd,HWND_TOPMOST,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE);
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
    static bool exclude(HWND window) {
        DWORD mode = 0;
        return SetWindowDisplayAffinity(window,WDA_EXCLUDEFROMCAPTURE)
            && GetWindowDisplayAffinity(window,&mode) && mode == WDA_EXCLUDEFROMCAPTURE;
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
        RECT p{};
        GetWindowRect(panel,&p);
        const auto m = monitorRect(MonitorFromWindow(panel,MONITOR_DEFAULTTONEAREST));
        int size = std::min({640L,m.bottom-m.top-80,m.right-m.left-80});
        hwnd = CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_LAYERED,
              cls.lpszClassName,L"DLSS5IT · Lentille",WS_POPUP|WS_THICKFRAME,
              m.left+40, m.top+48,size,size,nullptr,nullptr,instance,this);
        if (!hwnd) throw std::runtime_error("Fenêtre de lentille indisponible");
        SetLayeredWindowAttributes(hwnd,0,255,LWA_ALPHA);
    }
    ~Overlay() { hide(); DestroyWindow(hwnd); }
    bool active() const { return active_; }
    bool locked() const { return locked_; }
    bool full() const { return full_; }
    bool passKeys() const { return passKeys_; }
    HWND handle() const { return hwnd; }

    void open() {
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
        if (!exclude(panel) || !exclude(hwnd)) {
            hide();
            throw std::runtime_error("Windows n’a pas confirmé l’exclusion de capture.");
        }
        active_ = true;
        fit();
    }
    void show() {
        if (!active_ || IsWindowVisible(hwnd)) return;
        ShowWindow(hwnd,SW_SHOWNOACTIVATE);
        if (!locked_) SetWindowPos(panel,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    }
    void hide() {
        ShowWindow(hwnd,SW_HIDE);
        if (full_) position(restored);
        full_ = locked_ = active_ = dragging = false;
        SetWindowLongPtrW(hwnd,GWL_EXSTYLE,GetWindowLongPtrW(hwnd,GWL_EXSTYLE) & ~WS_EX_TRANSPARENT);
        SetWindowPos(panel,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        SetWindowDisplayAffinity(panel,WDA_NONE);
        for (int id = stopKey; id <= fewerKey; ++id) UnregisterHotKey(panel,id);
        passKeys_ = false;
    }
    void lock(bool enabled) {
        if (!active_) return;
        LONG_PTR flags = GetWindowLongPtrW(hwnd,GWL_EXSTYLE);
        flags = enabled ? flags|WS_EX_TRANSPARENT : flags & ~WS_EX_TRANSPARENT;
        SetWindowLongPtrW(hwnd,GWL_EXSTYLE,flags);
        SetWindowPos(hwnd,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_FRAMECHANGED);
        locked_ = enabled;
        if (enabled) ShowWindow(panel,SW_MINIMIZE);
        else {
            if (full_) { full_ = false; position(restored); }
            ShowWindow(panel,SW_RESTORE);
            SetWindowPos(panel,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        }
    }
    void fullscreen() {
        if (!active_) return;
        if (full_) { lock(false); return; }
        GetWindowRect(hwnd,&restored);
        position(monitorRect(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST)));
        full_ = true;
        lock(true);
    }
    Viewport view() const {
        if (!active_) return {};
        auto screen = MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST);
        RECT rect{};
        GetClientRect(hwnd,&rect);
        MapWindowPoints(hwnd,nullptr,reinterpret_cast<POINT*>(&rect),2);
        return {hwnd,screen,rect,dragging,!locked_};
    }
    static int action(WPARAM key) {
        return key >= stopKey && key <= fewerKey ? int(key)-stopKey : -1;
    }
};
} // namespace lens
