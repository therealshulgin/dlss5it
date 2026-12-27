// One process, one marked video source. Count only live, foreground time.
// The controlled source and timing helpers are defined before this header.
struct Soak {
    TestSource source;
    TestDisplay keepAwake;
    ClipTimes timing{source.pid};
    Utilization load;
    ComPtr<IDXGIAdapter3> adapter;
    std::ofstream log,csv;
    static constexpr unsigned cycles=4;
    struct Stage {
        ViewMode mode;
        int passes;
        float factor;
        bool history,motion,feedback;
    };
    // Freeze in place after stage 1, then resume on the same window and
    // generation for stage 2. Each cycle finishes at native scale in A.
    const std::array<Stage,6> plan{{
        {ViewMode::Track,   1,1.f, true, true, false},
        {ViewMode::Track,   3,.75f,false,false,false},
        {ViewMode::Monitor, 5,0.f, false,false,false},
        {ViewMode::Free,   10,.5f, true, true, true },
        {ViewMode::Track,  20,.5f, false,false,false},
        {ViewMode::Free,    1,1.f, false,false,false}
    }};
    enum class Phase { Boot, Opening, Live, Interrupted, Freezing, Frozen, Closing, Rest };
    Phase phase=Phase::Boot;
    const uint64_t birth=GetTickCount64(),duration,interval,rest;
    uint64_t since=birth,segment=0,accepted=0,total=0,lastChange=0,retry=0;
    uint64_t previousFrame=0,segmentChanges=0,changes=0,misses=0,allChanges=0;
    uint64_t previousSample=0,hidden=0,observedGeneration=0;
    unsigned cycle=1,stage=0,interruptions=0,recoveries=0,freezes=0,stops=0;
    bool pausedObserved=false,loopObserved=false,motionObserved=false;
    LONG64 previousTick=0;
    LARGE_INTEGER frequency{};
    const DWORD cores=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    double previousCpu=0;
    RECT manual{},monitor{};

    explicit Soak(Panel& p,bool quick)
        : log(p.root/"local/ui-test.log"), duration(quick ? 2000 : 75100),
          interval(quick ? 500 : 2000), rest(quick ? 150 : 600) {
        if (source.kind!=L"video" || !QueryPerformanceFrequency(&frequency))
            throw std::runtime_error("Soak requires timed video");
        const auto folder=p.root/"runs"/std::format("soak-{}-{}",GetCurrentProcessId(),birth);
        if (!fs::create_directories(folder)) throw std::runtime_error("Soak folder already exists");
        csv.exceptions(std::ios::failbit|std::ios::badbit);
        csv.open(folder/"resources.csv");
        csv<<"t_ms,cycle,stage,mode,point,accepted_ms,requested,passes,width,height,display_w,display_h,"
              "scale,temporal,motion,beta,frames,distinct,clip_changes,invalid_markers,dropped,cuts,iterations,"
              "nr_ms,gpu_ms,fps,cpu_s,cpu_pct,gpu_pct,ram_mib,private_mib,vram_mib,handles,gdi,user,"
              "interruptions,recoveries\n";
        manual=source.client();
        MONITORINFO info{sizeof(MONITORINFO)};
        RECT overlap{};
        if (manual.right-manual.left<192 || manual.bottom-manual.top<144 ||
            !GetMonitorInfoW(MonitorFromWindow(source.win,MONITOR_DEFAULTTONEAREST),&info) ||
            !IntersectRect(&overlap,&manual,&info.rcMonitor) || !EqualRect(&overlap,&manual))
            throw std::runtime_error("Video must fit on one monitor");
        monitor=info.rcMonitor;
        // The worker clears its Status at every stop. Poll the process and
        // local adapter independently so the idle readings are meaningful.
        ComPtr<IDXGIDevice> device;
        ComPtr<IDXGIAdapter> base;
        check(p.renderer.device.As(&device));
        check(device->GetAdapter(&base));
        check(base.As(&adapter));
        log<<std::unitbuf<<folder.filename().string()<<" quick="<<quick<<" stage_ms="<<duration
           <<" cycles="<<cycles<<" cores="<<cores<<" source_pid="<<source.pid
           <<" client="<<manual.right-manual.left<<"x"<<manual.bottom-manual.top
           <<" dpi="<<GetDpiForWindow(p.window)<<" in_place=1\n";
        p.lens.restoreManual(manual);
    }

    uint64_t liveTime(uint64_t now) const {
        return accepted+(phase==Phase::Live ? now-segment : 0);
    }
    void sample(Panel& p,uint64_t now,const char* point) {
        const auto process=GetCurrentProcess();
        PROCESS_MEMORY_COUNTERS_EX memory{};
        DWORD handles=0;
        if (!GetProcessMemoryInfo(process,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory))
            || !GetProcessHandleCount(process,&handles)) throw std::runtime_error("Process counters unavailable");
        DXGI_QUERY_VIDEO_MEMORY_INFO local{};
        check(adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&local));
        const auto gdi=GetGuiResources(process,GR_GDIOBJECTS),user=GetGuiResources(process,GR_USEROBJECTS);
        const auto cpu=Utilization::cpuSeconds();
        const auto pct=previousSample && now>previousSample && cores && previousCpu>=0 && cpu>=previousCpu
            ? 100000.*(cpu-previousCpu)/(double(now-previousSample)*cores) : -1.;
        const auto& r=plan[stage];
        const auto& s=p.state;
        constexpr double mib=1048576.;
        csv<<now-birth<<','<<cycle<<','<<stage+1<<','<<char('A'+int(r.mode))<<','<<point<<','<<liveTime(now)
           <<','<<r.passes<<','<<s.livePasses<<','<<s.width<<','<<s.height<<','<<s.presentedWidth<<','<<s.presentedHeight
           <<','<<p.settings.scale<<','<<r.history<<','<<r.motion<<','<<(r.feedback ? .5 : 0.)
           <<','<<s.frames<<','<<s.distinct<<','<<changes<<','<<misses<<','<<s.dropped<<','<<s.cuts<<','<<s.iterations
           <<','<<s.ms<<','<<s.gpuMs<<','<<s.fps<<','<<std::format("{:.6f}",cpu)<<','<<pct<<','<<load.gpu()
           <<','<<double(memory.WorkingSetSize)/mib<<','<<double(memory.PrivateUsage)/mib<<','<<double(local.CurrentUsage)/mib
           <<','<<handles<<','<<gdi<<','<<user<<','<<interruptions<<','<<recoveries<<'\n'<<std::flush;
        if (stage+1==plan.size() && (phase==Phase::Rest || liveTime(now)>=duration))
            log<<"reference cycle="<<cycle<<" point="<<point<<" RAM="<<(memory.WorkingSetSize>>20)
               <<" private="<<(memory.PrivateUsage>>20)<<" VRAM="<<(local.CurrentUsage>>20)
               <<" handles="<<handles<<" GDI="<<gdi<<" USER="<<user<<'\n';
        previousCpu=cpu;
        previousSample=now;
    }

    void launch(Panel& p,uint64_t now) {
        const auto& r=plan[stage];
        auto& cfg=p.settings;
        cfg=Settings{};
        cfg.livePasses=r.passes;
        cfg.scale=r.factor ? r.factor : std::clamp(720.f/float(monitor.bottom-monitor.top),.125f,1.f);
        cfg.temporal=r.history;
        cfg.motion=r.motion;
        cfg.liveLoop=r.feedback;
        cfg.liveBeta=.5f;
        cfg.hz=12;
        cfg.compareLive=r.mode==ViewMode::Monitor;
        accepted=changes=misses=retry=0;
        loopObserved=motionObserved=false;
        p.studio.takeMeasurements();
        p.studio.measureClip(source.win);
        if (stage==1) {
            if (!p.state.frozen || !source.ready(p,r.mode) || p.state.generation!=observedGeneration)
                throw std::runtime_error("Frozen target lost before thaw");
            p.shortcut(713);
        } else source.launch(p,r.mode);
        since=now;
        phase=Phase::Opening;
        log<<"launch cycle="<<cycle<<" stage="<<stage+1<<" mode="<<char('A'+int(r.mode))
           <<" passes="<<r.passes<<" scale="<<cfg.scale<<" feedback="<<r.feedback<<'\n';
    }

    void checkStopped(Panel& p) const {
        const auto saved=p.lens.manualRect();
        if (p.lens.active() || p.lens.locked() || IsWindowVisible(p.lens.handle()) ||
            IsIconic(p.window) || !EqualRect(&saved,&manual))
            throw std::runtime_error("Stop failed to restore panel or manual rectangle");
        // The panel retains its single hidden lens HWND until process exit.
        unsigned count=0;
        EnumThreadWindows(GetCurrentThreadId(),[](HWND win,LPARAM data)->BOOL {
            wchar_t name[64]{};
            if (GetClassNameW(win,name,64) && std::wstring_view(name)==L"DLSS5IT.Lens")
                ++*reinterpret_cast<unsigned*>(data);
            return TRUE;
        },reinterpret_cast<LPARAM>(&count));
        if (count!=1 || !IsWindow(p.lens.handle())) throw std::runtime_error("Unexpected overlay count");
    }
    void hold(Panel& p,uint64_t now) {
        const auto& s=p.state;
        if (now-since>15000) throw std::runtime_error("Soak freeze timeout");
        if (p.finishing || !source.ready(p,plan[stage].mode) || s.generation!=observedGeneration)
            throw std::runtime_error("Freeze changed target, generation, lock or geometry");
        if (phase==Phase::Freezing) {
            if (!s.frozen || s.passesDone) return;
            if (s.livePasses!=plan[stage].passes || !(s.ms>0))
                throw std::runtime_error("Invalid frozen frame");
            // Read only the green channel of the 16-bit marker in the test window.
            p.studio.probe({manual.left+16,manual.top+16,manual.left+137,manual.top+17});
            ++freezes;
            log<<"freeze done_ms="<<now-since<<" locked=1 in_place=1\n";
            since=now;
            phase=Phase::Frozen;
            return;
        }
        if (!s.frozen) throw std::runtime_error("Unexpected thaw");
        const auto patch=p.studio.probe();
        if (!patch || now-since<rest) return;
        unsigned id=0;
        for (unsigned bit=0;bit<16;++bit)
            if (patch->original.at(4*8*bit+1)>127) id|=1u<<bit;
        LARGE_INTEGER tick{};
        QueryPerformanceCounter(&tick);
        const auto stamp=timing.ticks[id];
        if (!stamp || stamp>tick.QuadPart || tick.QuadPart-stamp>10*frequency.QuadPart)
            throw std::runtime_error("Missing or stale frozen video marker");
        sample(p,now,"frozen");
        ++stage;
        launch(p,now);
    }

    void stopped(Panel& p,uint64_t now) {
        const auto& s=p.state;
        if (phase==Phase::Closing) {
            if (now-since>15000) throw std::runtime_error("Soak stop timeout");
            if (!hidden && !IsWindowVisible(p.lens.handle())) hidden=now;
            if (s.live || p.finishing || p.lens.active() || s.running || s.busy) return;
            checkStopped(p);
            if (!hidden) throw std::runtime_error("Visible after stop");
            if (s.frozen) throw std::runtime_error("Frozen source survived stop");
            ++stops;
            log<<"stop hidden_ms="<<hidden-since
               <<" done_ms="<<now-since<<" restored=1 orphan=0\n";
            since=now;
            phase=Phase::Rest;
            return;
        }
        if (now-since<rest) return;
        checkStopped(p);
        sample(p,now,"idle");
        if (++stage==plan.size()) {
            stage=0;
            if (cycle==cycles) {
                if (total<duration*cycles*plan.size() || freezes!=cycles || stops!=(plan.size()-1)*cycles ||
                    recoveries!=interruptions) throw std::runtime_error("Incomplete soak");
                log<<"active_ms="<<total<<" elapsed_ms="<<now-birth<<" clip_changes="<<allChanges
                   <<" stops="<<stops<<" freezes="<<freezes<<" interruptions="<<interruptions
                   <<" resumed="<<recoveries<<"\nOK\n";
                p.close=true;
                return;
            }
            ++cycle;
        }
        launch(p,now);
    }

    void poll(Panel& p) {
        const auto now=GetTickCount64();
        const auto& s=p.state;
        if (now-birth>2150000) throw std::runtime_error("Soak exceeded 2150 s");
        if (!s.error.empty()) throw std::runtime_error(s.error);
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        source.validate();
        if (phase==Phase::Boot) {
            if (now-birth>30000) throw std::runtime_error("Soak startup timeout");
            if (!s.busy) launch(p,now);
            return;
        }
        if (phase==Phase::Freezing || phase==Phase::Frozen) { hold(p,now); return; }
        if (phase==Phase::Closing || phase==Phase::Rest) { stopped(p,now); return; }
        const auto& r=plan[stage];
        auto frames=p.studio.takeMeasurements();
        if (!p.lens.active()) throw std::runtime_error("Soak stopped while live");
        if (!p.lens.captureSafe()) throw std::runtime_error("Soak lost capture exclusion");
        if (stage==1 && phase==Phase::Opening) {
            if (s.generation!=observedGeneration) throw std::runtime_error("Thaw restarted capture");
            if (now-since>35000) throw std::runtime_error("Soak thaw timeout");
            if (s.frozen || s.livePasses!=r.passes || s.passesDone) return;
        }
        const bool foreground=GetForegroundWindow()==source.win;
        const bool ready=source.ready(p,r.mode);
        if (!foreground || !ready || (phase==Phase::Live && s.generation!=observedGeneration)) {
            if (phase==Phase::Live) {
                accepted+=now-segment;
                phase=Phase::Interrupted;
                since=now;
                retry=0;
                pausedObserved=false;
                ++interruptions;
                p.studio.measureClip(nullptr);
                log<<"interrupted ms="<<now-birth<<" foreground="<<foreground<<" paused="<<s.paused
                   <<" locked="<<p.lens.locked()<<'\n';
                sample(p,now,"interrupted");
            }
            if (phase==Phase::Interrupted && r.mode==ViewMode::Track && !foreground) {
                if (s.paused && p.lens.suspended() && !IsWindowVisible(p.lens.handle())) pausedObserved=true;
                if (!pausedObserved && now-since>3000) throw std::runtime_error("Track failed to suspend");
            }
            if (now-since>(phase==Phase::Interrupted ? 240000u : 35000u))
                throw std::runtime_error("Soak could not start or recover");
            if (phase==Phase::Interrupted && now-previousSample>=interval) sample(p,now,"waiting");
            // Opening the controls is supported in all three modes. Exercise
            // the normal lock command again only while one of our test
            // windows owns the foreground. An emergency stop stays final.
            if (!p.lens.locked() && (foreground || GetForegroundWindow()==p.window) && now-since>=1500) {
                p.shortcut(711);
                SetForegroundWindow(source.win);
                return;
            }
            if (!foreground && now-since>=2000 && now>=retry) {
                LASTINPUTINFO li{sizeof(LASTINPUTINFO)};
                if (GetLastInputInfo(&li) && GetTickCount()-li.dwTime>10000) SetForegroundWindow(source.win);
                retry=now+3000;
            }
            return;
        }
        const auto bounds=source.client(),box=p.lens.view().rect;
        const auto expected=r.mode==ViewMode::Monitor ? monitor : manual;
        const auto axis=[&](unsigned size) { return unsigned(std::clamp(std::lround(float(size)*p.settings.scale),64L,8192L)); };
        if (!EqualRect(&bounds,&manual) || !EqualRect(&box,&expected) || s.livePasses!=r.passes ||
            s.width!=axis(s.presentedWidth) || s.height!=axis(s.presentedHeight) || s.frozen || s.latest || s.original)
            throw std::runtime_error("Soak geometry, history or configuration mismatch");
        if (phase!=Phase::Live) {
            if (phase==Phase::Interrupted) {
                if (pausedObserved && s.generation==observedGeneration)
                    throw std::runtime_error("Resumed without renewing paused capture");
                ++recoveries;
                log<<"resumed after_ms="<<now-since<<" pause_observed="<<pausedObserved<<'\n';
            }
            observedGeneration=s.generation;
            p.studio.measureClip(source.win);
            previousFrame=segmentChanges=0;
            previousTick=0;
            segment=lastChange=now;
            phase=Phase::Live;
            sample(p,now,accepted ? "resumed" : "start");
            return;
        }
        for (const auto& f:frames) {
            if ((previousFrame && f.frame!=previousFrame+1) || f.passes!=r.passes ||
                f.width!=s.width || f.height!=s.height || !(f.ms>0) || !std::isfinite(f.ms))
                throw std::runtime_error("Invalid or missing completed frame");
            previousFrame=f.frame;
            motionObserved|=f.motionMs>0;
            const auto stamp=f.clip>=0 && f.clip<65536 ? timing.ticks[f.clip] : 0;
            if (!stamp || stamp>f.presentQpc || f.presentQpc-stamp>3*frequency.QuadPart) { ++misses; continue; }
            if (stamp>previousTick) {
                previousTick=stamp;
                lastChange=now;
                ++segmentChanges;
                ++changes;
            }
        }
        loopObserved|=s.iterations>1;
        if (now-lastChange>4000) throw std::runtime_error("Soak video stopped advancing");
        if (liveTime(now)<duration || segmentChanges<3 || now-lastChange>500) {
            if (now-previousSample>=interval) sample(p,now,"live");
            return;
        }
        if ((r.motion && !motionObserved) || (r.feedback && !loopObserved))
            throw std::runtime_error("Missing temporal analysis or feedback iterations");
        sample(p,now,"end");
        accepted=liveTime(now);
        total+=accepted;
        allChanges+=changes;
        log<<"end active_ms="<<accepted<<" frames="<<s.frames<<" clip_changes="<<changes
           <<" invalid_markers="<<misses<<" cuts="<<s.cuts<<'\n';
        phase=stage==0 ? Phase::Freezing : Phase::Closing;
        since=GetTickCount64();
        hidden=0;
        // Exercise the real panel message path without synthesizing system input.
        if (!PostMessageW(p.window,WM_HOTKEY,stage==0 ? 713 : 710,
                          MAKELPARAM(MOD_CONTROL|MOD_ALT,stage==0 ? 'C' : 'X')))
            throw std::runtime_error("Cannot send test hotkey");
    }
};
