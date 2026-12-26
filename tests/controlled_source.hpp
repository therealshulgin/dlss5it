// Shared by acceptance tests. The wrapper supplies the exact HWND and PID
// of the isolated fixture. Never infer ownership from a caption.
struct TestSource {
    std::wstring kind;
    HWND win;
    DWORD pid;
    static std::wstring variable(const wchar_t* name) {
        wchar_t value[128]{};
        const auto n=GetEnvironmentVariableW(name,value,128);
        if (!n || n>=128) throw std::runtime_error("Run tools/sources.ps1 for this test");
        return value;
    }
    explicit TestSource(bool desktop=false) : kind(variable(L"DLSS5IT_TEST_SOURCE")),
        win(reinterpret_cast<HWND>(std::stoull(variable(L"DLSS5IT_TEST_HWND")))),
        pid(std::stoul(variable(L"DLSS5IT_TEST_PID"))) {
        validate();
        wchar_t cls[128]{};
        GetClassNameW(win,cls,128);
        if (desktop) {
            if (kind!=L"browser" && kind!=L"blender") throw std::runtime_error("Unexpected desktop source");
        } else if (kind!=L"emulator" && std::wstring_view(cls)!=L"DLSS5IT.Source")
            throw std::runtime_error("Unexpected fixture");
    }
    void validate() const {
        DWORD process=0;
        if (!IsWindow(win) || !GetWindowThreadProcessId(win,&process) || process!=pid)
            throw std::runtime_error("Test source closed");
    }
    RECT client() const {
        validate();
        RECT box{};
        if (!GetClientRect(win,&box) || IsRectEmpty(&box)) throw std::runtime_error("Empty source");
        MapWindowPoints(win,nullptr,reinterpret_cast<POINT*>(&box),2);
        return box;
    }
    int video(int op) const {
        validate();
        DWORD_PTR reply=0;
        if (kind!=L"video" || !SendMessageTimeoutW(win,WM_APP+123,op,0,SMTO_ABORTIFHUNG,2000,&reply) || !reply)
            throw std::runtime_error("Fixture video command failed");
        return int(reply-1);
    }
    void launch(Panel& p,ViewMode mode) const {
        auto box=client();
        if (mode==ViewMode::Free) {
            if (kind==L"photo") box.right=box.left+(box.right-box.left)/2;
            if (kind==L"browser" || kind==L"blender") {
                RECT visible{};
                RECT screen{0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN)};
                if (!IntersectRect(&visible,&screen,&box) || visible.right-visible.left<512 ||
                    visible.bottom-visible.top<384) throw std::runtime_error("Desktop fixture too small");
                const auto x=(visible.right+visible.left)/2,y=(visible.bottom+visible.top)/2;
                box={x-256,y-192,x+256,y+192};
            }
            p.lens.restoreManual(box);
        }
        if (!p.selectWindow(mode==ViewMode::Track ? win : nullptr)) throw std::runtime_error("Selection failed");
        p.mode=mode;
        SetForegroundWindow(win);
        p.startLens();
        if (!p.lens.active()) throw std::runtime_error("Start: "+p.warning);
        if (!p.lens.locked()) p.lens.lock(true);
        SetForegroundWindow(win);
        p.studio.update(p.settings,p.lens.view());
    }
    bool ready(Panel& p,ViewMode mode) const {
        const auto& s=p.state;
        validate();
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (!s.error.empty()) throw std::runtime_error(s.error);
        if (!p.lens.current(s) || !IsWindowVisible(p.lens.handle()) || !IsIconic(p.window)
            || !p.lens.locked() || p.mode!=mode || !p.lens.captureSafe()) return false;
        RECT lens{};
        GetWindowRect(p.lens.handle(),&lens);
        if (mode==ViewMode::Monitor) {
            MONITORINFO m{sizeof(MONITORINFO)};
            if (!GetMonitorInfoW(MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST),&m)
                || !EqualRect(&lens,&m.rcMonitor)) return false;
        }
        if (mode==ViewMode::Track) {
            const auto c=client();
            if (!EqualRect(&lens,&c) || p.lens.view().target!=win) return false;
        }
        return s.presentedWidth==unsigned(lens.right-lens.left) && s.presentedHeight==unsigned(lens.bottom-lens.top);
    }
};
