// Click the actual ImGui button. No system cursor movement or desktop readback.
struct FreeVisibility {
    enum Phase { init, click, opened, raised, blended, bypass, opaque, resized, locked, unlocked, full, returned,
                 stopped, monitorClick, monitorOpen, monitorHidden, monitorRestored, finished };
    Phase phase=init;
    ULONGLONG since=GetTickCount64();
    RECT box{}, monitor{}, originalPanel{};
    ImVec2 point{};
    int clickFrame=0;
    std::ofstream log;

    explicit FreeVisibility(Panel& p) : log(p.root/"local/ui-test.log") {
        expect(log.is_open() && !p.persistence,"Free visibility test setup");
        log<<std::unitbuf<<"Free visibility "<<GetCurrentProcessId()<<" dpi="<<GetDpiForWindow(p.window)<<'\n';
        p.mode=ViewMode::Free;
        p.settings=Settings{};
        p.prefs.showEffect=true;
    }

    static void expect(bool ok,const char* why) {
        if (!ok) throw std::runtime_error(why);
    }
    void advance(Phase next) {
        phase=next;
        since=GetTickCount64();
    }
    void input(const Panel&) {
        auto& io=ui::GetIO();
        io.ConfigInputTrickleEventQueue=false;
        io.ClearEventsQueue();
        if (phase!=click && phase!=opened && phase!=monitorClick) {
            io.AddMousePosEvent(1,1);
            return;
        }
        // The layout changes on the first release. Keep the pointer at
        // the original position, even if a different control is now there.
        io.AddMousePosEvent(point.x,point.y);
        if (phase==click || phase==monitorClick) {
            ++clickFrame; // Hover, press, release on separate UI frames.
            io.AddMouseButtonEvent(0,clickFrame==2);
        } else if (clickFrame==3 && GetTickCount64()-since>=180) {
            ++clickFrame;
            io.AddMouseButtonEvent(0,true);
        } else if (clickFrame==4) {
            ++clickFrame;
            io.AddMouseButtonEvent(0,false);
        }
    }

    void checkOpening(const Panel& p) {
        DWORD cloaked=0;
        expect(IsWindowVisible(p.window) && !IsIconic(p.window) &&
               SUCCEEDED(DwmGetWindowAttribute(p.window,DWMWA_CLOAKED,&cloaked,sizeof(cloaked))) &&
               !cloaked,"Open click minimized or hid the panel");
        expect(p.lens.active() && !p.lens.locked() && !p.lens.full() && !p.lens.following(),
               "Open click invoked another action");
        expect(IsWindowVisible(p.lens.shellHandle()),"Title missing during startup");
    }
    void checkShell(HWND shell,const RECT& r) {
        DWORD cloaked=0, affinity=0, flags=0;
        COLORREF key=0;
        BYTE alpha=0;
        expect(IsWindowVisible(shell) && !IsIconic(shell) &&
               SUCCEEDED(DwmGetWindowAttribute(shell,DWMWA_CLOAKED,&cloaked,sizeof(cloaked))) &&
               !cloaked,"Free lens title hidden or cloaked");
        const auto style=GetWindowLongPtrW(shell,GWL_STYLE);
        constexpr LONG_PTR required=WS_CAPTION|WS_THICKFRAME|WS_SYSMENU;
        expect((style&required)==required,"Missing caption, sizing frame or close button");
        expect(GetWindowDisplayAffinity(shell,&affinity) && affinity==WDA_EXCLUDEFROMCAPTURE,
               "Lens frame not excluded from capture");
        expect(GetLayeredWindowAttributes(shell,&key,&alpha,&flags) && (flags&LWA_COLORKEY),
               "Lens frame client is not color keyed");
        RECT client{};
        expect(GetClientRect(shell,&client),"Missing lens frame client");
        MapWindowPoints(shell,nullptr,reinterpret_cast<POINT*>(&client),2);
        expect(EqualRect(&client,&r),"Lens frame client does not match rendered area");
        const POINT title{(r.left+r.right)/2,r.top-GetSystemMetricsForDpi(SM_CYCAPTION,GetDpiForWindow(shell))/2};
        expect(WindowFromPoint(title)==shell &&
               SendMessageW(shell,WM_NCHITTEST,0,MAKELPARAM(title.x,title.y))==HTCAPTION,
               "Lens title is obscured or not draggable");
        log<<"Transparent frame aligned, title accessible\n";
    }
    void moveAndResize(HWND shell) {
        RECT outer{};
        expect(GetWindowRect(shell,&outer),"Cannot locate lens frame");
        SendMessageW(shell,WM_ENTERSIZEMOVE,0,0);
        const auto moved=SetWindowPos(shell,nullptr,outer.left+23,outer.top+7,
            outer.right-outer.left+50,outer.bottom-outer.top+60,SWP_NOZORDER|SWP_NOACTIVATE);
        SendMessageW(shell,WM_EXITSIZEMOVE,0,0);
        expect(moved!=FALSE,"Cannot move and resize lens frame");
        OffsetRect(&box,23,7);
        box.right+=50;
        box.bottom+=60;
    }
    void checkFrame(Panel& p,bool isLocked,bool isFull,BYTE expectedAlpha=255) {
        const auto hwnd=p.lens.handle();
        const auto shell=p.lens.shellHandle();
        expect(SUCCEEDED(DwmFlush()),"Cannot flush DWM");
        DWORD cloaked=0;
        expect(IsWindowVisible(hwnd) && !IsIconic(hwnd) &&
               SUCCEEDED(DwmGetWindowAttribute(hwnd,DWMWA_CLOAKED,&cloaked,sizeof(cloaked))) &&
               !cloaked,"Lens hidden or cloaked");
        expect(p.lens.locked()==isLocked && p.lens.full()==isFull && !p.lens.following(),
               "Unexpected free lens mode");
        expect(IsWindowVisible(p.window) && !!IsIconic(p.window)==isLocked,"Unexpected panel state");
        const auto& expected=isFull ? monitor : box;
        RECT r{};
        expect(GetWindowRect(hwnd,&r) && EqualRect(&r,&expected),"Unexpected lens geometry");
        expect(p.state.presentedWidth==unsigned(r.right-r.left) && p.state.presentedHeight==unsigned(r.bottom-r.top),
               "Presentation size does not match lens");
        BYTE alpha=0;
        DWORD flags=0;
        expect(GetLayeredWindowAttributes(hwnd,nullptr,&alpha,&flags) && (flags&LWA_ALPHA) &&
               alpha==expectedAlpha,"Unexpected lens opacity");
        const LONG x=(r.left+r.right)/2, y=(r.top+r.bottom)/2;
        log<<"Phase "<<int(phase)<<" at "<<r.left<<','<<r.top<<" size "
           <<r.right-r.left<<'x'<<r.bottom-r.top<<" visible, uncloaked alpha="<<unsigned(alpha)<<'\n';
        const auto hit=[&](LONG a,LONG b,int area) {
            const auto win=WindowFromPoint({a,b});
            if (area==HTTRANSPARENT) expect(win!=hwnd,"Locked lens captures pointer");
            else {
                expect(win!=p.window,"Free lens hidden behind DLSS5IT panel");
                expect(win==hwnd,"Free lens occluded or unreachable");
            }
            expect(SendMessageW(hwnd,WM_NCHITTEST,0,MAKELPARAM(a,b))==area,"Unexpected drag or resize hit");
        };
        if (isLocked || isFull) {
            expect(!IsWindowVisible(shell),"Lens frame visible while locked or full screen");
            hit(x,y,HTTRANSPARENT);
            if (isFull && !isLocked) {
                RECT panel{};
                expect(GetWindowRect(p.window,&panel) &&
                       WindowFromPoint({(panel.left+panel.right)/2,(panel.top+panel.bottom)/2})==p.window,
                       "Panel unreachable during full screen");
            }
            return;
        }
        checkShell(shell,r);
        if (!expectedAlpha) return;
        hit(x,y,HTCAPTION);
        hit(r.left+4,y,HTLEFT);
        hit(r.right-5,y,HTRIGHT);
        hit(x,r.top+4,HTTOP);
        hit(x,r.bottom-5,HTBOTTOM);
        log<<"Center and four edges accessible\n";
    }
    void poll(Panel& p) {
        const auto elapsed=GetTickCount64()-since;
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (!p.state.error.empty()) throw std::runtime_error(p.state.error);
        if (elapsed>10000) throw std::runtime_error(std::format("Free lens timeout in phase {}",int(phase)));
        if (phase==opened) {
            checkOpening(p);
            if (clickFrame<5) return;
        }
        if (phase!=init && phase!=click && phase!=stopped && phase!=monitorClick && phase!=finished &&
            (elapsed<300 || !p.lens.current(p.state))) return;
        switch (phase) {
        case init: {
            if (!p.state.original || p.state.busy || elapsed<150) return;
            RECT panel{};
            MONITORINFO info{sizeof(MONITORINFO)};
            expect(GetWindowRect(p.window,&panel) &&
                   GetMonitorInfoW(MonitorFromWindow(p.window,MONITOR_DEFAULTTONEAREST),&info),"Panel geometry");
            monitor=info.rcMonitor;
            const LONG x=(panel.left+panel.right)/2, y=(panel.top+panel.bottom)/2;
            box={x-320,y-320,x+320,y+320};
            RECT overlap{};
            expect(IntersectRect(&overlap,&box,&panel) && EqualRect(&overlap,&box) &&
                   IntersectRect(&overlap,&box,&monitor) && EqualRect(&overlap,&box),
                   "Need 640x640 inside panel and monitor");
            p.lens.restoreManual(box);
            point=p.openPoint;
            expect(point.x>0 && point.y>0,"Open button position unavailable");
            log<<"Opening 640x640 entirely inside panel bounds using ImGui at "<<point.x<<','<<point.y<<'\n';
            advance(click);
            break;
        }
        case click:
            if (clickFrame<3) return;
            checkOpening(p);
            log<<"First click opened the floating window with panel visible\n";
            advance(opened);
            break;
        case opened:
            expect(!IsWindowVisible(p.badge.handle()),"Effect indicator appeared on a floating window");
            log<<"Repeated click at the original position kept both windows open\n";
            expect(p.opacity==100,"Unexpected initial opacity");
            checkFrame(p,false,false);
            // Simulate an activated panel raised during a move. Its topmost
            // state is deliberately stronger than a normal title-bar drag.
            expect(GetWindowRect(p.window,&originalPanel) &&
                   SetWindowPos(p.window,HWND_TOPMOST,originalPanel.left+16,originalPanel.top,0,0,SWP_NOSIZE),
                   "Cannot raise and move test panel");
            advance(raised);
            break;
        case raised:
            expect(!(GetWindowLongPtrW(p.window,GWL_EXSTYLE)&WS_EX_TOPMOST) &&
                   (GetWindowLongPtrW(p.lens.handle(),GWL_EXSTYLE)&WS_EX_TOPMOST) &&
                   (GetWindowLongPtrW(p.lens.shellHandle(),GWL_EXSTYLE)&WS_EX_TOPMOST),
                   "Floating windows lost topmost order to the panel");
            expect(GetActiveWindow()==p.window,"Raising the floating windows took focus from controls");
            checkFrame(p,false,false);
            expect(SetWindowPos(p.window,nullptr,originalPanel.left,originalPanel.top,0,0,
                                SWP_NOZORDER|SWP_NOSIZE|SWP_NOACTIVATE)!=FALSE,"Cannot restore panel");
            log<<"Moved and raised panel remains active below the floating title and result\n";
            p.opacity=50;
            advance(blended);
            break;
        case blended:
            checkFrame(p,false,false,128);
            p.settings.effect=false;
            advance(bypass);
            break;
        case bypass:
            checkFrame(p,false,false,0);
            p.opacity=100;
            p.settings.effect=true;
            advance(opaque);
            break;
        case opaque:
            checkFrame(p,false,false);
            moveAndResize(p.lens.shellHandle());
            advance(resized);
            break;
        case resized:  checkFrame(p,false,false); p.shortcut(711); advance(locked); break;
        case locked:   checkFrame(p,true,false);  p.shortcut(711); advance(unlocked); break;
        case unlocked: checkFrame(p,false,false); p.shortcut(712); advance(full); break;
        case full:
            checkFrame(p,false,true);
            expect(IsWindowVisible(p.badge.handle()),"Missing full-screen indicator");
            p.shortcut(712);
            advance(returned);
            break;
        case returned:
            checkFrame(p,false,false);
            expect(!IsWindowVisible(p.badge.handle()),"Badge still visible on return to floating");
            SendMessageW(p.lens.shellHandle(),WM_CLOSE,0,0);
            advance(stopped);
            break;
        case stopped: {
            if (p.state.live || p.finishing) return;
            const auto manual=p.lens.manualRect();
            expect(!p.lens.active() && !IsWindowVisible(p.lens.handle()) &&
                   !IsWindowVisible(p.lens.shellHandle()) && EqualRect(&box,&manual),
                   "Lens not dismissed or position lost");
            expect(IsWindowVisible(p.window) && !IsIconic(p.window) &&
                   !(GetWindowLongPtrW(p.window,GWL_EXSTYLE)&WS_EX_TOPMOST),"Panel not restored on stop");
            log<<"Stopped, manual rectangle and panel restored\n";
            p.mode=ViewMode::Monitor;
            p.settings.scale=.25f;
            p.prefs.metrics=true;
            p.prefs.showEffect=false;
            clickFrame=0;
            point=p.openPoint;
            advance(monitorClick);
            break;
        }
        case monitorClick:
            if (clickFrame<3) return;
            expect(p.lens.full() && !p.lens.locked() && !IsIconic(p.window),"Open full screen hid controls");
            advance(monitorOpen);
            break;
        case monitorOpen:
            checkFrame(p,false,true);
            expect(IsWindowVisible(p.badge.handle()),"Missing metrics-only display");
            ShowWindow(p.window,SW_MINIMIZE);
            advance(monitorHidden);
            break;
        case monitorHidden:
            expect(IsIconic(p.window) && !p.lens.view().panelVisible,"Panel still marked visible when minimized");
            p.shortcut(711);
            advance(monitorRestored);
            break;
        case monitorRestored:
            checkFrame(p,false,true);
            expect(p.lens.view().panelVisible,"Panel visibility not restored");
            p.stopLens();
            advance(finished);
            break;
        case finished:
            if (p.state.live || p.finishing) return;
            expect(!IsWindowVisible(p.badge.handle()),"Metrics still visible after stop");
            log<<"Full-screen button, metrics alone, manual minimize and restore OK\nPASS\n";
            p.close=true;
            break;
        }
    }
};
