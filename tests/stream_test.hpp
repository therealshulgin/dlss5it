// --stream-test runs against the isolated marked video in tools/sources.ps1.
// The only pixels sampled are from a verified crop of that fixture, in memory.
struct StreamTest {
    TestSource source;
    std::ofstream log;
    struct Comparison {
        int exact=0, maxError=0, differentFromRaw=0;
    };
    std::future<Comparison> witness;
    enum Phase { init, click, waitImage, sample, fallback, windows, reconnect, monitorSample, translated, partial, restored, empty, resumed,
                 french, english, freeze, frozenPair, frozenDiff, png, loop, pauseLoop, hideCompare, showCompare,
                 resume, changed, reset, stopped, tracked, full, finished };
    Phase phase=init;
    ULONGLONG since=GetTickCount64();
    int clickFrame=0;
    bool moved=false, covered=false;
    bool directGpu=false;
    bool floatingOnly=false;
    fs::path pngFile;
    std::shared_ptr<const TestProbe> reference;
    RECT box{}, patch{}, savedVideo{}, originalPanel{};
    uint64_t previousGeneration=0, frozenDistinct=0;
    uint64_t pausedIteration=0, pausedFrame=0;
    ImVec2 point{};

    explicit StreamTest(Panel& p,bool floating) : log(p.root/"local/ui-test.log"),floatingOnly(floating) {
        expect(source.kind==L"video" && log.is_open() && !p.persistence,"Stream test requires a video fixture");
        log<<std::unitbuf<<"Stream "<<GetCurrentProcessId()<<" source_pid="<<source.pid
           <<" dpi="<<GetDpiForWindow(p.window)<<'\n';
        p.mode=ViewMode::Free;
        expect(p.streaming,"Streaming should be enabled by default");
        p.settings=Settings{};
        wchar_t input[16]{};
        directGpu=GetEnvironmentVariableW(L"DLSS5IT_TEST_INPUT",input,16)==3 && std::wstring_view(input)==L"gpu";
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
        if (phase==click || phase==french || phase==english || phase==reset || phase==freeze || phase==resume) {
            io.AddMousePosEvent(point.x,point.y);
            io.AddMouseButtonEvent(0,++clickFrame==2);
        } else io.AddMousePosEvent(1,1);
    }

    static void visible(HWND w) {
        DWORD cloaked=0, affinity=0;
        expect(IsWindowVisible(w) && !IsIconic(w) &&
               SUCCEEDED(DwmGetWindowAttribute(w,DWMWA_CLOAKED,&cloaked,sizeof(cloaked))) &&
               !cloaked,"Streaming window invisible, minimized or cloaked");
        expect(GetWindowDisplayAffinity(w,&affinity) && affinity==WDA_NONE,
               "Streaming window excluded from display capture");
    }
    void checkCrop() const {
        const auto client=source.client();
        expect(box.left>client.left && box.top>client.top &&
               box.right<client.right && box.bottom<client.bottom,"Crop outside test video");
    }
    void place(Panel& p) {
        // Keep both crops on the exposed left portion of the player.
        RECT panel{}, outer{};
        const auto client=source.client();
        expect(GetWindowRect(p.window,&panel) && GetWindowRect(source.win,&outer),"Cannot locate test windows");
        const LONG x=panel.left-390, y=(panel.top+panel.bottom)/2;
        const LONG dx=x-client.left-(client.right-client.left)*5/12;
        const LONG dy=y-client.top-(client.bottom-client.top)*2/3;
        // The comparison-only run does not require the player to take focus.
        if (!floatingOnly) SetForegroundWindow(p.window);
        expect(SetWindowPos(source.win,floatingOnly ? HWND_TOPMOST : p.window,outer.left+dx,outer.top+dy,0,0,
                            SWP_NOACTIVATE|SWP_NOSIZE)!=FALSE,"Cannot position test video behind panel");
        box={x-225,y-160,x+225,y+160};
        checkCrop();
        expect(WindowFromPoint({x,y})==source.win,"Test video occluded");
        expect(source.video(2)==240,"Test video did not pause at the requested frame");
        p.lens.restoreManual(box);
        point=p.openPoint;
        expect(point.x>0 && point.y>0,"Open button missing");
        log<<"Video paused at 240 beside panel, opening 450x320 through ImGui\n";
    }
    void moveAndResize(HWND shell) {
        RECT outer{};
        expect(GetWindowRect(shell,&outer),"Cannot locate title");
        OffsetRect(&box,31,9);
        box.right+=46;
        box.bottom+=32;
        checkCrop();
        SendMessageW(shell,WM_ENTERSIZEMOVE,0,0);
        const auto ok=SetWindowPos(shell,nullptr,outer.left+31,outer.top+9,
            outer.right-outer.left+46,outer.bottom-outer.top+32,SWP_NOACTIVATE|SWP_NOZORDER);
        SendMessageW(shell,WM_EXITSIZEMOVE,0,0);
        expect(ok!=FALSE,"Cannot move and resize title");
        moved=true;
    }
    void checkInput(const Panel& p) const {
        const auto shell=p.lens.shellHandle();
        const POINT center{(box.left+box.right)/2,(box.top+box.bottom)/2};
        const POINT title{center.x,box.top-GetSystemMetricsForDpi(SM_CYCAPTION,GetDpiForWindow(shell))/2};
        expect(WindowFromPoint(title)==shell &&
               SendMessageW(shell,WM_NCHITTEST,0,MAKELPARAM(title.x,title.y))==HTCAPTION,
               "Floating title is not draggable");
        const auto hit=MAKELPARAM(center.x,center.y);
        expect(SendMessageW(shell,WM_NCHITTEST,0,hit)==HTTRANSPARENT &&
               SendMessageW(p.lens.handle(),WM_NCHITTEST,0,hit)==HTTRANSPARENT &&
               WindowFromPoint(center)==source.win,"Click at lens center does not reach test video");
    }
    void moveTo(Panel& p,LONG x,LONG y) const {
        const auto shell=p.lens.shellHandle();
        RECT outer{};
        POINT at{};
        expect(GetWindowRect(shell,&outer) && ClientToScreen(shell,&at),"Cannot locate floating client");
        SendMessageW(shell,WM_ENTERSIZEMOVE,0,0);
        const auto ok=SetWindowPos(shell,nullptr,outer.left+x-at.x,outer.top+y-at.y,0,0,
                                   SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOSIZE);
        SendMessageW(shell,WM_EXITSIZEMOVE,0,0);
        expect(ok!=FALSE,"Cannot translate floating window");
    }
    void coverWithPanel(const Panel& p,bool cover) {
        if (cover) {
            previousGeneration=p.lens.view().generation;
            expect(GetWindowRect(p.window,&originalPanel),"Panel position missing");
        }
        expect(SetWindowPos(p.window,HWND_TOP,cover ? box.left-32 : originalPanel.left,
                            originalPanel.top,0,0,SWP_NOSIZE)!=FALSE,"Cannot move panel across the lens");
        covered=cover;
    }
    void shiftVideo(const Panel& p,bool restore) {
        const auto client=source.client();
        LONG dx=0;
        if (!restore) {
            // Leave just over half the 496 px crop on the video. Its center
            // must still target the verified client, even during the move.
            dx=(box.left+box.right)/2-8-client.left;
            expect(dx>0,"Test video cannot shift right");
        }
        previousGeneration=p.lens.view().generation;
        RECT before{};
        expect(GetWindowRect(source.win,&before),"Cannot locate test video");
        expect(SetWindowPos(source.win,nullptr,restore ? savedVideo.left : before.left+dx,savedVideo.top,0,0,
                            SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOSIZE)!=FALSE,"Cannot shift test video");
        RECT current{};
        const auto shifted=source.client();
        const POINT center{(box.left+box.right)/2,(box.top+box.bottom)/2};
        expect(PtInRect(&shifted,center) && GetWindowRect(source.win,&current) &&
               (!restore || EqualRect(&current,&savedVideo)),"Incorrect test video position");
    }
    void checkImage(const Panel& p,bool clipped=false) {
        visible(p.lens.handle());
        const auto view=p.lens.view();
        RECT r{},panel{},overlap{},frame{},expected{},client{};
        expect(GetWindowRect(p.window,&panel),"Panel position missing");
        const bool intersects=IntersectRect(&overlap,&box,&panel)!=FALSE;
        expect(covered ? intersects && EqualRect(&overlap,&box) : !intersects,
               "Unexpected overlap with the controls");
        const auto shell=p.lens.shellHandle();
        expect(GetClientRect(shell,&client),"Cannot inspect floating client");
        MapWindowPoints(shell,nullptr,reinterpret_cast<POINT*>(&client),2);
        expect(EqualRect(&client,&box),"Floating client moved or shrank with the video");
        expect(SUCCEEDED(DwmGetWindowAttribute(source.win,DWMWA_EXTENDED_FRAME_BOUNDS,&frame,sizeof(frame))) &&
               IntersectRect(&expected,&frame,&box),"No intersection with test video");
        if (clipped) {
            expect(expected.left>box.left && expected.right==box.right && expected.top==box.top &&
                   expected.bottom==box.bottom,"Video should cover only the right part of the lens");
        } else {
            checkCrop();
            expect(EqualRect(&expected,&box),"Test video does not cover the full lens");
        }
        expect(view.target==source.win && EqualRect(&view.rect,&expected) &&
               GetWindowRect(p.lens.handle(),&r) && EqualRect(&r,&expected),"Wrong video target or physical crop");
        const auto& s=p.state;
        expect(s.presentedWidth==unsigned(expected.right-expected.left) &&
               s.presentedHeight==unsigned(expected.bottom-expected.top)
               && s.livePasses==1 && s.ms>0,"Incorrect presentation or neural pass");
    }
    void verify(const TestProbe& probe) {
        expect(probe.passes==1 && EqualRect(&probe.screen,&patch) && probe.width==320 && probe.height==192 &&
               probe.original.size()==320*192*4 && probe.displayed.size()==probe.original.size(),
               "Unexpected streaming probe");
        unsigned changed=0, textured=0;
        for (size_t i=0;i<probe.original.size();i+=4) {
            if (std::memcmp(&probe.original[i],&probe.displayed[i],3)) ++changed;
            if (std::memcmp(&probe.original[i],probe.original.data(),3)) ++textured;
        }
        log<<"Three windows visible WDA_NONE, video crop "<<box.right-box.left<<"x"<<box.bottom-box.top
           <<" frame="<<probe.frame<<" textured="<<textured<<" changed="<<changed<<'\n';
        expect(textured && changed,"Uniform test video or missing processing");
    }

    // Independent WGC monitor session. A second device on an MTA worker
    // samples the composed desktop, never the application's swap chain.
    static Comparison compare(std::shared_ptr<const TestProbe> probe,TestSource video,HWND render,HWND shell,
                              HWND behind) {
        expect(SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED)),"Cannot initialize monitor witness");
        struct Uninit { ~Uninit() { RoUninitialize(); } } uninit;
        Gpu gpu(false);
        CaptureContext context(gpu);
        const RECT region=probe->screen;
        const auto monitor=MonitorFromRect(&region,MONITOR_DEFAULTTONULL);
        expect(monitor!=nullptr,"Missing monitor for test patch");
        Capture capture(context,monitor);
        const auto start=GetTickCount64();
        while (GetTickCount64()-start<3000) {
            capture.waitForFrame(15);
            const auto client=video.client();
            RECT area{},clip{};
            expect(IsWindowVisible(video.win) && !IsIconic(video.win) && video.video(4)==240 &&
                   region.left>client.left && region.top>client.top &&
                   region.right<client.right && region.bottom<client.bottom &&
                   IsWindowVisible(render) && GetWindowRect(render,&area) &&
                   IntersectRect(&clip,&area,&region) && EqualRect(&clip,&region),
                   "Monitor probe no longer inside paused video and lens");
            for (LONG x : {region.left,region.right-1,(region.left+region.right)/2})
                for (LONG y : {region.top,region.bottom-1,(region.top+region.bottom)/2}) {
                    const HWND top=WindowFromPoint({x,y});
                    expect(top==render || top==shell || top==behind,"Test patch occluded");
                }
            if (!capture.poll(region)) continue;
            auto* texture=capture.texture();
            const auto desc=texture->GetDesc();
            expect(desc.Width==320 && desc.Height==192 && desc.Format==DXGI_FORMAT_B8G8R8A8_UNORM,
                   "Unexpected WGC patch dimensions or format");
            const auto bgra=gpu.read(texture);
            expect(bgra.size()==probe->displayed.size(),"Unexpected monitor readback size");
            Comparison result{};
            for (size_t i=0;i<bgra.size();i+=4) {
                int error=0;
                bool changed=false;
                for (size_t c=0;c<3;++c) {
                    const int value=bgra[i+2-c];
                    error=std::max(error,std::abs(value-probe->displayed[i+c]));
                    changed|=value!=probe->original[i+c];
                }
                result.exact+=error==0;
                result.maxError=std::max(result.maxError,error);
                result.differentFromRaw+=changed;
            }
            return result;
        }
        throw std::runtime_error("No WGC monitor sample");
    }

    void poll(Panel& p) {
        const auto elapsed=GetTickCount64()-since;
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (!p.state.error.empty()) throw std::runtime_error(p.state.error);
        if (elapsed>(phase==init ? 45000u : 15000u))
            throw std::runtime_error(std::format("Streaming timeout phase {}",int(phase)));
        if (phase!=tracked && phase!=full) visible(p.window);
        if (phase>=waitImage && phase<stopped) {
            expect(p.streaming && p.lens.active() && !p.lens.locked() && p.mode==ViewMode::Free,
                   "Unexpected streaming mode");
            visible(p.lens.shellHandle());
        }
        if (covered) {
            expect(GetActiveWindow()==p.window && p.lens.current(p.state) &&
                   p.lens.view().generation==previousGeneration && p.lens.view().target==source.win,
                   "Moving the panel interrupted the live image or stole focus");
            visible(p.lens.handle());
        }
        switch (phase) {
        case init:
            if (elapsed<150 || !p.state.original || p.state.busy) return;
            if (!floatingOnly && GetForegroundWindow()!=p.window) {
                if (GetForegroundWindow()==source.win) SetForegroundWindow(p.window);
                return;
            }
            place(p);
            advance(click);
            break;
        case click:
            if (clickFrame<3) return;
            visible(p.lens.shellHandle());
            expect(p.lens.active() && !p.lens.locked(),"Click did not open the floating window");
            advance(waitImage);
            break;
        case waitImage: {
            if (elapsed<300 || !p.lens.current(p.state) || !p.state.livePasses) return;
            checkImage(p);
            const LONG x=(box.left+box.right)/2, y=(box.top+box.bottom)/2;
            patch={x-160,y-96,x+160,y+96};
            p.studio.probe(patch,true);
            advance(sample);
            break;
        }
        case sample: {
            checkImage(p);
            const auto probe=p.studio.probe();
            if (!probe) return;
            verify(*probe);
            expect(p.state.directGpu==directGpu,"Unexpected capture transport");
            if (floatingOnly) {
                previousGeneration=p.lens.view().generation;
                reference=probe;
                point=p.freezePoint;
                clickFrame=0;
                if (GetTickCount64()<p.actionsAfter) return;
                advance(freeze);
                break;
            }
            if (directGpu && !reference) {
                reference=probe;
                source.video(6);
                advance(fallback);
                break;
            }
            if (directGpu && !moved) {
                expect(probe->original==reference->original,"GPU reconnect changed the paused crop");
                log<<"GPU direct resumed with identical pixels\n";
            }
            expect(SUCCEEDED(DwmFlush()),"Cannot flush desktop composition");
            witness=std::async(std::launch::async,compare,probe,source,p.lens.handle(),p.lens.shellHandle(),
                               covered ? p.window : source.win);
            advance(monitorSample);
            break;
        }
        case fallback:
            if (elapsed<150 || p.state.directGpu || p.state.frames<=reference->frame) return;
            p.studio.probe(patch,true);
            advance(windows);
            break;
        case windows: {
            const auto probe=p.studio.probe();
            if (!probe) return;
            expect(!p.state.directGpu && probe->original==reference->original,"GPU and Windows source pixels differ");
            log<<"GPU direct -> Windows, identical 320x192 source pixels\n";
            source.video(7);
            advance(reconnect);
            break;
        }
        case reconnect:
            if (!p.state.directGpu) return;
            p.studio.probe(patch,true);
            advance(sample);
            break;
        case monitorSample: {
            checkImage(p);
            if (witness.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready) return;
            const auto result=witness.get();
            log<<"WGC monitor 320x192 exact="<<result.exact<<" max_error="<<result.maxError
               <<" different_from_raw="<<result.differentFromRaw<<'\n';
            expect(result.maxError<=1 && result.differentFromRaw,"WGC monitor did not show processed pixels");
            if (!moved) {
                moveAndResize(p.lens.shellHandle());
                advance(waitImage);
            } else if (!covered) {
                checkInput(p);
                log<<"Title draggable, center click reaches the video\n";
                coverWithPanel(p,true);
                advance(waitImage);
            } else {
                log<<"Live output still visible over the moved, active panel, same video and generation\n";
                coverWithPanel(p,false);
                expect(GetWindowRect(source.win,&savedVideo),"Cannot locate test video");
                expect(SetWindowPos(source.win,HWND_TOPMOST,savedVideo.left+12,savedVideo.top,0,0,
                                    SWP_NOSIZE|SWP_NOACTIVATE)!=FALSE,"Cannot raise test video");
                advance(translated);
            }
            break;
        }
        case translated:
            visible(p.lens.handle());
            if (elapsed<250 || p.lens.view().generation==previousGeneration || !p.lens.current(p.state)) return;
            checkImage(p);
            checkInput(p);
            expect(GetActiveWindow()==p.window,"Moving the source changed the active window");
            expect(SetWindowPos(source.win,HWND_NOTOPMOST,0,0,0,0,
                                SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE)!=FALSE,"Cannot demote test video");
            expect(SetWindowPos(source.win,p.window,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE)!=FALSE,
                   "Cannot put video behind controls");
            log<<"Moving and raising the video left the title accessible and the renderer visible\n";
            shiftVideo(p,false);
            advance(partial);
            break;
        case partial:
        case restored: {
            if (elapsed<150 || p.lens.view().generation==previousGeneration ||
                !p.lens.current(p.state) || !p.state.livePasses) return;
            checkImage(p,phase==partial);
            log<<(phase==partial ? "Partial" : "Restored")<<" video crop "
               <<p.state.presentedWidth<<"x"<<p.state.presentedHeight<<" inside unchanged 496x352 client\n";
            if (phase==partial) {
                shiftVideo(p,true);
                advance(restored);
            } else {
                checkInput(p);
                RECT controls{};
                expect(GetWindowRect(p.window,&controls),"Panel position missing");
                moveTo(p,controls.left+120,controls.top+240);
                advance(empty);
            }
            break;
        }
        case empty:
            if (elapsed<300 || !p.state.paused) return;
            expect(p.lens.suspended() && !p.lens.view().target && !IsWindowVisible(p.lens.handle()),
                   "Self-capture or stale output over controls");
            log<<"No eligible source, transparent window remains open and capture paused\n";
            moveTo(p,box.left,box.top);
            advance(resumed);
            break;
        case resumed:
            if (elapsed<300 || !p.lens.current(p.state)) return;
            checkImage(p);
            checkInput(p);
            log<<"Video automatically reacquired\n";
            previousGeneration=p.lens.view().generation;
            point=p.languagePoints[1];
            clickFrame=0;
            advance(french);
            break;
        case french:
        case english:
            checkImage(p);
            expect(p.lens.current(p.state) && p.lens.view().generation==previousGeneration,
                   "Language change interrupted capture");
            if (clickFrame<5) return;
            expect(p.prefs.english==(phase==english),"Live language switch failed");
            if (phase==french) {
                point=p.languagePoints[0];
                clickFrame=0;
                advance(english);
                break;
            }
            log<<"EN -> FR -> EN, same live window and generation\n";
            point=p.freezePoint;
            clickFrame=0;
            advance(freeze);
            break;
        case freeze:
            if (clickFrame<5 || !p.state.frozen) return;
            checkImage(p);
            frozenDistinct=p.state.distinct;
            source.video(3);
            p.settings.livePasses=3;
            p.settings.compareLive=true;
            p.settings.referencePass=1;
            p.settings.comparison={CompareView::Pair,4.f,2.f,.55f,.5f};
            advance(frozenPair);
            break;
        case frozenPair:
            if (elapsed<400 || p.state.livePasses!=3 || p.state.passesDone) return;
            expect(source.video(4)!=240 && p.state.frozen && p.state.distinct==frozenDistinct &&
                   p.lens.current(p.state) && p.lens.view().generation==previousGeneration &&
                   p.state.directGpu==directGpu,"Source changed or window restarted during frozen comparison");
            if (floatingOnly) {
                p.settings.comparison.view=CompareView::Difference;
                p.settings.comparison.amplify=8;
                p.settings.feedback=.75f;
                p.updateWorker();
                p.studio.probe(patch);
                advance(frozenDiff);
                break;
            }
            point=p.freezePoint;
            clickFrame=0;
            advance(resume);
            break;
        case frozenDiff: {
            const auto diff=p.studio.probe();
            if (!diff || elapsed<250) return;
            expect(p.state.frozen && p.state.distinct==frozenDistinct && diff->original==reference->original &&
                   diff->displayed!=reference->displayed && p.lens.view().target==source.win &&
                   p.state.generation==previousGeneration && p.state.presentedWidth==450 &&
                   p.state.presentedHeight==320,"Unexpected frozen input or output");
            reference=diff;
            pngFile=p.root/"runs"/std::format("floating-{}-{}.png",GetCurrentProcessId(),GetTickCount64());
            p.request({Task::SaveLive,0,pngFile});
            advance(png);
            break;
        }
        case png: {
            if (!p.state.savedAt) return;
            const auto saved=loadPng(pngFile);
            expect(saved.width==450 && saved.height==320 && p.state.frozen,"Incorrect frozen PNG size");
            for (unsigned y=0;y<192;++y) {
                const auto i=4*((y+patch.top-box.top)*saved.width+patch.left-box.left);
                expect(!std::memcmp(saved.rgba.data()+i,reference->displayed.data()+4*y*320,4*320),
                       "Exported difference pixels differ from the presentation");
            }
            log<<"Frozen input held on playing video, PNG 450x320 with 61440 exact displayed RGBA pixels\n";
            p.settings.liveLoop=true;
            p.settings.hz=12;
            advance(loop);
            break;
        }
        case loop:
            if (p.state.iterations<3) return;
            p.request(Task::PauseLive);
            advance(pauseLoop);
            break;
        case pauseLoop:
            if (!p.state.loopPaused) return;
            pausedIteration=p.state.iterations;
            pausedFrame=p.state.frames;
            p.settings.compareLive=false;
            advance(hideCompare);
            break;
        case hideCompare:
        case showCompare:
            if (p.state.frames<=pausedFrame) return;
            expect(p.state.loopPaused && p.state.frozen && p.state.iterations==pausedIteration &&
                   p.state.distinct==frozenDistinct,"Toggling comparison reset the held loop");
            if (phase==hideCompare) {
                pausedFrame=p.state.frames;
                p.settings.compareLive=true;
                advance(showCompare);
                break;
            }
            log<<"Disabled and restored pass comparison at paused iteration "<<pausedIteration<<" OK\n";
            p.settings.liveLoop=false;
            point=p.freezePoint;
            clickFrame=0;
            advance(resume);
            break;
        case resume:
            if (clickFrame<5 || p.state.frozen || p.state.distinct<frozenDistinct+2) return;
            expect(p.lens.current(p.state) && p.lens.view().generation==previousGeneration &&
                   p.state.directGpu==directGpu,"Resume restarted the floating window");
            log<<"Freeze, zoomed pass 1 vs 3 on playing video, resume by click with same window OK\n";
            p.settings.livePasses=3;
            p.settings.protectHud=p.editHud=p.settings.compareLive=true;
            p.opacity=45;
            advance(changed);
            break;
        case changed:
            if (p.state.livePasses!=3 || elapsed<150) return;
            point=p.resetPoint;
            clickFrame=0;
            advance(reset);
            break;
        case reset:
            if (clickFrame<5 || p.state.livePasses!=1) return;
            expect(p.settings.livePasses==1 && p.opacity==100 && !p.settings.protectHud &&
                   !p.editHud && !p.settings.compareLive && p.lens.view().generation==previousGeneration,
                   "Live reset failed or restarted capture");
            checkImage(p);
            log<<"Reset settings during capture: three passes to one, same video and window\n";
            SendMessageW(p.lens.shellHandle(),WM_CLOSE,0,0);
            advance(stopped);
            break;
        case stopped: {
            if (p.state.live || p.finishing || p.lens.active()) return;
            expect(!IsWindowVisible(p.lens.handle()) && !IsWindowVisible(p.lens.shellHandle()),
                   "Close left streaming windows visible");
            log<<"Closed by title, panel stayed visible\n";
            if (floatingOnly) {
                advance(finished);
                break;
            }
            const auto client=source.client();
            const LONG x=(GetSystemMetrics(SM_CXSCREEN)-client.right+client.left)/2;
            const LONG y=(GetSystemMetrics(SM_CYSCREEN)-client.bottom+client.top)/2;
            expect(SetWindowPos(source.win,HWND_TOP,x,y,0,0,SWP_NOSIZE)!=FALSE,"Cannot center test video");
            p.prefs.metrics=p.prefs.showEffect=true;
            source.launch(p,ViewMode::Track);
            advance(tracked);
            break;
        }
        case tracked:
            if (elapsed<250 || !source.ready(p,ViewMode::Track)) return;
            visible(p.lens.handle());
            expect(p.state.livePasses==1 && p.lens.view().streaming,"Stream tracking missing");
            expect(p.state.directGpu==directGpu,"Tracked client chose the wrong input");
            visible(p.badge.handle());
            log<<"Tracked video, one neural pass, WDA_NONE\n";
            p.shortcut(711);
            p.shortcut(712);
            advance(full);
            break;
        case full: {
            if (elapsed<250 || !p.lens.current(p.state) || !p.lens.full()) return;
            visible(p.lens.handle());
            visible(p.badge.handle());
            visible(p.window);
            expect(!p.lens.locked(),"Streaming full screen hid controls");
            RECT frame{},actual{};
            expect(p.lens.view().target==source.win && p.lens.captureSafe() && p.state.livePasses==1 &&
                   SUCCEEDED(DwmGetWindowAttribute(source.win,DWMWA_EXTENDED_FRAME_BOUNDS,&frame,sizeof(frame))) &&
                   GetWindowRect(p.lens.handle(),&actual) && EqualRect(&frame,&actual),
                   "Full display did not isolate the centered test video");
            log<<"Full display, panel and indicators visible, video isolated, WDA_NONE\n";
            expect(!p.state.directGpu,"Title bar needs Windows capture");
            p.stopLens();
            advance(finished);
            break;
        }
        case finished:
            if (p.state.live || p.finishing || p.lens.active()) return;
            log<<"OK\n";
            p.close=true;
            break;
        }
    }
};
