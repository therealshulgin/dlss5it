#pragma once
#include "shortcut.hpp"
#include <algorithm>
#include <cwchar>

namespace lens {
// A separate click-through window keeps the indicator out of the neural
// input, comparison, HUD mask and exported PNG. No game resources are used.
class EffectBadge {
    HWND window_=nullptr;
    HFONT font_=nullptr;
    int fontSize_=0;
    bool on_=false, metrics_=false, stacked_=false, narrow_=false;
    int fps_=-1, tenths_=-1;
    ULONGLONG nextSample_=0, nextAffinity_=0;
    DWORD affinity_=DWORD(-1);
    bool safe_=false;

    void paint(HDC dc) const noexcept {
        RECT area{};
        GetClientRect(window_,&area);
        const int w=area.right, h=area.bottom/(1+int(stacked_)+int(narrow_));
        const auto brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc,RGB(11,14,16));
        FillRect(dc,&area,brush);
        SetDCBrushColor(dc,RGB(67,74,89));
        FrameRect(dc,&area,brush);
        SetBkMode(dc,TRANSPARENT);
        const auto old=SelectObject(dc,font_ ? font_ : GetStockObject(SYSTEM_FIXED_FONT));
        auto text=[&](int left,int top,int right,const wchar_t* label,COLORREF color) {
            RECT r{left,top,right,top+h};
            SetTextColor(dc,color);
            DrawTextW(dc,label,-1,&r,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX);
        };
        const int split=on_ && metrics_ && !stacked_ ? w/3 : 0;
        if (on_) {
            const int right=split ? split : w;
            const int d=std::max(3,h*3/10), x=(right-h*3)/2, y=(h-d)/2;
            const auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
            const auto fill=SelectObject(dc,brush);
            SetDCBrushColor(dc,RGB(111,245,209));
            Ellipse(dc,x,y,x+d,y+d);
            SelectObject(dc,fill);
            SelectObject(dc,pen);
            text(x+d,0,right,L"DLSS5 ON",RGB(250,248,255));
            if (split) {
                RECT line{split,h/4,split+std::max(1,h/24),3*h/4};
                SetDCBrushColor(dc,RGB(67,74,89));
                FillRect(dc,&line,brush);
            }
        }
        if (metrics_) {
            wchar_t rate[24]=L"-- FPS", time[32]=L"--.- ms GPU";
            if (fps_>=0) swprintf_s(rate,L"%d FPS",fps_);
            if (tenths_>=0) swprintf_s(time,L"%d.%d ms GPU",tenths_/10,tenths_%10);
            const int top=stacked_ ? h : 0, middle=split+(w-split)*2/5;
            text(split,top,narrow_ ? w : middle,rate,RGB(166,235,255));
            text(narrow_ ? 0 : middle,narrow_ ? top+h : top,w,time,RGB(250,248,255));
        }
        if (old) SelectObject(dc,old);
    }

    static LRESULT CALLBACK proc(HWND window,UINT msg,WPARAM w,LPARAM l) noexcept {
        if (msg==WM_NCCREATE) {
            auto* create=reinterpret_cast<CREATESTRUCTW*>(l);
            SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        switch (msg) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_NCHITTEST: return HTTRANSPARENT;
        case WM_ERASEBKGND: return 1;
        case WM_CLOSE: return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            const auto dc=BeginPaint(window,&ps);
            auto* self=reinterpret_cast<EffectBadge*>(GetWindowLongPtrW(window,GWLP_USERDATA));
            if (self && dc) self->paint(dc);
            EndPaint(window,&ps);
            return 0;
        }
        }
        return DefWindowProcW(window,msg,w,l);
    }

    bool captureSafe(bool streaming,ULONGLONG now) noexcept {
        // Streaming captures an individual application. Desktop capture must
        // positively confirm exclusion before we show even the first frame.
        const DWORD desired=streaming ? WDA_NONE : WDA_EXCLUDEFROMCAPTURE;
        if (desired==affinity_ && now<nextAffinity_) return safe_;
        DWORD actual=0;
        if (affinity_!=desired || !safe_) {
            hide();
            SetWindowDisplayAffinity(window_,desired);
        }
        affinity_=desired;
        nextAffinity_=now+1000;
        safe_=GetWindowDisplayAffinity(window_,&actual) && actual==desired;
        return safe_;
    }
public:
    EffectBadge() noexcept {
        WNDCLASSW cls{};
        cls.hInstance=GetModuleHandleW(nullptr);
        cls.lpfnWndProc=proc;
        cls.lpszClassName=L"DLSS5IT.EffectBadge";
        if (!RegisterClassW(&cls) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return;
        constexpr DWORD style=WS_EX_TOPMOST|WS_EX_LAYERED|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT;
        window_=CreateWindowExW(style,cls.lpszClassName,L"",WS_POPUP,0,0,0,0,nullptr,nullptr,cls.hInstance,this);
        if (window_ && !SetLayeredWindowAttributes(window_,0,242,LWA_ALPHA)) {
            DestroyWindow(window_);
            window_=nullptr;
        }
    }
    EffectBadge(const EffectBadge&)=delete;
    EffectBadge& operator=(const EffectBadge&)=delete;
    ~EffectBadge() {
        if (window_) DestroyWindow(window_);
        if (font_) DeleteObject(font_);
    }
    HWND handle() const noexcept { return window_; }
    void hide() noexcept {
        if (window_ && IsWindowVisible(window_)) ShowWindow(window_,SW_HIDE);
        nextSample_=0;
    }

    void sync(HWND overlay,Indicator corner,bool streaming,bool effectOn,
              bool metrics,double fps,double gpuMs) noexcept {
        if (!window_) return;
        RECT area{};
        POINT origin{};
        const auto now=GetTickCount64();
        if (corner==Indicator::Off || (!effectOn && !metrics) || !IsWindowVisible(overlay) ||
            IsIconic(overlay) || !GetClientRect(overlay,&area) || !ClientToScreen(overlay,&origin) ||
            area.right<48 || area.bottom<24 || !captureSafe(streaming,now)) {
            hide();
            return;
        }
        const auto dpi=GetDpiForWindow(overlay);
        const int width=area.right, height=area.bottom;
        const bool stacked=effectOn && metrics && width<MulDiv(300,dpi,96);
        const bool narrow=metrics && width<MulDiv(200,dpi,96);
        const int rows=1+int(stacked)+int(narrow);
        const int units=narrow ? 122 : !metrics ? 100 : !effectOn || stacked ? 200 : 300;
        const int w=std::min({width,MulDiv(units,dpi,96),height*units/(26*rows)});
        const int row=MulDiv(26,w,units), h=rows*row;
        if (row<11 || h>height) { hide(); return; }
        const int margin=std::min({row/2,(width-w)/2,(height-h)/2});
        const int x=origin.x+(corner==Indicator::Left ? margin : width-w-margin);
        const int y=origin.y+margin;
        bool redraw=effectOn!=on_ || metrics!=metrics_ || stacked!=stacked_ || narrow!=narrow_;
        on_=effectOn;
        metrics_=metrics;
        stacked_=stacked;
        narrow_=narrow;
        if (metrics && (redraw || now>=nextSample_)) {
            const int f=fps>0 && fps<10000 ? int(fps+.5) : -1;
            const int t=gpuMs>0 && gpuMs<10000 ? int(gpuMs*10+.5) : -1;
            redraw=redraw || fps_!=f || tenths_!=t;
            fps_=f;
            tenths_=t;
            nextSample_=now+250;
        }
        const int size=MulDiv(14,row,26);
        if (fontSize_!=size) {
            if (font_) DeleteObject(font_);
            font_=CreateFontW(-size,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,FIXED_PITCH|FF_MODERN,L"Consolas");
            fontSize_=size;
            redraw=true;
        }
        // Insert directly above the image, preserving any panel above it.
        // Repaint changing numbers without moving or raising either window.
        const auto before=GetWindow(overlay,GW_HWNDPREV);
        RECT current{};
        const RECT desired{x,y,x+w,y+h};
        const bool moved=!GetWindowRect(window_,&current) || !EqualRect(&current,&desired);
        if (moved || before!=window_ || !IsWindowVisible(window_)) {
            const UINT flags=SWP_NOACTIVATE|SWP_SHOWWINDOW|(before==window_ ? SWP_NOZORDER : 0);
            if (!SetWindowPos(window_,before ? before : HWND_TOPMOST,x,y,w,h,flags)) {
                hide();
                return;
            }
        }
        if (redraw || moved) InvalidateRect(window_,nullptr,FALSE);
    }
};
} // namespace lens
