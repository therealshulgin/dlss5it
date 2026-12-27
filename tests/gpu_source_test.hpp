// Operate only the separate sample process launched by tools/sources.ps1.
struct GpuSourceTest {
    TestSource source;
    std::ofstream log;
    enum Phase { open, photo, manual, automatic, animation, resized, held, windows,
                 reconnected, freeze, compare, save, verify, resumed, cadence, finished } phase=open;
    ULONGLONG since=GetTickCount64();
    uint64_t frames=0;
    unsigned width=0, height=0;
    uint64_t generation=0, distinct=0;
    fs::path png;
    explicit GpuSourceTest(Panel& p) : log(p.root/"local/ui-test.log") {
        if (source.kind!=L"gpu") throw std::runtime_error("Run with the standalone GPU example");
        p.streaming=true;
        p.settings=Settings{};
        log<<std::unitbuf<<"Standalone producer "<<source.pid<<" reader "<<GetCurrentProcessId()<<'\n';
    }
    void key(WPARAM code) {
        source.validate();
        if (!PostMessageW(source.win,WM_KEYDOWN,code,1)) throw std::runtime_error("Sample command failed");
    }
    void poll(Panel& p) {
        const auto& s=p.state;
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (!s.error.empty()) throw std::runtime_error(s.error);
        const auto elapsed=GetTickCount64()-since;
        if (elapsed>(phase==open ? 45000u : 20000u))
            throw std::runtime_error(std::format("Demo phase {} timed out",int(phase)));
        if (elapsed<150) return;
        const auto ready=[&](bool direct) {
            return source.ready(p,ViewMode::Track) && s.directGpu==direct && s.livePasses==1;
        };
        switch (phase) {
        case open: {
            if (GetForegroundWindow()!=source.win && GetForegroundWindow()!=p.window) return;
            wchar_t caption[128]{};
            GetWindowTextW(source.win,caption,128);
            if (!std::wstring_view(caption).ends_with(L"R  Orbit")) return;
            source.launch(p,ViewMode::Track);
            break;
        }
        case photo:
            if (!ready(true)) return;
            p.lens.preferDirect=false;
            break;
        case manual:
            if (!ready(false)) return;
            p.lens.preferDirect=true;
            break;
        case automatic:
            if (!ready(true)) return;
            log<<"Static PNG connected, manual Windows override and GPU reconnect OK\n";
            frames=s.frames;
            key('R');
            break;
        case animation: {
            if (!ready(true) || s.frames<frames+8) return;
            RECT area{};
            if (!GetWindowRect(source.win,&area) || !SetWindowPos(source.win,nullptr,0,0,
                    area.right-area.left-160,area.bottom-area.top-90,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE))
                throw std::runtime_error("Sample resize failed");
            width=s.presentedWidth-160;
            height=s.presentedHeight-90;
            break;
        }
        case resized:
            if (!ready(true) || s.presentedWidth!=width || s.presentedHeight!=height) return;
            key(VK_SPACE);
            break;
        case held:
            if (!ready(true) || elapsed<400) return;
            key('G');
            break;
        case windows:
            if (!ready(false)) return;
            key('G');
            break;
        case reconnected:
            if (!ready(true)) return;
            log<<"Animation, resize to "<<width<<'x'<<height<<", pause, disconnect and resume OK\n";
            generation=s.generation;
            p.shortcut(713);
            break;
        case freeze:
            if (!s.frozen) return;
            if (!ready(true) || s.generation!=generation) throw std::runtime_error("Lost frozen live window");
            distinct=s.distinct;
            p.settings.livePasses=5;
            p.settings.compareLive=true;
            p.settings.referencePass=2;
            p.settings.comparison.view=CompareView::Pair;
            key(VK_SPACE);
            break;
        case compare:
            if (s.livePasses!=5 || s.passesDone) return;
            if (!s.live || !s.frozen || s.distinct!=distinct || s.generation!=generation)
                throw std::runtime_error("GPU freeze advanced or left Live");
            p.settings.comparison={CompareView::Difference,8.f,2.f,.4f,.55f};
            frames=s.frames;
            break;
        case save:
            if (s.frames<=frames || elapsed<1650) return;
            if (!s.frozen || s.distinct!=distinct) throw std::runtime_error("GPU input changed while zooming");
            png=p.root/"runs"/std::format("gpu-compare-{}-{}.png",GetCurrentProcessId(),GetTickCount64());
            fs::create_directories(png.parent_path());
            p.request({Task::SaveLive,0,png});
            break;
        case verify: {
            if (!s.savedAt) return;
            const auto img=loadPng(png);
            if (img.width!=width || img.height!=height || !s.frozen || !s.directGpu || s.distinct!=distinct)
                throw std::runtime_error("Wrong PNG or interrupted live input");
            log<<"Frozen GPU frame, pass 2 vs 5, side by side, zoom, difference and PNG "<<width<<"x"<<height<<" OK\n";
            p.settings=Settings{};
            p.shortcut(713);
            break;
        }
        case resumed:
            if (s.frozen || !ready(true) || s.distinct<distinct+5) return;
            if (s.generation!=generation) throw std::runtime_error("Resume recreated GPU source");
            log<<"Resumed tracked GPU source in place OK\n";
            if (!PostMessageW(source.win,WM_APP+135,2,0)) throw std::runtime_error("Sample cadence failed");
            p.settings.autoScale=p.settings.halfRate=true;
            p.settings.mfg=2;
            p.updateWorker();
            break;
        case cadence:
            if (!ready(true) || s.generated<12 || !s.reused) return;
            if (s.generation!=generation || s.presentedWidth!=width || s.presentedHeight!=height)
                throw std::runtime_error("Frame generation changed the tracked viewport");
            log<<"Visible tracked sample with Auto scale, Half Rate and 2x, "<<s.generated
               <<" intermediates submitted OK\n";
            p.stopLens();
            break;
        case finished:
            if (s.live || p.finishing || p.lens.active()) return;
            log<<"OK\n";
            p.close=true;
            return;
        }
        phase=Phase(int(phase)+1);
        since=GetTickCount64();
    }
};
