// Manual two-process experiment. Gate Run receives no libraries from the lens.
// Only this test build may continue offering frames while the game owns input.
#include "studio.hpp"
#include "native_fg.hpp"
#include <chrono>
#include <format>
#include <iostream>

namespace {
using namespace lens;

void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
void pump() {
    MSG msg;
    while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    MsgWaitForMultipleObjectsEx(0,nullptr,3,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
}
void deadline(ULONGLONG until,const char* why) {
    require(!(GetAsyncKeyState(VK_ESCAPE)&0x8000),"Escape pressed");
    require(GetTickCount64()<until,why);
    pump();
}
bool inputOwner(HWND w) {
    GUITHREADINFO info{};
    info.cbSize=sizeof(info);
    return GetForegroundWindow()==w && GetGUIThreadInfo(0,&info) &&
           info.hwndActive==w && info.hwndFocus==w;
}
bool covers(HWND w,const RECT& screen) {
    RECT r{};
    if (!IsWindowVisible(w) || IsIconic(w) || !GetClientRect(w,&r)) return false;
    MapWindowPoints(w,nullptr,reinterpret_cast<POINT*>(&r),2);
    return EqualRect(&r,&screen);
}

struct Game {
    PROCESS_INFORMATION process{};
    HWND win{};
    bool owns(HWND w) const {
        DWORD pid=0;
        return w && GetWindowThreadProcessId(w,&pid) && pid==process.dwProcessId &&
               WaitForSingleObject(process.hProcess,0)==WAIT_TIMEOUT;
    }
    ~Game() {
        if (!process.hProcess) return;
        if (owns(win)) PostMessageW(win,WM_CLOSE,0,0);
        if (WaitForSingleObject(process.hProcess,3000)==WAIT_TIMEOUT)
            TerminateProcess(process.hProcess,1);
        CloseHandle(process.hProcess);
    }
    void open(const fs::path& exe,const RECT& screen) {
        require(exe.filename()==L"GateRun12.exe" && exe.is_absolute(),"Expected GateRun12.exe");
        require(!fs::exists(exe.parent_path()/L"version.dll"),"Run Gate Run from a separate clean folder");
        auto cmd=L"\""+exe.wstring()+L"\" --focus-test="+std::to_wstring(GetCurrentProcessId());
        STARTUPINFOW si{};
        si.cb=sizeof(si);
        require(CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,
                    exe.parent_path().c_str(),&si,&process),"Cannot launch Gate Run");
        CloseHandle(process.hThread);
        const auto until=GetTickCount64()+15000;
        while (!win || !IsWindowVisible(win)) {
            require(WaitForSingleObject(process.hProcess,0)==WAIT_TIMEOUT,"Gate Run quit during startup");
            for (HWND w=nullptr;(w=FindWindowExW(nullptr,w,L"DLSS5IT.Source",nullptr));)
                if (owns(w)) { win=w; break; }
            deadline(until,"Cannot find Gate Run");
        }
        require(SetWindowPos(win,nullptr,screen.left,screen.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE) &&
                PostMessageW(win,WM_KEYDOWN,VK_F11,1),"Failed to enter borderless mode");
        while (!covers(win,screen)) deadline(until,"Gate Run did not cover monitor");
    }
};

struct Output {
    HWND win{};
    ~Output() { if (win) DestroyWindow(win); }
    void open(const RECT& r,bool stream) {
        constexpr DWORD flags=WS_EX_TOPMOST|WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW;
        win=CreateWindowExW(flags,L"STATIC",L"DLSS5IT / Focus test",WS_POPUP,r.left,r.top,
            r.right-r.left,r.bottom-r.top,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        require(win && SetLayeredWindowAttributes(win,0,255,LWA_ALPHA),"Cannot create full-screen overlay");
        const DWORD mode=stream?WDA_NONE:WDA_EXCLUDEFROMCAPTURE;
        DWORD actual=0;
        require(SetWindowDisplayAffinity(win,mode) && GetWindowDisplayAffinity(win,&actual) && actual==mode,
                "Invalid capture affinity");
        ShowWindow(win,SW_SHOWNOACTIVATE);
        require(covers(win,r),"Overlay not full screen");
    }
};
struct Session {
    Studio studio;
    ~Session() {
        studio.shutdown();
        while (!studio.done()) pump();
    }
};

void run(const fs::path& exe,bool stream,bool control,unsigned first,unsigned last) {
    const auto root=NativeFg::directory();
    const auto model=root/L"local/model/nvngx_dlssnr.dll";
    require(fs::is_regular_file(model),"Missing private model");
    const auto monitor=MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW info{};
    info.cbSize=sizeof(info);
    DEVMODEW mode{};
    mode.dmSize=sizeof(mode);
    require(monitor && GetMonitorInfoW(monitor,&info) &&
        EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode),"No active primary display");
    const auto& r=info.rcMonitor;
    const auto width=unsigned(r.right-r.left),height=unsigned(r.bottom-r.top);
    POINT center{(r.right+r.left)/2,(r.bottom+r.top)/2};
    std::cout<<"pid="<<GetCurrentProcessId()<<" game=GateRun12.exe fullscreen="<<width<<'x'<<height
             <<" hz="<<mode.dmDisplayFrequency<<" capture="<<(stream?"window":"monitor")
             <<" keep_submitting="<<!control<<'\n';
    Game game;
    game.open(exe,r);
    Output out;
    out.open(r,stream);
    auto focus=[&](HWND destination) {
        if (destination==out.win && inputOwner(game.win)) {
            DWORD_PTR allowed{};
            require(SendMessageTimeoutW(game.win,WM_APP+126,0,0,SMTO_ABORTIFHUNG,1500,&allowed) && allowed,
                    "Gate Run could not return foreground permission");
        }
        if (!inputOwner(destination)) SetForegroundWindow(destination);
        const auto until=GetTickCount64()+2500;
        while (!inputOwner(destination)) deadline(until,"Windows did not grant keyboard focus");
    };
    focus(out.win);
    Viewport port{};
    port.window=out.win;
    port.rect=r;
    port.display=monitor;
    port.full=true;
    port.streaming=stream;
    port.target=stream?game.win:nullptr;
    port.preferDirect=false;
    port.generation=1;
    port.testFocusPeer=control?nullptr:game.win;
    Settings config{};
    config.effect=true;
    config.livePasses=1;
    config.mfg=1;
    config.nativeMultiplier=first;
    Session session{Studio(root,model)};
    auto& studio=session.studio;
    studio.update(config,port);
    studio.send(Task::Live);

    auto wait=[&](HWND foreground,uint64_t count) {
        const auto until=GetTickCount64()+35000;
        for (;;) {
            deadline(until,"Live stopped advancing");
            require(game.owns(game.win) && IsWindow(out.win) && !studio.done(),"Window or worker closed");
            require(inputOwner(foreground),"Unexpected focus change");
            auto s=studio.state();
            if (!s.error.empty()) throw std::runtime_error(s.error);
            if (!s.nativeError.empty()) throw std::runtime_error(s.nativeError);
            if (!s.firstFrame || s.distinct<count) continue;
            require(s.live && s.livePasses==1 && !s.generated && !s.directGpu &&
                    s.presentedWidth==width && s.presentedHeight==height,"Unexpected Live pipeline");
            require(covers(game.win,r) && covers(out.win,r) &&
                    (GetWindowLongPtrW(out.win,GWL_EXSTYLE)&WS_EX_TOPMOST) &&
                    WindowFromPoint(center)==game.win,"Overlay no longer covers the game or intercepts clicks");
            return s;
        }
    };
    const auto ready=wait(out.win,5);
    std::cout<<Gpu::adapterInfo()<<'\n'<<"sm86_backend="<<ready.nativeCommunity
             <<" max="<<ready.nativeMax<<" runtime_extra_max="<<ready.nativeReportedExtraLimit
             <<" dynamic="<<ready.nativeDynamic<<" size="<<ready.width<<'x'<<ready.height<<'\n';
    require(ready.nativeCommunity && ready.nativeMax>=last,"SM86 or requested factors unavailable");
    bool valid=true;
    for (unsigned factor=first;factor<=last;++factor) {
        config.nativeMultiplier=factor;
        studio.update(config,port);
        for (int step=0;step<3;++step) {
            const bool peer=step==1;
            const auto owner=peer?game.win:out.win;
            require(game.owns(game.win) && (inputOwner(game.win)||inputOwner(out.win)),"Focus left the trial");
            focus(owner);
            const auto before=wait(owner,studio.state().distinct+12);
            const auto t=std::chrono::steady_clock::now();
            const auto after=wait(owner,before.distinct+45);
            const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-t).count();
            const auto submitted=after.nativeFrames-before.nativeFrames;
            const auto reported=after.nativePresented-before.nativePresented;
            const auto exact=after.nativeExact-before.nativeExact;
            const auto invalid=after.nativeInvalid-before.nativeInvalid;
            const auto gameFrames=after.nativePeerFrames-before.nativePeerFrames;
            const auto frames=after.distinct-before.distinct;
            const auto nr=after.inferences-before.inferences;
            const auto changes=after.nativeStarts-before.nativeStarts;
            const bool steady=nr>=frames && !after.presentRejected && !invalid && !changes;
            const bool sampling=steady && gameFrames==(peer?submitted:0) && submitted>=frames-frames/10 &&
                                submitted<=frames && after.nativeActive==factor;
            const bool generated=sampling && fg::confirmed(submitted,reported,exact,invalid,factor);
            const bool one=sampling && reported==submitted && exact==0;
            const bool paused=steady && peer && control && !submitted && !reported && after.nativeActive==1;
            const char* result=generated?"GENERATED":one?"ONE_TO_ONE":paused?"APP_PAUSED":"INCONCLUSIVE";
            std::cout<<"factor="<<factor<<" focus="<<(peer?"game":step?"restored":"output")
                     <<" distinct="<<frames<<" nr="<<nr<<" sent="<<submitted<<" sent_game="<<gameFrames
                     <<" reported="<<reported<<" exact="<<exact<<" invalid="<<invalid
                     <<" starts="<<after.nativeStarts<<" restarts="<<changes<<" seconds="<<seconds
                     <<" nr_fps="<<nr/seconds<<" reported_per_second="<<reported/seconds
                     <<" result="<<result<<'\n';
            valid&=peer ? (control?paused:(one||generated)) : generated;
        }
    }
    require(valid,"At least one phase was inconclusive");
}
}

int wmain(int argc,wchar_t** argv) try {
    if (argc<2) {
        std::cerr<<"native-fg-focus <absolute-GateRun12.exe> [--window] [--control] [--6x]\n";
        return 2;
    }
    bool stream=false,control=false,six=false;
    for (int i=2;i<argc;++i) {
        const std::wstring_view arg=argv[i];
        if (arg==L"--window") stream=true;
        else if (arg==L"--control") control=true;
        else if (arg==L"--6x") six=true;
        else return 2;
    }
    std::cout<<std::unitbuf;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    run(argv[1],stream,control,six?6:2,6);
    return 0;
} catch (const std::exception& e) {std::cerr<<"FAILED: "<<e.what()<<'\n';return 1;}
