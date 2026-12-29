// Feed pointer events into this ImGui context only. No desktop capture,
// cursor movement, real keyboard input or user preferences are involved.
struct DesignTest {
    std::ofstream log;
    int frame=0;
    void checkIcons(HWND window,UINT dpi) {
        for (const auto kind : {ICON_SMALL,ICON_BIG}) {
            const auto icon=reinterpret_cast<HICON>(SendMessageW(window,WM_GETICON,kind,dpi));
            ICONINFOEXW info{};
            info.cbSize=sizeof(info);
            if (!icon || !GetIconInfoExW(icon,&info)) throw std::runtime_error("Window icon missing");
            BITMAP bitmap{};
            GetObjectW(info.hbmColor,sizeof(bitmap),&bitmap);
            DeleteObject(info.hbmColor);
            DeleteObject(info.hbmMask);
            const int size=GetSystemMetricsForDpi(kind==ICON_SMALL ? SM_CXSMICON : SM_CXICON,dpi);
            log<<"Icon "<<info.wResID<<" at "<<dpi<<" dpi: "<<bitmap.bmWidth<<"x"<<bitmap.bmHeight<<'\n';
            if (info.wResID!=IDI_DLSS5IT || bitmap.bmWidth!=size || bitmap.bmHeight!=size)
                throw std::runtime_error("Unexpected icon resource or size");
        }
    }
    explicit DesignTest(Panel& p) : log(p.root/"local/ui-test.log") {
        log<<std::unitbuf<<"Design "<<GetCurrentProcessId()<<" dpi="<<GetDpiForWindow(p.window)<<'\n';
        for (auto window : {p.window,p.lens.shellHandle()}) {
            const auto dpi=GetDpiForWindow(window);
            checkIcons(window,dpi);
            const UINT other=dpi==96 ? 240 : 96;
            setAppIcons(window,other);
            checkIcons(window,other);
            setAppIcons(window,dpi);
            checkIcons(window,dpi);
        }
        p.testPreferencePath=settingsFile(p.root/"runs"/std::format("language-{}-{}",GetCurrentProcessId(),GetTickCount64()));
        p.restorePreferences();
        if (!p.prefs.english || !p.autoSave || fs::exists(p.testPreferencePath))
            throw std::runtime_error("Expected a fresh English session");
        p.settings=Settings{};
    }
    void input(const Panel& p) {
        auto& io=ui::GetIO();
        io.ConfigInputTrickleEventQueue=false;
        io.ClearEventsQueue();
        auto move=[&](ImVec2 xy) { io.AddMousePosEvent(xy.x,xy.y); };
        auto click=[&](int i) {
            move(p.featureToggles[i/4]);
            io.AddMouseButtonEvent(0,i%4==1);
        };
        auto point=[&](float x,float y) {
            move({std::lerp(p.editorTop.x,p.editorBottom.x,x),std::lerp(p.editorTop.y,p.editorBottom.y,y)});
        };
        if (frame>=5 && frame<17) click(frame-5);
        else if (frame>=18 && frame<=21) {
            if (frame<20) point(.07f,.74f);
            else point(.32f,.92f);
            io.AddMouseButtonEvent(0,frame==19 || frame==20);
        } else if (frame>=26 && frame<38) click(frame-26);
        else if ((frame>=40 && frame<=42) || (frame>=50 && frame<=52)) {
            move(p.languagePoints[frame<50 ? 1 : 0]);
            io.AddMouseButtonEvent(0,frame==41 || frame==51);
        } else if (frame>=61 && frame<=63) {
            move(p.resetPoint);
            io.AddMouseButtonEvent(0,frame==62);
        } else if (frame>=72 && frame<=74) {
            move(p.bindingPoint);
            io.AddMouseButtonEvent(0,frame==73);
        } else if (frame>=77 && frame<97) {
            const ImVec2 controls[]{p.rateToggles[0],p.rateToggles[1],p.targetPoint,p.mfgPoint,p.sixPoint};
            const auto offset=frame-77;
            move(controls[offset/4]);
            io.AddMouseButtonEvent(0,offset%4==1);
        } else if (frame>=102 && frame<122) {
            const auto offset=frame-102;
            move(p.timingPoints[offset/4]);
            io.AddMouseButtonEvent(0,offset%4==1);
        } else if (frame>=127 && frame<143) {
            const ImVec2 controls[]{p.decouplePoint,p.budgetPoint,p.rateToggles[1],p.budgetPoint};
            const auto offset=frame-127;
            move(controls[offset/4]);
            io.AddMouseButtonEvent(0,offset%4==1);
        }
#ifdef LENS_DLSSG
        else if (frame>=146 && frame<186) {
            const ImVec2 controls[]{p.mfgPoint,p.nativePoint,p.nativeParallelPoint,p.nativeAdaptivePoint,
                                    p.budgetPoint,p.nativeParallelPoint,p.budgetPoint,p.nativeAdaptivePoint,
                                    p.mfgPoint,p.sixPoint};
            const auto offset=frame-146;
            move(controls[offset/4]);
            io.AddMouseButtonEvent(0,offset%4==1);
        }
#endif
        else move({1,1});
    }
    void check(Panel& p) {
        const auto& s=p.settings;
        if (frame==4 && p.state.busy) return;
#ifdef LENS_DLSSG
        if (frame==4 && !p.state.nativeReady && p.state.error.empty()) return;
#endif
        if (frame==4 || frame==23) {
            p.renderer.screenshot(p.root/"local"/std::format("{}-{}.png",
                frame==4 ? "rendu" : "hud",GetCurrentProcessId()));
        }
        // Expanding stabilization can push HUD protection below the fold.
        if (frame==11) p.reveal=Panel::Reveal::Advanced;
        if (frame==13) p.reveal=Panel::Reveal::None;
        if (frame==36) p.reveal=Panel::Reveal::Top;
        if (frame==38) p.reveal=Panel::Reveal::None;
        if (frame==23) {
            const auto& b=s.hud[0];
            if (!s.optical || !s.stabilize || !s.protectHud || !p.editHud || p.drawing ||
                std::abs(b.x0-.07f)>.005f || std::abs(b.y0-.74f)>.005f ||
                std::abs(b.x1-.32f)>.005f || std::abs(b.y1-.92f)>.005f)
                throw std::runtime_error("Effect controls or HUD drag failed");
            log<<"Enabled all, HUD drag OK "<<b.x0<<" "<<b.y0<<" "<<b.x1<<" "<<b.y1<<'\n';
        }
        if (frame==39) {
            if (s.optical || s.stabilize || s.protectHud || p.editHud || !s.effect)
                throw std::runtime_error("Disabling features changed main effect or left editor active");
            log<<"Disabled all, effect still active\n";
            p.settings.livePasses=7;
            p.settings.compareLive=true;
            p.settings.referencePass=3;
            p.settings.comparison.view=CompareView::Difference;
            p.settings.comparison.amplify=8.f;
            p.warning="Raccourci déjà utilisé. Libérer Ctrl + Alt + X.";
        }
        if (frame==45 || frame==55) {
            const bool english=frame==55;
            if (p.prefs.english!=english || Preferences::load(p.testPreferencePath).english!=english ||
                s.livePasses!=7 || p.lens.active() ||
                uiMessage(p.warning,english)!=(english ? "Shortcut in use. Free up Ctrl + Alt + X." : p.warning))
                throw std::runtime_error("Language toggle, message or session persistence failed");
            p.renderer.screenshot(p.root/"local"/std::format("{}-{}.png",
                english ? "live-en" : "live-fr",GetCurrentProcessId()));
            p.prefs=Preferences{};
            p.prefs.english=!english;
            p.restorePreferences();
            if (p.prefs.english!=english || s.livePasses!=7 || !s.compareLive || s.referencePass!=3 ||
                s.comparison.view!=CompareView::Difference || s.comparison.amplify!=8.f)
                throw std::runtime_error("Language not restored with last session");
            log<<(english ? "English" : "French")<<" selected by click and restored, 7 passes retained\n";
        }
        if (frame==56) {
            p.warning.clear();
            p.modelPage=true;
            p.mode=ViewMode::Track;
        }
        if (frame==59) {
            p.renderer.screenshot(p.root/"local"/std::format("model-en-{}.png",GetCurrentProcessId()));
            p.prefs.english=false;
            p.prefs.slot=2;
            p.loadProfile();
            p.settings.effect=false;
            p.settings.compareLive=true;
            p.settings.referencePass=3;
            p.settings.comparison.view=CompareView::Pair;
            p.settings.comparison.zoom=2.f;
            p.settings.model.intensity=8.f;
            p.settings.hudCount=2;
            p.settings.hud[1]={.1f,.2f,.3f,.4f};
            p.settings.autoScale=p.settings.halfRate=true;
            p.settings.targetFps=120;
            p.settings.mfg=6;
#ifdef LENS_DLSSG
            p.settings.nativeMultiplier=2;
            p.settings.nativeAdaptive=p.settings.nativeParallel=true;
#endif
            p.settings.decoupled=true;
            p.settings.generationBudgetMs=8;
            p.hudIndex=1;
            p.editHud=true;
            p.streaming=false;
            p.showStats=false;
        }
        if (frame==65) {
            const auto saved=Preferences::load(p.testPreferencePath);
            Preferences expected;
            expected.english=false;
            expected.slot=2;
            expected.mode=ViewMode::Track;
            expected.manual=p.lens.manualRect();
            if (saved.encode()!=expected.encode() || p.prefs.english || !p.modelPage || p.streaming ||
#ifdef LENS_DLSSG
                s.nativeMultiplier!=1 || s.nativeAdaptive || s.nativeParallel ||
#endif
                p.extreme || p.editHud || p.hudIndex || !s.effect || s.livePasses!=1 || !p.showStats ||
                s.compareLive || s.referencePass || s.comparison!=Comparison{} ||
                s.autoScale || s.halfRate || s.targetFps!=60 || s.mfg!=1 || s.decoupled || s.generationBudgetMs)
                throw std::runtime_error("Reset failed to restore defaults or modified profiles or language");
            log<<"French Model reset with effect disabled, profile and capture mode preserved\n";
            p.persistence=false;
            p.modelPage=false;
            p.selectWindow(nullptr);
            p.warning.clear();
            if (!SetWindowPos(p.window,nullptr,0,0,int(u(965)),int(u(685)),
                              SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOMOVE))
                throw std::runtime_error("Cannot inspect the compact window");
        }
        if (frame==70) {
            if (p.prefs.english || p.languagePoints[0].y!=p.languagePoints[1].y ||
                p.openPoint.x<=0 || p.openPoint.y<=0 || p.openPoint.y>=ui::GetIO().DisplaySize.y)
                throw std::runtime_error("Invalid compact Live layout");
            p.renderer.screenshot(p.root/"local"/std::format("compact-fr-{}.png",GetCurrentProcessId()));
        }
        if (frame==75) {
            if (!p.listeningUntil) throw std::runtime_error("Effect shortcut button inaccessible");
            SendMessageW(p.window,WM_KEYDOWN,VK_F19,0);
            if (p.listeningUntil || p.prefs.shortcut!=Shortcut{VK_F19,0} ||
                !RegisterHotKey(p.window,799,MOD_NOREPEAT,VK_F19))
                throw std::runtime_error("Effect shortcut recording or idle release failed");
            UnregisterHotKey(p.window,799);
            p.listeningUntil=GetTickCount64()+1000;
            SendMessageW(p.window,WM_KEYDOWN,VK_ESCAPE,0);
            if (p.listeningUntil || p.prefs.shortcut!=Shortcut{VK_F19,0})
                throw std::runtime_error("Recording cancellation changed the shortcut");
            p.resetSettings();
            if (p.prefs.shortcut!=Shortcut{}) throw std::runtime_error("Shortcut reset failed");
            log<<"Effect binding via button, Escape, idle release and reset OK\n";
        }
        if (frame==97) {
            log<<"Compact panel auto="<<s.autoScale<<" half="<<s.halfRate
               <<" target="<<s.targetFps<<" mfg="<<s.mfg<<'\n';
            if (!s.autoScale || !s.halfRate || s.targetFps!=120 || s.mfg!=6 || s.livePasses!=1 || s.scale!=1.f)
                throw std::runtime_error("Compact performance controls did not preserve the pass count and scale");
            p.renderer.screenshot(p.root/"local"/std::format("rate-fr-{}.png",GetCurrentProcessId()));
            log<<"Compact Auto scale, Half Rate, 120 FPS and 6x selected independently\n";
            p.revealExperiments=true;
        }
        if (frame==100) p.revealExperiments=false;
        if (frame==113) {
            if (!s.asyncGpu || !s.estimatedDepth || !p.timingPoints[4].x)
                throw std::runtime_error("V2 switches or timing window unavailable");
            // A held diagnostic fixture exercises the UI without any capture.
            FrameSample sample{};
            sample.fresh=sample.presented=sample.asyncGpu=sample.estimatedDepth=true;
            sample.sourceWidth=1920;
            sample.sourceHeight=1080;
            sample.evaluations=1;
            sample.submissions=3;
            p.timingView.held=true;
            FrameSample interrupted{};
            interrupted.interrupted=true;
            interrupted.generated=1;
            interrupted.cancelledGenerated=2;
            p.timingView.earlierInterruptions={interrupted};
            for (int i=0;i<80;i++) {
                sample.completedMs=i*16.;
                sample.afterAcquireMs=5.+std::sin(double(i)*.35);
                sample.gpuMs=sample.afterAcquireMs-.7;
                sample.frameMs=sample.afterAcquireMs;
                p.timingView.frames.push_back(sample);
            }
            p.timingView.report=timing::Report(p.timingView.frames);
        }
        if (frame==117) {
            const auto& file=p.timingView.file;
            if (file.empty() || !fs::exists(p.root/"local"/"diagnostics"/file))
                throw std::runtime_error("Timing CSV export unavailable");
            if (!p.timingView.savedInterruptions ||
                !fs::exists(p.root/"local"/"diagnostics"/(fs::path(file).stem().string()+"-interruptions.csv")))
                throw std::runtime_error("Missing companion CSV");
            p.renderer.screenshot(p.root/"local"/std::format("timings-fr-{}.png",GetCurrentProcessId()));
        }
        if (frame==122) {
            if (ui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel))
                throw std::runtime_error("Timing modal did not close");
            log<<"Compact async GPU, estimated depth, timing graph, CSV export and close OK\n";
            p.reveal=Panel::Reveal::Advanced;
        }
        if (frame==125) p.reveal=Panel::Reveal::None;
        if (frame==138) {
            if (!p.decoupling() || !s.halfRate || s.generationBudgetMs!=20 || s.mfg!=6 ||
                !s.asyncGpu || !s.estimatedDepth)
                throw std::runtime_error("Decoupled rendering, retained Half Rate or MFG budget unavailable");
            p.renderer.screenshot(p.root/"local"/std::format("advanced-fr-{}.png",GetCurrentProcessId()));
        }
        if (frame==143) {
            if (!p.decoupling() || !s.halfRate || s.generationBudgetMs || s.mfg!=6)
                throw std::runtime_error("Disabling the MFG budget altered another setting");
            p.settings.compareLive=true;
            if (p.decoupling()) throw std::runtime_error("Comparison advertised as decoupled");
            p.settings.compareLive=false;
            p.settings.liveLoop=true;
            if (p.decoupling()) throw std::runtime_error("Loop advertised as decoupled");
            p.settings.liveLoop=false;
            p.state.live=p.state.frozen=true;
            if (p.decoupling()) throw std::runtime_error("Frozen input advertised as decoupled");
            p.state.live=p.state.frozen=false;
            if (!p.decoupling()) throw std::runtime_error("Decoupling selection lost on resume");
            log<<"Compact decoupled rendering, Half Rate suspension, MFG budget on/off and sync fallback OK\n";
#ifdef LENS_DLSSG
            if (p.state.nativeMax>=2) {
                ++frame;
                return;
            }
        }
        if (frame==153) {
            if (s.nativeMultiplier!=2 || s.mfg!=6 || s.nativeAdaptive || s.nativeParallel)
                throw std::runtime_error("NVIDIA 2x unavailable or local setting lost");
            p.renderer.screenshot(p.root/"local"/std::format("dlssg-fr-{}.png",GetCurrentProcessId()));
        }
        if (frame==157 && (!s.nativeParallel || s.nativeAdaptive || !s.decoupled))
            throw std::runtime_error("Independent NVIDIA generation switch failed");
        if (frame==165) {
            if (!s.nativeParallel || !s.nativeAdaptive || s.nativeMultiplier!=2 || s.generationBudgetMs!=20)
                throw std::runtime_error("Adaptive NVIDIA budget unavailable");
            p.renderer.screenshot(p.root/"local"/std::format("adaptive-fr-{}.png",GetCurrentProcessId()));
            // Only write to this test's private preferences path.
            p.persistence=true;
            p.savePreferences(true);
            p.persistence=false;
            const auto& profile=p.prefs.profiles[p.prefs.slot].settings;
            if (profile.nativeMultiplier!=1 || profile.nativeAdaptive || profile.nativeParallel ||
                profile.mfg!=6 || profile.generationBudgetMs!=20)
                throw std::runtime_error("Profile leaked NVIDIA session options or lost the MFG budget");
        }
        if (frame==169 && (s.nativeParallel || !s.nativeAdaptive || !s.decoupled))
            throw std::runtime_error("Decoupled generation changed rendering or adaptive generation");
        if (frame==177 && (s.nativeAdaptive || s.nativeParallel || s.generationBudgetMs || s.nativeMultiplier!=2))
            throw std::runtime_error("Fixed NVIDIA generation not restored");
        if (frame==185) {
            if (s.nativeMultiplier!=1 || s.mfg!=6)
                throw std::runtime_error("Switching back to local 6x failed");
            log<<"NVIDIA 2x and local 6x selected independently\n";
            log<<"Adaptive MFG, decoupled generation, budget and profile isolation OK\n";
        }
        if (frame==143 || frame==185) {
#endif
            log<<"PASS\n";
            p.close=true;
        }
        ++frame;
    }
};
