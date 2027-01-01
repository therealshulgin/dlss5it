// Feed pointer events into this ImGui context only. No desktop capture,
// cursor movement, real keyboard input or user preferences are involved.
struct DesignTest {
    std::ofstream log;
    int frame=0;
    RECT initialPanel{};
    FrameGenerator selectedBeforeSr=FrameGenerator::Off;
#ifdef LENS_LOCAL_FG
    static constexpr int profileFactor=6;
    static constexpr bool profileFsr=false;
#else
    static constexpr int profileFactor=1;
    static constexpr bool profileFsr=true;
#endif
    static FrameGenerator activeFsr(const Panel& p) {
        return p.state.fsrAvailable ? FrameGenerator::Fsr : FrameGenerator::Off;
    }
    static void checkFsrRequest(const Panel& p) {
        if (!p.settings.fsr || selectedGenerator(p.settings)!=FrameGenerator::Fsr ||
            selectedGenerator(p.settings,p.state.fsrAvailable)!=activeFsr(p))
            throw std::runtime_error("FSR request or unavailable-runtime fallback lost");
    }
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
        if (!GetWindowRect(p.window,&initialPanel)) throw std::runtime_error("Missing panel dimensions");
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
        if (!p.prefs.english || !p.autoSave || p.settings.autoHud || fs::exists(p.testPreferencePath))
            throw std::runtime_error("Expected a fresh English session");
        checkFsrRequest(p);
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
            const ImVec2 controls[]{p.rateToggles[0],p.rateToggles[1],p.targetPoint
#ifdef LENS_LOCAL_FG
                                    ,p.localPoint,p.sixPoint
#endif
            };
            const auto offset=frame-77;
            if (offset/4>=int(std::size(controls))) return;
            move(controls[offset/4]);
            io.AddMouseButtonEvent(0,offset%4==1);
        } else if (frame>=102 && frame<122) {
            const auto offset=frame-102;
            move(p.timingPoints[offset/4]);
            io.AddMouseButtonEvent(0,offset%4==1);
        } else if (frame>=127 && frame<143) {
            const ImVec2 controls[]{p.decouplePoint,p.budgetPoint,p.rateToggles[1],p.budgetPoint};
            const auto offset=frame-127;
            if ((offset/4)%2 && selectedGenerator(p.settings,p.state.fsrAvailable)==FrameGenerator::Off)
                return; // Budget controls are hidden when the runtime is missing.
            move(controls[offset/4]);
            io.AddMouseButtonEvent(0,offset%4==1);
        }
#ifdef LENS_DLSSG
        else if (frame>=146 && frame<186) {
            const ImVec2 controls[]{p.nativePoint,p.nativeTwoPoint,p.nativeParallelPoint,p.nativeAdaptivePoint,
                                    p.budgetPoint,p.nativeParallelPoint,p.budgetPoint,p.nativeAdaptivePoint,
#ifdef LENS_LOCAL_FG
                                    p.localPoint,p.sixPoint
#else
                                    p.state.fsrAvailable ? p.fsrPoint : p.offPoint
#endif
            };
            const auto offset=frame-146;
            if (offset/4>=int(std::size(controls))) return;
            move(controls[offset/4]);
            io.AddMouseButtonEvent(0,offset%4==1);
        }
#endif
        else if ((frame>=190 && frame<194) || (frame>=198 && frame<218)) {
            const auto clickFrame=frame<194 ? frame-190 : frame-198;
            const ImVec2 controls[]{p.cadencePoint,p.priorityPoint,p.calibrationPoint,p.cadencePoint,p.calibrationPoint};
            move(frame<194 ? p.duplicationPoint : controls[clickFrame/4]);
            io.AddMouseButtonEvent(0,clickFrame%4==1);
        }
        else if (frame>=221 && frame<249) {
            const ImVec2 controls[]{p.halfScalePoint,
#ifdef LENS_LOCAL_FG
                                    p.localPoint,p.sixPoint,p.autoPoint,
#else
                                    p.fsrPoint,p.offPoint,p.fsrPoint,
#endif
                                    p.offPoint,p.fullScalePoint,
#ifdef LENS_DLSSG
                                    p.nativePoint
#else
                                    p.offPoint
#endif
            };
            const auto clickFrame=frame-221;
            move(controls[clickFrame/4]);
            io.AddMouseButtonEvent(0,clickFrame%4==1);
        }
        else if (frame>=251 && frame<275) {
            const ImVec2 controls[]{p.srPoint,p.balancedPoint,p.fullScalePoint,p.qualityPoint,
                                    p.ultraPoint,p.halfScalePoint};
            const auto clickFrame=frame-251;
            move(controls[clickFrame/4]);
            io.AddMouseButtonEvent(0,clickFrame%4==1);
        }
        else if (frame>=278 && frame<282) {
            move(p.languagePoints[0]);
            io.AddMouseButtonEvent(0,frame==279);
        }
        else if (frame>=289 && frame<297) {
            const auto clickFrame=frame-289;
            move(clickFrame<4 ? p.detailPoint : p.srPoint);
            io.AddMouseButtonEvent(0,clickFrame%4==1);
        }
        else if (frame>=299 && frame<311) {
#ifdef LENS_LOCAL_FG
            const ImVec2 controls[]{p.localPoint,p.sixPoint,p.fsrPoint};
#else
            const ImVec2 controls[]{p.offPoint,p.fsrPoint};
#endif
            const auto clickFrame=frame-299;
            if (clickFrame/4>=int(std::size(controls))) return;
            move(controls[clickFrame/4]);
            io.AddMouseButtonEvent(0,clickFrame%4==1);
        }
        else if (frame>=314 && frame<318) {
            move(p.languagePoints[1]);
            io.AddMouseButtonEvent(0,frame==315);
        }
#ifdef LENS_LOCAL_FG
        else if (frame>=326 && frame<330) {
            move(p.localPoint);
            io.AddMouseButtonEvent(0,frame==327);
        }
#endif
        else if (frame>=330 && frame<334) {
            move(p.offPoint);
            io.AddMouseButtonEvent(0,frame==331);
        }
        else if (frame>=337 && frame<357) {
            const ImVec2 controls[]{p.autoHudPoint,p.featureToggles[2],p.languagePoints[0],
                                    p.featureToggles[2],p.autoHudPoint};
            const auto clickFrame=frame-337;
            // Move off the language button before the documentation capture.
            if (frame==348) move({1,1});
            else move(controls[clickFrame/4]);
            io.AddMouseButtonEvent(0,clickFrame%4==1);
        }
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
        if (frame==11) p.reveal=Panel::Reveal::Hud;
        if (frame==13) p.reveal=Panel::Reveal::None;
        if (frame==36) p.reveal=Panel::Reveal::Top;
        if (frame==38) p.reveal=Panel::Reveal::None;
        if (frame==23) {
            const auto& b=s.hud[0];
#ifdef LENS_OPTICAL
            if (!s.optical) throw std::runtime_error("Optical Flow toggle did not respond");
#endif
            if (!s.stabilize || !s.protectHud || s.autoHud || !p.editHud || p.drawing ||
                std::abs(b.x0-.07f)>.005f || std::abs(b.y0-.74f)>.005f ||
                std::abs(b.x1-.32f)>.005f || std::abs(b.y1-.92f)>.005f)
                throw std::runtime_error("Effect controls or HUD drag failed");
            log<<"HUD grid drag OK "<<b.x0<<" "<<b.y0<<" "<<b.x1<<" "<<b.y1<<'\n';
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
            p.settings.model.fast=true;
            p.settings.hudCount=2;
            p.settings.autoHud=true;
            p.settings.hud[1]={.1f,.2f,.3f,.4f};
            p.settings.autoScale=p.settings.halfRate=true;
            p.settings.targetFps=120;
            p.settings.mfg=6;
#ifdef LENS_DLSSG
            p.settings.nativeMultiplier=2;
            p.settings.nativeAdaptive=p.settings.nativeParallel=true;
#endif
            p.settings.decoupled=true;
            p.settings.preferDuplication=p.settings.adaptiveCadence=p.settings.autoCalibrate=true;
            p.settings.motionPriority=true;
            p.settings.superResolution=true;
            p.settings.fsr=false;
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
                p.extreme || p.editHud || p.hudIndex || s.autoHud || !s.effect || s.livePasses!=1 || !p.showStats ||
                s.compareLive || s.referencePass || s.comparison!=Comparison{} ||
                s.preferDuplication || s.adaptiveCadence || s.autoCalibrate || s.motionPriority || s.superResolution ||
                s.autoScale || s.halfRate || s.targetFps!=60 || s.mfg!=1 || s.decoupled || s.generationBudgetMs)
                throw std::runtime_error("Reset failed to restore defaults or modified profiles or language");
            checkFsrRequest(p);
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
            if (!s.autoScale || !s.halfRate || s.targetFps!=120 || s.mfg!=profileFactor ||
                s.fsr!=profileFsr || s.livePasses!=1 || s.scale!=1.f)
                throw std::runtime_error("Compact performance controls did not preserve the pass count and scale");
            p.renderer.screenshot(p.root/"local"/std::format("rate-fr-{}.png",GetCurrentProcessId()));
            log<<"Compact Auto scale, Half Rate and 120 FPS selected independently\n";
            p.revealExperiments=true;
        }
        if (frame==100) p.revealExperiments=false;
        if (frame==113) {
            if (!s.asyncGpu || !s.estimatedDepth || !p.timingPoints[4].x)
                throw std::runtime_error("V2 switches or timing window unavailable");
            // A held diagnostic fixture exercises the UI without any capture.
            FrameSample sample{};
            sample.fresh=sample.presented=sample.asyncGpu=sample.estimatedDepth=true;
            sample.desktopDuplication=true;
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
            const bool hasBudget=selectedGenerator(s,p.state.fsrAvailable)!=FrameGenerator::Off;
            if (!p.decoupling() || !s.halfRate || s.generationBudgetMs!=(hasBudget ? 20 : 0) || s.mfg!=profileFactor ||
                !s.asyncGpu || !s.estimatedDepth)
                throw std::runtime_error("Decoupled rendering, retained Half Rate or MFG budget unavailable");
            p.renderer.screenshot(p.root/"local"/std::format("advanced-fr-{}.png",GetCurrentProcessId()));
        }
        if (frame==143) {
            if (!p.decoupling() || !s.halfRate || s.generationBudgetMs || s.mfg!=profileFactor || s.fsr!=profileFsr)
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
            log<<"Compact decoupled rendering, Half Rate suspension and sync fallback OK\n";
#ifdef LENS_DLSSG
            if (p.state.nativeMax>=2) {
                ++frame;
                return;
            }
        }
        if (frame==153) {
            if (s.nativeMultiplier!=2 || s.mfg!=profileFactor || s.fsr!=profileFsr ||
                selectedGenerator(s,p.state.fsrAvailable)!=FrameGenerator::Nvidia || s.nativeAdaptive || s.nativeParallel)
                throw std::runtime_error("NVIDIA 2x unavailable or generation preference lost");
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
                profile.mfg!=profileFactor || profile.fsr!=profileFsr || profile.generationBudgetMs!=20)
                throw std::runtime_error("Profile leaked NVIDIA session options or lost the MFG budget");
        }
        if (frame==169 && (s.nativeParallel || !s.nativeAdaptive || !s.decoupled))
            throw std::runtime_error("Decoupled generation changed rendering or adaptive generation");
        if (frame==177 && (s.nativeAdaptive || s.nativeParallel || s.generationBudgetMs || s.nativeMultiplier!=2))
            throw std::runtime_error("Fixed NVIDIA generation not restored");
        if (frame==185) {
            if (s.nativeMultiplier!=1 || s.mfg!=profileFactor || s.fsr!=(profileFsr && p.state.fsrAvailable))
                throw std::runtime_error("Leaving NVIDIA 2x changed the generation preference");
            log<<"Adaptive MFG, decoupled generation, budget and profile isolation OK\n";
        }
        if (frame==143 || frame==185) {
#endif
            // Exercise the remaining controls even without DLSS-G.
            frame=185;
            p.settings=Settings{};
            p.settings.halfRate=true;
            p.settings.targetFps=120;
            p.reveal=Panel::Reveal::Top;
        }
        if (frame==188) p.reveal=Panel::Reveal::None;
        if (frame==194) {
            if (!s.preferDuplication || p.streaming || p.mode==ViewMode::Track)
                throw std::runtime_error("Local DXGI option unavailable");
            p.reveal=Panel::Reveal::Calibration;
        }
        if (frame==196) p.reveal=Panel::Reveal::None;
        if (frame==201 && (!s.adaptiveCadence || s.motionPriority || s.autoCalibrate || !p.decoupling()))
            throw std::runtime_error("Adaptive cadence alone did not select decoupling");
        if (frame==205 && (!s.motionPriority || !s.adaptiveCadence || s.autoCalibrate || s.livePasses!=1))
            throw std::runtime_error("Motion priority unavailable or changed the pass limit");
        if (frame==209) {
            if (!s.adaptiveCadence || !s.motionPriority || !s.autoCalibrate || !p.decoupling() ||
                s.autoScale || s.decoupled || !s.halfRate || s.targetFps!=120)
                throw std::runtime_error("Automated controls overwrote manual settings");
            p.renderer.screenshot(p.root/"local"/std::format("calibration-fr-{}.png",GetCurrentProcessId()));
            p.settings.compareLive=true;
            if (p.decoupling()) throw std::runtime_error("Automation active during comparison");
            p.settings.compareLive=false;
        }
        if (frame==213 && (s.adaptiveCadence || !s.motionPriority || !s.autoCalibrate || !p.decoupling()))
            throw std::runtime_error("Hardware calibration alone did not select decoupling");
        if (frame==217) {
            if (s.adaptiveCadence || !s.motionPriority || s.autoCalibrate || p.decoupling() || s.autoScale ||
                !s.halfRate || s.targetFps!=120 || !s.preferDuplication)
                throw std::runtime_error("Manual performance settings not restored");
            log<<"Motion priority enabled independently and retained with adaptive cadence off\n";
            log<<"Compact DXGI, adaptive cadence and automatic calibration controls OK\n";
            p.settings=Settings{};
            p.reveal=Panel::Reveal::Top;
        }
        if (frame==220) p.reveal=Panel::Reveal::None;
        if (frame==224 && (s.scale!=.5f || s.livePasses!=1 || selectedGenerator(s)!=FrameGenerator::Off))
            throw std::runtime_error("Half-resolution preset changed generation");
#ifdef LENS_LOCAL_FG
        if (frame==228 && (s.mfg!=0 || selectedGenerator(s)!=FrameGenerator::Local))
            throw std::runtime_error("Local interpolation did not start in Auto");
        if (frame==232) {
            if (s.scale!=.5f || s.mfg!=6 || selectedGenerator(s)!=FrameGenerator::Local)
                throw std::runtime_error("Local 6x changed scale");
            p.renderer.screenshot(p.root/"local"/std::format("half-fr-{}.png",GetCurrentProcessId()));
        }
        if (frame==236 && (s.mfg!=0 || selectedGenerator(s)!=FrameGenerator::Local))
            throw std::runtime_error("Auto changed the selected engine");
#else
        if ((frame==228 || frame==236) && (s.scale!=.5f || s.mfg!=1 || selectedGenerator(s)!=activeFsr(p)))
            throw std::runtime_error("FSR availability or half-resolution preset changed");
        if (frame==232) {
            if (s.scale!=.5f || selectedGenerator(s)!=FrameGenerator::Off)
                throw std::runtime_error("Off failed to clear FSR or changed scale");
            p.renderer.screenshot(p.root/"local"/std::format("half-fr-{}.png",GetCurrentProcessId()));
        }
#endif
        if (frame==240 && (s.scale!=.5f || selectedGenerator(s)!=FrameGenerator::Off))
            throw std::runtime_error("Generation off changed scale");
        if (frame==244 && s.scale!=1.f)
            throw std::runtime_error("Native-resolution preset not restored");
        if (frame==248) {
#ifdef LENS_DLSSG
            if (p.state.nativeMax>=2) {
                if (selectedGenerator(s)!=FrameGenerator::Nvidia || s.nativeMultiplier!=2 || s.mfg!=1 || s.fsr)
                    throw std::runtime_error("NVIDIA selection affected the Off preference");
            } else if (selectedGenerator(s)!=FrameGenerator::Off)
                throw std::runtime_error("Unavailable DLSS-G selected");
            log<<"DLSS-G limit="<<p.state.nativeMax<<" error="<<p.state.nativeError<<'\n';
#endif
            log<<"50% and 100% presets, Off and backend availability OK\n";
            selectedBeforeSr=selectedGenerator(s);
            p.reveal=Panel::Reveal::Top;
            p.noticeUntil=0;
        }
        if (frame==250) p.reveal=Panel::Reveal::None;
        if (frame==254) {
            if (s.superResolution!=p.state.srAvailable || s.scale!=(p.state.srAvailable ? 2.f/3 : 1.f))
                throw std::runtime_error("SR availability check or automatic Quality preset failed");
            // Simulate loading a profile made on another machine. The user
            // must still be able to adjust scale and turn SR off.
            if (!p.state.srAvailable) p.settings.superResolution=true;
        }
        if (frame>=258 && frame<=274 && (frame-258)%4==0) {
            constexpr float scales[]{.58f,1.f,2.f/3,1.f/3,.5f};
            if (!s.superResolution || s.scale!=scales[(frame-258)/4] || s.livePasses!=1 ||
                selectedGenerator(s)!=selectedBeforeSr)
                throw std::runtime_error("SR preset changed unrelated settings or selected the wrong scale");
        }
        if (frame==276) {
            if (p.prefs.english) throw std::runtime_error("Expected French SR controls");
            p.renderer.screenshot(p.root/"local"/std::format("sr-live-fr-{}.png",GetCurrentProcessId()));
            if (!SetWindowPos(p.window,nullptr,0,0,initialPanel.right-initialPanel.left,
                              initialPanel.bottom-initialPanel.top,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOMOVE))
                throw std::runtime_error("Cannot restore full-size panel");
        }
        if (frame==286) {
            if (!p.prefs.english || !s.superResolution || s.scale!=.5f)
                throw std::runtime_error("Language change lost Super Resolution");
            p.renderer.screenshot(p.root/"local"/std::format("sr-live-en-{}.png",GetCurrentProcessId()));
        }
        if (frame==292 && (s.superResolution || s.scale!=.5f))
            throw std::runtime_error("SR request could not be disabled without changing the scale");
        if (frame==296) {
            if (s.superResolution!=p.state.srAvailable || s.scale!=.5f ||
                selectedGenerator(s)!=selectedBeforeSr)
                throw std::runtime_error("Changing the upscaler affected scale or generation");
            log<<"SR available="<<p.state.srAvailable<<" bilingual selectors, presets and return to original detail OK\n";
        }
        if (frame==310) {
            if (!p.prefs.english || s.fsr!=p.state.fsrAvailable || s.mfg!=profileFactor ||
                selectedGenerator(s)!=(s.fsr ? FrameGenerator::Fsr :
                    profileFsr ? FrameGenerator::Off : FrameGenerator::Local) ||
                s.superResolution!=p.state.srAvailable || s.scale!=.5f)
                throw std::runtime_error("FSR 3.1 availability, generation or upscaling changed");
            // The disabled button must ignore the click. Now exercise a saved
            // request made on another machine even when the runtime is absent.
            if (!p.state.fsrAvailable) p.settings.fsr=true;
        }
        if (frame==312) {
            checkFsrRequest(p);
            p.renderer.screenshot(p.root/"local"/std::format("fsr-live-en-{}.png",GetCurrentProcessId()));
            p.persistence=true;
            p.savePreferences(true);
            p.persistence=false;
            p.noticeUntil=0;
            const auto saved=Preferences::load(p.testPreferencePath);
            const auto& profile=saved.profiles[p.prefs.slot].settings;
            if (!profile.fsr || profile.mfg!=profileFactor || profile.superResolution!=s.superResolution ||
                !saved.current.settings.fsr || !p.prefs.current.settings.fsr || !s.fsr)
                throw std::runtime_error("Saving a profile lost FSR FG or changed the session");
        }
        if (frame==318 && !SetWindowPos(p.window,nullptr,0,0,int(u(965)),int(u(685)),
                                       SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOMOVE))
            throw std::runtime_error("Cannot inspect compact FSR controls");
        if (frame==324) {
            checkFsrRequest(p);
            if (p.prefs.english || p.offPoint.x<=0 || p.fsrPoint.x<=p.offPoint.x ||
#ifdef LENS_LOCAL_FG
                p.localPoint.x<=p.offPoint.x || p.fsrPoint.x<=p.localPoint.x || p.localPoint.y!=p.offPoint.y ||
#else
                p.localPoint.x!=0 || p.localPoint.y!=0 ||
#endif
#ifdef LENS_DLSSG
                p.nativePoint.x<=p.fsrPoint.x || p.nativePoint.y!=p.offPoint.y ||
                p.nativePoint.x>=ui::GetIO().DisplaySize.x ||
#endif
                p.fsrPoint.y!=p.offPoint.y || p.fsrPoint.x>=ui::GetIO().DisplaySize.x)
                throw std::runtime_error("Invalid compact FSR layout");
            p.renderer.screenshot(p.root/"local"/std::format("fsr-live-fr-{}.png",GetCurrentProcessId()));
        }
#ifdef LENS_LOCAL_FG
        if (frame==329) {
            if (s.fsr || s.mfg!=6 || selectedGenerator(s)!=FrameGenerator::Local)
                throw std::runtime_error("Local factor lost on leaving FSR FG");
        }
#endif
        if (frame==333) {
            if (s.fsr || s.mfg!=1 || selectedGenerator(s)!=FrameGenerator::Off ||
                s.superResolution!=p.state.srAvailable || s.scale!=.5f)
                throw std::runtime_error("Off failed to clear generation or affected upscaling");
            p.persistence=true;
            p.savePreferences(true);
            p.persistence=false;
            const auto saved=Preferences::load(p.testPreferencePath);
            if (selectedGenerator(saved.current.settings)!=FrameGenerator::Off ||
                selectedGenerator(saved.profiles[p.prefs.slot].settings)!=FrameGenerator::Off)
                throw std::runtime_error("Explicit Off not restored from the session or profile");
            log<<"FSR 3.1 available="<<p.state.fsrAvailable
               <<" bilingual selection, SR, FSR and Off profile round trips OK\n";
            p.reveal=Panel::Reveal::Hud;
        }
        if (frame==336) p.reveal=Panel::Reveal::None;
        if (frame==340 || frame==352) {
            if (!s.autoHud || s.protectHud || p.editHud || p.prefs.english!=(frame==352))
                throw std::runtime_error("Auto HUD requires manual regions or launched the editor");
            p.renderer.screenshot(p.root/"local"/std::format("auto-hud-{}-{}.png",
                                  p.prefs.english ? "en" : "fr",GetCurrentProcessId()));
        }
        if (frame==347) p.noticeUntil=0;
        if (frame==344 || frame==348) {
            if (!s.autoHud || !s.protectHud || !p.editHud || p.prefs.english!=(frame==348))
                throw std::runtime_error("Manual HUD regions and auto protection cannot coexist");
            if (frame==348)
                p.renderer.screenshot(p.root/"local"/std::format("hud-editor-en-{}.png",GetCurrentProcessId()));
        }
        if (frame==356) {
            if (s.autoHud || s.protectHud || p.editHud || !s.effect || s.hud!=Settings{}.hud)
                throw std::runtime_error("Auto HUD toggle altered regions or effect");
            log<<"Compact English and French auto HUD and manual regions independent, reset OK\n";
            log<<"PASS\n";
            p.close=true;
        }
        ++frame;
    }
};
