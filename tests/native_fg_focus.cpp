// Manual two-process experiment. No libraries are installed in the game.
// The Streamline control and the NGX texture path have separate counters.
#include "studio.hpp"
#include "native_fg.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <vector>

namespace {
using namespace lens;
using Clock=std::chrono::steady_clock;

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

double percentile(const std::vector<double>& sorted,size_t p) {
    return sorted.empty() ? -1. : sorted[(sorted.size()*p-1)/100];
}

// Only completed real frames belong in the latency distribution. For texture
// generation, afterAcquireMs includes the earlier intermediate presentations.
struct Metrics {
    std::vector<double> timings,scene,overlaps;
    std::vector<double> oneX,interpolated,acquire,stampToPresent,capture,beforeCopy,copy,flip;
    std::vector<double> motion,renderBatch,gpu,fence;
    std::array<uint64_t,7> planned{},sent{};
    uint64_t extras=0,exact=0,pixelChecks=0,different=0,substantial=0;
    uint64_t groups=0,trimmed=0;
    uint64_t fast=0,fastInterpolated=0,fastExtras=0;
    uint64_t textureFast=0,textureInterpolated=0,batched=0;
    Metrics(const std::vector<FrameSample>& samples,uint64_t from,uint64_t to,unsigned factor,int passes) {
        uint64_t last=from;
        for (const auto& f:samples) {
            if (f.frame<=from || f.frame>to || !f.fresh || !f.presented ||
                f.evaluations!=passes || f.passes!=passes || f.interrupted || f.reused || f.loop || f.decoupled) continue;
            require(f.frame>last,"Duplicate or out-of-order presentation sample");
            last=f.frame;
            require(f.generated>=0 && unsigned(f.generated)<factor,"Invalid intermediate frame count");
            require(std::isfinite(f.afterAcquireMs) && f.afterAcquireMs>=0. && f.presentQpc>0,
                    "Missing acquisition-to-Present timing");
            timings.push_back(f.afterAcquireMs);
            // Classify by accepted intermediates. Priming and fully trimmed
            // groups both present only a real image, even at a high ceiling.
            (f.generated ? interpolated : oneX).push_back(f.afterAcquireMs);
            // Keep signed WGC stamp offsets. Sum per frame before computing
            // percentiles. GPU times and fence waits overlap the wall times.
            acquire.push_back(f.acquireMs);
            stampToPresent.push_back(f.acquireMs+f.afterAcquireMs);
            capture.push_back(f.captureMs);
            beforeCopy.push_back(f.beforeCopyMs);
            copy.push_back(f.copyMs);
            flip.push_back(f.flipMs);
            motion.push_back(f.motionMs);
            renderBatch.push_back(f.ms);
            gpu.push_back(f.gpuMs);
            fence.push_back(f.fenceMs);
            extras+=f.generated;
            exact+=(unsigned(f.generated)==factor-1);
            if (f.nativeFactor) {
                const auto actual=1+unsigned(f.generated);
                require(actual<=f.nativeFactor && f.nativeFactor<=factor,"NGX count exceeds requested ceiling");
                ++groups;
                ++planned[f.nativeFactor];
                ++sent[actual];
                trimmed+=f.nativeFactor-actual;
                require(std::isfinite(f.nativeOverlapMs) && f.nativeOverlapMs>=0.,"Invalid NGX overlap duration");
                if (f.nativeOverlapMs>0.) overlaps.push_back(f.nativeOverlapMs);
            }
            if (f.sourceChange>=0 && !f.cut) {
                scene.push_back(f.sourceChange);
                batched+=f.batchedMotion;
                if (f.sourceChange<.04f && f.sourceActivity>=.085f) {
                    ++textureFast;
                    textureInterpolated+=f.generated>0;
                }
                // Keep this threshold fixed for comparisons across revisions.
                if (f.sourceChange>=.04f) {
                    ++fast;
                    fastInterpolated+=f.generated>0;
                    fastExtras+=f.generated;
                }
            }
            if (f.generated && f.fgMinDifference>=0) {
                ++pixelChecks;
                different+=f.fgMinDifference>0;
                substantial+=f.fgMinDifference>=1.;
            }
        }
        for (auto* values:{&timings,&scene,&overlaps,&oneX,&interpolated,&acquire,&stampToPresent,
                          &capture,&beforeCopy,&copy,&flip,&motion,&renderBatch,&gpu,&fence}) {
            require(std::all_of(values->begin(),values->end(),[](double v){return std::isfinite(v);}),
                    "Non-finite measurement");
            std::sort(values->begin(),values->end());
        }
    }
    void print() const {
        std::cout<<" timed="<<timings.size()<<" after_p50="<<percentile(timings,50)
                 <<" after_p95="<<percentile(timings,95)<<" generated="<<extras
                 <<" sampled_linesets="<<pixelChecks<<" distinct_sets="<<different<<" min_diff_ge_1="<<substantial
                 <<" change_n="<<scene.size()<<" change_p50="<<percentile(scene,50)
                 <<" change_p95="<<percentile(scene,95)<<" change_max="<<percentile(scene,100);
        if (groups) {
            std::cout<<" ngx_groups="<<groups<<" trimmed="<<trimmed
                     <<" overlap_n="<<overlaps.size()<<" overlap_p50_ms="<<percentile(overlaps,50)
                     <<" overlap_p95_ms="<<percentile(overlaps,95);
            for (unsigned n=1;n<=6;++n)
                std::cout<<" plan_"<<n<<"x="<<planned[n]<<" sent_"<<n<<"x="<<sent[n];
        }
        const auto under20=std::lower_bound(timings.begin(),timings.end(),20.)-timings.begin();
        std::cout<<" fast_n="<<fast<<" fast_interpolated="<<fastInterpolated<<" fast_extras="<<fastExtras
                 <<" texture_fast_n="<<textureFast<<" texture_interpolated="<<textureInterpolated
                 <<" motion_batched="<<batched
                 <<" under20_n="<<under20<<" under20_pct="<<(timings.empty()?-1.:100.*under20/timings.size())
                 <<" one_x_n="<<oneX.size()<<" interpolated_n="<<interpolated.size();
        auto stage=[](const char* name,const std::vector<double>& sorted) {
            std::cout<<' '<<name<<"_p50_ms="<<percentile(sorted,50)
                     <<' '<<name<<"_p95_ms="<<percentile(sorted,95);
        };
        stage("after_1x",oneX);
        stage("after_interpolated",interpolated);
        stage("acquire",acquire);
        stage("stamp_to_present",stampToPresent);
        stage("capture",capture);
        stage("before_copy",beforeCopy);
        stage("copy",copy);
        stage("flip",flip);
        stage("motion_gpu",motion);
        stage("render_batch",renderBatch);
        stage("gpu",gpu);
        stage("fence",fence);
    }
};

struct Policy {
    bool adaptive=false,parallel=false,expectOne=false,twoThirds=false;
    int budgetMs=0,passes=1;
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
    require(!attached || (external.valid() && stream),"Expected a valid external game window");
    const auto monitor=attached ? MonitorFromWindow(external.win,MONITOR_DEFAULTTONULL)
                                : MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW info{};
    info.cbSize=sizeof(info);
    DEVMODEW mode{};
    mode.dmSize=sizeof(mode);
    require(monitor && GetMonitorInfoW(monitor,&info) &&
        EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode),"No active primary display");
    const auto& r=info.rcMonitor;
    const auto width=unsigned(r.right-r.left),height=unsigned(r.bottom-r.top);
    POINT center{(r.right+r.left)/2,(r.bottom+r.top)/2};
    std::cout<<"pid="<<GetCurrentProcessId()<<" game="<<(attached?"external":"GateRun12.exe")
             <<" fullscreen="<<width<<'x'<<height
             <<" hz="<<mode.dmDisplayFrequency<<" capture="<<(stream?"window":"monitor")
             <<" keep_submitting="<<!control<<" path="<<(textures?"ngx_textures":"streamline")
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
    port.testFgPixels=moving;
    Settings config{};
    config.effect=true;
    config.scale=halfScale?.5f:policy.twoThirds?2.f/3:1.f;
    config.livePasses=policy.passes;
    config.mfg=1;
    config.nativeMultiplier=first;
    config.nativeAdaptive=policy.adaptive;
    config.nativeParallel=policy.parallel;
    config.generationBudgetMs=policy.budgetMs;
    Session session{Studio(root,model,textures?Studio::FgPath::textures:Studio::FgPath::streamline)};
    auto& studio=session.studio;
    studio.update(config,port);
    studio.send(Task::Live);

    auto wait=[&](HWND foreground,uint64_t count,Clock::time_point end={}) {
        const auto until=GetTickCount64()+35000;
        for (;;) {
            deadline(until,"Live stopped advancing");
            require(validSource() && IsWindow(out.win) && !studio.done(),"Window or worker closed");
            require(inputOwner(foreground),"Unexpected focus change");
            auto s=studio.state();
            if (!s.error.empty()) throw std::runtime_error(s.error);
            if (!s.nativeError.empty()) throw std::runtime_error(s.nativeError);
            if (end!=Clock::time_point{}) {
                if (Clock::now()<end) continue;
                require(s.distinct>=count,"No fresh frames in motion interval");
            }
            if (!s.firstFrame || s.distinct<count) continue;
            require(s.live && s.livePasses==policy.passes && s.nativeTextures==textures &&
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
    require((textures || ready.nativeCommunity) && ready.nativeMax>=last,"Requested backend or factors unavailable");
    // The producer can already be rendering the next capture when the
    // presentation worker publishes its counters. Use the same boundaries
    // for the counters and the samples, including any 1x policy decisions.
    const auto boundary=[&](const Status& s) {
        return policy.parallel ? s.nativeCompletedFrame : s.frames;
    };
    bool valid=true;
    for (unsigned factor=first;factor<=last;++factor) {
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
            if (moving) {
                std::cout<<"motion=BASELINE seconds=5 keep_camera_still=1\n";
                double idle95=-1;
                for (int slice=1;slice<=6;++slice) {
                    const auto previous=after;
                    const auto start=seconds;
                    after=wait(owner,previous.distinct+1,t+std::chrono::seconds(slice*5));
                    seconds=std::chrono::duration<double>(Clock::now()-t).count();
                    drain();
                    const Metrics m(samples,boundary(previous),boundary(after),factor,policy.passes);
                    const auto calls=completedCalls(after)-completedCalls(previous);
                    if (slice==1) idle95=percentile(m.scene,95);
                    const auto above=m.scene.end()-std::upper_bound(m.scene.begin(),m.scene.end(),idle95);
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
                    std::cout<<" above_idle_p95="<<(idle95<0?-1:above)<<'\n';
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
            const Metrics m(samples,boundary(before),boundary(after),factor,policy.passes);
            const bool steady=nr>=frames*unsigned(policy.passes) && nr%unsigned(policy.passes)==0 &&
                              !after.presentRejected && !invalid && !changes &&
                              after.cuts==before.cuts;
            const bool sampling=steady && gameFrames==(peer?submitted:0) && after.nativeActive==factor &&
                                submitted>=frames-frames/10 && submitted<=frames+unsigned(policy.parallel);
            // Cross-check per-frame work against accepted DXGI submissions.
            // Never count a silent fallback or a repeated source as native MFG.
            const bool aligned=policy.parallel ?
                (submitted+1>=frames && boundary(after)-boundary(before)==submitted) : submitted==frames;
            const bool matched=aligned && m.timings.size()==submitted && m.extras==after.generated-before.generated &&
                               reported==submitted+m.extras && (!moving || m.scene.size()==submitted);
            const bool active=before.nativeAdaptive==policy.adaptive && after.nativeAdaptive==policy.adaptive &&
                              before.nativeParallel==policy.parallel && after.nativeParallel==policy.parallel;
            const bool concurrent=!policy.parallel || (!m.overlaps.empty() && m.groups==submitted);
            const bool fixed=fg::confirmed(submitted,reported,exact,invalid,factor) &&
                             (!textures || (active && concurrent && matched && exact==submitted && m.exact==submitted &&
                              (!moving || (m.pixelChecks==submitted && m.substantial>0))));
            // In adaptive mode 1x is a valid outcome for an individual pair.
            // A whole run at 1x cannot demonstrate interpolation. A budget
            // cutoff can also leave a group without a full set of scanlines.
            if (policy.adaptive && textures)
                require(!m.fastInterpolated && !m.textureInterpolated,"Unsafe pair interpolated during rapid movement");
            const bool adaptive=active && concurrent && matched && submitted>=30 && m.groups==submitted && m.extras>0 &&
                                (!moving || (m.pixelChecks>0 && m.substantial>0));
            const bool generated=sampling && (policy.adaptive ? adaptive : fixed);
            const bool one=sampling && reported==submitted && (policy.adaptive || exact==0);
            const bool paused=steady && peer && control && !submitted && !reported && after.nativeActive==1;
            const char* result=generated?"GENERATED":one?"ONE_TO_ONE":paused?"APP_PAUSED":"INCONCLUSIVE";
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
            std::cout<<" result="<<result<<'\n';
            // A tight-budget test must deliberately choose real frames only.
            // No overlap is required when the generator has no work.
            if (policy.expectOne)
                valid&=one && active && matched && submitted>=30 && m.planned[1]==submitted;
            else valid&=peer && !textures ? (control?paused:(one||generated)) : generated;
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
                 <<"All modes support [--passes 1..6] (default 1).\n"
                 <<"Additional --textures options: [--adaptive [--budget-ms 8..100 [--expect-1x]]] [--parallel]\n";
        return 2;
    };
    if (argc<2) return usage();
    bool stream=false,control=false,two=false,six=false,halfScale=false,textures=false,moving=false;
    Policy policy;
    bool passesSet=false;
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
        if (arg==L"--window") stream=true;
        else if (arg==L"--half-scale") halfScale=true;
        else if (arg==L"--control") control=true;
        else if (arg==L"--textures") textures=true;
        else if (arg==L"--adaptive") policy.adaptive=true;
        else if (arg==L"--parallel") policy.parallel=true;
        else if (arg==L"--expect-1x") policy.expectOne=true;
        else if (arg==L"--passes") {
            if (++i==argc || passesSet) return usage();
            const std::wstring_view value=argv[i];
            if (value.size()!=1 || value[0]<L'1' || value[0]>L'6') return usage();
            policy.passes=value[0]-L'0';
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
    if ((two && six) || (control && textures) ||
        (!textures && (policy.adaptive || policy.parallel)) || (policy.budgetMs && !policy.adaptive) ||
        (policy.expectOne && !policy.budgetMs) || (policy.twoThirds && halfScale) ||
        (moving && (!external.gameFocus || !textures || !(two || six)))) return usage();
    std::cout<<std::unitbuf;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    run(argv[1],stream,control,six?6:2,two?2:6,external,halfScale,textures,moving,policy);
    return 0;
} catch (const std::exception& e) {std::cerr<<"FAILED: "<<e.what()<<'\n';return 1;}
