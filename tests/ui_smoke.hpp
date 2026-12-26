// Included from the app translation unit in test builds. Screenshots are
// limited to the laboratory's own swap chain before opening any capture.
struct Smoke {
    static constexpr int side=400;
    HWND board=nullptr;
    Image source=makeScene(side,side,2);
    Picture live, liveTen;
    fs::path png;
    std::ofstream log;
    ULONGLONG start=GetTickCount64(), next=0;
    int phase=0, lastPhase=-1, cycles=0;
    bool full=false;
    int labFrames=0;
    unsigned hits=0;
    static constexpr std::array motionPasses{1,3,10,20};
    size_t motionIndex=0;
    ULONGLONG motionStart=0, measureStart=0, stopStart=0;
    uint64_t baseline=0;
    int sweep=0;
    std::vector<double> timings;
    uint64_t sampled=0;
    static constexpr POINT center{80+side/2,80+side/2};

    explicit Smoke(Panel& p,bool exercise) : log(p.root/"local/ui-test.log"),full(exercise) {
        log<<std::unitbuf<<"Test "<<GetCurrentProcessId()<<" dpi="<<GetDpiForWindow(p.window)<<'\n';
        wchar_t title[128]{};
        expect(GetWindowTextW(p.window,title,int(std::size(title)))>0 &&
               std::wstring_view(title)==L"DLSS5IT","Unexpected main window title");
        log<<"Main title DLSS5IT OK\n";
        expect(p.settings.livePasses==1,"Default live pass count");
        p.settings.hz=60;
        p.request(Task::Run);
    }
    ~Smoke() { if (board) DestroyWindow(board); }

    static void expect(bool ok,const char* why) {
        if (!ok) throw std::runtime_error(why);
    }

    // The title bar is external to the render surface. Compare every RGB
    // pixel, including the first and last rows and columns.
    static int error(const Image& a,const Image& b) {
        expect(a.width==b.width && a.height==b.height &&
               a.rgba.size()==size_t(a.width)*a.height*4 && a.rgba.size()==b.rgba.size(),"Image dimensions");
        int worst=0;
        for (size_t p=0;p<a.rgba.size();p+=4)
            for (size_t k=p;k<p+3;++k)
                worst=std::max(worst,std::abs(int(a.rgba[k])-int(b.rgba[k])));
        return worst;
    }

    static LRESULT CALLBACK paint(HWND win,UINT msg,WPARAM wp,LPARAM lp) {
        if (msg==WM_LBUTTONUP) {
            auto* self=reinterpret_cast<Smoke*>(GetWindowLongPtrW(win,GWLP_USERDATA));
            if (self) ++self->hits;
            return 0;
        }
        if (msg==WM_PAINT) {
            PAINTSTRUCT ps{};
            auto dc=BeginPaint(win,&ps);
            const auto* self=reinterpret_cast<Smoke*>(GetWindowLongPtrW(win,GWLP_USERDATA));
            if (self) {
                auto pixels=self->source.rgba;
                for (size_t i=0;i<pixels.size();i+=4) std::swap(pixels[i],pixels[i+2]);
                BITMAPINFO info{};
                auto& b=info.bmiHeader;
                b.biSize=sizeof(b); b.biBitCount=32; b.biPlanes=1;
                b.biWidth=side; b.biHeight=-side;
                RECT rect{};
                GetClientRect(win,&rect);
                StretchDIBits(dc,0,0,rect.right,rect.bottom,0,0,side,side,pixels.data(),&info,DIB_RGB_COLORS,SRCCOPY);
                if (self->sweep) {
                    RECT mark{self->sweep,140,self->sweep+60,480};
                    FillRect(dc,&mark,static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
                }
            }
            EndPaint(win,&ps);
            return 0;
        }
        return DefWindowProcW(win,msg,wp,lp);
    }

    // Before capture starts, verify that DWM really composites both primary
    // colours on the test window. No capture exclusions have been requested.
    void verifyDisplay(Overlay& lens) {
        const auto hwnd=lens.handle();
        Gpu gpu(false);
        ShowWindow(hwnd,SW_SHOWNOACTIVATE);
        Presenter display(gpu,hwnd);
        auto* target=display.target(side,side);
        for (auto color : {RGB(255,0,0),RGB(0,0,255)}) {
            std::vector<uint8_t> pixels(4*side*side,255);
            for (size_t i=0;i<pixels.size();i+=4) {
                pixels[i]=GetRValue(color); pixels[i+1]=0; pixels[i+2]=GetBValue(color);
            }
            gpu.upload(target,pixels);
            display.present();
            DwmFlush();
            expect(WindowFromPoint(center)==hwnd,"Test window is obscured");
            auto dc=GetDC(nullptr);
            auto actual=GetPixel(dc,center.x,center.y);
            ReleaseDC(nullptr,dc);
            expect(actual==color,"DWM display mismatch");
        }
        // Check the actual DWM blend of the last (blue) frame with the
        // known RGB fixture underneath. Read only the test window's centre.
        const auto i=4*(side/2*side+side/2);
        const auto& bg=source.rgba;
        for (const int percent : {0,50,100}) {
            lens.setOpacity(percent);
            display.present();
            DwmFlush();
            DwmFlush();
            const auto hit=WindowFromPoint(center);
            expect(hit==board || hit==hwnd,"Opacity fixture is obscured");
            auto dc=GetDC(nullptr);
            const auto sample=GetPixel(dc,center.x,center.y);
            ReleaseDC(nullptr,dc);
            const int a=(percent*255+50)/100;
            int worst=0;
            for (int c=0;c<3;++c) {
                const int wanted=(bg[i+c]*(255-a)+(c==2 ? 255 : 0)*a+127)/255;
                worst=std::max(worst,std::abs(int((sample>>(8*c))&255)-wanted));
            }
            log<<"DWM opacity "<<percent<<"% RGB error "<<worst<<'\n';
            expect(sample!=CLR_INVALID && worst<=2,"Desktop transparency mismatch");
        }
        ShowWindow(hwnd,SW_HIDE);
        log<<"DWM display OK\n";
    }

    void open(Panel& p) {
        WNDCLASSW cls{};
        cls.lpfnWndProc=paint;
        cls.lpszClassName=L"DLSS5IT.Fixture";
        cls.hInstance=GetModuleHandleW(nullptr);
        RegisterClassW(&cls);
        board=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE,cls.lpszClassName,L"Mire de test",
            WS_POPUP,80,80,side,side,nullptr,nullptr,cls.hInstance,nullptr);
        expect(board!=nullptr,"Mire");
        SetWindowLongPtrW(board,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(this));
        ShowWindow(board,SW_SHOWNOACTIVATE);
        UpdateWindow(board);
        DwmFlush();
        expect(RegisterHotKey(board,98,MOD_CONTROL|MOD_ALT,'X'),"Ctrl Alt X already in use");
        p.startLens();
        UnregisterHotKey(board,98);
        expect(!p.lens.active() && !p.warning.empty(),"Missed hotkey conflict");
        log<<"Hotkey conflict caught\n";
        SetWindowPos(p.lens.handle(),HWND_TOPMOST,80,80,side,side,SWP_NOACTIVATE);
        verifyDisplay(p.lens);
        p.settings.effect=false;
        p.startLens();
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        for (const auto hwnd : {p.window,p.lens.handle()}) {
            DWORD mode=0;
            expect(GetWindowDisplayAffinity(hwnd,&mode) && mode==WDA_EXCLUDEFROMCAPTURE,"Capture affinity");
        }
        log<<"Capture exclusions verified\n";
    }

    void poll(Panel& p) {
        const auto now=GetTickCount64();
        if (phase!=lastPhase) {
            log<<"Phase "<<phase<<" at "<<now-start<<" ms\n";
            lastPhase=phase;
        }
        if (!p.state.error.empty()) throw std::runtime_error(p.state.error);
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (now-start>90000) throw std::runtime_error(std::format(
            "Timeout at phase {}, passes requested {}, presented {}, in progress {}",
            phase,p.settings.livePasses,p.state.livePasses,p.state.passesDone));
        if (now<next) return;
        auto shortcut=[&](int id){ SendMessageW(p.window,WM_HOTKEY,id,0); };
        const auto& s=p.state;
        switch (phase) {
        case 0:
            if (s.latest!=10 || s.running) return;
            p.renderer.screenshot(p.root/"local"/std::format("laboratoire-{}.png",GetCurrentProcessId()));
            log<<"10 passes presented\n";
            if (!full) {
                png=p.root/"local"/std::format("smoke-{}-{}.png",GetCurrentProcessId(),start);
                savePng(source,png);
                p.request({Task::Load,0,png});
                phase=20;
                return;
            }
            open(p);
            ++phase;
            break;
        case 1:
            if (!s.firstFrame || !s.image) return;
            log<<"Witness RGB max error "<<error(*s.image,source)<<'\n';
            expect(error(*s.image,source)==0,"Witness differs from source");
            p.settings.effect=true;
            ++phase;
            break;
        case 2:
            if (s.ms<=0 || !s.image || error(*s.image,source)==0) return;
            expect(s.livePasses==1,"Expected one live pass");
            live=s.image;
            log<<"NR "<<s.ms<<" ms\n";
            ++phase;
            break;
        case 3:
            expect(WindowFromPoint(center)==p.lens.handle(),"Unlocked hit-test");
            shortcut(711);
            ++phase;
            next=now+50;
            break;
        case 4:
            expect(p.lens.locked() && IsIconic(p.window),"Lock failed");
            {
                const auto hit=WindowFromPoint(center);
                expect(hit==board,"Click did not pass through");
                SendMessageW(hit,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(side/2,side/2));
                SendMessageW(hit,WM_LBUTTONUP,0,MAKELPARAM(side/2,side/2));
                expect(hits==unsigned(cycles+1),"Target did not receive click");
            }
            shortcut(711);
            phase=++cycles<10 ? 3 : 5;
            next=now+50;
            break;
        case 5:
            log<<"10 lock cycles OK\n";
            p.settings.livePasses=10;
            phase=11;
            break;
        case 11:
            if (s.livePasses!=10 || s.passesDone || !s.image) return;
            expect(error(*s.image,*live)>0,"Pass 10 identical to pass 1");
            liveTen=s.image;
            log<<"Live 10 passes "<<s.ms<<" ms\n";
            shortcut(714);
            expect(p.settings.livePasses==11,"PageUp did not increment live passes");
            ++phase;
            break;
        case 12:
            if (s.livePasses!=11 || s.passesDone || !s.image) return;
            expect(error(*s.image,*liveTen)>0,"Pass 11 identical to pass 10");
            shortcut(715);
            expect(p.settings.livePasses==10,"PageDown did not decrement live passes");
            ++phase;
            break;
        case 13:
            if (s.livePasses!=10 || s.passesDone || !s.image) return;
            expect(error(*s.image,*liveTen)==0,"Returning to pass 10 changed RGB");
            log<<"Live 1 -> 10 -> 11 -> 10 OK\n";
            shortcut(711);
            shortcut(714);
            phase=17;
            break;
        case 17:
            if (s.livePasses!=11 || s.passesDone) return;
            expect(p.lens.locked() && p.settings.livePasses==11,"Locked shortcut failed");
            shortcut(715);
            phase=18;
            break;
        case 18:
            if (s.livePasses!=10 || s.passesDone) return;
            expect(p.lens.locked() && p.settings.livePasses==10,"Locked decrement failed");
            log<<"Locked pass keys OK\n";
            shortcut(711);
            p.settings.livePasses=maxLivePasses;
            phase=19;
            break;
        case 19:
            if (s.livePasses!=maxLivePasses || s.passesDone || !s.image) return;
            expect(error(*s.image,*liveTen)>0,"Pass 100 identical to pass 10");
            log<<"Full 100-pass frame at 400x400, NR "<<s.ms<<" ms\n";
            p.settings.livePasses=10;
            shortcut(713);
            phase=6;
            break;
        case 6:
            if (s.live || !s.original || !s.image || s.step!=1 || s.running) return;
            log<<"Frozen RGB max error "<<error(*s.original,source)
               <<" | NR live vs lab "<<error(*s.image,*live)<<'\n';
            expect(error(*s.original,source)==0,"Freeze mismatch");
            expect(error(*s.image,*live)==0,"Live NR mismatch");
            // T2 continues from the single pass just computed by Freeze.
            p.settings.count=10;
            p.settings.temporal=false;
            p.settings.feedback=1.f;
            p.request(Task::Run);
            phase=14;
            break;
        case 14: {
            if (s.running || s.step!=10 || !s.image) return;
            const auto diff=error(*s.image,*liveTen);
            log<<"Pass 10 live vs lab T2 RGB max error "<<diff<<'\n';
            expect(diff==0,"Live NR mismatch at T2 pass 10");
            p.startLens();
            phase=15;
            break;
        }
        case 15:
            if (!s.firstFrame || s.livePasses!=10 || s.passesDone) return;
            p.settings.livePasses=1;
            phase=7;
            break;
        case 7:
            if (!s.firstFrame || s.livePasses!=1 || s.passesDone || !s.image) return;
            expect(error(*s.image,*live)==0,"Returning to pass 1 changed RGB");
            log<<"Live 10 -> 1 OK\n";
            p.settings.scale=.5f;
            ++phase;
            break;
        case 8:
            if (s.width!=side/2 || s.height!=side/2) return;
            log<<"Half scale OK\n";
            // Verify geometry and restore without ever sampling the desktop
            // beyond the fixture. The worker receives only the restored rect.
            shortcut(712);
            expect(p.lens.full() && p.lens.locked(),"Fullscreen lock");
            shortcut(712);
            expect(!p.lens.full() && !p.lens.locked() && p.lens.view().rect.left==80,"Restore");
            if (GetSystemMetrics(SM_CXSCREEN)>=1360 && GetSystemMetrics(SM_CYSCREEN)>=800) {
                SetWindowPos(board,HWND_TOPMOST,80,80,1280,720,SWP_NOACTIVATE);
                InvalidateRect(board,nullptr,FALSE);
                UpdateWindow(board);
                DwmFlush();
                SetWindowPos(p.lens.handle(),HWND_TOPMOST,80,80,1280,720,SWP_NOACTIVATE);
                p.settings.scale=1.f;
                shortcut(711);
                phase=10;
            } else {
                shortcut(710);
                phase=9;
            }
            break;
        case 9:
            if (stopStart && s.live) expect(s.frames==baseline,"Frame presented despite emergency stop");
            if (s.live) return;
            expect(!p.lens.active() && !IsWindowVisible(p.lens.handle()),"Stop failed");
            expect(s.passesDone==0,"Stale pass progress after stop");
            if (stopStart) log<<"Stop acknowledged in "<<now-stopStart<<" ms\n";
            log<<"Emergency stop OK\nPASS\n";
            p.close=true;
            break;
        case 10: {
            sweep=(sweep+7)%1200+1;
            InvalidateRect(board,nullptr,FALSE);
            UpdateWindow(board);
            const int passes=motionPasses[motionIndex];
            if (s.width!=1280 || s.height!=720 || s.livePasses!=passes || s.ms<=0 || s.passesDone) return;
            if (!motionStart) {
                log<<"Warm-up 1280x720 x "<<passes<<'\n';
                motionStart=now;
            }
            if (now-motionStart<600) return;
            if (!measureStart) {
                measureStart=now;
                baseline=sampled=s.frames;
                return;
            }
            if (sampled!=s.frames) {
                timings.push_back(s.ms);
                sampled=s.frames;
            }
            if (now-measureStart<3000) return;
            expect(s.frames-baseline>5 && timings.size()>5,"Animated source stalled");
            std::sort(timings.begin(),timings.end());
            const auto n=timings.size();
            const double median=(timings[(n-1)/2]+timings[n/2])*.5;
            log<<"Motion 1280x720 x "<<passes<<" | "<<s.frames-baseline<<" presents over "<<now-measureStart
               <<" ms | "<<1000.*double(s.frames-baseline)/double(now-measureStart)<<" fps"
               <<" | NR GPU median "<<median<<" ms over "<<n
               <<" UI samples | VRAM "<<s.vram<<" MiB\n";
            if (++motionIndex<motionPasses.size()) {
                p.settings.livePasses=motionPasses[motionIndex];
                motionStart=measureStart=0;
                timings.clear();
                break;
            }
            p.settings.livePasses=100;
            phase=16;
            break;
        }
        case 16:
            // A final 20-pass frame may still be in flight. Wait for progress
            // that can only belong to the requested 100-pass frame.
            if (s.passesDone<=motionPasses.back()) {
                sweep=(sweep+7)%1200+1;
                InvalidateRect(board,nullptr,FALSE);
                UpdateWindow(board);
                return;
            }
            expect(s.passesDone<100,"Unexpected partial frame progress");
            log<<"Emergency stop during pass sequence at "<<s.passesDone<<"/100\n";
            baseline=s.frames;
            stopStart=now;
            shortcut(710);
            expect(!p.lens.active() && !IsWindowVisible(p.lens.handle()),"Stop did not hide lens immediately");
            p.studio.send(Task::Reset);
            phase=9;
            break;
        case 20:
            if (!s.image || s.width!=side || s.step) return;
            expect(*s.original==source,"Loaded PNG differs");
            p.settings.count=100;
            p.settings.feedback=.9f;
            p.request(Task::Run);
            ++phase;
            break;
        case 21:
            if (s.running) ++labFrames;
            if (s.latest!=100 || s.running) return;
            expect(labFrames>5,"UI did not update during 100 passes");
            log<<labFrames<<" panel updates during 100 passes\n";
            p.zoomFactor=2.f; p.offset={u(16),u(22)}; p.settings.split=.33f;
            p.request({Task::Review,5});
            ++phase;
            break;
        case 22:
            if (s.step!=5) return;
            p.renderer.screenshot(p.root/"local"/std::format("zoom-{}.png",GetCurrentProcessId()));
            p.direct=true;
            p.settings.livePasses=10;
            ++phase;
            break;
        case 23:
            p.renderer.screenshot(p.root/"local"/std::format("direct-{}.png",GetCurrentProcessId()));
            log<<"PNG load, review and zoom OK\n";
            p.direct=false;
            p.settings.hz=1;
            p.request(Task::Loop);
            ++phase;
            break;
        case 24:
            if (!s.running || s.latest<101) return;
            p.resetSettings();
            ++phase;
            break;
        case 25:
            if (s.running) return;
            expect(s.latest>=101 && *s.original==source && p.settings.count==10 &&
                   p.settings.feedback==1.f && p.zoomFactor==1.f,"Lab reset cleared the source or history");
            p.request({Task::Review,5});
            ++phase;
            break;
        case 26:
            if (s.step!=5) return;
            log<<"Lab reset paused the loop and preserved the original and pass history\nPASS\n";
            p.close=true;
            break;
        }
    }
};
