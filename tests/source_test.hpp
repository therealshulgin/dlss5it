// Matrix for the real, isolated fixture processes. Never read or save the
// rest of the desktop. Each check addresses a patch inside the source HWND.
struct SourceTest {
    TestSource source;
    TestDisplay keepAwake;
    std::ofstream log;
    enum Phase { open, awaitFirst, exercise, waitPatch, compare, bypass, restore,
        pause, seek, resume, lost, reconnect, maximize, normal, minimize, activate,
        freeze, frozen, frozenPatch, reprocess, close, next };
    Phase phase=open;
    static constexpr int passes[]{1,3,5,10,20,50,100};
    ViewMode mode=ViewMode::Free;
    size_t index=0;
    uint64_t since=GetTickCount64(),prev=0,freezeGeneration=0;
    int frozenIndex=0,lastClip=-1;
    int cycles=0;
    RECT manual{}, lensBox{};
    bool video=source.kind==L"video";
    bool desktop;
    bool animated=source.kind==L"d3d" || source.kind==L"animated" || source.kind==L"browser";
    std::vector<uint8_t> first,frozenPixels;
    size_t maxChanges=0;
    Picture reference;
    explicit SourceTest(Panel& p,bool extra=false): source(extra), log(p.root/"local/ui-test.log"),desktop(extra) {
        log<<std::unitbuf<<"Matrix "<<GetCurrentProcessId()<<" dpi="<<GetDpiForWindow(p.window)
           <<" source="<<fs::path(source.kind).string()<<" pid="<<source.pid<<'\n';
        if (video) p.studio.measureClip(source.win);
        if (source.kind==L"photo" || source.kind==L"text")
            reference=std::make_shared<Image>(loadPng(p.root/"local/corpus"/
                    (source.kind==L"photo" ? "curiosity.png" : "wesnoth.png")));
        if (source.kind==L"chart") reference=std::make_shared<Image>(makeScene(512,512,0));
    }
    void go(Phase step) {
        since=GetTickCount64();
        phase=step;
    }
    void request(Panel& p) {
        p.studio.update(p.settings,p.lens.view());
        RECT overlap{};
        auto area=source.client();
        if (!IntersectRect(&overlap,&area,&lensBox)) throw std::runtime_error("No fixture in lens");
        const auto x=(overlap.left+overlap.right)/2, y=(overlap.top+overlap.bottom)/2;
        p.studio.probe({x-128,y-80,x+128,y+80});
    }
    // Read RGB before and after the shader. Ignore alpha, which is not part
    // of the model comparison. Test the two halves separately for split view.
    void checkPixels(const TestProbe& patch,bool split=false) {
        const auto client=source.client();
        int rawMin=255,rawMax=0,maxDelta=0,originalError=0,leftError=0;
        uint64_t total=0;
        if (animated) {
            if (first.empty()) first=patch.original;
            if (patch.original.size()!=first.size()) throw std::runtime_error("Changed test area");
            size_t changes=0;
            for (size_t i=0;i<first.size();i+=4)
                if (std::memcmp(&first[i],&patch.original[i],3)) ++changes;
            maxChanges=std::max(maxChanges,changes);
        }
        for (unsigned y=0;y<patch.height;++y) for (unsigned x=0;x<patch.width;++x) {
            for (int c=0;c<3;++c) {
                const auto i=4*(y*patch.width+x)+c;
                const int raw=patch.original[i];
                const auto delta=std::abs(raw-int(patch.displayed[i]));
                if (x<patch.width/2) leftError=std::max(leftError,delta);
                maxDelta=std::max(maxDelta,delta);
                rawMin=std::min(rawMin,raw);
                rawMax=std::max(rawMax,raw);
                total+=delta;
                if (reference) {
                    const unsigned col=patch.screen.left+x-client.left;
                    const unsigned row=patch.screen.top+y-client.top;
                    if (col>=reference->width || row>=reference->height)
                        throw std::runtime_error("Fixture sampled outside image");
                    originalError=std::max(originalError,std::abs(raw-int(reference->rgba[
                        4*(row*reference->width+col)+c])));
                }
            }
        }
        log<<" rawRange="<<rawMax-rawMin<<" rawMaxError="<<originalError
           <<" maxChange="<<maxDelta<<" meanChange="<<double(total)/(patch.width*patch.height*3)
           <<" leftMax="<<leftError<<'\n';
        if (rawMax<=rawMin || originalError>0) throw std::runtime_error("Wrong raw fixture pixels");
        if ((patch.passes==0)!=(maxDelta==0)) throw std::runtime_error("Bypass/model pixel mismatch");
        if (split && leftError>0) throw std::runtime_error("Split witness modified");
    }
    void interact(Panel& p) {
        auto area=source.client();
        if (!IntersectRect(&area,&area,&lensBox)) throw std::runtime_error("No area for hit test");
        const POINT pt{(area.left+area.right)/2,(area.top+area.bottom)/2};
        const auto hit=WindowFromPoint(pt);
        if (!hit || GetAncestor(hit,GA_ROOT)!=source.win)
            throw std::runtime_error("Click not routed to source");
        if (source.kind==L"win32") {
            HWND edit=FindWindowExW(source.win,nullptr,L"EDIT",nullptr);
            if (!edit || hit!=edit) throw std::runtime_error("Expected Windows EDIT control");
            const auto before=SendMessageW(edit,EM_GETFIRSTVISIBLELINE,0,0);
            SendMessageW(hit,WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA),MAKELPARAM(pt.x,pt.y));
            auto after=SendMessageW(edit,EM_GETFIRSTVISIBLELINE,0,0);
            if (before==after) throw std::runtime_error("No EDIT scroll");
            SendMessageW(hit,WM_KEYDOWN,VK_NEXT,0);
            SendMessageW(hit,WM_KEYUP,VK_NEXT,0);
            log<<"EDIT wheel "<<before<<"->"<<after<<", page key sent\n";
        }
        if (source.kind==L"emulator") {
            POINT local=pt;
            ScreenToClient(hit,&local);
            SendMessageW(hit,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(local.x,local.y));
            SendMessageW(hit,WM_LBUTTONUP,0,MAKELPARAM(local.x,local.y));
            log<<"Emulator hit test and mouse messages OK\n";
        }
        if (!p.lens.effectKey() || !p.lens.passKeys()) throw std::runtime_error("Test hotkey unavailable");
        log<<"Input routed, hotkeys registered, exclusions verified\n";
    }
    void poll(Panel& p) {
        const auto& s=p.state;
        const auto elapsed=GetTickCount64()-since;
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (!s.error.empty()) throw std::runtime_error(s.error);
        if (elapsed>35000) throw std::runtime_error(std::format(
            "Timeout mode={} phase={} frames={} current={} visible={} passes={} clip={}",
            int(mode),int(phase),s.frames,p.lens.current(s),IsWindowVisible(p.lens.handle()),s.livePasses,lastClip));
        if (video) for (const auto& f:p.studio.takeMeasurements()) lastClip=f.clip;
        const auto patch=p.studio.probe();
        switch (phase) {
        case open:
            if (s.busy || p.finishing) return;
            p.settings=Settings{};
            p.settings.scale=mode==ViewMode::Monitor ? 1.f/3 : 1.f;
            source.launch(p,mode);
            manual=p.lens.manualRect();
            log<<"Mode "<<char('A'+int(mode))<<'\n';
            index=0;
            first.clear();
            maxChanges=0;
            go(awaitFirst);
            return;
        case awaitFirst:
            if (!source.ready(p,mode) || !s.livePasses || elapsed<300) return;
            lensBox=p.lens.view().rect;
            log<<"Presented "<<s.presentedWidth<<'x'<<s.presentedHeight<<" at "<<lensBox.left<<','<<lensBox.top<<'\n';
            interact(p);
            go(exercise);
            return;
        case exercise:
            if (!source.ready(p,mode)) return;
            p.settings.livePasses=passes[index];
            if (passes[index]>=20) p.settings.scale=mode==ViewMode::Monitor ? .125f : .5f;
            request(p);
            go(waitPatch);
            return;
        case waitPatch:
            if (!source.ready(p,mode) || s.livePasses!=passes[index] || !patch) return;
            if (patch->passes!=passes[index]) { request(p); return; }
            log<<"Passes "<<patch->passes<<" internal="<<s.width<<'x'<<s.height
               <<" NR="<<s.ms<<" ms reaction="<<elapsed<<" ms";
            checkPixels(*patch);
            if (++index<std::size(passes)) { go(exercise); return; }
            p.settings.livePasses=1;
            p.settings.compareLive=true;
            p.settings.split=float(patch->screen.left+128-lensBox.left)/float(s.presentedWidth);
            request(p);
            go(compare);
            return;
        case compare:
            if (!patch || !source.ready(p,mode)) return;
            if (patch->passes!=1 || patch->split!=p.settings.split) { request(p); return; }
            log<<"Split at "<<patch->split;
            checkPixels(*patch,true);
            p.settings.compareLive=false;
            p.shortcut(716);
            request(p);
            go(bypass);
            return;
        case bypass:
            if (!patch || !source.ready(p,mode)) return;
            if (patch->passes) { request(p); return; }
            log<<"Bypass";
            checkPixels(*patch);
            if (animated) {
                if (!maxChanges) throw std::runtime_error("No motion under the lens");
                log<<"Changed pixels in animated patch "<<maxChanges<<'\n';
            }
            p.shortcut(716);
            go(restore);
            return;
        case restore:
            if (!source.ready(p,mode) || s.livePasses!=1 || elapsed<200) return;
            if (video) {
                frozenIndex=source.video(1);
                go(pause);
            } else if (source.kind==L"chart") {
                p.studio.interruptCapture();
                go(lost);
            } else if (source.kind==L"win32" && mode==ViewMode::Track) {
                ShowWindowAsync(source.win,SW_MAXIMIZE);
                go(maximize);
            } else go(freeze);
            return;
        case pause:
            if (elapsed<350 || lastClip!=(frozenIndex&65535)) return;
            if (source.video(4)!=frozenIndex) throw std::runtime_error("Video advanced while paused");
            log<<"Paused at "<<frozenIndex;
            if (source.video(2)!=240) throw std::runtime_error("Seek failed");
            p.settings.livePasses=3;
            go(seek);
            return;
        case seek:
            if (elapsed<250 || lastClip!=240 || s.livePasses!=3 || !source.ready(p,mode)) return;
            if (source.video(4)!=240) throw std::runtime_error("Seek lost");
            log<<", seek and reprocess x3 at 240";
            source.video(3);
            go(resume);
            return;
        case resume:
            if (elapsed<350 || lastClip<=240 || !source.ready(p,mode)) return;
            log<<", resumed at "<<lastClip<<'\n';
            go(freeze);
            return;
        case lost:
            if (IsWindowVisible(p.lens.handle()) || s.firstFrame) return;
            prev=s.frames;
            go(reconnect);
            return;
        case reconnect:
            if (!source.ready(p,mode) || s.frames<=prev) return;
            log<<"Reconnected after simulated WGC exception in "<<elapsed<<" ms\n";
            go(freeze);
            return;
        case maximize:
            if (elapsed<400 || !IsZoomed(source.win) || !source.ready(p,mode) || s.livePasses!=1) return;
            log<<"Maximized "<<s.presentedWidth<<'x'<<s.presentedHeight<<'\n';
            ShowWindowAsync(source.win,SW_RESTORE);
            go(normal);
            return;
        case normal:
            if (elapsed<400 || IsZoomed(source.win) || !source.ready(p,mode) || s.livePasses!=1) return;
            if (s.presentedWidth!=unsigned(lensBox.right-lensBox.left)) throw std::runtime_error("Restore width");
            ShowWindowAsync(source.win,SW_MINIMIZE);
            go(minimize);
            return;
        case minimize:
            if (elapsed<250 || !IsIconic(source.win) || !s.paused || IsWindowVisible(p.lens.handle())) return;
            ShowWindowAsync(source.win,SW_RESTORE);
            SetForegroundWindow(source.win);
            go(activate);
            return;
        case activate:
            if (elapsed<400 || !source.ready(p,mode) || s.livePasses!=1) return;
            log<<"Maximize, restore, minimize and return cycle "<<++cycles<<" OK\n";
            if (cycles<3) { ShowWindowAsync(source.win,SW_MAXIMIZE); go(maximize); }
            else go(freeze);
            return;
        case freeze:
            if (!source.ready(p,mode)) return;
            freezeGeneration=s.generation;
            p.shortcut(713);
            go(frozen);
            return;
        case frozen:
            if (!s.frozen) return;
            if (!source.ready(p,mode) || p.finishing || s.generation!=freezeGeneration ||
                s.presentedWidth!=unsigned(lensBox.right-lensBox.left) ||
                s.presentedHeight!=unsigned(lensBox.bottom-lensBox.top))
                throw std::runtime_error("Freeze changed source, generation, lock or geometry");
            request(p);
            go(frozenPatch);
            return;
        case frozenPatch:
            if (!patch || patch->passes!=p.settings.livePasses) return;
            log<<"Frozen "<<s.presentedWidth<<'x'<<s.presentedHeight<<" NR="<<s.ms<<" ms";
            checkPixels(*patch);
            frozenPixels=patch->original;
            p.settings.livePasses=2;
            request(p);
            go(reprocess);
            return;
        case reprocess:
            if (!patch || s.livePasses!=2 || s.passesDone) return;
            if (patch->passes!=2) { request(p); return; }
            if (!s.frozen || !source.ready(p,mode) || s.generation!=freezeGeneration ||
                patch->original!=frozenPixels)
                throw std::runtime_error("Frozen input changed during reprocessing");
            log<<"Reprocessed same frame x2";
            checkPixels(*patch);
            p.settings.livePasses=video ? 3 : 1;
            p.shortcut(713);
            go(close);
            return;
        case close:
            if (s.frozen || !source.ready(p,mode) || s.livePasses!=p.settings.livePasses || elapsed<200) return;
            if (s.generation!=freezeGeneration) throw std::runtime_error("Thaw restarted capture");
            log<<"Resume OK\n";
            p.shortcut(710);
            if (IsWindowVisible(p.lens.handle())) throw std::runtime_error("Overlay visible after emergency stop");
            go(next);
            return;
        case next: {
            if (s.live || p.finishing) return;
            if (s.frozen) throw std::runtime_error("Frozen source survived stop");
            const auto box=p.lens.manualRect();
            if (!EqualRect(&box,&manual)) throw std::runtime_error("Free rectangle not restored");
            if (desktop || mode==ViewMode::Monitor) { log<<"OK\n"; p.close=true; return; }
            mode=mode==ViewMode::Free ? ViewMode::Track : ViewMode::Monitor;
            go(open);
            return;
        }
        }
    }
};
