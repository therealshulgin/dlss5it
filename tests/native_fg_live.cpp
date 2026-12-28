// Opt-in hardware check. The only capture target is the test process we start.
#include "studio.hpp"
#include "gpu_feed.hpp"
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace lens;

void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}

void pump() {
    MSG m{};
    while (PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    MsgWaitForMultipleObjectsEx(0,nullptr,5,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
}

struct Source {
    PROCESS_INFORMATION process{};
    HWND win{};
    bool owns(HWND w) const {
        DWORD pid=0;
        return w && GetWindowThreadProcessId(w,&pid) && pid==process.dwProcessId &&
               WaitForSingleObject(process.hProcess,0)==WAIT_TIMEOUT;
    }
    ~Source() {
        if (!process.hProcess) return;
        if (owns(win)) PostMessageW(win,WM_CLOSE,0,0);
        if (WaitForSingleObject(process.hProcess,3000)==WAIT_TIMEOUT)
            TerminateProcess(process.hProcess,1);
        CloseHandle(process.hProcess);
    }
    RECT start(const fs::path& exe,const RECT& work) {
        require(exe.is_absolute() && exe.filename()==L"DLSS5IT-Source.exe","Expected absolute DLSS5IT-Source.exe path");
        auto cmd=L"\""+exe.wstring()+L"\"";
        STARTUPINFOW si{};
        si.cb=sizeof(si);
        require(CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,
                               exe.parent_path().c_str(),&si,&process),"Cannot launch Orbit");
        CloseHandle(process.hThread);
        const auto deadline=GetTickCount64()+15000;
        while (!win || !IsWindowVisible(win) || !feed::available(win)) {
            require(GetTickCount64()<deadline && WaitForSingleObject(process.hProcess,0)==WAIT_TIMEOUT,
                    "Orbit did not publish its GPU feed");
            for (HWND w=nullptr;(w=FindWindowExW(nullptr,w,L"DLSS5IT.Source",nullptr));)
                if (owns(w)) { win=w; break; }
            pump();
        }
        DWORD_PTR reply{};
        require(SendMessageTimeoutW(win,WM_APP+136,1,30,SMTO_ABORTIFHUNG,2000,&reply) &&
                (reply==3011 || reply==3012),"Orbit needs a BUILD_TESTING=ON producer");
        require(PostMessageW(win,WM_KEYDOWN,'R',1),"Cannot start Orbit animation");
        require(SetWindowPos(win,nullptr,work.left+8,work.top+8,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER),
                "Cannot position Orbit");
        RECT area{};
        require(GetClientRect(win,&area) && area.right==960 && area.bottom==540,"Unexpected Orbit client size");
        MapWindowPoints(win,nullptr,reinterpret_cast<POINT*>(&area),2);
        return area;
    }
};

struct Output {
    HWND win{};
    ~Output() { if (win) DestroyWindow(win); }
};

struct Live {
    Studio worker;
    ~Live() {
        // DXGI may send synchronous messages while releasing the swap chain.
        worker.shutdown();
        while (!worker.done()) pump();
    }
};

void focus(HWND window) {
    SetForegroundWindow(window);
    const auto deadline=GetTickCount64()+2000;
    while (GetForegroundWindow()!=window) {
        require(GetTickCount64()<deadline,"Windows did not grant foreground focus");
        pump();
    }
}
}

int wmain(int argc,wchar_t** argv) try {
    bool windows=false,resize=false;
    for (int i=3;i<argc;++i) {
        if (std::wstring_view(argv[i])==L"--wgc") windows=true;
        else if (std::wstring_view(argv[i])==L"--1080p") resize=true;
        else return 2;
    }
    if (argc<3) {
        std::cerr<<"native-fg-live <repository-root> <absolute-path-to-DLSS5IT-Source.exe> [--wgc] [--1080p]\n";
        return 2;
    }
    std::cout<<std::unitbuf;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto root=fs::canonical(argv[1]);
    RECT work{};
    require(SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0),"Missing work area");
    Source source;
    Viewport port{};
    port.rect=source.start(argv[2],work);
    port.streaming=true;
    port.preferDirect=!windows;
    port.target=source.win;
    port.generation=1;
    Output output;
    output.win=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_LAYERED|WS_EX_TOOLWINDOW,L"STATIC",
        L"DLSS5IT / Live DLSS-G",WS_POPUP,work.right-968,work.bottom-548,960,540,
        nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    require(output.win && SetLayeredWindowAttributes(output.win,0,255,LWA_ALPHA),"Cannot create output");
    port.window=output.win;
    ShowWindow(output.win,SW_SHOWNOACTIVATE);
    focus(output.win);
    Live live{Studio(root,root/"local/model/nvngx_dlssnr.dll")};
    auto& studio=live.worker;
    Settings config{};
    config.effect=true;
    config.mfg=1;
    config.nativeMultiplier=1;
    studio.update(config,port);
    studio.send(Task::Live);
    auto wait=[&](HWND foreground,auto ready) {
        const auto deadline=GetTickCount64()+60000;
        for (;;) {
            pump();
            const auto s=studio.state();
            if (!s.error.empty()) throw std::runtime_error(s.error);
            if (!s.nativeError.empty()) throw std::runtime_error(s.nativeError);
            require(source.owns(source.win) && IsWindow(output.win),"Test window closed");
            require(!foreground || GetForegroundWindow()==foreground,"Foreground changed during test");
            require(!s.firstFrame || (s.livePasses==1 && !s.generated),"Lost NR or native-only generation");
            if (ready(s)) return s;
            require(GetTickCount64()<deadline && !studio.done(),"Live phase stalled");
        }
    };
    auto measure=[&](const char* label,HWND foreground,bool native) {
        const auto warm=studio.state().distinct+15;
        // A resized producer republishes its shared texture. WGC can supply
        // the first frame while the GPU feed reconnects. Measure only after it settles.
        const auto start=wait(foreground,[&](const Status& s){
            return s.firstFrame && s.directGpu!=windows && s.distinct>=warm;
        });
        const auto end=wait(foreground,[&](const Status& s){
            require(s.directGpu!=windows && s.firstFrame,"Capture backend changed during measurement");
            return s.distinct>=start.distinct+(native?60:30);
        });
        require(end.nativeFrames>=start.nativeFrames && end.nativePresented>=start.nativePresented,
                "Native counters regressed");
        const auto submitted=end.nativeFrames-start.nativeFrames;
        const auto presented=end.nativePresented-start.nativePresented;
        std::cout<<label<<" direct="<<end.directGpu<<" fps="<<end.fps<<" distinct="<<end.distinct-start.distinct
                 <<" nr="<<end.inferences-start.inferences<<" max="<<end.nativeMax
                 <<" size="<<end.width<<'x'<<end.height
                 <<" nativeFrames="<<submitted<<" nativePresented="<<presented<<'\n';
        require(end.inferences>start.inferences && !end.presentRejected,"NR or output stopped advancing");
        if (native) require(end.nativeMax>=2 && submitted>=50 && presented>submitted && presented<=2*submitted,
                            "Unexpected native presentation count");
        else require(!submitted && !presented,"Unexpected native generation");
    };
    measure("native-off-start",output.win,false);
    config.nativeMultiplier=2;
    studio.update(config,port);
    measure("output-focused",output.win,true);
    studio.send(Task::CloseLive);
    wait(nullptr,[](const Status& s){return !s.live;});
    studio.send(Task::Live);
    wait(output.win,[](const Status& s){return s.live && s.firstFrame;});
    measure("reopened",output.win,true);
    config.nativeMultiplier=1;
    studio.update(config,port);
    measure("native-off",output.win,false);
    config.nativeMultiplier=2;
    config.scale=2.f/3;
    config.autoScale=true;
    studio.update(config,port);
    measure("native-on",output.win,true);
    if (resize) {
        port.paused=true;
        studio.update(config,port);
        wait(output.win,[](const Status& s){return s.paused;});
        RECT outer{},client{};
        require(GetWindowRect(source.win,&outer) && GetClientRect(source.win,&client),"Missing source geometry");
        constexpr UINT flags=SWP_NOACTIVATE|SWP_NOZORDER;
        require(SetWindowPos(source.win,nullptr,work.left,work.top,1920+outer.right-outer.left-client.right,
                             1080+outer.bottom-outer.top-client.bottom,flags),"Cannot resize Orbit");
        require(GetClientRect(source.win,&client) && client.right==1920 && client.bottom==1080,
                "Unexpected 1080p geometry");
        MapWindowPoints(source.win,nullptr,reinterpret_cast<POINT*>(&client),2);
        require(SetWindowPos(output.win,nullptr,work.left,work.top,1920,1080,flags),"Cannot resize output");
        config.autoScale=false;
        config.scale=1.f;
        ++port.generation;
        port.rect=client;
        port.paused=false;
        studio.update(config,port);
        wait(output.win,[](const Status& s){return s.firstFrame && s.width==1920 && s.height==1080;});
        measure("resized",output.win,true);
    }
    // Hand the foreground back once. Never try to steal it from the source.
    focus(source.win);
    measure("source-focused",source.win,false);
    studio.send(Task::CloseLive);
    wait(nullptr,[](const Status& s){return !s.live;});
    std::cout<<"Live stopped\n";
    return 0;
} catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
