// --profile-test uses the same panel actions as startup, Save, Load and
// shutdown. No selection, capture or write to the user's settings.
struct ProfileSmoke {
    std::ofstream log;
    fs::path file;
    ULONGLONG start=GetTickCount64();
    int phase=0;
    RECT manual{43,51,474,328}, other{91,79,398,282};
    std::array<Profile,3> expected;

    static void expect(bool ok,const char* why) {
        if (!ok) throw std::runtime_error(why);
    }

    explicit ProfileSmoke(Panel& p) : log(p.root/"local/ui-test.log") {
        expect(!p.persistence && !p.autoSave,"Unexpected startup preferences in profile test");
        const auto dir=p.root/"runs"/std::format("profiles-{}-{}",GetCurrentProcessId(),start);
        expect(fs::create_directories(dir),"Profile test directory already exists");
        file=settingsFile(dir);
        p.testPreferencePath=file;
        expect(p.preferencePath()==file && !fs::exists(file),"Test preferences not isolated");
        log<<std::unitbuf<<dir.filename().string()<<" dpi="<<GetDpiForWindow(p.window)<<'\n';
        for (int i=0;i<3;++i) {
            auto& profile=expected[i];
            auto& s=profile.settings;
            profile.extended=i==2;
            s.model.intensity=i==2 ? 10.f : .25f;
            s.model.tone=i==2 ? 4.f : .75f;
            s.model.structure=i==2 ? 5.f : .8f;
            s.model.mask=i%2;
            s.model.style=i;
            s.model.fast=i==1;
            s.livePasses=i==2 ? 100 : 3+i;
            s.count=20+i;
            s.hz=10+i;
            s.scale=i==0 ? 1.f/3 : .5f;
            s.autoScale=i==1;
            s.halfRate=i==2;
            s.targetFps=std::array{30,60,120}[i];
            s.mfg=std::array{0,1,6}[i];
            s.fsr=i!=1;
            s.feedback=i*.5f;
            s.gain=i==2 ? 4.f : .9f;
            s.split=.37f;
            s.comparison.view=std::array{CompareView::Wipe,CompareView::Pair,CompareView::Difference}[i];
            s.comparison.zoom=2.f+i;
            s.comparison.centerX=.3f+i*.05f;
            s.comparison.centerY=.6f+i*.025f;
            s.comparison.amplify=2.f+i;
            s.referencePass=i;
            s.temporal=i!=0;
            s.compareLive=i!=1;
            s.effect=i!=1;
            s.motion=s.liveLoop=i==2;
            s.optical=i!=0;
            s.opticalQuality=i==2;
            s.stabilize=i!=1;
            s.protectHud=i==2;
            s.autoHud=i!=1;
            s.stability=.25f*(i+1);
            s.hudCount=2;
            s.hud[1]={.15f,.7f,.36f,.91f};
            s.liveBeta=.91f;
        }
    }

    static void verify(const Panel& p,const Profile& wanted) {
        const auto& a=p.settings;
        const auto& b=wanted.settings;
        expect(p.extreme==wanted.extended && a.model.intensity==b.model.intensity
            && a.model.tone==b.model.tone && a.model.structure==b.model.structure
            && a.model.mask==b.model.mask && a.model.style==b.model.style
            && a.model.fast==b.model.fast,"Model parameters lost");
        expect(a.feedback==b.feedback && a.gain==b.gain && a.split==b.split && a.scale==b.scale
            && a.autoScale==b.autoScale && a.halfRate==b.halfRate && a.targetFps==b.targetFps && a.mfg==b.mfg && a.fsr==b.fsr
            && a.comparison==b.comparison && a.referencePass==b.referencePass
            && a.count==b.count && a.livePasses==b.livePasses && a.hz==b.hz
            && a.temporal==b.temporal && a.compareLive==b.compareLive && a.effect==b.effect
            && a.motion==b.motion && a.liveLoop==b.liveLoop && a.liveBeta==b.liveBeta
            && a.optical==b.optical && a.opticalQuality==b.opticalQuality
            && a.stabilize==b.stabilize && a.stability==b.stability
            && a.autoHud==b.autoHud && a.protectHud==b.protectHud && a.hudCount==b.hudCount && a.hud==b.hud,
            "Pass, feedback or display settings lost");
    }

    void roundTrip(Panel& p,ViewMode mode) {
        // Auto-save a configuration distinct from every named profile.
        auto last=expected[2];
        last.settings.livePasses=17;
        last.settings.referencePass=10;
        last.settings.comparison.zoom=3.f;
        last.settings.model.tone=2.125f;
        p.prefs.slot=1;
        p.settings=last.settings;
        p.extreme=last.extended;
        p.mode=mode;
        p.showStats=false;
        p.lens.restoreManual(manual);
        p.savePreferences();
        expect(p.warning.empty(),"Last session save failed");
        expect(Preferences::load(file).direct,"New sessions must default to Live");
        if (mode==ViewMode::Track) {
            auto legacy=Preferences::load(file);
            legacy.direct=false;
            legacy.save(file);
        }

        // Clear all in-memory copies so the next load must use the file.
        p.prefs=Preferences{};
        p.settings={};
        p.extreme=p.persistence=p.autoSave=false;
        p.mode=mode==ViewMode::Free ? ViewMode::Monitor : ViewMode::Free;
        p.showStats=true;
        p.lastSaved.clear();
        p.lens.restoreManual(other);
        auto box=p.lens.manualRect();
        expect(EqualRect(&box,&other),"Geometry precondition");
        p.restorePreferences();
        verify(p,last);
        expect(p.persistence && p.autoSave && p.prefs.slot==1 && p.mode==mode && !p.showStats,
            "Expected Live with the restored capture mode and comparison setting");
        box=p.lens.manualRect();
        expect(EqualRect(&box,&manual),"Manual frame not restored in physical pixels");
        log<<"Last session mode="<<int(mode)<<" rect="<<box.left<<','<<box.top<<','
           <<box.right<<','<<box.bottom<<" passes="<<p.settings.livePasses<<'\n';
    }

    void appBinding(Panel& p) {
        // Use a separate test root and the panel's own real process identity.
        // It is never offered as a capture target or sent to the worker.
        p.testPreferencePath=settingsFile(file.parent_path()/"app-test");
        const auto local=p.preferencePath().parent_path();
        expect(!fs::exists(local),"Unexpected profile directory");
        const auto source=AppWindow::inspect(p.window);
        const auto id=source.identify();
        expect(bool(id),"Cannot resolve process of test panel");
        const auto select=[&] {
            p.mode=ViewMode::Track;
            p.selectedWindow={p.window,source.pid,source.thread,
                              GetClassLongPtrW(p.window,GCW_ATOM),"Test window"};
            p.syncAppProfile();
        };
        p.restorePreferences();
        p.prefs.english=false;
        p.settings.livePasses=2;
        select();
        expect(p.appProfiles.target()==id && !p.appProfiles.linked(),"Premature binding");
        p.settings.livePasses=7;
        p.settings.estimatedDepth=p.settings.asyncGpu=true;
        p.prefs.metrics=true;
        p.appProfiles.link(local,p.currentAppProfile());
        p.settings.livePasses=13;
        p.selectedWindow.label="Changed title";
        p.syncAppProfile();
        expect(p.settings.livePasses==13,"New title reloaded a profile");
        p.savePreferences();
        const auto global=Preferences::load(p.testPreferencePath);
        expect(global.current.settings.livePasses==2 && !global.metrics &&
               !global.english && fs::is_regular_file(id.file(local)),"Global settings leak");
        expect(p.selectWindow(nullptr) && p.settings.livePasses==2,"Global settings not restored");
        p.restorePreferences();
        select();
        expect(p.settings.livePasses==7 && p.settings.estimatedDepth && p.settings.asyncGpu &&
               p.prefs.metrics && !p.prefs.english && p.mode==ViewMode::Track &&
               !p.lens.active() && !p.state.live,"Automatic recall failed or started capture");
        const auto previous=p.appProfiles.unlink(local);
        expect(previous && !fs::exists(id.file(local)),"App profile not removed");
        p.applyAppProfile(*previous);
        expect(p.settings.livePasses==2 && !p.prefs.metrics && !p.lens.active(),"Unlink retained profile");
        p.selectWindow(nullptr);
        p.testPreferencePath=file;
        log<<"App identity, opt-in, recall, title change, global isolation and unlink OK\n";
    }

    void poll(Panel& p) {
        expect(GetTickCount64()-start<20000,"Profile test timeout");
        expect(p.preferencePath()==file,"Profile test path changed");
        expect(!p.lens.active() && !IsWindowVisible(p.lens.handle()) && !p.state.live
            && !p.selectedWindow.handle,"Restoring settings selected or captured a source");
        if (!p.state.error.empty()) throw std::runtime_error(p.state.error);
        if (p.state.busy) return;
        if (phase==0) {
            p.restorePreferences();
            expect(p.autoSave && p.mode==ViewMode::Free && !fs::exists(file),
                "Fresh preferences should remain in memory until save");
        } else if (phase<=3) {
            const int slot=phase-1;
            p.prefs.slot=slot;
            p.settings=expected[slot].settings;
            p.extreme=expected[slot].extended;
            p.savePreferences(true);
            expect(fs::is_regular_file(file) && p.warning.empty(),"Named profile save failed");
            log<<"Saved slot="<<slot<<'\n';
        } else if (phase<=6) {
            roundTrip(p,std::array{ViewMode::Free,ViewMode::Track,ViewMode::Monitor}[phase-4]);
        } else {
            if (phase>7) verify(p,expected[phase-8]); // Survived a complete panel frame.
            if (phase==10) {
                p.renderer.screenshot(file.parent_path()/"extended.png");
                appBinding(p);
                p.persistence=false; // Leave the auto-saved session available for inspection.
                log<<"All three slots survived auto-save. Capture stayed off.\nOK\n";
                p.close=true;
                return;
            }
            const int slot=phase-7;
            p.prefs.slot=slot;
            p.loadProfile();
            verify(p,expected[slot]);
            const auto box=p.lens.manualRect();
            expect(p.mode==ViewMode::Monitor && EqualRect(&box,&manual),"Profile changed the lens placement");
            log<<"Loaded slot="<<slot<<" passes="<<p.settings.livePasses<<" extended="<<p.extreme<<'\n';
        }
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        ++phase;
    }
};
