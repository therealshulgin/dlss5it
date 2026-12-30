// Test build only. A specific, already open game window supplies WGC frames.
// No private messages to the game, shared-texture discovery, or game input.
struct RealGame {
    std::ofstream log;
    WindowSource source;
    unsigned width=0,height=0,seconds=0;
    std::vector<std::string> phases;
    size_t phase=0;
    ULONGLONG since=0,warm=0;
    std::vector<FrameSample> frames;
    bool closing=false;

    explicit RealGame(Panel& p) : log(p.root/"local/ui-test.log") {
        log<<std::unitbuf<<"Live WGC test " DLSS5IT_VERSION " (after acquisition, before Present)\n";
        const auto hwnd=reinterpret_cast<HWND>(std::stoull(TestSource::variable(L"DLSS5IT_TEST_HWND")));
        const auto expected=std::stoul(TestSource::variable(L"DLSS5IT_TEST_PID"));
        DWORD pid=0;
        const DWORD tid=GetWindowThreadProcessId(hwnd,&pid);
        source={hwnd,pid,tid,GetClassLongPtrW(hwnd,GCW_ATOM),"WGC test"};
        RECT area{};
        if (!log || !tid || !expected || pid!=expected || pid==GetCurrentProcessId() ||
            !source.exists() || !IsWindowVisible(hwnd) || IsIconic(hwnd) || GetAncestor(hwnd,GA_ROOT)!=hwnd ||
            !GetClientRect(hwnd,&area) || area.right<640 || area.bottom<360)
            throw std::runtime_error("Select a visible game window by PID and HWND");
        width=area.right;
        height=area.bottom;
        seconds=std::stoul(TestSource::variable(L"DLSS5IT_TEST_SECONDS"));
        if (seconds<5 || seconds>120) throw std::runtime_error("Invalid duration");
        std::wistringstream plan(TestSource::variable(L"DLSS5IT_TEST_PHASES"));
        std::wstring part;
        while (std::getline(plan,part,L',')) {
            if (part!=L"off" && part!=L"33" && part!=L"50" && part!=L"67" && part!=L"100" &&
                part!=L"depth" && part!=L"half" && part!=L"decoupled" && part!=L"budget")
                throw std::runtime_error("Expected off,33,50,67,100,depth,half,decoupled or budget");
            std::string name;
            for (const auto digit:part) name+=static_cast<char>(digit);
            phases.push_back(name);
        }
        if (phases.empty() || phases.size()>20) throw std::runtime_error("Invalid game test plan");
        p.mode=ViewMode::Track;
        p.selectedWindow=source;
        p.streaming=true;
        p.lens.preferDirect=false;
        log<<"source="<<width<<'x'<<height<<" seconds="<<seconds<<'\n';
        start(p);
        p.startLens();
        if (!p.lens.active()) throw std::runtime_error("Cannot start tracking: "+p.warning);
        p.lens.lock(true);
        p.updateWorker();
    }

    void start(Panel& p) {
        frames.clear();
        warm=0;
        since=GetTickCount64();
        const auto& mode=phases.at(phase);
        p.settings=Settings{};
        p.settings.effect=mode!="off";
        p.settings.estimatedDepth=mode=="depth";
        p.settings.halfRate=mode=="half";
        p.settings.decoupled=mode=="decoupled" || mode=="budget";
        if (mode=="budget") {
            p.settings.mfg=0;
            p.settings.generationBudgetMs=20;
        }
        p.settings.scale=mode=="33" ? 1.f/3 : mode=="67" ? 2.f/3 :
            mode=="50" || mode=="depth" || mode=="half" || p.settings.decoupled ? .5f : 1.f;
        log<<"warmup phase="<<phase+1<<" mode="<<mode<<'\n';
    }

    void poll(Panel& p) {
        const auto& s=p.state;
        const auto now=GetTickCount64();
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (!s.error.empty()) throw std::runtime_error(s.error);
        if (closing) {
            if (!s.live) {log<<"OK\n"; p.close=true;}
            else if (now-since>10000) throw std::runtime_error("Could not stop WGC");
            return;
        }
        if (!source.exists() || !p.lens.active() || p.lens.view().target!=source.handle || s.directGpu)
            throw std::runtime_error("Lost game window or WGC capture");
        if (now-since>seconds*1000ull+45000) throw std::runtime_error("WGC phase timed out");
        auto pending=p.studio.takeMeasurements();
        RECT target{},output{};
        const bool ready=p.lens.locked() && p.lens.current(s) && IsWindowVisible(p.lens.handle()) &&
            IsIconic(p.window) && GetForegroundWindow()==source.handle && p.lens.captureSafe() &&
            source.locate(p.window,target)==WindowState::Ready && GetWindowRect(p.lens.handle(),&output) &&
            EqualRect(&target,&output) && s.presentedWidth==width && s.presentedHeight==height;
        if (!ready) {
            if (warm) throw std::runtime_error("Game focus, size or output visibility changed");
            return;
        }
        const auto size=workingSize(width,height,p.settings.scale);
        for (const auto& f:pending) {
            const int passes=p.settings.effect ? 1 : 0;
            if (f.directGpu || f.frozen || f.loop || (f.generated && p.settings.mfg==1) || f.asyncGpu ||
                f.sourceWidth!=width || f.sourceHeight!=height || f.width!=size.width || f.height!=size.height ||
                f.passes!=passes || f.decoupled!=p.settings.decoupled || f.estimatedDepth!=p.settings.estimatedDepth ||
                (f.decoupled ? (f.evaluations<0 || f.evaluations>1 || (f.reused && !f.corrected)) :
                (f.evaluations!=(f.reused ? 0 : passes) || (f.reused && !p.settings.halfRate)))) {
                if (warm) throw std::runtime_error("Capture configuration changed");
                continue;
            }
            if (!warm) {
                if (!f.decoupled || f.corrected) warm=now;
                continue;
            }
            if (now-warm<(seconds>=60 ? 10000 : 5000)) continue;
            if (!frames.empty() && (frames.back().frame+1!=f.frame || frames.back().series!=f.series))
                throw std::runtime_error("Discontinuous measurement series");
            frames.push_back(f);
            if (f.completedMs-frames.front().completedMs<seconds*1000.) continue;
            timing::Report stats(frames);
            const auto& post=stats.metric(&FrameSample::afterAcquireMs);
            if (!post.count || (passes && !stats.metric(&FrameSample::ms).count))
                throw std::runtime_error("No presented samples");
            if (p.settings.decoupled && std::none_of(frames.begin(),frames.end(),[](const auto& frame){
                return frame.corrected && frame.presented && frame.fresh;
            })) throw std::runtime_error("No corrected frames during measurement");
            if (p.settings.halfRate && std::none_of(frames.begin(),frames.end(),[](const auto& frame){return frame.reused;}))
                throw std::runtime_error("Half Rate never reused an image");
            const auto file=timing::save(p.root,frames);
            log<<std::format("mode={} render={}x{} n={} fps={:.2f} dropped={} gpu={:.3f} after={:.3f} p95={:.3f} under20={} file={}\n",
                phases[phase],f.width,f.height,post.count,stats.sourceFps,stats.dropped,
                stats.metric(&FrameSample::gpuMs).median,post.median,post.p95,post.below20,file.string());
            if (++phase==phases.size()) {
                p.stopLens(false);
                closing=true;
                since=now;
            } else {
                start(p);
                p.updateWorker();
            }
            break;
        }
    }
};
