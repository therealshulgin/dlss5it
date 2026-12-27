// Run against the independent Gate Run process launched with --test.
// All screen rectangles belong to the verified game client. No pixels are saved.
struct GameCaptureTest {
    TestSource source;
    std::ofstream log;
    enum Phase { cold, connect, flight, pause, gpuPatch, windows, windowsPatch, reconnect,
                 resume, movingPatch, resize, borderless, restore, stopped } phase=cold;
    ULONGLONG start=GetTickCount64(), since=start, quiet=0;
    RECT crop{}, monitor{};
    uint64_t generation=0, frame=0;
    int64_t stamp=0;
    std::vector<double> ages;
    std::shared_ptr<const TestProbe> reference;

    static void expect(bool condition,const char* why) {
        if (!condition) throw std::runtime_error(why);
    }
    explicit GameCaptureTest(Panel& p) : log(p.root/"local/ui-test.log") {
        expect(source.kind==L"game" && !p.persistence && log.is_open(),"Gate Run fixture required");
        p.streaming=true;
        p.lens.preferDirect=true;
        p.settings=Settings{};
        log<<std::unitbuf<<"Gate Run pid="<<source.pid<<" reader="<<GetCurrentProcessId()<<'\n';
    }
    void advance(Phase next) {
        phase=next;
        since=GetTickCount64();
        ages.clear();
        stamp=0;
        log<<"phase="<<int(next)<<" at "<<since-start<<" ms\n";
    }
    void key(WPARAM code) const {
        source.validate();
        expect(PostMessageW(source.win,WM_KEYDOWN,code,1) &&
               PostMessageW(source.win,WM_KEYUP,code,LPARAM(0xc0000001u)),"Game key failed");
    }
    void sizeGame(LONG width,LONG height) const {
        const auto client=source.client();
        RECT outer{};
        expect(GetWindowRect(source.win,&outer),"Cannot locate game");
        expect(SetWindowPos(source.win,HWND_TOPMOST,monitor.left+16,monitor.top+16,
                            outer.right-outer.left+width-(client.right-client.left),
                            outer.bottom-outer.top+height-(client.bottom-client.top),
                            SWP_NOACTIVATE|SWP_NOOWNERZORDER),"Cannot resize game");
    }
    bool covered() const {
        const auto client=source.client();
        RECT clipped{};
        return IntersectRect(&clipped,&client,&crop) && EqualRect(&clipped,&crop);
    }
    void place(Panel& p) {
        MONITORINFO info{sizeof(info)};
        expect(GetMonitorInfoW(MonitorFromWindow(p.window,MONITOR_DEFAULTTONEAREST),&info),"Monitor missing");
        monitor=info.rcMonitor;
        sizeGame(960,540);
        const auto c=source.client();
        crop={c.left+144,c.top+135,c.left+624,c.top+405};
        RECT panel{};
        expect(GetWindowRect(p.window,&panel),"Panel position missing");
        // Keep the panel clear so the floating window opens on this exact crop.
        if (panel.left<crop.right+8)
            expect(SetWindowPos(p.window,nullptr,crop.right+8,panel.top,0,0,
                                SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE),"Cannot position panel");
        expect(covered() && SUCCEEDED(DwmFlush()) &&
               WindowFromPoint({crop.left+240,crop.top+135})==source.win,"Game crop obscured");
        expect(p.selectWindow(nullptr),"Could not select floating mode");
        p.lens.restoreManual(crop);
        expect(!lens::feed::available(source.win),"Unexpected GPU feed before capture");
        p.startLens();
        expect(p.lens.active() && p.lens.view().target==source.win,"Floating window missed game");
    }
    bool ready(Panel& p,bool gpu) const {
        const auto& s=p.state;
        if (!p.lens.current(s) || s.directGpu!=gpu || lens::feed::available(source.win)!=gpu ||
            s.livePasses!=1 || !s.ms || !IsWindowVisible(p.lens.handle())) return false;
        const auto view=p.lens.view();
        RECT output{};
        expect(view.target==source.win && view.streaming && !p.lens.locked() && p.mode==ViewMode::Free &&
               IsWindowVisible(p.lens.shellHandle()) && p.lens.captureSafe() && covered() &&
               EqualRect(&view.rect,&crop) && GetWindowRect(p.lens.handle(),&output) &&
               EqualRect(&output,&crop) && s.presentedWidth==480 && s.presentedHeight==270,
               "Unexpected game target, presentation or crop");
        return true;
    }
    std::shared_ptr<const TestProbe> sample(Panel& p,bool gpu) const {
        auto probe=p.studio.probe();
        if (!probe) return {};
        expect(ready(p,gpu) && probe->passes==1 && EqualRect(&probe->screen,&crop) &&
               probe->width==480 && probe->height==270 && probe->original.size()==480*270*4 &&
               probe->displayed.size()==probe->original.size(),"Unexpected game probe");
        return probe;
    }
    void poll(Panel& p) {
        source.validate();
        const auto& s=p.state;
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (!s.error.empty()) throw std::runtime_error(s.error);
        const auto now=GetTickCount64(), elapsed=now-since;
        const bool shared=lens::feed::available(source.win);
        if (elapsed>12000)
            throw std::runtime_error(std::format("Gate Run phase {} timeout, feed={} GPU={} frames={} generation={}",
                int(phase),shared,s.directGpu,s.frames,s.generation));
        wchar_t title[256]{};
        GetWindowTextW(source.win,title,256);
        std::wstring_view caption(title);
        const bool flying=caption.starts_with(L"Gate Run") && caption.find(L"Autopilot")!=caption.npos;
        const bool paused=caption.starts_with(L"Gate Run") && caption.find(L"Paused")!=caption.npos;
        if (phase!=cold && phase!=stopped)
            expect(p.lens.active() && p.lens.view().target==source.win,"Lost selected game");
        for (const auto& m : p.studio.takeMeasurements()) {
            if (m.directGpu && m.passes==1 && m.stamp>stamp) {
                stamp=m.stamp;
                ages.push_back(m.age);
            }
        }
        switch (phase) {
        case cold:
            expect(!shared,"Game published without a reader");
            if (elapsed<1200 || !flying || s.busy) return;
            log<<"No feed before opening floating window\n";
            place(p);
            advance(connect);
            break;
        case connect:
            if (!ready(p,true)) return;
            log<<"First shared GPU presentation after "<<elapsed<<" ms\n";
            advance(flight);
            break;
        case flight:
            if (!ready(p,true) || !flying || now-start<7000 || ages.size()<10) return;
            std::sort(ages.begin(),ages.end());
            log<<"Live GPU 480x270 x1, distinct stamps="<<ages.size()<<" source stamp to Present ms p50="
               <<ages[ages.size()/2]<<" p95="<<ages[(ages.size()*95-1)/100]<<'\n';
            key(VK_SPACE);
            advance(pause);
            break;
        case pause:
            if (!paused || !ready(p,true) || elapsed<500 || ages.size()<5) return;
            p.studio.probe(crop);
            advance(gpuPatch);
            break;
        case gpuPatch:
            reference=sample(p,true);
            if (!reference) return;
            expect(paused,"Game resumed before reference");
            p.lens.preferDirect=false;
            advance(windows);
            break;
        case windows:
            if (!ready(p,false) || elapsed<300 || s.frames<=reference->frame) return;
            expect(paused,"Game resumed before Windows sample");
            log<<"Windows capture active and publication withdrawn after "<<elapsed<<" ms\n";
            p.studio.probe(crop);
            advance(windowsPatch);
            break;
        case windowsPatch: {
            const auto test=sample(p,false);
            if (!test) return;
            expect(paused,"Game changed while comparing inputs");
            unsigned changed=0, different=0, textured=0;
            int worst=0;
            const auto& original=reference->original;
            for (size_t i=0;i<original.size();i+=4) {
                textured+=std::memcmp(&original[i],original.data(),3)!=0;
                changed+=std::memcmp(&original[i],&reference->displayed[i],3)!=0;
                different+=std::memcmp(&original[i],&test->original[i],3)!=0;
                for (unsigned j=0;j<3;j++)
                    worst=std::max(worst,std::abs(int(original[i+j])-int(test->original[i+j])));
            }
            log<<"GPU vs Windows raw RGB exact="<<480*270-different<<"/129600 max_error="<<worst
               <<" textured="<<textured<<" changed_by_NR="<<changed<<'\n';
            expect(!different && textured>1000 && changed>1000,"Incorrect game RGB or processing");
            p.lens.preferDirect=true;
            advance(reconnect);
            break;
        }
        case reconnect:
            if (!ready(p,true) || ages.size()<3) return;
            expect(paused,"Game resumed early");
            key(VK_SPACE);
            advance(resume);
            break;
        case resume:
            if (!flying || !ready(p,true) || elapsed<450 || ages.size()<10) return;
            p.studio.probe(crop);
            advance(movingPatch);
            break;
        case movingPatch: {
            const auto moved=sample(p,true);
            if (!moved) return;
            expect(moved->original!=reference->original,"Stale game frame after reconnect");
            log<<"GPU reconnected and game advancing\n";
            generation=s.generation;
            sizeGame(800,450);
            advance(resize);
            break;
        }
        case resize:
        case borderless:
        case restore: {
            if (s.generation==generation || elapsed<350 || !ready(p,true) || !flying) return;
            const auto c=source.client();
            const auto w=c.right-c.left,h=c.bottom-c.top;
            const bool popup=(GetWindowLongPtrW(source.win,GWL_STYLE)&WS_POPUP)!=0;
            if (phase==borderless ? !popup || !EqualRect(&c,&monitor) : popup || w!=800 || h!=450) return;
            // Count fresh presentations only after the new geometry is confirmed.
            if (!frame) { frame=s.frames; ages.clear(); return; }
            if (s.frames<frame+10 || ages.size()<10) return;
            log<<(popup ? "Borderless" : "Windowed")<<" client "<<w<<"x"<<h
               <<" generation="<<s.generation<<" GPU stamps="<<ages.size()<<'\n';
            generation=s.generation;
            frame=0;
            if (phase==restore) {
                p.stopLens(false);
                advance(stopped);
            } else {
                key(VK_F11);
                advance(phase==resize ? borderless : restore);
            }
            break;
        }
        case stopped:
            if (p.lens.active() || s.live || p.finishing || shared || !flying) { quiet=0; return; }
            if (!quiet) quiet=now;
            if (now-quiet<300) return;
            log<<"Publication removed after stop in "<<quiet-since<<" ms with game still running\nOK\n";
            p.close=true;
            break;
        }
    }
};
