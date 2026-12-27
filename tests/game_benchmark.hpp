// Compare the two inputs against the game's own Present call. WGC timestamps
// and add-on timestamps refer to different events and cannot be compared.
struct GameBenchmark : GameCaptureTest {
    enum Stage { open, trackedGpu, trackedWindows, borderlessGame, fullWindows,
                 fullGpu, backToTrack, windowed, closing } stage=open;
    std::vector<FrameSample> samples;
    std::ofstream csv;
    ULONGLONG warm=0;
    UINT initialQueue=0;
    LARGE_INTEGER frequency{};
    explicit GameBenchmark(Panel& p) : GameCaptureTest(p) {
        QueryPerformanceFrequency(&frequency);
        const auto name=std::format("game-present-{}.csv",GetCurrentProcessId());
        csv.open(p.root/"local/cache"/name);
        expect(csv.is_open(),"Game presentation trace unavailable");
        csv<<"mode,input,width,height,marker,gameQpc,lensQpc,frequency,deltaMs,gpuMs,ageMs,acquireMs,beforeCopyMs,flipMs\n";
        log<<"Presentation trace "<<name<<'\n';
    }
    void next(Stage s) {
        since=GetTickCount64();
        warm=0;
        samples.clear();
        stage=s;
        log<<"Stage "<<int(stage)<<" at "<<since-start<<" ms\n";
    }
    UINT queueLength() const {
        source.validate();
        DWORD_PTR length=0;
        expect(SendMessageTimeoutW(source.win,WM_APP+125,0,0,SMTO_ABORTIFHUNG,2000,&length) &&
               length>0 && length<=16,"Cannot read the game queue");
        return UINT(length);
    }
    void summarize(bool full,bool gpu) {
        source.validate();
        const char* mode=full ? "borderless" : "tracked";
        const char* input=gpu ? "GPU" : "Windows";
        std::vector<double> lag;
        // Ask after the run. No synchronous messages during the timed frames.
        for (auto& sample:samples) {
            DWORD_PTR tick=0;
            expect(SendMessageTimeoutW(source.win,WM_APP+124,sample.clip,0,SMTO_ABORTIFHUNG,2000,&tick)
                   && tick && LONGLONG(tick)<=sample.presentQpc,"Invalid game frame number");
            const auto dt=(sample.presentQpc-LONGLONG(tick))*1000./double(frequency.QuadPart);
            lag.push_back(dt);
            csv<<mode<<','<<input<<','<<sample.width<<','<<sample.height<<','<<sample.clip
               <<','<<tick<<','<<sample.presentQpc<<','<<frequency.QuadPart<<','<<dt<<','<<sample.gpuMs
               <<','<<sample.age<<','<<sample.acquireMs<<','<<sample.beforeCopyMs<<','<<sample.flipMs<<'\n';
        }
        csv.flush();
        expect(csv.good(),"Could not write game trace");
        std::sort(lag.begin(),lag.end());
        const auto n=lag.size();
        const auto duration=(samples.back().presentQpc-samples.front().presentQpc)/double(frequency.QuadPart);
        const auto queue=queueLength();
        expect(gpu || queue==initialQueue,"Game queue was not restored during Windows capture");
        log<<mode<<" "<<input<<" queue="<<queue<<" "<<samples.front().width<<"x"<<samples.front().height
           <<" x1 n="<<n<<" distinct/s="<<(n-1)/duration<<" Present to Present ms p50="
           <<(lag[n/2]+lag[(n-1)/2])*.5<<" p95="<<lag[(n*95-1)/100]<<'\n';
    }
    void poll(Panel& p) {
        source.validate();
        auto& s=p.state;
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (!s.error.empty()) throw std::runtime_error(s.error);
        const auto now=GetTickCount64();
        if (now-since>(stage==open ? 45000u : 18000u))
            throw std::runtime_error(std::format("Game benchmark stage {}, GPU={}, frames={}, samples={}",
                                                int(stage),s.directGpu,s.frames,samples.size()));
        auto batch=p.studio.takeMeasurements();
        if (stage==open) {
            if (s.busy || now-start<1000 ||
                (GetForegroundWindow()!=p.window && GetForegroundWindow()!=source.win)) return;
            MONITORINFO info{sizeof(info)};
            expect(GetMonitorInfoW(MonitorFromWindow(source.win,MONITOR_DEFAULTTONEAREST),&info),"Monitor missing");
            monitor=info.rcMonitor;
            initialQueue=queueLength();
            log<<"Initial game queue="<<initialQueue<<'\n';
            sizeGame(1920,1080);
            p.studio.measureClip(source.win,384); // below ReShade's startup banner
            source.launch(p,ViewMode::Track);
            next(trackedGpu);
            return;
        }
        if (stage==closing) {
            if (s.live || p.finishing || p.lens.active() || lens::feed::available(source.win)) return;
            expect(queueLength()==initialQueue,"Game queue was not restored after stopping");
            log<<"Back in windowed GPU tracking, publication stopped, original queue restored\nOK\n";
            p.close=true;
            return;
        }
        const bool full=stage==fullWindows || stage==fullGpu;
        const bool large=full || stage==borderlessGame || stage==backToTrack;
        const bool gpu=stage!=trackedWindows && stage!=borderlessGame && stage!=fullWindows;
        const UINT w=large ? monitor.right-monitor.left : 1920;
        const UINT h=large ? monitor.bottom-monitor.top : 1080;
        const auto c=source.client();
        if (now-since<300 || s.livePasses!=1 || s.directGpu!=gpu || lens::feed::available(source.win)!=gpu ||
            s.presentedWidth!=w || s.presentedHeight!=h || UINT(c.right-c.left)!=w || UINT(c.bottom-c.top)!=h ||
            (large && !EqualRect(&c,&monitor)) || !source.ready(p,full ? ViewMode::Monitor : ViewMode::Track) ||
            p.lens.view().target!=source.win) {
            warm=0;
            samples.clear();
            return;
        }
        if (stage==borderlessGame) { p.shortcut(712); next(fullWindows); return; }
        if (stage==backToTrack) { key(VK_F11); next(windowed); return; }
        if (stage==windowed) {
            p.studio.measureClip(nullptr);
            p.stopLens(false);
            next(closing);
            return;
        }
        if (!warm) { warm=now; return; }
        if (now-warm<1200 || now-start<7000) return;
        for (auto& m:batch) {
            if (m.directGpu!=gpu || m.passes!=1 || m.width!=w || m.height!=h || m.clip<=0)
                throw std::runtime_error(std::format("Unexpected {}x{} x{} GPU={} code={}",
                                                     m.width,m.height,m.passes,m.directGpu,m.clip));
            if (!samples.empty() && samples.back().clip==m.clip) continue;
            expect(samples.empty() || m.clip>samples.back().clip,"Out-of-order game frame");
            samples.push_back(m);
            if (samples.size()==180) break;
        }
        if (samples.size()<180) return;
        summarize(full,gpu);
        switch (stage) {
        case trackedGpu: p.lens.preferDirect=false; next(trackedWindows); break;
        case trackedWindows: key(VK_F11); next(borderlessGame); break;
        case fullWindows: p.lens.preferDirect=true; next(fullGpu); break;
        case fullGpu: p.shortcut(712); next(backToTrack); break;
        default: throw std::runtime_error("Unexpected game benchmark stage");
        }
    }
};
