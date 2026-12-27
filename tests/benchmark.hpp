// One process per source size. The UI drains every completed worker record,
// including frames delivered between two message-pump iterations.
struct Utilization {
    using Device=void*;
    struct Rates { unsigned gpu,memory; };
    HMODULE library=LoadLibraryExW(L"nvml.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    Device device=nullptr;
    using Stop=int(*)();
    using ByIndex=int(*)(unsigned,Device*);
    using Read=int(*)(Device,Rates*);
    Stop stop=nullptr;
    Read read=nullptr;
    template<class T> T symbol(const char* name) {
        auto fn=GetProcAddress(library,name);
        T result;
        std::memcpy(&result,&fn,sizeof(result));
        return result;
    }
    Utilization() {
        if (!library) return;
        auto init=symbol<Stop>("nvmlInit_v2");
        auto close=symbol<Stop>("nvmlShutdown");
        auto byIndex=symbol<ByIndex>("nvmlDeviceGetHandleByIndex_v2");
        auto sample=symbol<Read>("nvmlDeviceGetUtilizationRates");
        if (!init || !close || !byIndex || !sample || init()!=0) return;
        stop=close;
        if (byIndex(0,&device)==0) read=sample;
    }
    ~Utilization() { if (stop) stop(); if (library) FreeLibrary(library); }
    int gpu() const {
        Rates info{};
        return read && !read(device,&info) ? int(info.gpu) : -1;
    }
    static double cpuSeconds() {
        FILETIME a{},b{},k{},u{};
        if (!GetProcessTimes(GetCurrentProcess(),&a,&b,&k,&u)) return -1;
        const auto secs=[](FILETIME t) { return double((uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime)*1.e-7; };
        return secs(k)+secs(u);
    }
};
struct ClipTimes {
    HANDLE mapping=nullptr;
    const volatile LONG64* ticks=nullptr;
    explicit ClipTimes(DWORD pid) {
        const auto name=std::format(L"Local\\DLSS5ITClip-{}",pid);
        mapping=OpenFileMappingW(FILE_MAP_READ,FALSE,name.c_str());
        if (mapping) ticks=static_cast<const LONG64*>(MapViewOfFile(mapping,FILE_MAP_READ,0,0,65536*sizeof(LONG64)));
        if (!ticks) {
            if (mapping) CloseHandle(mapping);
            throw std::runtime_error("Missing clip timing table");
        }
    }
    ~ClipTimes() {
        UnmapViewOfFile(const_cast<const LONG64*>(ticks));
        CloseHandle(mapping);
    }
};

struct TestDisplay {
    TestDisplay() { SetThreadExecutionState(ES_CONTINUOUS|ES_DISPLAY_REQUIRED|ES_SYSTEM_REQUIRED); }
    ~TestDisplay() { SetThreadExecutionState(ES_CONTINUOUS); }
};

struct Benchmark {
    TestSource source;
    TestDisplay display;
    ClipTimes timing{source.pid};
    Utilization load;
    std::ofstream log,frames,system;
    std::ostringstream batch,resources;
    unsigned interruptions=0;
    uint64_t retryTime=0;
    struct Run { int n; bool history=false,motion=false; int height=0; unsigned features=0; };
    std::vector<Run> runs;
    bool quick,full,latency,floating;
    bool expectDirect=false;
    int trial=1;
    size_t index=0;
    uint64_t deadline=0,start=0,lastSystem=0,prevFrame=0,count=0,unique=0;
    int prevClip=-1;
    bool started=false,closing=false;
    ViewMode mode;
    explicit Benchmark(Panel& p,std::wstring_view arg) :
        log(p.root/"local/ui-test.log"),quick(arg.ends_with(L"-quick")),full(arg.starts_with(L"--benchmark-full")),
        latency(arg.find(L"-latency")!=arg.npos),
        floating(arg.starts_with(L"--benchmark-float-latency")),
        mode(full ? ViewMode::Monitor : floating ? ViewMode::Free : ViewMode::Track) {
        if (source.kind!=L"video") throw std::runtime_error("Benchmark requires test clip");
        const auto folder=p.root/"runs"/std::format("bench-{}-{}",GetCurrentProcessId(),GetTickCount64());
        if (!fs::create_directories(folder)) throw std::runtime_error("Benchmark folder already exists");
        wchar_t input[16]{};
        if (GetEnvironmentVariableW(L"DLSS5IT_TEST_INPUT",input,16)) {
            expectDirect=std::wstring_view(input)==L"gpu";
            if (!expectDirect && std::wstring_view(input)!=L"windows") throw std::runtime_error("Bad input mode");
        }
        p.lens.preferDirect=expectDirect;
        std::ofstream(folder/"input.txt")<<(expectDirect ? "gpu" : "windows")<<'\n';
        frames.exceptions(std::ios::failbit|std::ios::badbit);
        system.exceptions(std::ios::failbit|std::ios::badbit);
        frames.open(folder/"frames.csv");
        system.open(folder/"resources.csv");
        frames<<"config,trial,t_ms,id,stamp100ns,clip,dropped,width,height,passes,nr_ms,motion_ms,gpu_ms,acquire_ms,age_ms,frame_ms,cut,source_ms"
              <<(latency ? ",before_copy_ms,flip_ms" : "")<<'\n';
        system<<"config,trial,t_ms,cpu_seconds,all_cores,gpu_pct,ram_mib,vram_mib,source\n";
        const auto r=source.client();
        log<<std::unitbuf<<folder.filename().string()<<" window="<<r.right-r.left<<"x"<<r.bottom-r.top
           <<" monitor="<<full<<" quick="<<quick<<" cores="<<GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)<<'\n';
        if (floating) {
            // Use the ordinary window-only path over the test player. No
            // foreground requirement, but reject any other capture source.
            if (!SetWindowPos(source.win,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE))
                throw std::runtime_error("Cannot position the test video");
            ShowWindow(p.window,SW_MINIMIZE);
            p.streaming=true;
            log<<"floating=1 streaming=1\n";
            runs={{1},{3},{10},{20}};
            if (arg==L"--benchmark-float-latency-single-quick") runs.resize(1);
        } else if (latency && arg.find(L"-fx")!=arg.npos) {
            for (unsigned flags : {0u,1u,2u,4u,7u,15u})
                runs.push_back({1,false,false,1080,flags});
        } else if (latency) {
            runs={{1,false,false,1080}};
        } else if (full) {
            for (int h : {720,1080,1440,GetSystemMetrics(SM_CYSCREEN)})
                if (h<=GetSystemMetrics(SM_CYSCREEN) && (runs.empty() || runs.back().height!=h))
                    runs.push_back({1,false,false,h});
        } else runs={{0},{1},{2},{3},{1,true,false},{1,true,true}};
        // Continue a long series at the first trial which was not flushed
        // before a foreground interruption. Always use a new output folder.
        if (const auto sep=arg.find(L"=");sep!=arg.npos) {
            const auto part=arg.substr(sep+1);
            if (quick || part.empty() || part.size()>2 || part.find_first_not_of(L"0123456789")!=arg.npos)
                throw std::invalid_argument("Invalid benchmark offset");
            const auto skip=std::stoul(std::wstring(part));
            if (skip>=runs.size()*3) throw std::invalid_argument("Offset beyond benchmark");
            index=skip/3;
            trial=1+int(skip%3);
        }
        p.studio.measureClip(source.win);
        p.direct=true;
        deadline=GetTickCount64()+35000;
    }
    void configure(Panel& p) {
        auto& cfg=p.settings;
        const auto r=runs.at(index);
        cfg.effect=r.n!=0;
        cfg.livePasses=std::max(1,r.n);
        cfg.temporal=r.history;
        cfg.motion=r.motion;
        cfg.optical=(r.features&1)!=0;
        cfg.stabilize=(r.features&2)!=0;
        cfg.protectHud=(r.features&4)!=0;
        cfg.opticalQuality=(r.features&8)!=0;
        cfg.scale=full ? float(r.height)/GetSystemMetrics(SM_CYSCREEN) : 1.f;
        if (!p.lens.active()) source.launch(p,mode);
        p.studio.update(cfg,p.lens.view());
        started=true;
        batch.str({});
        resources.str({});
        start=lastSystem=prevFrame=count=unique=0;
        prevClip=-1;
        p.studio.takeMeasurements();
        deadline=GetTickCount64()+35000;
        if (r.features) log<<"features="<<r.features<<'\n';
        log<<"warm config="<<index<<" trial="<<trial<<" passes="<<r.n<<" temporal="<<r.history
           <<" motion="<<r.motion<<" scale="<<cfg.scale<<'\n';
    }
    void poll(Panel& p) {
        const auto now=GetTickCount64();
        const auto& s=p.state;
        if (closing) {
            if (s.live || p.finishing) return;
            if (IsWindowVisible(p.lens.handle())) throw std::runtime_error("Orphan overlay");
            log<<"OK\n";
            p.close=true;
            return;
        }
        if (!started) {
            if (!s.original) return;
            configure(p);
            return;
        }
        const auto run=runs.at(index);
        if (floating) {
            const auto view=p.lens.view();
            const auto rect=source.client();
            if (!view.streaming || view.target!=source.win || !EqualRect(&rect,&view.rect))
                throw std::runtime_error("Floating benchmark lost the video crop");
        }
        if (!source.ready(p,mode) || s.livePasses!=run.n || (!floating && GetForegroundWindow()!=source.win) ||
            (full && int(s.height)!=run.height)) {
            if (start || now>deadline) {
                log<<"discard incomplete trial at "<<(start && now>start ? now-start : 0)
                   <<" ms active="<<p.lens.active()<<" visible="<<IsWindowVisible(p.lens.handle())
                   <<" targetForeground="<<(GetForegroundWindow()==source.win)<<" paused="<<s.paused
                   <<" mode="<<int(p.mode)<<" panelMinimized="<<IsIconic(p.window)
                   <<" presented="<<s.presentedWidth<<'x'<<s.presentedHeight<<'\n';
                if (!p.lens.active() || ++interruptions>4)
                    throw std::runtime_error("Invalid geometry or interruption in benchmark");
                configure(p);
                retryTime=now+2000;
            }
            if (retryTime && now>=retryTime) {
                LASTINPUTINFO li{sizeof(LASTINPUTINFO)};
                if (GetLastInputInfo(&li) && GetTickCount()-li.dwTime>10000) SetForegroundWindow(source.win);
                retryTime=0;
            }
            return;
        }
        if (!start) {
            start=now+(quick ? 1200 : 10000);
            p.studio.takeMeasurements();
        }
        auto samples=p.studio.takeMeasurements();
        if (now<start) return;
        const auto duration=quick ? 3500u : 60000u;
        if (!lastSystem || now-lastSystem>=500 || now>=start+duration) {
            lastSystem=now;
            resources<<index<<','<<trial<<','<<now-start<<','<<std::format("{:.6f}",load.cpuSeconds())<<','
                  <<GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)<<','<<load.gpu()<<','<<s.ram<<','<<s.vram<<','
                  <<source.video(4)<<'\n';
        }
        for (const auto& f:samples) {
            if (f.tick<start || f.tick>=start+duration) continue;
            if (f.directGpu!=expectDirect) throw std::runtime_error("Unexpected capture transport");
            if (prevFrame && f.frame!=prevFrame+1) throw std::runtime_error("Benchmark queue overflow");
            if (f.passes!=run.n || (full && int(f.height)!=run.height))
                throw std::runtime_error("Unexpected frame configuration");
            // A redraw can reuse the previous NR timing. A new marker must
            // include the actual NR work even when WGC repeats its timestamp.
            if (floating && run.n && prevClip>=0 && prevClip!=f.clip && f.gpuMs+.001<f.ms)
                throw std::runtime_error("New clip marker presented with a stale NR result");
            if (prevClip!=f.clip) ++unique;
            ++count;
            prevFrame=f.frame;
            prevClip=f.clip;
            if (f.clip<0 || f.clip>=65536) throw std::runtime_error("Time code missing");
            const auto sourceTime=timing.ticks[f.clip];
            LARGE_INTEGER freq{};
            QueryPerformanceFrequency(&freq);
            const auto delay=sourceTime ? double(f.presentQpc-int64_t(sourceTime))*1000./double(freq.QuadPart) : -1.;
            batch<<index<<','<<trial<<','<<f.tick-start<<','<<f.frame<<','<<f.stamp<<','<<f.clip<<','<<f.dropped
                  <<','<<f.width<<','<<f.height<<','<<f.passes<<','<<f.ms<<','<<f.motionMs<<','<<f.gpuMs<<','
                  <<f.acquireMs<<','<<f.age<<','<<f.frameMs<<','<<f.cut<<','<<delay;
            if (latency) batch<<','<<f.beforeCopyMs<<','<<f.flipMs;
            batch<<'\n';
        }
        if (now<start+duration) return;
        frames<<batch.view()<<std::flush;
        system<<resources.view()<<std::flush;
        log<<s.width<<'x'<<s.height<<" ms="<<duration<<" samples="<<count<<" clip_changes="<<unique
           <<" VRAM="<<s.vram<<" RAM="<<s.ram<<'\n';
        if (count<3 || unique<3) throw std::runtime_error("Benchmark source not advancing");
        if (quick || ++trial>3) { ++index; trial=1; }
        if (index==runs.size()) {
            p.shortcut(710);
            closing=true;
        } else configure(p);
    }
};
