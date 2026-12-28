// Compare identical pixel markers in the standalone producer and the raw
// capture. Query the producer only *after* each timed block. Intentionally
// compatible with the 1.3 worker for an instrumented reference build.
struct OrbitLatency : RateSmoke {
    std::ofstream trace;
    LARGE_INTEGER hz{};
    bool legacy=false, longTest=false, async=false, depth=false;
    bool detached=false;
    unsigned corrected=0, evaluations=0;
    double ageSum=0;
    unsigned block=1;
    unsigned syncInterval=1;
    unsigned fpsCap=0;
    ULONGLONG warm=0;
    int64_t previousTick=0;
    DWORD_PTR previousTimeouts=0;

    static std::wstring option(const wchar_t* name) {
        wchar_t value[32]{};
        const auto n=GetEnvironmentVariableW(name,value,32);
        if (!n || n>=32) throw std::runtime_error("Run the Orbit benchmark via tools/sources.ps1");
        return value;
    }
    template<class Config> void setLane(Config& c) {
        if constexpr (requires { c.decoupled; }) c.decoupled=detached;
        else if (detached) throw std::runtime_error("Decoupled rendering unavailable");
        if constexpr (requires { c.asyncGpu; }) {
            c.asyncGpu=async;
            c.estimatedDepth=depth;
        } else if (async || depth) throw std::runtime_error("Async and depth require 1.4");
    }
    template<class Sample> void checkLane(const Sample& f) {
        if constexpr (requires { f.decoupled; }) {
            if (f.decoupled!=detached || f.correctionAgeMs<0 || f.correctionAgeMs>150 ||
                (detached && (f.reused!=f.corrected || f.evaluations<0 || f.evaluations>1)))
                throw std::runtime_error("Unexpected neural correction or evaluation count");
            corrected+=f.corrected;
            evaluations+=f.evaluations;
            ageSum+=f.correctionAgeMs;
        }
        if constexpr (requires { f.asyncGpu; }) {
            if (f.asyncGpu!=async || !f.presented || !f.fresh)
                throw std::runtime_error("Unexpected async mode, refused or stale frame");
            if (f.estimatedDepth!=depth || (depth && (f.depthMs<=0 || f.submissions!=1 ||
                f.depthMs+f.ms>f.gpuMs+.001)))
                throw std::runtime_error("Unexpected depth timing or more than one GPU submission");
        }
    }
    DWORD_PTR query(UINT command,WPARAM arg=0,LPARAM value=0) {
        DWORD_PTR reply{};
        if (!SendMessageTimeoutW(source.win,WM_APP+command,arg,value,SMTO_ABORTIFHUNG,2000,&reply))
            throw std::runtime_error("Orbit producer unavailable");
        return reply;
    }
    template<class Sample> void logAcquisition(const Sample& f) {
        if constexpr (requires { f.captureMs; f.afterAcquireMs; })
            trace<<f.captureMs<<','<<f.afterAcquireMs;
        else trace<<',';
    }
    explicit OrbitLatency(Panel& p) : RateSmoke(p) {
        const auto lane=option(L"DLSS5IT_TEST_ORBIT_INPUT");
        legacy=option(L"DLSS5IT_TEST_ORBIT_LEGACY")==L"1";
        longTest=option(L"DLSS5IT_TEST_ORBIT_LONG")==L"1";
        syncInterval=option(L"DLSS5IT_TEST_ORBIT_SYNC")==L"2" ? 2 : 1;
        fpsCap=option(L"DLSS5IT_TEST_ORBIT_CAP")==L"30" ? 30 : 0;
        async=lane==L"Async";
        depth=lane==L"Depth";
        detached=lane==L"Decoupled" || lane==L"DecoupledWindows";
        view.preferDirect=lane!=L"Windows" && lane!=L"DecoupledWindows";
        setLane(p.settings);
        QueryPerformanceFrequency(&hz);
        const auto folder=p.root/"local/cache";
        fs::create_directories(folder);
        const auto name=std::format("orbit-{}-{}.csv",GetCurrentProcessId(),GetTickCount64());
        trace.open(folder/name);
        if (!trace) throw std::runtime_error("Could not create Orbit trace");
        trace<<"version,producer,input,block,marker,sourceQpc,lensQpc,frequency,gpuMs,ageMs,acquireMs,flipMs,syncInterval,captureMs,afterAcquireMs,fpsCap,evaluations,corrected,correctionAgeMs\n";
        log<<"Orbit trace "<<name<<" version=" DLSS5IT_VERSION " legacy="<<legacy<<" long="<<longTest<<" sync="<<syncInterval<<" cap="<<fpsCap<<'\n';
    }

    template<class Sample> void logCorrection(const Sample& f) {
        trace<<','<<f.evaluations;
        if constexpr (requires { f.decoupled; }) trace<<','<<f.corrected<<','<<f.correctionAgeMs;
        else trace<<",,";
    }
    void summarize() {
        source.validate();
        if (query(138)!=previousTimeouts) throw std::runtime_error("Orbit producer timed out");
        std::vector<double> lag;
        size_t under=0;
        unsigned skipped=0;
        int previous=0;
        for (const auto& f:samples) {
            const auto sent=int64_t(query(137,f.clip));
            if (sent<=previousTick || sent>f.presentQpc) throw std::runtime_error("Missing or non-monotonic Orbit marker");
            const double delta=1000.*double(f.presentQpc-sent)/double(hz.QuadPart);
            const int gap=previous ? (f.clip-previous+65535)%65535 : 1;
            if (gap<1 || gap>32767) throw std::runtime_error("Out-of-order Orbit marker");
            skipped+=unsigned(gap-1);
            previous=f.clip;
            previousTick=sent;
            lag.push_back(delta);
            under+=delta<20.;
            trace<<DLSS5IT_VERSION<<','<<(legacy?"legacy":"paced")<<','
                 <<(detached ? (view.preferDirect?"decoupled":"decoupled-windows") :
                    async?"async":depth?"depth":view.preferDirect?"direct":"windows")<<','<<block<<','<<f.clip<<','
                 <<sent<<','<<f.presentQpc<<','<<hz.QuadPart<<','<<f.gpuMs<<','<<f.age<<','
                 <<f.acquireMs<<','<<f.flipMs<<','<<syncInterval<<',';
            logAcquisition(f);
            trace<<','<<fpsCap;
            logCorrection(f);
            trace<<'\n';
        }
        trace.flush();
        if (!trace) throw std::runtime_error("Could not write Orbit trace");
        std::sort(lag.begin(),lag.end());
        const auto n=lag.size();
        const auto seconds=double(samples.back().presentQpc-samples.front().presentQpc)/double(hz.QuadPart);
        if (n<2 || seconds<=0) throw std::runtime_error("Too few Orbit frames");
        log<<std::format("Orbit block={} n={} seconds={:.2f} fps={:.2f} Present p50={:.3f} p95={:.3f} under20={} skipped={}\n",
            block,n,seconds,double(n-1)/seconds,(lag[(n-1)/2]+lag[n/2])*.5,lag[(n*95-1)/100],under,skipped);
        if (detached) {
            if (!evaluations || !corrected) throw std::runtime_error("No corrected frames in this block");
            log<<"NR="<<evaluations<<" corrected="<<corrected<<" mean correction age="<<ageSum/corrected<<" ms\n";
            evaluations=corrected=0;
            ageSum=0;
        }
    }
    void poll(Panel& p) {
        const auto& s=p.state;
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (!s.error.empty()) throw std::runtime_error(s.error);
        const auto now=GetTickCount64();
        if (now-since>(longTest ? 100000u : 30000u)) throw std::runtime_error("Orbit block timed out");
        auto pending=p.studio.takeMeasurements();
        if (phase==closed) {
            if (!s.live) {log<<"OK\n"; p.close=true;}
            return;
        }
        source.validate();
        if (phase==open) {
            if (now-since<150) return;
            wchar_t caption[128]{};
            GetWindowTextW(source.win,caption,128);
            if (!std::wstring_view(caption).ends_with(L"R  Orbit")) return;
            sizeSample();
            view.rect=source.client();
            if (view.rect.right-view.rect.left!=1920 || view.rect.bottom-view.rect.top!=1080)
                throw std::runtime_error("Orbit requires a 1920x1080 client");
            if (query(136,syncInterval,fpsCap)!=(legacy ? 1u : 2u)+10*syncInterval+100*fpsCap)
                throw std::runtime_error("Unexpected DXGI source mode");
            if (!PostMessageW(source.win,WM_KEYDOWN,'R',1)) throw std::runtime_error("Could not start Orbit");
            p.studio.measureClip(source.win);
            p.studio.update(p.settings,view);
            p.studio.send(Task::Live);
            phase=connect;
            return;
        }
        if (!s.live || !s.firstFrame || s.directGpu!=view.preferDirect || s.livePasses!=1 ||
            s.presentedWidth!=1920 || s.presentedHeight!=1080) {
            if (warm) throw std::runtime_error("Orbit lost the selected capture path");
            return;
        }
        if (!warm) {
            if (detached && !s.inferences) return;
            warm=now;
            previousTimeouts=query(138);
            return;
        }
        if (now-warm<(longTest ? 10000u : 1500u)) return;
        for (const auto& f:pending) {
            if (f.directGpu!=view.preferDirect || f.passes!=1 || (!detached && f.evaluations!=1) || f.generated ||
                f.width!=1920 || f.height!=1080 || f.clip<=0)
                throw std::runtime_error("Invalid Orbit frame");
            if (!samples.empty() && f.clip==samples.back().clip) continue;
            checkLane(f);
            samples.push_back(f);
            if (longTest ? f.presentQpc-samples.front().presentQpc>=60*hz.QuadPart : samples.size()>=180) {
                summarize();
                samples.clear();
                since=GetTickCount64();
                warm=0;
                if (++block>3) {
                    p.studio.measureClip(nullptr);
                    p.studio.send(Task::CloseLive);
                    phase=closed;
                }
                break;
            }
        }
    }
};
