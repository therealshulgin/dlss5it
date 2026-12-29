// Opt-in hardware check. The only capture target is the test process we start.
#include "studio.hpp"
#include "gpu_feed.hpp"
#include "native_fg.hpp"
#include <chrono>
#include <fstream>
#include <format>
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
    RECT start(const fs::path& exe,const RECT& work,bool portable) {
        require(exe.is_absolute() && exe.filename()==L"DLSS5IT-Source.exe","Expected absolute DLSS5IT-Source.exe path");
        auto cmd=L"\""+exe.wstring()+L"\"";
        if (portable) cmd+=L" --orbit-30";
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
        if (!portable) {
            DWORD_PTR reply{};
            require(SendMessageTimeoutW(win,WM_APP+136,1,30,SMTO_ABORTIFHUNG,2000,&reply) &&
                    (reply==3011 || reply==3012),"Orbit needs a BUILD_TESTING=ON producer");
        }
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
struct Sweep {
    std::ostream& log;
    unsigned best[2]{},patternBest=0;
    unsigned cap=1;
    bool complete=true,testingNative=false;

    // Both runs use the same release Studio worker, with the local interpolator
    // disabled. Close the first swap chain and reset all counters between inputs.
    void series(Studio& studio,Settings config,Viewport port,auto& wait) {
        for (unsigned index=0;index<2;++index) {
            const bool direct=index==0;
            const auto label=direct?"shared-gpu":"windows";
            log<<"\n[Live "<<label<<"]\n";
            if (!direct) {
                port.preferDirect=false;
                ++port.generation;
                studio.update(config,port);
                studio.send(Task::Live);
            }
            const auto initial=wait(port.window,[](const Status& s){return s.live && s.firstFrame;});
            if (direct) log<<Gpu::adapterInfo()<<'\n';
            cap=initial.nativeMax;
            log<<"max="<<cap<<" runtime_extra_max="<<initial.nativeReportedExtraLimit
               <<" dynamic="<<initial.nativeDynamic<<" sm86_backend="<<initial.nativeCommunity
               <<" min="<<initial.nativeMinSize<<" local_interpolation=off passes=1\n";
            if (!initial.nativeError.empty()) log<<"dlssg_error="<<initial.nativeError<<'\n';
            const auto both=initial.distinct+30;
            const auto settled=wait(port.window,[&](const Status& s){
                return s.directGpu==direct || s.distinct>=both;
            });
            if (settled.directGpu!=direct) {
                log<<"verdict=UNAVAILABLE reason=capture_fallback\n";
                complete=false;
            } else {
                for (unsigned factor=1;factor<=6;++factor) {
                    if (factor>cap) {
                        log<<"requested="<<factor<<" verdict=SKIPPED reason="
                           <<(initial.nativeReportedExtraLimit<factor-1?"runtime_limit":"sm86_limit")<<'\n';
                        continue;
                    }
                    log<<"testing="<<factor<<'\n';
                    std::cout<<"Live "<<label<<" "<<factor<<"x\n";
                    auto phase=config;
                    phase.nativeMultiplier=factor;
                    testingNative=factor>1;
                    studio.update(phase,port);
                    const auto warm=studio.state().distinct+15;
                    const auto start=wait(port.window,[&](const Status& s) {
                        require(s.live && s.directGpu==direct,"Capture changed while warming up");
                        return s.distinct>=warm;
                    });
                    const auto t=std::chrono::steady_clock::now();
                    const auto end=wait(port.window,[&](const Status& s) {
                        require(s.live && s.directGpu==direct && s.firstFrame,"Capture changed during Live");
                        return s.distinct>=start.distinct+(factor==1?30:60);
                    });
                    const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-t).count();
                    const auto frames=end.distinct-start.distinct;
                    const auto nr=end.inferences-start.inferences;
                    const auto inputs=end.nativeFrames-start.nativeFrames;
                    const auto presented=end.nativePresented-start.nativePresented;
                    const auto exact=end.nativeExact-start.nativeExact;
                    const auto invalid=end.nativeInvalid-start.nativeInvalid;
                    const bool running=nr>=frames && !end.presentRejected && end.width==960 && end.height==540;
                    const bool ok=running && (factor==1 ? (!inputs && !presented && !invalid) :
                        (inputs>=frames-frames/10 && inputs<=frames && end.nativeActive==factor &&
                         fg::confirmed(inputs,presented,exact,invalid,factor)));
                    log<<"requested="<<factor<<" capture="<<label<<" size="<<end.width<<'x'<<end.height
                       <<" distinct="<<frames<<" nr="<<nr<<" local_generated="<<end.generated
                       <<" source="<<inputs<<" reported="<<presented<<" exact_samples="<<exact
                       <<" errors="<<invalid<<" seconds="<<seconds<<" input_fps="<<frames/seconds
                       <<" nr_fps="<<nr/seconds<<" reported_per_second="<<presented/seconds
                       <<" ratio="<<(inputs?double(presented)/inputs:0.)
                       <<" verdict="<<(!ok?"INCONCLUSIVE":factor==1?"NR_ONLY":"CONFIRMED")<<'\n';
                    if (ok && factor>1) best[index]=factor;
                    if (!ok) complete=false;
                }
            }
            log<<"best_confirmed="<<best[index]<<'\n';
            studio.send(Task::CloseLive);
            wait(port.window,[](const Status& s){return !s.live;});
        }
    }
};

void runLive(const fs::path& root,const fs::path& producer,bool windows,bool resize,Sweep* sweep) {
    RECT work{};
    require(SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0),"Missing work area");
    Source source;
    Viewport port{};
    port.rect=source.start(producer,work,sweep!=nullptr);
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
    Live live{Studio(root,root/"local/model/nvngx_dlssnr.dll",Studio::FgPath::streamline)};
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
            if (!s.nativeError.empty() && (!sweep || sweep->testingNative))
                throw std::runtime_error(s.nativeError);
            require(source.owns(source.win) && IsWindow(output.win),"Test window closed");
            require(!foreground || GetForegroundWindow()==foreground,"Foreground changed during test");
            require(!s.firstFrame || (s.livePasses==1 && !s.generated),"Lost NR or native-only generation");
            if (ready(s)) return s;
            require(GetTickCount64()<deadline && !studio.done(),"Live phase stalled");
        }
    };
    if (sweep) {
        sweep->series(studio,config,port,wait);
        return;
    }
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
}

bool runPattern(const fs::path& root,std::ostream& report,unsigned& best) {
    // Keep the synthetic D3D12 test in a separate process. Streamline and the
    // community runtime must be completely shut down before starting Studio.
    const auto exe=root/"native-fg-tests.exe";
    const auto path=root/"diagnostic-mire-6x.txt";
    std::ofstream clear(path,std::ios::binary);
    require(bool(clear),"Impossible de créer diagnostic-mire-6x.txt");
    clear.close();
    auto cmd=L"\""+exe.wstring()+L"\" --suite-report";
    STARTUPINFOW si{};
    si.cb=sizeof(si);
    PROCESS_INFORMATION process{};
    require(CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,root.c_str(),&si,&process),
            "Impossible de lancer native-fg-tests.exe. Extraire le kit complet.");
    CloseHandle(process.hThread);
    const auto result=WaitForSingleObject(process.hProcess,120000);
    DWORD code=1;
    if (result==WAIT_TIMEOUT) {
        TerminateProcess(process.hProcess,1);
        WaitForSingleObject(process.hProcess,3000);
    }
    const bool exited=result==WAIT_OBJECT_0 && GetExitCodeProcess(process.hProcess,&code);
    CloseHandle(process.hProcess);
    std::ifstream input(path,std::ios::binary);
    std::string line;
    bool passed=false;
    while (std::getline(input,line)) {
        if (line.starts_with("\xEF\xBB\xBF")) line.erase(0,3);
        if (line=="RESULT=EXTRA_PRESENTS") passed=true;
        const std::string_view key="best_confirmed=";
        if (line.starts_with(key) && line.size()==key.size()+1 && line.back()>='2' && line.back()<='6')
            best=unsigned(line.back()-'0');
        report<<line<<'\n';
    }
    report<<"pattern_exit="<<code<<'\n';
    require(exited,"La mire a dépassé le temps imparti.");
    return code==0 && passed && best>=2;
}

void show(const std::string& message,const fs::path& path,bool success) {
    wchar_t text[3072]{};
    if (!MultiByteToWideChar(CP_UTF8,0,message.c_str(),-1,text,int(std::size(text))))
        wcscpy_s(text,L"Consulter la console pour plus de détails.");
    std::wstring body=text;
    if (!path.empty()) body+=L"\n\nRapport\n"+path.wstring();
    MessageBoxW(nullptr,body.c_str(),L"DLSS5IT · DLSS5 + Frame Generation",
                MB_OK | MB_SETFOREGROUND | (success?MB_ICONINFORMATION:MB_ICONWARNING));
}

int portableTest(bool interactive) {
    const auto root=NativeFg::directory();
    const auto path=root/"diagnostic-6x.txt";
    std::ofstream report(path,std::ios::binary);
    require(bool(report),"Impossible de créer diagnostic-6x.txt. Extraire le kit dans un dossier accessible en écriture.");
    report.exceptions(std::ios::badbit|std::ios::failbit);
    report<<std::unitbuf<<"\xEF\xBB\xBF" "DLSS5IT / DLSS5 + DLSS-G / R3 / D3D12\n[Pattern]\n";
    std::cout<<"DLSS5IT - Laisser les fenetres de test au premier plan.\n";
    Sweep sweep{report};
    std::string note;
    bool pattern=false;
    try {
        pattern=runPattern(root,report,sweep.patternBest);
        if (!pattern) note="La mire seule n’a pas confirmé tous les facteurs proposés.\n";
        if (!fs::is_regular_file(root/"local/model/nvngx_dlssnr.dll")) {
            report<<"\n[Live]\nverdict=SKIPPED reason=missing_model\n";
            note+="Pour tester Live, placer le modèle dans local\\model\\nvngx_dlssnr.dll.\n";
        } else {
            runLive(root,root/"DLSS5IT-Source.exe",false,false,&sweep);
            if (sweep.cap<6)
                note+=sweep.cap==1 ? "DLSS-G indisponible en Live.\n" :
                    std::format("Plafond proposé en Live pour cet essai · {}×.\n",sweep.cap);
        }
    } catch (const std::exception& e) {
        report<<"verdict=INCONCLUSIVE error="<<e.what()<<'\n';
        sweep.complete=false;
        note+=std::string("Essai interrompu. ")+e.what()+"\n";
    }
    const bool ok=pattern && sweep.complete && sweep.best[0]>=2 && sweep.best[1]>=2;
    report<<"\n[Summary]\npattern_ok="<<pattern<<" best_pattern="<<sweep.patternBest
          <<" best_shared_gpu="<<sweep.best[0]
          <<" best_windows="<<sweep.best[1]<<" live_6x_both="<<(sweep.best[0]==6 && sweep.best[1]==6)
          <<"\nSUITE_RESULT="<<(ok?"AVAILABLE_MODES_CONFIRMED":"INCOMPLETE")<<'\n';
    report.close();
    auto label=[](unsigned factor) {return factor?std::to_string(factor)+"×":std::string("non confirmé");};
    if (!sweep.complete) note+="Une ou plusieurs mesures restent à vérifier.\n";
    auto summary=std::format("Meilleur facteur confirmé par Streamline\n\nMire seule     {}\n"
                             "DLSS5 + partage GPU     {}\nDLSS5 + capture Windows     {}\n\n{}"
                             "Les compteurs de présentation ne mesurent pas la latence ni les images visibles.",
                             label(sweep.patternBest),label(sweep.best[0]),label(sweep.best[1]),note);
    std::cout<<summary<<'\n';
    if (interactive) show(summary,path,ok);
    return ok?0:1;
}
}

int wmain(int argc,wchar_t** argv) try {
    std::cout<<std::unitbuf;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (argc==1 || (argc==2 && std::wstring_view(argv[1])==L"--report-only"))
        return portableTest(argc==1);
    bool windows=false,resize=false;
    for (int i=3;i<argc;++i) {
        if (std::wstring_view(argv[i])==L"--wgc") windows=true;
        else if (std::wstring_view(argv[i])==L"--1080p") resize=true;
        else return 2;
    }
    if (argc<3) {
        std::cerr<<"native-fg-live [--report-only | <repository-root> <absolute-path-to-DLSS5IT-Source.exe> [--wgc] [--1080p]]\n";
        return 2;
    }
    runLive(fs::canonical(argv[1]),argv[2],windows,resize,nullptr);
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    if (argc==1) show(e.what(),{},false);
    return 1;
}
