// Included from the app translation unit in test builds. Screenshots are
// limited to the laboratory's own swap chain before opening any capture.
struct Smoke {
    static constexpr int side=400;
    HWND board=nullptr;
    Image source=makeScene(side,side,2);
    Picture live;
    fs::path png;
    std::ofstream log;
    ULONGLONG start=GetTickCount64(), next=0;
    int phase=0, cycles=0;
    bool full=false;
    int labFrames=0;
    unsigned hits=0;
    ULONGLONG motionStart=0;
    uint64_t baseline=0;
    int sweep=0;
    std::vector<double> timings;
    uint64_t sampled=0;
    static constexpr POINT center{80+side/2,80+side/2};

    explicit Smoke(Panel& p,bool exercise) : log(p.root/"local/ui-test.log"),full(exercise) {
        log<<std::unitbuf<<"Test "<<GetCurrentProcessId()<<" dpi="<<GetDpiForWindow(p.window)<<'\n';
        p.settings.hz=60;
        p.request(Task::Run);
    }
    ~Smoke() { if (board) DestroyWindow(board); }

    static void expect(bool ok,const char* why) {
        if (!ok) throw std::runtime_error(why);
    }

    static int error(const Image& a,const Image& b,int margin=0) {
        expect(a.width==b.width && a.height==b.height,"Image dimensions");
        int worst=0;
        for (int y=margin;y<int(a.height)-margin;++y)
            for (int x=margin;x<int(a.width)-margin;++x)
                for (int i=0;i<3;i++) {
                    const auto k=4*(y*a.width+x)+i;
                    worst=std::max(worst,std::abs(int(a.rgba[k])-int(b.rgba[k])));
                }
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
    void verifyDisplay(HWND hwnd) {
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
        verifyDisplay(p.lens.handle());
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
        if (!p.state.error.empty()) throw std::runtime_error(p.state.error);
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (now-start>45000) throw std::runtime_error(std::format("Timeout at phase {}",phase));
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
            log<<"Witness RGB max error "<<error(*s.image,source,3)<<'\n';
            expect(error(*s.image,source,3)==0,"Witness differs from source");
            p.settings.effect=true;
            ++phase;
            break;
        case 2:
            if (s.ms<=0 || !s.image || error(*s.image,source,3)==0) return;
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
            shortcut(713);
            ++phase;
            break;
        case 6:
            if (s.live || !s.original || s.step!=1 || s.running) return;
            log<<"Frozen RGB max error "<<error(*s.original,source)
               <<" | NR live vs lab "<<error(*s.image,*live,3)<<'\n';
            expect(error(*s.original,source)==0,"Freeze mismatch");
            expect(error(*s.image,*live,3)==0,"Live NR mismatch");
            p.startLens();
            ++phase;
            break;
        case 7:
            if (!s.firstFrame) return;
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
            if (s.live) return;
            expect(!p.lens.active() && !IsWindowVisible(p.lens.handle()),"Stop failed");
            log<<"Emergency stop OK\nPASS\n";
            p.close=true;
            break;
        case 10:
            sweep=(sweep+7)%1200+1;
            InvalidateRect(board,nullptr,FALSE);
            UpdateWindow(board);
            if (s.width!=1280 || s.height!=720 || s.ms<=0) return;
            if (!motionStart) motionStart=now;
            if (now-motionStart<1000) { baseline=s.frames; return; }
            if (sampled!=s.frames) {
                timings.push_back(s.ms);
                sampled=s.frames;
            }
            if (now-motionStart<6000) return;
            std::sort(timings.begin(),timings.end());
            log<<"Motion 1280x720 | "<<s.frames-baseline<<" presents over "<<now-motionStart-1000
               <<" ms | NR median "<<timings[timings.size()/2]<<" ms over "<<timings.size()
               <<" UI samples | VRAM "<<s.vram<<" MiB\n";
            expect(s.frames-baseline>5 && timings.size()>5,"Animated source stalled");
            shortcut(710);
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
            ++phase;
            break;
        case 23:
            p.renderer.screenshot(p.root/"local"/std::format("direct-{}.png",GetCurrentProcessId()));
            log<<"PNG load, review and zoom OK\nPASS\n";
            p.close=true;
            break;
        }
    }
};
