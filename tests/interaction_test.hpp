// An independent PNG viewer supplies the real photograph. A small, opaque
// Win32 board can be raised in its place behind the same locked free lens.
struct InteractionTest {
    TestSource source;
    TestDisplay keepAwake;
    std::ofstream log;
    Image photo, pattern=makeScene(400,400,2);
    HWND board=nullptr,copy=nullptr;
    enum Phase { open, place, checkPhoto, moved, movedLens, cover, uncovered, edges, returnFrame,
        reference, seed, advance, exact, loop, pause, resetMove, changeSource, cut, clean, prepareZero, zero,
        extreme, loseDevice, resetDevice, again, close };
    Phase phase=open;
    ULONGLONG since=GetTickCount64();
    uint64_t generation=0, step=0;
    int corner=0;
    RECT box{},originalWindow{};
    std::shared_ptr<const TestProbe> ten,one,afterCut;
    uint64_t previousCuts=0;
    static constexpr int side=400;
    explicit InteractionTest(Panel& p): log(p.root/"local/ui-test.log"),
        photo(loadPng(p.root/"local/corpus/curiosity.png")) {
        if (source.kind!=L"photo") throw std::runtime_error("Run interaction test with photo");
        p.direct=true;
        log<<std::unitbuf<<"Interaction "<<GetCurrentProcessId()<<" dpi="<<GetDpiForWindow(p.window)<<'\n';
    }
    ~InteractionTest() {
        if (board) DestroyWindow(board);
        if (copy) DestroyWindow(copy);
    }
    static void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
    static LRESULT CALLBACK paint(HWND win,UINT msg,WPARAM wp,LPARAM lp) {
        if (msg!=WM_PAINT) return DefWindowProcW(win,msg,wp,lp);
        PAINTSTRUCT ps{};
        auto dc=BeginPaint(win,&ps);
        auto* test=reinterpret_cast<InteractionTest*>(GetWindowLongPtrW(win,GWLP_USERDATA));
        if (test) {
            auto bytes=test->pattern.rgba;
            for (size_t i=0;i<bytes.size();i+=4) std::swap(bytes[i],bytes[i+2]);
            BITMAPINFO info{};
            auto& header=info.bmiHeader;
            header.biSize=sizeof(header); header.biPlanes=1; header.biBitCount=32;
            header.biWidth=side; header.biHeight=-side;
            SetDIBitsToDevice(dc,0,0,side,side,0,0,0,side,bytes.data(),&info,DIB_RGB_COLORS);
        }
        EndPaint(win,&ps);
        return 0;
    }
    void go(Phase next) {
        since=GetTickCount64();
        phase=next;
        log<<"Phase "<<int(phase)<<'\n';
    }
    static RECT square(LONG x,LONG y) { return {x,y,x+side,y+side}; }
    void sample(Panel& p) {
        p.studio.update(p.settings,p.lens.view());
        RECT region=box;
        InflateRect(&region,-12,-12);
        p.studio.probe(region);
    }
    bool exactRaw(Panel& p,const TestProbe& patch,bool boardVisible) const {
        const auto area=boardVisible ? box : source.client();
        const auto& wanted=boardVisible ? pattern : photo;
        if (patch.width!=side-24 || patch.height!=side-24) return false;
        for (unsigned y=0;y<patch.height;++y) for (unsigned x=0;x<patch.width;++x) {
            const unsigned col=x+patch.screen.left-area.left,row=y+patch.screen.top-area.top;
            if (col>=wanted.width || row>=wanted.height) return false;
            const size_t a=4*(y*patch.width+x),b=4*(row*wanted.width+col);
            if (std::memcmp(&wanted.rgba[b],&patch.original[a],3)) return false;
        }
        auto current=p.lens.view();
        return EqualRect(&current.rect,&box) && p.lens.current(p.state) && IsWindowVisible(current.window);
    }
    void moveLens(Panel& p,RECT dest,bool moveBoard) {
        if (p.lens.locked()) p.shortcut(711);
        const auto hwnd=p.lens.handle();
        SendMessageW(hwnd,WM_ENTERSIZEMOVE,0,0);
        if (moveBoard) {
            require(SetWindowPos(board,HWND_TOPMOST,dest.left,dest.top,side,side,
                SWP_NOACTIVATE|SWP_SHOWWINDOW)!=FALSE,"Show test board");
            UpdateWindow(board);
        }
        require(SetWindowPos(hwnd,HWND_TOPMOST,dest.left,dest.top,side,side,SWP_NOACTIVATE)!=FALSE,"Move lens");
        SendMessageW(hwnd,WM_EXITSIZEMOVE,0,0);
        box=dest;
        p.shortcut(711);
        DwmFlush();
        sample(p);
    }
    void poll(Panel& p) {
        const auto elapsed=GetTickCount64()-since;
        const auto& s=p.state;
        if (elapsed>25000) throw std::runtime_error(std::format("Interaction timeout phase={} frame={} pass={} iterations={}",
            int(phase),s.frames,s.livePasses,s.iterations));
        if (phase!=loseDevice && phase!=resetDevice && phase!=close) {
            if (!p.warning.empty()) throw std::runtime_error(p.warning);
            if (!s.error.empty()) throw std::runtime_error(s.error);
        }
        const auto patch=p.studio.probe();
        auto matching=[&](bool onBoard) {
            if (!patch) return false;
            if (exactRaw(p,*patch,onBoard)) return true;
            sample(p);
            return false;
        };
        switch (phase) {
        case open: {
            if (!s.original) return;
            WNDCLASSW cls{};
            cls.lpfnWndProc=paint;
            cls.hInstance=GetModuleHandleW(nullptr);
            cls.lpszClassName=L"DLSS5IT.Interaction";
            require(RegisterClassW(&cls)!=0,"Interaction class");
            board=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,cls.lpszClassName,L"Mire",WS_POPUP,
                0,0,side,side,nullptr,nullptr,cls.hInstance,nullptr);
            require(board!=nullptr,"Interaction fixture");
            SetWindowLongPtrW(board,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(this));
            copy=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,cls.lpszClassName,L"Mire jumelle",WS_POPUP,
                800,160,side,side,nullptr,nullptr,cls.hInstance,nullptr);
            require(copy!=nullptr,"Second fixture");
            SetWindowLongPtrW(copy,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(this));
            require(GetWindowRect(source.win,&originalWindow)!=FALSE,"Photo placement");
            auto photoBox=source.client();
            box=square(photoBox.left+120,photoBox.top+150);
            p.lens.restoreManual(box);
            p.startLens();
            p.lens.lock(true);
            SetForegroundWindow(source.win);
            generation=p.lens.view().generation;
            go(place);
            return;
        }
        case place:
            if (!source.ready(p,ViewMode::Free) || elapsed<350) return;
            sample(p);
            go(checkPhoto);
            return;
        case checkPhoto:
            if (!matching(false)) return;
            require(patch->displayed!=patch->original,"Photo effect missing");
            log<<"Static photo interior exact RGB\n";
            source.validate();
            require(SetWindowPos(source.win,nullptr,originalWindow.left+75,originalWindow.top+47,0,0,
              SWP_NOZORDER|SWP_NOSIZE|SWP_NOACTIVATE)!=FALSE,"Move photo");
            DwmFlush();
            sample(p);
            go(moved);
            return;
        case moved: {
            if (!matching(false)) return;
            log<<"Photo moved under fixed frame, exact RGB\n";
            auto dest=box;
            OffsetRect(&dest,115,53);
            moveLens(p,dest,false);
            go(movedLens);
            return;
        }
        case movedLens:
            if (!matching(false)) return;
            log<<"Frame moved over photo, exact RGB\n";
            moveLens(p,box,true);
            go(cover);
            return;
        case cover:
            if (!matching(true)) return;
            ShowWindow(board,SW_HIDE);
            DwmFlush();
            sample(p);
            go(uncovered);
            return;
        case uncovered:
            if (!matching(false)) return;
            require(generation==s.generation,"Unexpected source selection");
            log<<"Two processes behind the same frame and back, exact RGB\n";
            moveLens(p,square(0,0),true);
            go(edges);
            return;
        case edges:
            if (!matching(true)) return;
            log<<"Corner "<<corner<<" at "<<box.left<<','<<box.top<<" exact RGB\n";
            if (++corner<4) {
                moveLens(p,square((corner&1) ? GetSystemMetrics(SM_CXSCREEN)-side : 0,
                                  (corner&2) ? GetSystemMetrics(SM_CYSCREEN)-side : 0),true);
                return;
            }
            p.settings.scale=.125f;
            p.shortcut(712);
            go(returnFrame);
            return;
        case returnFrame:
            if (!source.ready(p,ViewMode::Monitor) || elapsed<300) return;
            p.settings.scale=1;
            p.shortcut(712);
            require(p.lens.locked() && !p.lens.full(),"Fullscreen did not restore lock");
            go(reference);
            return;
        case reference:
            if (!source.ready(p,ViewMode::Free) || s.width!=side || s.height!=side || s.livePasses!=1 || elapsed<200) return;
            require([&]{ auto actual=p.lens.view().rect; return EqualRect(&box,&actual); }(),"Fullscreen lost manual geometry");
            log<<"Free to monitor to locked free OK\n";
            // Move away from the taskbar after leaving fullscreen, then
            // avoid the count badge by using the unlocked preview.
            moveLens(p,square(100,160),true);
            p.shortcut(711);
            require(SetWindowPos(copy,HWND_TOPMOST,800,160,side,side,SWP_NOACTIVATE|SWP_SHOWWINDOW)!=FALSE,
                    "Second fixture placement");
            UpdateWindow(copy);
            p.settings.livePasses=10;
            sample(p);
            go(seed);
            return;
        case seed:
            if (!matching(true)) return;
            if (patch->passes!=10) { sample(p); return; }
            ten=patch;
            p.settings.livePasses=1;
            p.settings.liveLoop=true;
            p.settings.liveBeta=1.f;
            p.settings.hz=1;
            p.request(Task::StepLive);
            go(advance);
            return;
        case advance:
            if (!s.loopPaused || s.iterations<1 || s.livePasses!=1) return;
            require(s.iterations==1,"Unexpected first iteration");
            sample(p);
            go(exact);
            return;
        case exact:
            if (!matching(true)) return;
            if (!one) one=patch;
            if (s.iterations<10) {
                p.request(Task::StepLive);
                sample(p);
                return;
            }
            require(s.iterations==10 && ten->displayed==patch->displayed,"Live beta 1 differs from T2 x10");
            log<<"10 single live steps = x10 RGB exactly\n";
            p.settings.hz=60;
            p.request(Task::PauseLive);
            go(loop);
            return;
        case loop:
            if (s.iterations<110) return;
            p.request(Task::PauseLive);
            go(pause);
            return;
        case pause:
            if (!s.loopPaused) return;
            if (!step) step=s.iterations;
            if (elapsed<350) return;
            require(step==s.iterations,"Pause advanced loop");
            log<<"Live loop paused at "<<step<<" iterations\n";
            // Same pixels at a different location. A cut detector cannot
            // reset the drift here, only invalidation of the old crop can.
            moveLens(p,square(800,160),false);
            p.shortcut(711);
            go(resetMove);
            return;
        case resetMove:
            if (!matching(true) || !s.loopPaused || s.iterations!=1) return;
            require(patch->displayed==one->displayed,"Position change leaked previous history");
            log<<"Moved after drift, fresh first pass RGB exact\n";
            // Keep the frame still. Change only the content behind it.
            previousCuts=s.cuts;
            pattern=makeScene(side,side,0);
            InvalidateRect(copy,nullptr,FALSE);
            UpdateWindow(copy);
            DwmFlush();
            go(changeSource);
            return;
        case changeSource:
            if (elapsed<300) return;
            p.request(Task::StepLive);
            sample(p);
            go(cut);
            return;
        case cut:
            if (!matching(true)) return;
            if (!s.loopPaused || s.cuts<=previousCuts || s.iterations!=1) return;
            afterCut=patch;
            p.request(Task::ResetLive);
            sample(p);
            go(clean);
            return;
        case clean:
            if (!matching(true) || elapsed<200) return;
            require(afterCut->displayed==patch->displayed,"Scene change leaked previous feedback");
            log<<"Scene cut in paused loop, clean first pass RGB exact\n";
            pattern=makeScene(side,side,2);
            InvalidateRect(copy,nullptr,FALSE);
            UpdateWindow(copy);
            DwmFlush();
            go(prepareZero);
            return;
        case prepareZero:
            if (elapsed<300) return;
            p.settings.liveBeta=0;
            p.request(Task::ResetLive);
            p.request(Task::StepLive);
            sample(p);
            go(zero);
            return;
        case zero:
            if (!matching(true) || !s.loopPaused || s.iterations>2) return;
            require(one->displayed==patch->displayed,"Beta zero reset mismatch");
            log<<"Beta zero RGB exact\n";
            p.settings.liveLoop=false;
            p.settings.model.intensity=10.f;
            p.settings.model.tone=4.f;
            p.settings.model.structure=5.f;
            p.settings.model.style=2;
            p.settings.model.mask=0;
            p.settings.gain=2.f;
            p.extreme=true;
            p.settings.livePasses=5;
            sample(p);
            go(extreme);
            return;
        case extreme:
            if (!matching(true)) return;
            if (patch->passes!=5) { sample(p); return; }
            require(patch->displayed!=one->displayed,"Extreme controls no effect");
            log<<"Extreme forces, style 2, mask 0, gain 2, x5 changed RGB\n";
            p.studio.simulateDeviceLoss();
            go(loseDevice);
            return;
        case loseDevice:
            if (!s.deviceLost || p.lens.active() || IsWindowVisible(p.lens.handle())) return;
            p.settings={};
            p.extreme=false;
            p.request(Task::Reinitialize);
            go(resetDevice);
            return;
        case resetDevice:
            if (s.deviceLost || !s.original || s.busy || p.finishing) return;
            p.startLens();
            go(again);
            return;
        case again:
            if (!p.lens.current(s) || s.livePasses!=1) return;
            log<<"Simulated device failure, overlay hidden and model restarted OK\n";
            require(SetWindowDisplayAffinity(p.lens.handle(),WDA_NONE)!=FALSE,"Could not revoke test exclusion");
            go(close);
            return;
        case close:
            if (p.lens.active() || s.live || IsWindowVisible(p.lens.handle())) return;
            if (p.warning.empty() && s.error.empty()) throw std::runtime_error("Silent loss of exclusion");
            log<<"Exclusion revoked, overlay stopped\nOK\n";
            p.close=true;
            return;
        default: break;
        }
    }
};
