// Operate only the separate sample process launched by tools/sources.ps1.
struct GpuSourceTest {
    TestSource source;
    std::ofstream log;
    enum Phase { open, photo, manual, automatic, animation, resized, held, windows,
                 reconnected, freeze, explore, resumed, finished } phase=open;
    ULONGLONG since=GetTickCount64();
    uint64_t frames=0;
    unsigned width=0, height=0;
    explicit GpuSourceTest(Panel& p) : log(p.root/"local/ui-test.log") {
        if (source.kind!=L"gpu") throw std::runtime_error("Run with the standalone GPU example");
        p.direct=p.streaming=true;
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
        if (elapsed>20000) throw std::runtime_error(std::format("Demo phase {} timed out",int(phase)));
        if (elapsed<150) return;
        const auto ready=[&](bool direct) {
            return source.ready(p,ViewMode::Track) && s.directGpu==direct && s.livePasses==1;
        };
        switch (phase) {
        case open: {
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
            p.openExplorer();
            break;
        case freeze: {
            if (s.live || p.finishing || !s.original || s.busy) return;
            if (!p.explorer || !p.canResume || s.latest || s.width!=width || s.height!=height)
                throw std::runtime_error("Wrong frozen input");
            Request request{Task::Explore};
            request.stages={1,2,3,4,5};
            p.request(std::move(request));
            break;
        }
        case explore:
            if (!s.exploring || s.running || !s.gallery.back()) return;
            if (s.gallery.front()!=s.original || s.latest!=5) throw std::runtime_error("Missing frozen series");
            p.explorer=false;
            p.releaseExplorer();
            p.resumeLens();
            break;
        case resumed:
            if (!ready(true)) return;
            log<<"Explore frozen GPU frame, five passes and return to tracked GPU source OK\n";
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
