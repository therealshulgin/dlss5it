// Worker test only. Use the exact GPU sample PID and HWND supplied by
// tools/sources.ps1. No foreground, desktop capture or screenshot required.
struct RateSmoke {
    TestSource source;
    std::ofstream log;
    enum Phase { open, connect, reference, adaptive, half, pressure, fixed2, fixed3, fixed4, fixed5, fixed6,
                 combined, bypass, enabled, freeze, held, comparison, resumed, automatic,
                 windows, crop, fullStream, manual, slow, fast, lowRate, budgeted, detachedWgc,
                 detachedCrop, detachedFull, restore, closed } phase=open;
    static constexpr const char* names[]={
        "open","connect","reference","adaptive","half","pressure","2x","3x","4x","5x","6x",
        "combined","bypass","enabled","freeze","held","comparison","resumed","auto",
        "windows","crop","full-stream","manual","slow","fast","low-rate","budgeted","detached-wgc",
        "detached-crop","detached-full","restore","closed"};
    ULONGLONG since=GetTickCount64();
    uint64_t frozenInput=0, generated=0, inferences=0;
    unsigned width=0, height=0;
    std::vector<FrameSample> samples;
    Viewport view{};

    bool pipeline=false;
    bool primed=false;
    unsigned trial=0;
    explicit RateSmoke(Panel& p,bool comparePipeline=false) : log(p.root/"local/ui-test.log"),pipeline(comparePipeline) {
        if (source.kind!=L"gpu") throw std::runtime_error("Run with the standalone GPU example");
        ShowWindow(p.window,SW_HIDE);
        view.window=p.lens.handle();
        view.target=source.win;
        view.streaming=true;
        view.generation=1;
        p.settings=Settings{};
        log<<std::unitbuf<<"Live rate test. Producer "<<source.pid<<" reader "<<GetCurrentProcessId()
           <<". Timings in ms. Age ends before the real Present. Submissions are not scanouts.\n";
    }

    void sizeSample() {
        const auto client=source.client();
        RECT outer{};
        MONITORINFO m{sizeof(MONITORINFO)};
        if (!GetWindowRect(source.win,&outer) ||
            !GetMonitorInfoW(MonitorFromWindow(source.win,MONITOR_DEFAULTTONEAREST),&m))
            throw std::runtime_error("Sample geometry unavailable");
        const int w=1920+(outer.right-outer.left)-(client.right-client.left);
        const int h=1080+(outer.bottom-outer.top)-(client.bottom-client.top);
        const auto& work=m.rcWork;
        if (w<=work.right-work.left && h<=work.bottom-work.top &&
            !SetWindowPos(source.win,nullptr,(work.left+work.right-w)/2,(work.top+work.bottom-h)/2,
                          w,h,SWP_NOZORDER|SWP_NOACTIVATE))
            throw std::runtime_error("Sample resize failed");
    }

    void start(Panel& p,Phase next) {
        phase=next;
        since=GetTickCount64();
        samples.clear();
        primed=false;
        generated=p.state.generated;
        inferences=p.state.inferences;
        auto& c=p.settings;
        switch (phase) {
        case reference: case half: case manual: case restore:
            c=Settings{};
            c.halfRate=phase==half;
            break;
        case adaptive:
            c.autoScale=true;
            c.targetFps=120;
            c.livePasses=width>=1920 ? 4 : 9;
            break;
        case fixed2: case fixed3: case fixed4: case fixed5: case fixed6:
            c=Settings{};
            c.mfg=2+int(phase)-int(fixed2);
            break;
        case pressure:
            c=Settings{};
            c.mfg=6;
            break;
        case combined:
            c.autoScale=c.halfRate=c.protectHud=c.stabilize=true;
            c.scale=.875f;
            c.mfg=3;
            break;
        case bypass: c.effect=false; break;
        case enabled: c.effect=true; break;
        case freeze: p.studio.send(Task::Freeze); break;
        case held:
            frozenInput=p.state.distinct;
            c.compareLive=true;
            c.livePasses=2;
            c.referencePass=1;
            c.comparison.view=CompareView::Pair;
            break;
        case comparison: p.studio.send(Task::Freeze); break;
        case resumed:
            c.livePasses=1;
            c.compareLive=false;
            break;
        case automatic:
            c=Settings{};
            c.mfg=0;
            break;
        case windows:
            c=Settings{};
            c.halfRate=true;
            c.autoScale=true;
            c.mfg=2;
#ifdef LENS_OPTICAL
            c.optical=true;
#endif
            break;
        case crop: case fullStream:
            c=Settings{};
            c.halfRate=c.protectHud=true;
            c.mfg=2;
            c.livePasses=2;
            break;
        case slow: case fast:
            c=Settings{};
            c.livePasses=5;
            c.decoupled=phase==fast;
            break;
        case lowRate: case budgeted: case detachedWgc: case detachedCrop: case detachedFull:
            c=Settings{};
            c.halfRate=c.decoupled=c.protectHud=true;
            c.mfg=phase==lowRate ? 1 : 6;
            c.generationBudgetMs=20;
            if (phase>=detachedWgc) {
                c.estimatedDepth=c.stabilize=c.asyncGpu=true;
#ifdef LENS_OPTICAL
                c.optical=true;
#endif
            }
            break;
        case closed: p.studio.send(Task::CloseLive); return;
        default: break;
        }
        view.preferDirect=phase!=windows && phase!=detachedWgc;
        if (pipeline && phase==reference) {
            // Alternating AB/BA/AB for each input path. Never sample other
            // windows or change the foreground application.
            view.preferDirect=trial<6;
            c.asyncGpu=std::array{false,true,true,false,false,true}[trial%6];
        }
        // Simulate the worker viewports for a floating subregion and the
        // complete shared client. Do not cover the desktop or test Z-order.
        if (phase==crop || phase==fullStream || phase==manual || phase>=detachedCrop) {
            ++view.generation;
            view.rect=source.client();
            view.display=phase==manual || phase==restore ? nullptr : MonitorFromWindow(source.win,MONITOR_DEFAULTTONEAREST);
            view.full=phase==fullStream || phase==detachedFull;
            if (phase==crop || phase==detachedCrop) InflateRect(&view.rect,-64,-36);
        }
        width=unsigned(view.rect.right-view.rect.left);
        height=unsigned(view.rect.bottom-view.rect.top);
        const auto divisor=phase==automatic || phase==crop || phase==fullStream ||
                           (phase>=lowRate && phase<=detachedFull) ? 2 :
                           phase>=fixed2 && phase<=resumed ? c.mfg : 1;
        DWORD_PTR reply{};
        if (!SendMessageTimeoutW(source.win,WM_APP+135,divisor,0,SMTO_ABORTIFHUNG,2000,&reply) || reply!=1)
            throw std::runtime_error("Need DLSS5IT-Source built with BUILD_TESTING");
        p.studio.update(c,view);
        log<<"Begin "<<names[phase]<<" producer divisor="<<divisor<<'\n';
    }

    void report(const Settings& c,const Status& s) {
        const bool active=c.effect && !c.compareLive;
        const bool reuse=active && c.halfRate && !c.decoupled;
        const int factor=active ? (c.mfg ? c.mfg : 6) : 1;
        const int passes=c.effect ? c.livePasses : 0;
        const float ceiling=c.effect ? c.scale : 1.f;
        const float minimum=c.effect && c.autoScale ? std::min(.5f,ceiling) : ceiling;
        const auto axis=[](unsigned size,float fraction) {
            return unsigned(std::lround(float(size)*fraction));
        };
        const auto check=[&](bool ok,const char* why) {
            if (!ok) throw std::runtime_error(std::format("Rate {}: {}",names[phase],why));
        };
        check(s.effectiveScale>=minimum && s.effectiveScale<=ceiling &&
              s.width==axis(width,s.effectiveScale) &&
              s.height==axis(height,s.effectiveScale),"invalid effective resolution");
        unsigned kept=0, gens=0, evals=0, cycles=0, minWidth=width, maxWidth=0;
        bool priorReuse=false;
        unsigned corrected=0, cancelled=0;
        double sumGpu=0,sumSynthesis=0;
        for (const auto& f:samples) {
            check(f.directGpu==view.preferDirect && f.passes==passes,"wrong source or pass count");
            check(f.width>=axis(width,minimum) && f.width<=axis(width,ceiling) &&
                  f.height>=axis(height,minimum) && f.height<=axis(height,ceiling),
                  "model dimensions outside expected range");
            minWidth=std::min(minWidth,f.width);
            maxWidth=std::max(maxWidth,f.width);
            check(f.decoupled==c.decoupled,"wrong neural mode");
            if (c.decoupled) {
                check(f.fresh && f.presented && (!f.evaluations || f.evaluations==passes) &&
                      (!f.reused || (f.corrected && f.correctionAgeMs>0 && f.correctionAgeMs<=150 && !f.cut)),
                      "invalid detached output");
                check(!f.evaluations || (f.neuralQueueMs>0 && (!c.estimatedDepth || f.depthMs>0)),
                      "missing neural timing or depth map");
                corrected+=f.corrected;
                cancelled+=f.cancelledGenerated;
            } else {
                check(!f.reused || (reuse && !priorReuse && !f.cut),"stale Half Rate history");
                check(f.evaluations==(f.reused ? 0 : passes),"wrong inference count");
            }
            check(f.generated>=0 && f.generated<factor && !(f.cut && f.generated),"wrong generation count");
            check(std::isfinite(f.gpuMs) && std::isfinite(f.age) && f.synthesisMs>=0 &&
                  f.synthesisMs<=f.gpuMs+.001,"invalid GPU timings");
            priorReuse=f.reused;
            kept+=unsigned(f.reused);
            gens+=unsigned(f.generated);
            evals+=unsigned(f.evaluations);
            cycles+=unsigned(f.generated==factor-1);
            sumGpu+=f.gpuMs;
            sumSynthesis+=f.synthesisMs;
        }
        LARGE_INTEGER hz{};
        QueryPerformanceFrequency(&hz);
        const double seconds=double(samples.back().presentQpc-samples.front().presentQpc)/double(hz.QuadPart);
        check(seconds>0,"invalid presentation clock");
        const auto percentile=[&](double FrameSample::*field,unsigned q) {
            std::vector<double> data;
            for (const auto& f:samples) data.push_back(f.*field);
            std::sort(data.begin(),data.end());
            return data[(q*data.size()-1)/100];
        };
        const auto n=samples.size();
        log<<std::format("{} n={} passes={} target={} modelWidth={}-{} evaluations={} reused={} generated={} "
                         "dropped={} inputHz={:.2f} submitHz={:.2f} gpuAvg={:.3f} gpuP50={:.3f} gpuP95={:.3f} "
                         "synthesisAvg={:.3f} ageP50={:.3f} ageP95={:.3f}\n",
            names[phase],n,passes,c.autoScale ? c.targetFps : 0,minWidth,maxWidth,evals,kept,gens,
            samples.back().dropped-samples.front().dropped,double(n-1)/seconds,
            double(n-1+gens-unsigned(samples.front().generated))/seconds,sumGpu/double(n),
            percentile(&FrameSample::gpuMs,50),percentile(&FrameSample::gpuMs,95),sumSynthesis/double(n),
            percentile(&FrameSample::age,50),percentile(&FrameSample::age,95));
        check(!reuse || kept*3>=n,"not enough Half Rate reuse");
        if (phase==slow || c.decoupled) {
            const auto age=timing::correctionAgeP50(samples);
            log<<std::format("   corrected={}/{} cancelled={} correctionAgeP50={} afterAcquire={:.3f}/{:.3f}\n",
                corrected,n,cancelled,age ? std::format("{:.3f}",*age) : "NA",
                percentile(&FrameSample::afterAcquireMs,50),percentile(&FrameSample::afterAcquireMs,95));
        }
        if (c.decoupled) {
            check(corrected && kept && evals,"no correction or reprojection");
            if (phase==budgeted) check(gens>0,"budget allowed no interpolation");
        } else if (phase==automatic)
            check(gens>n/3,"Auto never generated enough frames for half-refresh input");
        else if (phase==pressure || phase==windows)
            check(gens<n,"generated above the monitor ceiling");
        else check(factor==1 || (cycles && s.generated>generated),"no complete interpolation cycle");
        check(!passes || s.inferences>inferences,"missing model evaluations");
        check(!(kept || gens) || sumSynthesis>0,"synthesis timer inactive");
        if (phase==adaptive && minWidth==width)
            check(sumGpu/double(n)<8.,"adaptive scale did not respond to sustained overload");
    }

    void poll(Panel& p) {
        const auto& s=p.state;
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (!s.error.empty()) throw std::runtime_error(s.error);
        const auto elapsed=GetTickCount64()-since;
        if (elapsed>(phase==connect || phase==fast || phase==restore ? 25000u : 10000u))
            throw std::runtime_error(std::format("Rate {} timed out at frame {} with {} samples",
                                                 names[phase],s.frames,samples.size()));
        auto pending=p.studio.takeMeasurements();
        if (phase==closed) {
            if (!s.live && !p.finishing && !p.lens.active()) {
                log<<"OK\n";
                p.close=true;
            }
            return;
        }
        source.validate();
        if (phase==open) {
            if (elapsed<150) return;
            wchar_t caption[128]{};
            GetWindowTextW(source.win,caption,128);
            if (!std::wstring_view(caption).ends_with(L"R  Orbit")) return;
            sizeSample();
            view.rect=source.client();
            start(p,connect);
            p.studio.send(Task::Live);
            return;
        }
        if (!s.live || !s.firstFrame || s.directGpu!=view.preferDirect || s.passesDone) return;
        if (phase==connect) {
            if (s.livePasses!=1) return;
            width=s.presentedWidth;
            height=s.presentedHeight;
            log<<"GPU Orbit "<<width<<'x'<<height<<'\n';
            if (!PostMessageW(source.win,WM_KEYDOWN,'R',1)) throw std::runtime_error("Orbit command failed");
            start(p,reference);
            return;
        }
        if (s.generation!=view.generation) return;
        if (s.presentedWidth!=width || s.presentedHeight!=height)
            throw std::runtime_error("Rate test lost source dimensions or session");
        if (phase==freeze) {
            if (s.frozen && elapsed>=180) start(p,held);
            return;
        }
        if (phase==held) {
            if (!s.frozen || s.distinct!=frozenInput || s.generated!=generated)
                throw std::runtime_error("Frozen comparison advanced");
            if (elapsed>=200 && s.livePasses==2 && !s.reused && s.inferences>=inferences+2)
                start(p,comparison);
            return;
        }
        // Discard transition/compilation frames, including a queued sample
        // from the previous settings and redraws of the same capture.
        if (s.frozen || elapsed<650 || s.livePasses!=(p.settings.effect ? p.settings.livePasses : 0)) return;
        if (p.settings.decoupled && !primed) {
            if (!s.decoupled || !s.corrected || s.inferences==inferences) return;
            log<<"   first verified correction after warmup at "<<elapsed<<" ms\n";
            primed=true;
            return;
        }
        for (const auto& f:pending) {
            if (f.interrupted) continue;
            if (!samples.empty() && f.stamp==samples.back().stamp) continue;
            if (f.decoupled ? !f.fresh : (f.passes && !f.evaluations && !f.reused)) continue;
            samples.push_back(f);
        }
        const size_t goal=phase==reference || phase==half || phase==slow || phase==fast ? 100 :
                          phase==lowRate || phase==budgeted ? 60 :
                          phase==adaptive || phase==combined || phase==fixed2 ? 36 : 16;
        if (samples.size()<goal || (phase==adaptive && elapsed<4200) ||
            (phase==automatic && elapsed<3000)) return;
        report(p.settings,s);
        if (pipeline) {
            for (const auto& f:samples) {
                if (f.asyncGpu!=p.settings.asyncGpu || !f.fresh || f.frozen || !f.presented ||
                    f.fenceMs<0 || f.overlapMs<0 || f.copyMs>f.afterAcquireMs ||
                    std::abs(f.captureMs+f.afterAcquireMs+f.flipMs-f.frameMs)>.0001)
                    throw std::runtime_error("Invalid pipeline timings or stale frame");
            }
            const timing::Report result(samples);
            const auto& t=result.values;
            log<<std::format("Pipeline {} {} n={} ms after={:.3f}/{:.3f} fence={:.3f}/{:.3f} "
                             "flightCPU={:.3f} gpu={:.3f} age={:.3f} ageN={} dropped={} csv={}\n",
                view.preferDirect ? "direct" : "windows",p.settings.asyncGpu ? "async" : "sync",
                samples.size(),t[0].median,t[0].p95,t[5].median,t[5].p95,t[6].median,t[7].median,
                t.back().median,t.back().count,result.dropped,timing::save(p.root,samples).string());
            start(p,++trial<12 ? reference : closed);
            return;
        }
        start(p,Phase(int(phase)+1));
    }
};
