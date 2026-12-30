// Included by app.cpp in UI test builds only. The fixture and its expected
// pixels stay in memory. The sole test artifact is local/ui-test.log.
struct WindowSmoke {
    enum Phase { init, select, first, moved, resized, panelFocus, minimized,
                 suspended, restored, locked, lockedMove, background, resumed, unlocked, effect, bypass, reenabled, hudResized,
                 frozenTrack, heldTrack, resumedTrack, full, panelUp, panelDown, frozenFull,
                 heldFull, resumedFull, backToWindow, closed };
    Phase phase=init;
    HWND board=nullptr;
    HWND other=nullptr;
    RECT manual{};
    std::ofstream log;
    ULONGLONG since=GetTickCount64();
    uint64_t pausedFrames=0,monitorGeneration=0;
    uint64_t heldDistinct=0;
    std::shared_ptr<const TestProbe> frozenPatch;
    unsigned width=0, height=0, revision=0, hits=0;
    std::vector<uint32_t> bgra;
    std::string mismatch;

    explicit WindowSmoke(Panel& p) : log(p.root/"local/ui-test.log") {
        expect(log.is_open(),"Cannot create window test log");
        log<<std::unitbuf<<"Window test "<<GetCurrentProcessId()<<" dpi="<<GetDpiForWindow(p.window)<<'\n';
    }
    ~WindowSmoke() {
        if (other) DestroyWindow(other);
        if (board) DestroyWindow(board);
    }

    static void expect(bool ok,const char* why) {
        if (!ok) throw std::runtime_error(why);
    }

    void advance(Phase next) {
        phase=next;
        since=GetTickCount64();
        mismatch.clear();
        log<<"Phase "<<int(phase)<<'\n';
    }

    static LRESULT CALLBACK paint(HWND window,UINT msg,WPARAM wp,LPARAM lp) {
        auto* self=reinterpret_cast<WindowSmoke*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if (self && msg==WM_LBUTTONUP) {
            ++self->hits;
            return 0;
        }
        if (self && msg==WM_PAINT) {
            PAINTSTRUCT ps{};
            auto dc=BeginPaint(window,&ps);
            BITMAPINFO info{};
            auto& b=info.bmiHeader;
            b.biSize=sizeof(b);
            b.biWidth=LONG(self->width);
            b.biHeight=-LONG(self->height);
            b.biPlanes=1;
            b.biBitCount=32;
            SetDIBitsToDevice(dc,0,0,self->width,self->height,0,0,0,self->height,
                              self->bgra.data(),&info,DIB_RGB_COLORS);
            EndPaint(window,&ps);
            return 0;
        }
        return DefWindowProcW(window,msg,wp,lp);
    }

    RECT client() const {
        RECT r{};
        expect(GetClientRect(board,&r),"Fixture client rectangle");
        POINT a{r.left,r.top}, b{r.right,r.bottom};
        expect(ClientToScreen(board,&a) && ClientToScreen(board,&b),"Fixture screen coordinates");
        return {a.x,a.y,b.x,b.y};
    }

    RECT sampleBox() const {
        const auto box=client();
        const LONG x=(box.left+box.right)/2, y=(box.top+box.bottom)/2;
        for (auto dx : {-32L,0L,31L}) for (auto dy : {-32L,0L,31L})
            expect(WindowFromPoint({x+dx,y+dy})==board,"Full-screen probe outside the visible test fixture");
        return {x-32,y-32,x+32,y+32};
    }

    void repaint() {
        // A new colour ramp on every move/restore rules out a stale preview
        // even when the size is unchanged. Every one-pixel shift changes RGB.
        ++revision;
        bgra.resize(size_t(width)*height);
        for (unsigned y=0;y<height;++y)
            for (unsigned x=0;x<width;++x) {
                const unsigned r=(3*x+31*revision)&255;
                const unsigned g=(5*y+59*revision)&255;
                const unsigned b=((x/23+y/17+revision)&1) ? 231 : 37;
                bgra[y*width+x]=0xff000000u|(r<<16)|(g<<8)|b;
            }
        InvalidateRect(board,nullptr,FALSE);
        UpdateWindow(board);
        DwmFlush();
    }

    void place(int dx,int dy,unsigned w,unsigned h) {
        RECT outer{};
        expect(GetWindowRect(board,&outer),"Fixture outer rectangle");
        const auto old=client();
        const int borderX=(outer.right-outer.left)-(old.right-old.left);
        const int borderY=(outer.bottom-outer.top)-(old.bottom-old.top);
        expect(borderX>0 && borderY>borderX,"Fixture requires a real frame and title bar");
        expect(SetWindowPos(board,nullptr,outer.left+dx,outer.top+dy,int(w)+borderX,int(h)+borderY,
                            SWP_NOZORDER|SWP_NOACTIVATE),"Move fixture");
        const auto now=client();
        expect(now.right-now.left==LONG(w) && now.bottom-now.top==LONG(h) &&
               now.left==old.left+dx && now.top==old.top+dy,"Unexpected fixture geometry");
        width=w;
        height=h;
        repaint();
    }

    void open(Panel& p) {
        WNDCLASSW cls{};
        cls.lpfnWndProc=paint;
        cls.lpszClassName=L"DLSS5IT.WindowFixture";
        cls.hInstance=GetModuleHandleW(nullptr);
        expect(RegisterClassW(&cls)!=0,"Fixture class");
        RECT work{}, panel{};
        expect(SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0) && GetWindowRect(p.window,&panel),
               "Test window placement");
        // Keep the panel clear of the hit-test point even on smaller screens.
        if (panel.left<work.left+640)
            expect(SetWindowPos(p.window,nullptr,work.left+640,panel.top,0,0,
                                SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOSIZE),"Move panel");
        board=CreateWindowExW(0,cls.lpszClassName,L"DLSS5IT - Mire avec bordures",WS_OVERLAPPEDWINDOW,
                              work.left+24,work.top+24,480,380,nullptr,nullptr,cls.hInstance,nullptr);
        expect(board!=nullptr,"Create fixture");
        SetWindowLongPtrW(board,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(this));
        place(0,0,432,304);
        ShowWindow(board,SW_SHOWNORMAL);
        if (!SetForegroundWindow(board)) log<<"Waiting for the test window to be activated\n";
        UpdateWindow(board);
        DwmFlush();
    }

    bool aligned(Panel& p) {
        if (!p.lens.active() || !IsWindowVisible(p.lens.handle())) return false;
        RECT actual{};
        expect(GetWindowRect(p.lens.handle(),&actual),"Lens rectangle");
        const auto want=client();
        if (!EqualRect(&actual,&want)) {
            mismatch=std::format("lens [{},{},{},{}] client [{},{},{},{}]",
                actual.left,actual.top,actual.right,actual.bottom,want.left,want.top,want.right,want.bottom);
            return false;
        }
        expect(!(GetWindowLongPtrW(board,GWL_EXSTYLE)&WS_EX_TOPMOST),"Target became topmost");
        expect(p.lens.view().target==board,"Lens lost target handle");
        return true;
    }

    bool witness(Panel& p) {
        const auto& s=p.state;
        if (!s.live || !s.firstFrame || !s.image || !aligned(p)) return false;
        expect(!p.lens.locked() && IsWindowVisible(p.window) && !IsIconic(p.window),"Panel should be open");
        expect(s.livePasses==0,"Witness unexpectedly processed");
        if (s.image->width!=width || s.image->height!=height) {
            mismatch=std::format("preview {}x{} expected {}x{}",s.image->width,s.image->height,width,height);
            return false;
        }
        const auto& rgb=s.image->rgba;
        expect(rgb.size()==bgra.size()*4,"Invalid preview size");
        // Check that no legacy guide leaks into any edge of the target.
        for (const auto i : {width/2,(height-1)*width+width/2,width*(height/2),width*(height/2+1)-1})
            expect(!(rgb[4*i]==255 && rgb[4*i+1]==145 && rgb[4*i+2]==92),"Unexpected orange guide");
        for (unsigned y=8;y<height-8;++y)
            for (unsigned x=8;x<width-8;++x) {
                const auto i=y*width+x;
                const auto actual=(unsigned(rgb[4*i])<<16)|(unsigned(rgb[4*i+1])<<8)|rgb[4*i+2];
                const auto want=bgra[i]&0xffffffu;
                if (actual!=want) {
                    mismatch=std::format("preview pixel {},{} #{:06X} expected #{:06X}",x,y,actual,want);
                    return false; // The preview may still show the preceding revision.
                }
            }
        const auto area=client();
        log<<"Witness "<<revision<<" at "<<area.left<<','<<area.top<<" "<<width<<'x'<<height
           <<" exact interior RGB, no guide\n";
        return true;
    }

    bool hudPreview(Panel& p) {
        const auto& s=p.state;
        if (!p.lens.current(s) || s.livePasses!=3 || !s.image || s.image->width!=width ||
            s.image->height!=height || !aligned(p)) return false;
        const auto& rgb=s.image->rgba;
        const auto edge=(width+1)/2;
        unsigned changed=0;
        for (unsigned y=8;y<height-8;++y) for (unsigned x=8;x<width-8;++x) {
            const auto i=y*width+x;
            const auto pixel=(unsigned(rgb[4*i])<<16)|(unsigned(rgb[4*i+1])<<8)|rgb[4*i+2];
            if (pixel==(bgra[i]&0xffffffu)) continue;
            if (x<edge) {
                mismatch=std::format("HUD changed at {},{}",x,y);
                return false;
            }
            ++changed;
        }
        if (changed<width*height/4) return false;
        log<<"HUD "<<width<<"x"<<height<<" original RGB up to x="<<edge-1
           <<" changed outside="<<changed<<'\n';
        return true;
    }

    void click() {
        const auto r=client();
        const POINT pt{r.left+LONG(width/2),r.top+LONG(height/2)};
        const auto hit=WindowFromPoint(pt);
        expect(hit==board,"Lens blocked the target hit test");
        const auto before=hits;
        const auto pos=MAKELPARAM(width/2,height/2);
        SendMessageW(hit,WM_LBUTTONDOWN,MK_LBUTTON,pos);
        SendMessageW(hit,WM_LBUTTONUP,0,pos);
        expect(hits==before+1,"Target missed click");
    }

    void checkBadge(Panel& p) {
        const auto win=p.badge.handle();
        RECT r{},area{};
        DWORD affinity=0;
        expect(win && IsWindowVisible(win) && GetWindowRect(win,&r) && GetWindowRect(p.lens.handle(),&area)
               && r.top>=area.top && r.bottom<=area.bottom && r.left>=area.left && r.right<=area.right,
               "Badge outside the active rendering area");
        const auto left=r.left-area.left,right=area.right-r.right;
        expect(p.prefs.indicator==Indicator::Left ? left<=right : right<=left,"Wrong indicator corner");
        expect(GetWindowDisplayAffinity(win,&affinity) && affinity==WDA_EXCLUDEFROMCAPTURE &&
               GetForegroundWindow()!=win && SendMessageW(win,WM_NCHITTEST,0,0)==HTTRANSPARENT,
               "Indicator interferes with capture or input");
    }

    void poll(Panel& p) {
        const auto& s=p.state;
        const auto elapsed=GetTickCount64()-since;
        if (phase!=closed && !s.error.empty()) throw std::runtime_error(s.error);
        if (phase!=closed && !p.warning.empty()) throw std::runtime_error(p.warning);
        if (elapsed>(phase==effect || phase==select ? 45000u : 15000u))
            throw std::runtime_error(std::format("Window phase {} timeout, active={} visible={} live={} "
                "frames={} passes={} foreground target={} panel={} {}",int(phase),p.lens.active(),
                IsWindowVisible(p.lens.handle()),s.live,s.frames,s.livePasses,GetForegroundWindow()==board,
                GetForegroundWindow()==p.window,mismatch));
        switch (phase) {
        case init:
            if (s.busy) return;
            open(p);
            advance(select);
            break;
        case select:
            if (GetForegroundWindow()==p.window) SetForegroundWindow(board);
            if (GetForegroundWindow()!=board) return;
            {
                const auto windows=WindowSource::list();
                expect(std::any_of(windows.begin(),windows.end(),[&](const auto& w){return w.handle==board;}),
                       "Fixture missing from window list");
                for (const auto& w : windows)
                    expect(w.handle!=p.window && w.handle!=p.lens.handle(),"Own UI listed as a target");
                expect(GetWindowRect(p.lens.handle(),&manual),"Free lens geometry");
                log<<"Window enumeration OK\n";
            }
            expect(p.selectWindow(board),"Window selection refused");
            p.settings.effect=false;
            p.startLens();
            advance(first);
            break;
        case first:
            if (GetForegroundWindow()!=board || !witness(p)) return;
            click();
            place(73,61,width,height);
            advance(moved);
            break;
        case moved:
            if (!witness(p)) return;
            place(0,0,509,357);
            advance(resized);
            break;
        case resized:
            if (!witness(p)) return;
            SetForegroundWindow(p.window);
            repaint();
            advance(panelFocus);
            break;
        case panelFocus:
            if (GetForegroundWindow()!=p.window || !witness(p)) return;
            click();
            // Minimize the fixture without handing activation to an arbitrary
            // application outside the test.
            ShowWindow(board,SW_SHOWMINNOACTIVE);
            advance(minimized);
            break;
        case minimized:
            if (!IsIconic(board) || IsWindowVisible(p.lens.handle()) || !s.paused || elapsed<200) return;
            pausedFrames=s.frames;
            advance(suspended);
            break;
        case suspended:
            expect(p.lens.active() && s.paused && !IsWindowVisible(p.lens.handle()),"Lens not suspended");
            expect(s.frames==pausedFrames,"Frames continued while minimized");
            if (elapsed<250) return;
            log<<"Minimized and suspended OK\n";
            ShowWindow(board,SW_RESTORE);
            SetForegroundWindow(board);
            log<<"Restore iconic="<<IsIconic(board)<<" active="<<(GetForegroundWindow()==board)
               <<" panel="<<(GetForegroundWindow()==p.window)<<'\n';
            repaint();
            advance(restored);
            break;
        case restored:
            if (GetForegroundWindow()!=board || !witness(p)) return;
            p.shortcut(711);
            advance(locked);
            break;
        case locked:
            if (elapsed<100 || !aligned(p)) return;
            expect(p.lens.locked() && IsIconic(p.window),"Lock failed");
            click();
            SetWindowTextW(board,L"DLSS5IT - Nouvelle scène");
            place(-29,17,495,321);
            advance(lockedMove);
            break;
        case lockedMove:
            if (elapsed<200 || !aligned(p) || s.width!=width || s.height!=height) return;
            click();
            log<<"Move and resize with panel minimized OK\n";
            other=CreateWindowExW(0,L"STATIC",L"Autre fenêtre de test",WS_OVERLAPPEDWINDOW,
                                  70,40,360,240,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
            expect(other!=nullptr,"Secondary test window");
            ShowWindow(other,SW_SHOW);
            SetForegroundWindow(other);
            advance(background);
            break;
        case background:
            if (GetForegroundWindow()!=other || IsWindowVisible(p.lens.handle()) || !s.paused) return;
            if (elapsed<200) return;
            SetForegroundWindow(board);
            DestroyWindow(other);
            other=nullptr;
            advance(resumed);
            break;
        case resumed:
            if (GetForegroundWindow()!=board || !aligned(p) || s.paused) return;
            log<<"Foreground loss and return OK\n";
            p.shortcut(711);
            repaint();
            advance(unlocked);
            break;
        case unlocked:
            if (elapsed<100 || !witness(p)) return;
            click();
            log<<"Lock/unlock and "<<hits<<" click-through checks OK\n";
            p.settings.livePasses=3;
            p.settings.effect=true;
            p.prefs.showEffect=true;
            p.prefs.indicator=Indicator::Left;
#ifdef LENS_OPTICAL
            p.settings.optical=true;
#endif
            p.settings.protectHud=p.settings.stabilize=true;
            p.settings.hud[0]={0,0,.5f,1};
            advance(effect);
            break;
        case effect:
            if (s.passesDone || !hudPreview(p)) return;
            checkBadge(p);
            log<<"Live x3 "<<s.ms<<" ms\n";
            expect(p.lens.effectKey(),"Default shortcut unavailable");
            p.chooseShortcut({VK_F19,0});
            expect(p.prefs.shortcut==Shortcut{VK_F19,0} && p.lens.action(717)==6 &&
                   p.lens.action(716)<0,"Live binding not replaced");
            expect(RegisterHotKey(p.window,799,MOD_NOREPEAT,VK_F20)!=FALSE,"Cannot reserve test key");
            p.chooseShortcut({VK_F20,0});
            UnregisterHotKey(p.window,799);
            expect(p.prefs.shortcut==Shortcut{VK_F19,0} && p.keyProblem==Panel::KeyProblem::Taken,
                   "Shortcut conflict discarded the current key");
            SendMessageW(p.window,WM_HOTKEY,717,MAKELPARAM(0,VK_F19));
            advance(bypass);
            break;
        case bypass:
            if (s.livePasses || !p.lens.current(s) || elapsed<100) return;
            expect(!p.settings.effect && !IsWindowVisible(p.badge.handle()),"ON indicator during bypass");
            SendMessageW(p.window,WM_HOTKEY,717,MAKELPARAM(0,VK_F19));
            p.prefs.indicator=Indicator::Right;
            p.prefs.metrics=true;
            advance(reenabled);
            break;
        case reenabled:
            if (s.livePasses!=3 || !hudPreview(p)) return;
            checkBadge(p);
            log<<"Effect shortcut, conflict rollback, bypass and combined metrics OK\n";
            place(17,11,536,308);
            advance(hudResized);
            break;
        case hudResized:
            if (!hudPreview(p)) return;
            checkBadge(p);
            monitorGeneration=s.generation;
            p.shortcut(713);
            advance(frozenTrack);
            break;
        case frozenTrack:
            if (!s.frozen || s.passesDone || !hudPreview(p)) return;
            heldDistinct=s.distinct;
            repaint();
            p.settings.compareLive=true;
            p.settings.referencePass=1;
            p.settings.comparison.view=CompareView::Pair;
            pausedFrames=s.frames;
            advance(heldTrack);
            break;
        case heldTrack:
            if (s.frames<=pausedFrames || elapsed<300) return;
            expect(s.frozen && s.distinct==heldDistinct && s.generation==monitorGeneration &&
                   p.lens.current(s) && aligned(p) && s.livePasses==3,"Tracked comparison lost the held input");
            p.settings.compareLive=false;
            p.shortcut(713);
            advance(resumedTrack);
            break;
        case resumedTrack:
            if (s.frozen || !hudPreview(p) || s.distinct==heldDistinct) return;
            expect(s.generation==monitorGeneration,"Resume recreated window capture");
            log<<"Tracked freeze, pass 1 vs 3, resume with new HUD pixels OK\n";
            p.settings.scale=.25f;
            p.shortcut(712);
            advance(full);
            break;
        case full:
            if (!p.lens.current(s) || s.livePasses!=3 || elapsed<250) return;
            expect(p.lens.full() && !p.lens.locked() && !IsIconic(p.window) &&
                   p.lens.fromWindow(),"Monitor transition hid controls or lost tracked source");
            checkBadge(p);
            expect(s.presentedWidth==unsigned(GetSystemMetrics(SM_CXSCREEN)) &&
                s.presentedHeight==unsigned(GetSystemMetrics(SM_CYSCREEN)),"Monitor dimensions");
            advance(panelUp);
            break;
        case panelUp:
            if (!s.firstFrame || elapsed<300) return;
            expect(!IsIconic(p.window) && p.lens.full() && !p.lens.locked(),"Monitor settings inaccessible");
            click();
            p.shortcut(711);
            advance(panelDown);
            break;
        case panelDown:
            if (!p.lens.current(s) || !IsIconic(p.window) || elapsed<250) return;
            monitorGeneration=s.generation;
            p.shortcut(713);
            advance(frozenFull);
            break;
        case frozenFull:
            expect(!p.finishing && p.lens.current(s) && s.generation==monitorGeneration &&
                   p.lens.full() && p.lens.locked() && p.lens.fromWindow() && IsIconic(p.window) &&
                   IsWindowVisible(p.lens.handle()),"Monitor freeze lost tracked source or lock");
            if (!s.frozen || s.passesDone || s.livePasses!=3) return;
            heldDistinct=s.distinct;
            p.studio.probe(sampleBox());
            advance(heldFull);
            break;
        case heldFull:
            if (!frozenPatch) {
                frozenPatch=p.studio.probe();
                if (!frozenPatch) return;
                repaint();
                p.settings.compareLive=true;
                p.settings.comparison.view=CompareView::Difference;
                p.updateWorker();
                p.studio.probe(sampleBox());
                return;
            }
            if (!p.studio.probe() || elapsed<300) return;
            expect(s.frozen && s.distinct==heldDistinct && s.generation==monitorGeneration &&
                   p.studio.probe()->original==frozenPatch->original, "Full-screen input changed while frozen");
            p.settings.compareLive=false;
            p.shortcut(713);
            p.studio.probe(sampleBox());
            advance(resumedFull);
            break;
        case resumedFull:
            if (s.frozen || !p.lens.current(s) || s.livePasses!=3 || elapsed<250) return;
            if (const auto patch=p.studio.probe(); !patch || patch->original==frozenPatch->original) {
                p.studio.probe(sampleBox());
                return;
            }
            expect(p.lens.full() && p.lens.locked() && p.lens.fromWindow() &&
                   s.generation==monitorGeneration && IsIconic(p.window),"Monitor resume lost tracked source");
            log<<"Monitor "<<s.presentedWidth<<'x'<<s.presentedHeight
               <<" freeze: identical input after repaint, fresh input after resume, return target preserved\n";
            p.settings.scale=1.f;
            p.shortcut(711); // Deliberately restore controls before changing modes.
            p.shortcut(712);
            advance(backToWindow);
            break;
        case backToWindow:
            if (!aligned(p) || !p.lens.current(s) || s.livePasses!=3 || s.width!=width || s.height!=height) return;
            expect(!p.lens.locked() && !p.lens.full() && p.lens.following(),"Wrong return mode");
            log<<"Tracked -> monitor -> panel -> monitor -> tracked, x3 and geometry restored\n";
            expect(DestroyWindow(board),"Destroy fixture");
            board=nullptr;
            advance(closed);
            break;
        case closed:
            if (p.lens.active() || IsWindowVisible(p.lens.handle()) || s.live || s.busy) return;
            expect(!IsWindowVisible(p.badge.handle()) && RegisterHotKey(p.window,799,MOD_NOREPEAT,VK_F19),
                   "Badge or shortcut remained active on close");
            UnregisterHotKey(p.window,799);
            {
                RECT actual{};
                expect(GetWindowRect(p.lens.handle(),&actual) && EqualRect(&actual,&manual),
                       "Free lens rectangle not restored");
            }
            if (!p.warning.empty()) log<<"Close notice: "<<p.warning<<'\n';
            if (!s.error.empty()) log<<"Capture close: "<<s.error<<'\n';
            log<<"Target destroyed, lens hidden and live capture ended\nPASS\n";
            p.close=true;
            break;
        }
    }
};
