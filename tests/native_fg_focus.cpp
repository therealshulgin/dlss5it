// Manual two-process experiment. No libraries are installed in the game.
// The Streamline control and the NGX texture path have separate counters.
#include "native_fg_metrics.hpp"
#include "correction_metrics.hpp"
#include "native_fg.hpp"
#include <chrono>
#include <iostream>

namespace {
using namespace lens;
using namespace lens::focus_probe;
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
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
    ~Output() { if (win && IsWindow(win)) DestroyWindow(win); }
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

// A borrowed window is never opened as a process or sent test messages.
struct External {
    DWORD pid{};
    HWND win{};
    bool gameFocus=false;
    bool valid() const {
        DWORD actual{};
        return win && GetWindowThreadProcessId(win,&actual) && actual==pid &&
               pid!=GetCurrentProcessId() && GetAncestor(win,GA_ROOT)==win;
    }
};

struct Policy {
    bool adaptive=false,parallel=false,expectOne=false,twoThirds=false;
    int budgetMs=0,passes=1;
    bool corrections=false,dxgi=false,monitor=false,cadence=false,calibrate=false,motionPriority=false;
    bool fsr=false,autoHud=false,hudProbe=false,stabilize=false,sr=false,sample30=false;
    int seconds=0;
    fs::path csv;
};

// Studio may publish progress in the middle of a multi-pass image. Exclude its
// unfinished calls at both interval boundaries when reporting rendered FPS.
uint64_t completedCalls(const Status& s) {
    require(s.passesDone>=0 && uint64_t(s.passesDone)<=s.inferences,"Invalid pass progress");
    return s.inferences-uint64_t(s.passesDone);
}

void run(const fs::path& exe,bool stream,bool control,unsigned first,unsigned last,
         External external,bool halfScale,bool textures,bool moving,Policy policy) {
    const auto root=NativeFg::directory();
    const auto model=root/L"local/model/nvngx_dlssnr.dll";
    require(fs::is_regular_file(model),"Missing private model");
    const bool attached=external.win!=nullptr;
    require(!attached || (external.valid() && (stream || policy.corrections)),"Expected a valid external game window");
    const auto monitor=attached ? MonitorFromWindow(external.win,MONITOR_DEFAULTTONULL)
                                : MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW info{};
    info.cbSize=sizeof(info);
    DEVMODEW mode{};
    mode.dmSize=sizeof(mode);
    require(monitor && GetMonitorInfoW(monitor,&info) &&
        EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode),"No active primary display");
    const auto& r=info.rcMonitor;
    if (policy.sample30) require(mode.dmDisplayFrequency==60,"Controlled sampling requires 60 Hz");
    const auto width=unsigned(r.right-r.left),height=unsigned(r.bottom-r.top);
    POINT center{(r.right+r.left)/2,(r.bottom+r.top)/2};
    std::cout<<"pid="<<GetCurrentProcessId()<<" game="<<(attached?"external":"GateRun12.exe")
             <<" fullscreen="<<width<<'x'<<height
             <<" hz="<<mode.dmDisplayFrequency<<" capture="<<(stream?"window":"monitor")
             <<" keep_submitting="<<!control<<" path="<<(policy.fsr?"fsr":first==1?"off":textures?"ngx_textures":"streamline")
             <<" auto_hud="<<policy.autoHud<<" probe="<<policy.hudProbe<<" stabilize="<<policy.stabilize<<" sr="<<policy.sr
             <<" passes="<<policy.passes<<" adaptive="<<policy.adaptive<<" parallel="<<policy.parallel<<" budget_ms="<<policy.budgetMs
             <<" counts="<<(textures?"accepted_dxgi":"runtime_reported")<<'\n';
    Game child;
    if (!attached) child.open(exe,r);
    const auto source=attached?external.win:child.win;
    auto validSource=[&]{ return attached ? external.valid() : child.owns(source); };
    require(validSource() && covers(source,r),"Expected a visible borderless full-screen game");
    // A real game cannot grant foreground permission like our test source.
    // Ask for activation on an ordinary window before showing the overlay.
    Output prompt;
    if (attached && !external.gameFocus) {
        prompt.win=CreateWindowExW(WS_EX_APPWINDOW|WS_EX_TOPMOST,L"STATIC",
            L"DLSS5IT / Activate this window to start the output test",
            WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_VISIBLE|SS_CENTER|SS_CENTERIMAGE,
            center.x-485,center.y-115,970,230,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        require(prompt.win,"Cannot create focus prompt");
        const bool shortcut=RegisterHotKey(prompt.win,1,MOD_CONTROL|MOD_SHIFT|MOD_NOREPEAT,VK_F8)!=FALSE;
        if (shortcut) SetWindowTextW(prompt.win,L"DLSS5IT / Click here or press Ctrl+Shift+F8 to start");
        std::cout<<"waiting_focus=prompt shortcut="<<shortcut<<'\n';
        SetForegroundWindow(prompt.win);
        const auto until=GetTickCount64()+120000;
        while (GetForegroundWindow()!=prompt.win) {
            require(IsWindow(prompt.win) && validSource(),"Focus prompt or game closed");
            require(GetTickCount64()<until,"Activate the focus prompt before measuring");
            MSG msg{};
            if (!PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
                MsgWaitForMultipleObjectsEx(0,nullptr,50,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
                continue;
            }
            if (msg.hwnd==prompt.win && msg.message==WM_HOTKEY && msg.wParam==1 && inputOwner(source))
                SetForegroundWindow(prompt.win);
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (shortcut) UnregisterHotKey(prompt.win,1);
    }
    Output out;
    out.open(r,stream);
    auto focus=[&](HWND destination) {
        if (attached) {
            require(validSource(),"Game closed");
            if (destination==out.win && !inputOwner(out.win)) SetForegroundWindow(out.win);
            std::cout<<"waiting_focus="<<(destination==out.win?"output":"game")<<'\n';
            const auto until=GetTickCount64()+45000;
            while (!inputOwner(destination)) {
                require(validSource(),"Game closed while waiting for focus");
                deadline(until,"Requested focus unavailable");
            }
            return;
        }
        if (destination==out.win && inputOwner(child.win)) {
            DWORD_PTR allowed{};
            require(SendMessageTimeoutW(child.win,WM_APP+126,0,0,SMTO_ABORTIFHUNG,1500,&allowed) && allowed,
                    "Gate Run could not return foreground permission");
        }
        if (!inputOwner(destination)) SetForegroundWindow(destination);
        const auto until=GetTickCount64()+2500;
        while (!inputOwner(destination)) deadline(until,"Windows did not grant keyboard focus");
    };
    const auto initial=external.gameFocus?source:out.win;
    focus(initial);
    if (prompt.win) ShowWindow(prompt.win,SW_HIDE);
    Viewport port{};
    port.window=out.win;
    port.rect=r;
    port.display=monitor;
    port.full=true;
    port.streaming=stream;
    port.target=stream?source:nullptr;
    port.preferDirect=false;
    port.generation=1;
    port.testFocusPeer=control?nullptr:source;
    port.testAutoHud=port.testHudCrop=policy.hudProbe;
    port.testSample30=policy.sample30;
    port.testPresentation=policy.corrections && first==1;
    port.testFgPixels=moving || (policy.corrections && (first>1 || policy.fsr));
    Settings config{};
    config.effect=true;
    config.scale=halfScale?.5f:policy.twoThirds?2.f/3:1.f;
    config.livePasses=policy.passes;
    config.decoupled=policy.corrections;
    config.preferDuplication=policy.dxgi;
    config.adaptiveCadence=policy.cadence;
    config.motionPriority=policy.motionPriority;
    config.autoCalibrate=policy.calibrate;
    config.mfg=1;
    config.fsr=policy.fsr;
    config.autoHud=policy.autoHud;
    config.stabilize=policy.stabilize;
    config.superResolution=policy.sr;
    config.nativeMultiplier=first;
    config.nativeAdaptive=policy.adaptive;
    config.nativeParallel=policy.parallel;
    config.generationBudgetMs=policy.budgetMs;
    Session session{Studio(root,model,textures?Studio::FgPath::textures:Studio::FgPath::streamline)};
    auto& studio=session.studio;
    studio.update(config,port);
    studio.send(Task::Live);

    std::vector<FrameSample> correctionRows;
    auto wait=[&](HWND foreground,uint64_t count,Clock::time_point end={}) {
        const auto until=GetTickCount64()+35000+1000*policy.seconds;
        for (;;) {
            deadline(until,"Live stopped advancing");
            require(validSource() && IsWindow(out.win) && !studio.done(),"Window or worker closed");
            require(inputOwner(foreground),"Unexpected focus change");
            auto s=studio.state();
            if (!s.error.empty()) throw std::runtime_error(s.error);
            if (first>1 && !s.nativeError.empty()) throw std::runtime_error(s.nativeError);
            if (policy.corrections) {
                const auto queue=studio.takeMeasurements();
                correctionRows.insert(correctionRows.end(),queue.begin(),queue.end());
            }
            if (end!=Clock::time_point{}) {
                if (Clock::now()<end) continue;
                require(s.distinct>=count,"No fresh frames in motion interval");
            }
            if (!s.firstFrame || s.distinct<count) continue;
            require(s.live && s.livePasses==policy.passes && (first==1 || s.nativeTextures==textures) &&
                    (textures || !s.generated) && !s.directGpu &&
                    s.presentedWidth==width && s.presentedHeight==height,"Unexpected Live pipeline");
            require(covers(source,r) && covers(out.win,r) &&
                    (GetWindowLongPtrW(out.win,GWL_EXSTYLE)&WS_EX_TOPMOST),"Overlay no longer covers the game");
            require(GetAncestor(WindowFromPoint(center),GA_ROOT)==source,"Game not accessible at center");
            return s;
        }
    };
    const auto ready=wait(initial,5);
    std::cout<<Gpu::adapterInfo()<<'\n'<<"sm86_backend="<<ready.nativeCommunity
             <<" max="<<ready.nativeMax<<" runtime_extra_max="<<ready.nativeReportedExtraLimit
             <<" dynamic="<<ready.nativeDynamic<<" size="<<ready.width<<'x'<<ready.height<<'\n';
    if (first>1) require((textures || ready.nativeCommunity) && ready.nativeMax>=last,"Requested backend or factors unavailable");
    if (policy.fsr) require(ready.fsrAvailable && ready.fsrError.empty(),"FSR runtime unavailable");
    if (policy.corrections) {
        std::ofstream csv;
        if (!policy.csv.empty()) {
            require(!fs::exists(policy.csv),"Use a new CSV filename");
            csv.open(policy.csv);
            require(bool(csv),"Cannot open correction CSV");
        }
        std::cout<<"corrections=1 requested="<<(policy.dxgi?"dxgi":stream?"window":"monitor")
                 <<" active="<<(ready.desktopDuplication?"dxgi":"windows")
                 <<" cadence="<<policy.cadence<<" calibrate="<<policy.calibrate
                 <<" motion_priority="<<policy.motionPriority<<" factor="<<(policy.fsr?2:first)
                 <<" test_sample_30="<<policy.sample30<<'\n';
        require(ready.desktopDuplication==policy.dxgi,"Requested capture path not active");
        const auto limit=Clock::now()+30s;
        auto warmed=wait(source,ready.distinct+12,Clock::now()+2s);
        while (warmed.calibrating || !warmed.inferences) {
            require(Clock::now()<limit,"No neural calibration or model results");
            warmed=wait(source,warmed.distinct+1);
        }
        require(warmed.decoupled && (warmed.calibratedFps>0)==policy.calibrate,
                "Unexpected adaptive configuration");
        std::cout<<"target_fps="<<warmed.calibratedFps<<" stride="<<warmed.neuralStride
                 <<" motion=BASELINE seconds=5 keep_camera_still=1\n";
        const auto begin=Clock::now();
        const int seconds=policy.seconds?policy.seconds:25;
        const auto end=begin+std::chrono::seconds(5+seconds);
        const auto baseline=wait(source,warmed.distinct+1,begin+5s);
        std::cout<<"motion=START seconds="<<seconds<<" move_camera_and_player=1\n";
        const auto moved=wait(source,baseline.distinct+1,end);
        std::cout<<"motion=END\n";
        // Use the completion clock, including for groups recorded by the
        // output worker one iteration later. Keep polling through the boundary.
        const auto ms=[](Clock::time_point t) {
            return std::chrono::duration<double,std::milli>(t.time_since_epoch()).count();
        };
        auto tail=moved;
        while (correctionRows.empty() || correctionRows.back().completedMs<ms(end)) {
            require(Clock::now()<end+3s,"Missing last completed sample");
            tail=wait(source,tail.distinct+1);
        }
        if (csv.is_open()) {
            correctionCsv(csv,correctionRows,ms(begin),ms(end),policy.motionPriority);
            csv.close();
            require(bool(csv),"Cannot save correction CSV");
        }
        uint64_t previous=0;
        for (const auto& f:correctionRows) {
            if (f.completedMs<ms(begin) || f.completedMs>=ms(end)) continue;
            require(f.desktopDuplication==policy.dxgi && f.passes==policy.passes,
                    "Capture path or pass count changed");
            require(policy.motionPriority || !f.evaluations || f.evaluations==f.passes,
                    "Reduced model chain without motion priority");
            require(!previous || f.frame==previous+1,"Missing or unordered samples");
            previous=f.frame;
            require(!f.interrupted,"Interrupted real frame in correction measurement");
            require(f.generated>=0 && unsigned(f.generated)<(policy.fsr?2:first),"Unrequested intermediate count");
            if (policy.fsr) require(f.fsrRequested && (!f.generated || f.fsrEvaluated),"Unexpected FSR path");
            else if (f.generated) require(f.nativeFactor==first && f.nativeOnWorker==policy.parallel,
                                     "Unexpected generator or executor");
        }
        const CorrectionMetrics idle(correctionRows,ms(begin),ms(begin+5s));
        const CorrectionMetrics motion(correctionRows,ms(begin+5s),ms(end));
        const auto idle95=percentile(idle.change,95);
        const bool signal=idle.observed>=30 && motion.observed>=30 && percentile(motion.change,95)>idle95;
        std::cout<<"corrections_phase=idle seconds=5";
        idle.print(5.);
        std::cout<<'\n';
        for (int i=0;i<seconds;i+=5) {
            const auto dt=std::min(seconds-i,5);
            const auto a=begin+std::chrono::seconds(5+i);
            const CorrectionMetrics chunk(correctionRows,ms(a),ms(a+std::chrono::seconds(dt)));
            std::cout<<"motion_slice="<<2+i/5<<" seconds="<<dt;
            chunk.print(dt);
            std::cout<<'\n';
        }
        std::cout<<"corrections_phase=motion seconds="<<seconds<<" motion_ok="<<signal;
        motion.print(seconds);
        std::cout<<'\n';
        require(signal,"Motion p95 did not exceed the idle baseline or insufficient scores");
        require(!motion.age.empty() && motion.chains && !motion.aborted && motion.real==motion.fresh,
                "Missing corrections or rejected real presentations");
        if (first>1) require(motion.extras && motion.different && !moved.nativeInvalid,
                             "No confirmed distinct NVIDIA intermediates during motion");
        if (policy.fsr) {
            require(moved.fsrError.empty(),"FSR runtime error during motion");
            require(motion.extras && motion.different && motion.extras==motion.pixelChecks,
                    "No confirmed distinct FSR intermediates during motion or incomplete pixel checks");
        }
        std::cout<<"result=CORRECTIONS\n";
        return;
    }
    // The producer can already be rendering the next capture when the
    // presentation worker publishes its counters. Use the same boundaries
    // for the counters and the samples, including any 1x policy decisions.
    const auto boundary=[&](const Status& s) {
        return policy.parallel ? s.nativeCompletedFrame : s.frames;
    };
    bool valid=true;
    for (unsigned factor=first;factor<=last;++factor) {
        const bool measurePairs=textures && policy.parallel && !policy.adaptive && factor==2;
        config.nativeMultiplier=factor;
        studio.update(config,port);
        for (int step=0;step<(attached?1:3);++step) {
            const bool peer=attached?external.gameFocus:step==1;
            const auto owner=peer?source:out.win;
            require(validSource() && (inputOwner(source)||inputOwner(out.win)),"Focus left the trial");
            if (!attached) focus(owner);
            const auto before=wait(owner,studio.state().distinct+12);
            const auto t=Clock::now();
            std::vector<FrameSample> samples;
            auto drain=[&] {
                // A new sample can arrive between state() and takeMeasurements().
                // Keep it for the next slice, filtering by frame number below.
                const auto queue=studio.takeMeasurements();
                samples.insert(samples.end(),queue.begin(),queue.end());
            };
            auto after=before;
            double seconds=0;
            MotionEvidence motion;
            if (moving) {
                std::cout<<"motion=BASELINE seconds=5 keep_camera_still=1\n";
                for (int slice=1;slice<=6;++slice) {
                    const auto previous=after;
                    const auto start=seconds;
                    after=wait(owner,previous.distinct+1,t+std::chrono::seconds(slice*5));
                    seconds=std::chrono::duration<double>(Clock::now()-t).count();
                    drain();
                    const Metrics m(samples,boundary(previous),boundary(after),factor,policy.passes,
                                    measurePairs,mode.dmDisplayFrequency);
                    const auto calls=completedCalls(after)-completedCalls(previous);
                    const auto above=motion.add(m,slice==1);
                    std::cout<<"motion_slice="<<slice<<" elapsed_s="<<seconds
                             <<" distinct="<<after.distinct-previous.distinct
                             <<" sent_game="<<after.nativePeerFrames-previous.nativePeerFrames
                             <<" exact="<<after.nativeExact-previous.nativeExact
                             <<" accepted_dxgi="<<after.nativePresented-previous.nativePresented
                             <<" dxgi_per_second="<<(after.nativePresented-previous.nativePresented)/(seconds-start)
                             <<" passes="<<policy.passes<<" nr_fps="<<calls/double(policy.passes)/(seconds-start)
                             <<" nr_calls_per_second="<<calls/(seconds-start)
                             <<" cuts="<<after.cuts-previous.cuts;
                    m.print();
                    std::cout<<" above_idle_p95="<<above<<'\n';
                    if (slice==1) std::cout<<"motion=START seconds=25 move_camera_and_player=1\n";
                }
                std::cout<<"motion=END\n";
            } else {
                after=wait(owner,before.distinct+45);
                seconds=std::chrono::duration<double>(Clock::now()-t).count();
                drain();
            }
            const auto submitted=after.nativeFrames-before.nativeFrames;
            const auto reported=after.nativePresented-before.nativePresented;
            const auto exact=after.nativeExact-before.nativeExact;
            const auto invalid=after.nativeInvalid-before.nativeInvalid;
            const auto gameFrames=after.nativePeerFrames-before.nativePeerFrames;
            const auto frames=after.distinct-before.distinct;
            const auto nr=completedCalls(after)-completedCalls(before);
            const auto changes=after.nativeStarts-before.nativeStarts;
            const Metrics m(samples,boundary(before),boundary(after),factor,policy.passes,
                            measurePairs,mode.dmDisplayFrequency);
            const bool steady=nr>=frames*unsigned(policy.passes) && nr%unsigned(policy.passes)==0 &&
                              !after.presentRejected && !invalid && !changes &&
                              after.cuts==before.cuts;
            const bool sampling=steady && gameFrames==(peer?submitted:0) && after.nativeActive==factor &&
                                submitted>=frames-frames/10 && submitted<=frames+unsigned(policy.parallel);
            // Cross-check per-frame work against accepted DXGI submissions.
            // Never count a silent fallback or a repeated source as native MFG.
            const bool aligned=policy.parallel ?
                (submitted+1>=frames && boundary(after)-boundary(before)==submitted) : submitted==frames;
            // Check the actual executor even for a deliberate 1x budget fallback.
            const bool executor=!textures || (policy.parallel ?
                (m.groups==submitted && m.workerGroups==submitted) : m.workerGroups==0);
            const bool matched=aligned && executor && m.timings.size()==submitted && m.extras==after.generated-before.generated &&
                               reported==submitted+m.extras && (!moving || m.scene.size()==submitted);
            const bool active=before.nativeAdaptive==policy.adaptive && after.nativeAdaptive==policy.adaptive &&
                              before.nativeParallel==policy.parallel && after.nativeParallel==policy.parallel;
            // At fixed 2x a late capture can intentionally start after the previous
            // group has finished. Only a measured wait can replace overlap evidence.
            const bool concurrent=!policy.parallel || !m.overlaps.empty() || (measurePairs && m.lateCaptures>0);
            const bool fixed=fg::confirmed(submitted,reported,exact,invalid,factor) &&
                             (!measurePairs || m.x2First.size()==submitted) &&
                             (!textures || (active && concurrent && matched && exact==submitted && m.exact==submitted));
            // In adaptive mode 1x is a valid outcome for an individual pair.
            // A whole run at 1x cannot demonstrate interpolation. A budget
            // cutoff can also leave a group without a full set of scanlines.
            if (policy.adaptive && textures)
                require(!m.fastInterpolated && !m.textureInterpolated,"Unsafe pair interpolated during rapid movement");
            const bool adaptive=active && concurrent && matched && submitted>=30 && m.groups==submitted && m.extras>0;
            const bool generatedCounts=sampling && (policy.adaptive ? adaptive : fixed);
            const bool one=sampling && reported==submitted && (policy.adaptive || exact==0);
            const bool paused=steady && peer && control && !submitted && !reported && after.nativeActive==1;
            const auto result=verdict(generatedCounts,one,paused,policy.adaptive,moving?&motion:nullptr);
            std::cout<<"factor="<<factor<<" focus="<<(peer?"game":step?"restored":"output")
                     <<" passes="<<policy.passes<<" adaptive="<<policy.adaptive<<" parallel="<<policy.parallel<<" budget_ms="<<policy.budgetMs
                     <<" distinct="<<frames<<" nr="<<nr<<" sent="<<submitted<<" sent_game="<<gameFrames
                     <<" reported="<<reported<<" exact="<<exact<<" invalid="<<invalid
                     <<" starts="<<after.nativeStarts<<" restarts="<<changes<<" seconds="<<seconds
                     <<" nr_fps="<<nr/double(policy.passes)/seconds<<" nr_calls_per_second="<<nr/seconds
                     <<" reported_per_second="<<reported/seconds
                     <<" dropped="<<after.dropped-before.dropped<<" cuts="<<after.cuts-before.cuts;
            if (textures) std::cout<<" policy_active="<<active<<" counters_matched="<<matched;
            m.print();
            if (moving) {
                std::cout<<" generated_counts_ok="<<generatedCounts;
                motion.print(policy.adaptive);
            }
            std::cout<<" result="<<result.name()<<'\n';
            // A tight-budget test must deliberately choose real frames only.
            // No overlap is required when the generator has no work.
            if (policy.expectOne)
                valid&=result.one && active && matched && submitted>=30 && m.planned[1]==submitted;
            else valid&=peer && !textures ? (control?result.paused:(result.one||result.generated)) : result.generated;
        }
    }
    require(valid,"At least one phase was inconclusive");
}
}

int wmain(int argc,wchar_t** argv) try {
    auto usage=[] {
        std::cerr<<"native-fg-focus <absolute-GateRun12.exe> [--window] [--control|--textures] [--2x|--6x]\n"
                 <<"native-fg-focus --external <pid> <hwnd> game|output [--control|--textures] [--2x|--6x] [--half-scale]\n"
                 <<"native-fg-focus --external <pid> <hwnd> game --textures --2x|--6x --moving [--half-scale|--two-thirds]\n"
                 <<"native-fg-focus --external <pid> <hwnd> game --corrections [--dxgi|--monitor] [--cadence [--motion-priority]] [--calibrate]\n"
                 <<"  [--seconds 5..60] [--csv new.csv] [--half-scale|--two-thirds] [--passes 1..10] [--2x [--parallel]|--fsr-2x]\n"
                 <<"  [--auto-hud [--hud-probe]] [--stabilize] [--dlss-sr] [--sample-30 (DXGI 60 Hz)]\n"
                 <<"All modes support [--passes 1..6] (default 1).\n"
                 <<"Additional --textures options: [--adaptive [--budget-ms 8..100 [--expect-1x]]] [--parallel]\n";
        return 2;
    };
    if (argc<2) return usage();
    bool stream=false,control=false,two=false,six=false,halfScale=false,textures=false,moving=false;
    Policy policy;
    bool passesSet=false,window=false;
    External external;
    int start=2;
    if (std::wstring_view(argv[1])==L"--external") {
        if (argc<5) return usage();
        auto number=[](std::wstring_view digits) {
            require(!digits.empty() && digits.find_first_not_of(L"0123456789")==digits.npos,
                    "Expected a decimal identifier");
            return std::stoull(std::wstring(digits));
        };
        const auto pid=number(argv[2]), hwnd=number(argv[3]);
        const std::wstring_view owner=argv[4];
        if (!pid || pid>MAXDWORD || !hwnd || (owner!=L"game" && owner!=L"output")) return 2;
        external={DWORD(pid),reinterpret_cast<HWND>(hwnd),owner==L"game"};
        stream=true;
        start=5;
    }
    for (int i=start;i<argc;++i) {
        const std::wstring_view arg=argv[i];
        if (arg==L"--window") window=stream=true;
        else if (arg==L"--corrections") policy.corrections=true;
        else if (arg==L"--fsr-2x") policy.fsr=true;
        else if (arg==L"--auto-hud") policy.autoHud=true;
        else if (arg==L"--hud-probe") policy.hudProbe=true;
        else if (arg==L"--stabilize") policy.stabilize=true;
        else if (arg==L"--dlss-sr") policy.sr=true;
        else if (arg==L"--sample-30") policy.sample30=true;
        else if (arg==L"--cadence") policy.cadence=true;
        else if (arg==L"--motion-priority") policy.motionPriority=true;
        else if (arg==L"--calibrate") policy.calibrate=true;
        else if (arg==L"--dxgi") policy.dxgi=true;
        else if (arg==L"--monitor") policy.monitor=true;
        else if (arg==L"--csv") {
            if (++i==argc || !policy.csv.empty()) return usage();
            policy.csv=argv[i];
            if (policy.csv.extension()!=L".csv") return usage();
        }
        else if (arg==L"--seconds") {
            if (++i==argc || policy.seconds) return usage();
            const std::wstring_view value=argv[i];
            if (value.empty() || value.size()>2 || value.find_first_not_of(L"0123456789")!=value.npos)
                return usage();
            policy.seconds=std::stoi(std::wstring(value));
            if (policy.seconds<5 || policy.seconds>60) return usage();
        }
        else if (arg==L"--half-scale") halfScale=true;
        else if (arg==L"--control") control=true;
        else if (arg==L"--textures") textures=true;
        else if (arg==L"--adaptive") policy.adaptive=true;
        else if (arg==L"--parallel") policy.parallel=true;
        else if (arg==L"--expect-1x") policy.expectOne=true;
        else if (arg==L"--passes") {
            if (++i==argc || passesSet) return usage();
            const std::wstring_view value=argv[i];
            if (value==L"10") policy.passes=10;
            else if (value.size()==1 && value[0]>=L'1' && value[0]<=L'9') policy.passes=value[0]-L'0';
            else return usage();
            passesSet=true;
        }
        else if (arg==L"--budget-ms") {
            if (++i==argc || policy.budgetMs) return usage();
            const std::wstring_view value=argv[i];
            if (value.empty() || value.size()>3 || value.find_first_not_of(L"0123456789")!=value.npos)
                return usage();
            policy.budgetMs=std::stoi(std::wstring(value));
            if (policy.budgetMs<8 || policy.budgetMs>100) return usage();
        } else if (arg==L"--moving") moving=true;
        else if (arg==L"--two-thirds") policy.twoThirds=true;
        else if (arg==L"--2x") two=true;
        else if (arg==L"--6x") six=true;
        else return usage();
    }
    if (policy.motionPriority && !(policy.corrections && policy.cadence)) return usage();
    if (policy.sample30 && (!policy.corrections || !policy.dxgi)) return usage();
    if ((policy.hudProbe && !policy.autoHud) || (policy.fsr && two) ||
        (!policy.corrections && (policy.sr || policy.fsr || policy.autoHud || policy.stabilize))) return usage();
    if (policy.corrections) {
        if (!external.gameFocus || control || six || policy.adaptive || policy.expectOne ||
            (policy.parallel && !two) || (policy.monitor && policy.dxgi) ||
            (window && (policy.monitor || policy.dxgi))) return usage();
        textures=true;
        stream=!policy.monitor && !policy.dxgi;
    } else if (policy.dxgi || policy.monitor || policy.cadence || policy.calibrate ||
               policy.seconds || !policy.csv.empty() || policy.passes>6) return usage();
    if ((two && six) || (control && textures) ||
        (!textures && (policy.adaptive || policy.parallel)) || (policy.budgetMs && !policy.adaptive) ||
        (policy.expectOne && !policy.budgetMs) || (policy.twoThirds && halfScale) ||
        (moving && !policy.corrections && (!external.gameFocus || !textures || !(two || six)))) return usage();
    std::cout<<std::unitbuf;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const bool off=policy.corrections && !two;
    run(argv[1],stream,control,off?1:six?6:2,off?1:two?2:6,external,halfScale,textures,moving,policy);
    return 0;
} catch (const std::exception& e) {std::cerr<<"FAILED: "<<e.what()<<'\n';return 1;}
