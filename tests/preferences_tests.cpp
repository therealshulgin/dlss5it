#include "preferences.hpp"
#include "live_controls.hpp"
#include "nr_size.hpp"
#include <iostream>

using namespace lens;
namespace {
void require(bool ok,const char* text) {
    if (!ok) throw std::runtime_error(text);
}
template<typename Operation>
void reject(Operation operation) {
    try { operation(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error("Expected failure");
}

void generators() {
    Preferences prefs;
    auto& s=prefs.current.settings;
    require(s.fsr && selectedGenerator(s)==FrameGenerator::Fsr &&
            selectedGenerator(s,false)==FrameGenerator::Off,"FSR is not the default or failed to fall back");
    for (const auto& p:prefs.profiles)
        require(p.settings.fsr && p.settings.mfg==1,"Unexpected factory profile");
    s.generationBudgetMs=20;
    s.superResolution=true;
    auto active=s;
    applyGeneratorSelection(active,false);
    require(!active.fsr && active.mfg==1 && s.fsr,"Missing FSR leaked or erased preference");
    selectGenerator(s,FrameGenerator::Off,2,false);
    require(!s.fsr && !Preferences::decode(prefs.encode()).current.settings.fsr,"Cannot persist Off");
    selectGenerator(s,FrameGenerator::Fsr,1,false);
    require(selectedGenerator(s)==FrameGenerator::Off,"Unavailable FSR selected");
    for (int legacy:{0,2,3,4,5,6}) {
        auto stale=s;
        stale.mfg=legacy;
        require(selectedGenerator(stale)==FrameGenerator::Fsr &&
                selectedGenerator(stale,false)==FrameGenerator::Off,"Legacy local factor still works in release");
        applyGeneratorSelection(stale);
        require(stale.fsr && stale.mfg==1,"Legacy request reached the local renderer");
    }
    selectGenerator(s,FrameGenerator::Fsr,1,true);
    selectGenerator(s,FrameGenerator::Local,2,true);
    require(s.fsr && s.mfg==1 && s.superResolution,"Local FG selectable in release");
    active=s;
    applyGeneratorSelection(active);
    require(active.fsr && active.mfg==1 && active.generationBudgetMs==20 && active.superResolution,
            "FSR changed budget, resolution or factor");
    selectGenerator(s,FrameGenerator::Nvidia,1,true);
    require(selectedGenerator(s)==FrameGenerator::Fsr,"Unavailable DLSS-G cleared FSR");
#ifdef LENS_DLSSG
    selectGenerator(s,FrameGenerator::Nvidia,2,true);
    require(s.fsr && s.nativeMultiplier==2 && selectedGenerator(s)==FrameGenerator::Nvidia,
            "NVIDIA did not override FSR");
    s.nativeParallel=s.nativeAdaptive=true;
    active=s;
    applyGeneratorSelection(active);
    require(!active.fsr && active.mfg==1 && active.nativeMultiplier==2 && active.nativeAdaptive &&
            active.nativeParallel,"Concurrent FSR while NVIDIA active");
    require(selectedGenerator(Preferences::decode(prefs.encode()).current.settings)==FrameGenerator::Fsr,
            "NVIDIA session changed the saved FSR choice");
    selectGenerator(s,FrameGenerator::Fsr,2,true);
    active=s;
    applyGeneratorSelection(active);
    require(active.fsr && active.nativeMultiplier==1 && !active.nativeParallel && !active.nativeAdaptive &&
            active.mfg==1,"Worker received concurrent generators");
#endif
}

void indicators() {
    Settings settings;
    Status s;
    s.live=s.firstFrame=true;
    s.livePasses=3;
    s.decoupled=true;
    auto verify=[&](bool processed) {
        require(effectIndicator(ViewMode::Track,settings,s)==processed &&
                effectIndicator(ViewMode::Monitor,settings,s)==processed &&
                !effectIndicator(ViewMode::Free,settings,s),"Incorrect effect badge");
        require(showIndicators(s,true,true,false),"Effect badge suppressed independent FPS metrics");
    };
    verify(false);            // raw while the first detached job is running
    s.corrected=true;
    verify(true);             // exact result on an unchanged capture
    s.correctionAgeMs=150;
    s.reused=true;
    verify(true);
    s.corrected=s.reused=false;
    verify(false);            // expired correction, pass count still nonzero
    s.decoupled=false;
    s.frozen=true;
    verify(true);             // synchronous freeze has no detached correction
    s.presentRejected=true;
    verify(false);
    s.presentRejected=false;
    s.sizeBlocked=true;
    verify(false);
    s.sizeBlocked=false;
    s.livePasses=0;
    verify(false);
    s.livePasses=1;
    settings.effect=false;
    verify(false);
    std::cout<<"Effect badge, raw/expired, synchronous freeze, rejected flip and FPS isolation OK\n";
}
}

int main() try {
    generators();
    indicators();
    // A suspended full-screen underlay has no first frame, but Back must
    // still work. Lock and Freeze keep their own readiness requirements.
    constexpr LiveControls suspended(ViewMode::Monitor,false);
    static_assert(suspended.switchFullscreen && !suspended.lockOrHide && !suspended.freeze);
    static_assert(!LiveControls(ViewMode::Free,false).switchFullscreen);
    static_assert(LiveControls(ViewMode::Track,false).switchFullscreen);
    static_assert(LiveControls(ViewMode::Free,true).freeze);
    Status state;
    state.exportError="PNG failed";
    require(showIndicators(state,true,true,false),"Export failure hid indicators");
    require(!showIndicators(state,false,true,false) && !showIndicators(state,true,false,false)
        && !showIndicators(state,true,true,true),"Indicators shown without a visible stable frame");
    state.error="Capture failed";
    require(!showIndicators(state,true,true,false),"Capture failure still showed indicators");

    // The suspect dimensions are tested entirely on CPU. Exercise the
    // same rounding as the panel including the threshold at 64.5 pixels.
    for (const auto size : {workingSize(480,320,.125f),workingSize(515,515,.125f),NrSize{64,64}})
        reject([&]{size.requireSupported();});
    workingSize(516,320,.125f).requireSupported();
    workingSize(320,516,.125f).requireSupported();
    require(workingSize(1920,1080,.125f).width==240,"Unexpected 1080p minimum");
    for (unsigned w=64; w<=1024; ++w) {
        for (const float ceiling:{.125f,.5f,.66f,.875f,1.f}) {
            if (workingSize(w,64,ceiling).blocked()) continue;
            const auto desired=std::min(ceiling,.5f);
            const auto scale=safeAutoScale(w,64,desired,ceiling);
            require(scale>=desired && scale<=ceiling,"Automatic scale exceeded ceiling");
            workingSize(w,64,scale).requireSupported();
            workingSize(64,w,scale).requireSupported();
        }
    }
    require(Shortcut{}.valid() && Shortcut{}.label()=="Ctrl + Alt + E","Default effect shortcut");
    for (unsigned key=VK_F1; key<=VK_F24; ++key)
        require(Shortcut{key,0}.valid()==(key!=VK_F12),"Function key policy");
    for (const auto key : {'X','L','F','C',char(VK_PRIOR),char(VK_NEXT)})
        require(!Shortcut{unsigned(key),MOD_CONTROL|MOD_ALT}.valid() &&
                Shortcut{unsigned(key),0}.valid(),"Conflict only with the full combination");
    require(Shortcut{VK_NUMPAD0,0}.label()=="Num 0" && Shortcut{'0',0}.label()=="0" &&
            Shortcut{VK_NUMPAD9,MOD_SHIFT}.label(false)=="Maj + Num 9" &&
            Shortcut{VK_HOME,MOD_CONTROL}.label(false)=="Ctrl + Début" &&
            Shortcut{VK_F24,MOD_CONTROL|MOD_SHIFT}.label()=="Ctrl + Shift + F24" &&
            Shortcut{VK_DELETE,0}.label()=="Del","Effect shortcut labels");
    for (const auto shortcut : {Shortcut{VK_F12,MOD_SHIFT}, Shortcut{0,0}, Shortcut{VK_ESCAPE,0},
            Shortcut{VK_CONTROL,0}, Shortcut{VK_LWIN,0}, Shortcut{VK_RBUTTON,0},
            Shortcut{'E',MOD_WIN}, Shortcut{'E',MOD_NOREPEAT}, Shortcut{VK_F4,MOD_ALT},
            Shortcut{VK_TAB,MOD_ALT|MOD_SHIFT}, Shortcut{VK_DELETE,MOD_ALT|MOD_CONTROL},
            Shortcut{VK_SPACE,MOD_ALT}, Shortcut{VK_RETURN,MOD_ALT}, Shortcut{256,0}})
        require(!shortcut.valid(),"Rejected effect shortcut");
    auto root = fs::temp_directory_path() / ("DLSS5IT-preferences-" + std::to_string(GetCurrentProcessId())
                                            + "-" + std::to_string(GetTickCount64()));
    require(fs::create_directory(root),"Temporary directory");
    const auto path = root / L"préférences.txt";
    Preferences config = Preferences::load(path);
    require(!fs::exists(path) && config.english && config.current.settings.livePasses==1 &&
            config.shortcut==Shortcut{} && config.indicator==Indicator::Right && !config.showEffect && !config.metrics &&
            config.profiles[1].settings.livePasses==10 && config.profiles[2].extended,"Factory settings");
    const auto defaultPerformance=[](const Settings& s) {
        return !s.autoScale && s.targetFps==60 && !s.halfRate && s.mfg==1 && s.fsr &&
               !s.decoupled && s.generationBudgetMs==0 &&
               !s.preferDuplication && !s.adaptiveCadence && !s.autoCalibrate && !s.motionPriority &&
               !s.superResolution && !s.autoHud && !s.model.fast;
    };
    require(defaultPerformance(config.current.settings),"Unexpected default performance settings");
    config.save(path);
    require(Preferences::load(path).english,"English saved");
    config.english = false;
    config.slot = 2;
    config.mode = ViewMode::Track;
    config.direct = false;
    config.stats = false;
    config.comparison = 2;
    config.manual = {-3210,-10,-1920,710};
    config.shortcut={VK_F8,0};
    config.indicator=Indicator::Right;
    config.showEffect=true;
    config.current.extended = true;
    auto& s = config.current.settings;
    s.temporal = s.compareLive = s.motion = s.liveLoop = true;
    s.effect = false;
    s.liveBeta = .87f; s.gain = 4; s.feedback = .875f;
    s.livePasses = 100; s.hz = 60; s.count = 50;
    s.model.style = 2; s.model.mask = 0; s.model.fast = true;
    s.model.intensity = 10; s.model.tone = 5; s.model.structure = 7;
    s.scale = 1.f/3; s.split = .7f;
    s.autoScale=s.halfRate=true;
    s.targetFps=120;
    s.mfg=6;
    s.asyncGpu=s.estimatedDepth=true;
    s.decoupled=true;
    s.generationBudgetMs=20;
    s.preferDuplication=s.adaptiveCadence=s.autoCalibrate=true;
    s.motionPriority=true;
    s.superResolution=true;
    s.fsr=true;
    s.comparison.view=CompareView::Difference;
    s.comparison.amplify=16.f;
    s.comparison.zoom=16.f;
    s.comparison.centerX=0.f;
    s.comparison.centerY=1.f;
    s.referencePass=99;
    s.optical = s.opticalQuality = s.stabilize = s.protectHud = s.autoHud = true;
    s.stability=.35f;
    s.hudCount=4;
    s.hud={{{0,0,.2f,.2f},{.8f,0,1,.2f},{.1f,.88f,.4f,1},{.55f,.81f,.99f,.97f}}};
    config.profiles[2] = config.current;
    config.profiles[2].settings.autoHud = false;
    config.profiles[1].settings.autoHud = true;
    config.profiles[2].settings.model.fast = false;
    config.profiles[1].settings.model.fast = true;
    config.profiles[1].settings.scale = .125f;
    config.profiles[1].settings.targetFps = 30;
    config.profiles[1].settings.halfRate = true;
    config.profiles[1].settings.mfg = 0;
    config.profiles[1].settings.generationBudgetMs = 8;
    config.profiles[1].settings.adaptiveCadence = true;
    config.profiles[2].settings.generationBudgetMs = 100;
    config.profiles[2].settings.adaptiveCadence = false;
    config.profiles[1].settings.comparison.view=CompareView::Pair;
    config.profiles[1].settings.comparison.amplify=1.f;
    config.profiles[1].settings.comparison.zoom=2.125f;
    config.profiles[1].settings.referencePass=3;
    config.profiles[0].settings.hz = 1;
    config.save(path);
    const auto expected = config.encode();
    auto loaded = Preferences::load(path);
    require(!loaded.english && loaded.encode()==expected && loaded.current.settings.scale==s.scale &&
            loaded.current.settings.autoScale && loaded.current.settings.halfRate &&
            loaded.current.settings.asyncGpu && loaded.current.settings.estimatedDepth &&
            loaded.current.settings.decoupled && loaded.current.settings.generationBudgetMs==20 &&
            loaded.current.settings.preferDuplication && loaded.current.settings.adaptiveCadence &&
            loaded.current.settings.autoCalibrate && loaded.current.settings.motionPriority &&
            loaded.current.settings.superResolution && loaded.profiles[2].settings.superResolution &&
            loaded.current.settings.fsr && loaded.profiles[2].settings.fsr &&
            loaded.current.settings.autoHud && loaded.current.settings.protectHud &&
            loaded.profiles[1].settings.autoHud && !loaded.profiles[1].settings.protectHud &&
            !loaded.profiles[2].settings.autoHud && loaded.profiles[2].settings.protectHud &&
            loaded.current.settings.model.fast && loaded.profiles[1].settings.model.fast &&
            !loaded.profiles[2].settings.model.fast &&
            !loaded.profiles[1].settings.superResolution &&
            loaded.current.settings.targetFps==120 && loaded.current.settings.mfg==6 &&
            defaultPerformance(loaded.profiles[0].settings) &&
            loaded.profiles[2].settings.decoupled && loaded.profiles[2].settings.generationBudgetMs==100 &&
            loaded.profiles[2].settings.preferDuplication && !loaded.profiles[2].settings.adaptiveCadence &&
            loaded.profiles[2].settings.autoCalibrate && loaded.profiles[2].settings.motionPriority &&
            !loaded.profiles[1].settings.decoupled && loaded.profiles[1].settings.generationBudgetMs==8 &&
            !loaded.profiles[1].settings.preferDuplication && loaded.profiles[1].settings.adaptiveCadence &&
            !loaded.profiles[1].settings.autoCalibrate && !loaded.profiles[1].settings.motionPriority &&
            loaded.profiles[1].settings.targetFps==30 && loaded.profiles[1].settings.halfRate &&
            !loaded.profiles[1].settings.autoScale && loaded.profiles[1].settings.mfg==0 &&
            loaded.current.settings.comparison==s.comparison && loaded.current.settings.referencePass==99 &&
            loaded.current.settings.feedback==s.feedback &&
            loaded.profiles[1].settings.comparison==config.profiles[1].settings.comparison &&
            loaded.profiles[1].settings.referencePass==3 && !loaded.profiles[0].settings.referencePass &&
            loaded.mode==ViewMode::Track && EqualRect(&loaded.manual,&config.manual) &&
            loaded.shortcut==config.shortcut && loaded.indicator==Indicator::Right &&
            loaded.showEffect && !loaded.metrics &&
            loaded.profiles[0].settings.hz==1 && loaded.profiles[2].settings.livePasses==100,
            "Profiles and last session");
    loaded.mode = ViewMode::Monitor;
    loaded.shortcut={'G',MOD_CONTROL|MOD_SHIFT};
    loaded.indicator=Indicator::Left;
    loaded.showEffect=false;
    loaded.metrics=true;
    const auto monitor=Preferences::decode(loaded.encode());
    require(monitor.mode==ViewMode::Monitor && monitor.indicator==Indicator::Left &&
            monitor.shortcut==loaded.shortcut && !monitor.showEffect && monitor.metrics,
            "Monitor mode with modified shortcut and independent frame metrics");
    loaded.showEffect=true;
    require(Preferences::decode(loaded.encode()).encode()==loaded.encode(),"Indicator and frame metrics together");
    loaded.shortcut={'X',MOD_CONTROL|MOD_ALT};
    reject([&]{ loaded.save(path); });
    loaded=config;
    loaded.indicator=Indicator(3);
    reject([&]{ loaded.save(path); });
    loaded.indicator=Indicator::Off;
    reject([&]{ loaded.save(path); });
    loaded=config;
    loaded.current.extended = false;
    reject([&]{ loaded.save(path); });
    loaded = config;
    loaded.current.settings.feedback = std::numeric_limits<float>::quiet_NaN();
    reject([&]{ loaded.save(path); });
    loaded = config;
    loaded.profiles[1].settings.livePasses = 101;
    reject([&]{ loaded.save(path); });
    loaded = config;
    loaded.manual.left = LONG_MIN;
    reject([&]{ loaded.save(path); });
    reject([&]{ Preferences::decode(expected + " x"); });
    reject([&]{ Preferences::decode(expected.substr(0,expected.size()-3)); });
    reject([&]{ Preferences::decode(std::string(expected).replace(8,2,std::to_string(Preferences::formatVersion+1))); });
    const std::string header="DLSS5IT 14\n2 1 0 0 2 ";
    require(expected.starts_with(header+"0\n"),"French language marker");
    for (const char* value : {"2","-1","fr",""})
        reject([&]{ Preferences::decode(std::string(expected).replace(header.size(),1,value)); });
    const std::string shortcutLine=std::to_string(VK_F8)+" 0 2 1 0\n";
    const auto lineAt=expected.find(shortcutLine);
    require(lineAt!=std::string::npos,"Global v5 shortcut and indicator");
    for (const char* invalid : {"-1 0 2 1 0", "0 0 2 1 0", "88 3 2 1 0", "69 -1 2 1 0", "69 8 2 1 0",
                                "69 0 -1 1 0", "69 0 0 1 0", "69 0 3 1 0", "123 0 2 1 0", "69 0 2 1",
                                "69 0 2 2 0", "69 0 2 1 -1", "text", "4294967365 0 2 1 0"})
        reject([&]{ Preferences::decode(std::string(expected).replace(lineAt,shortcutLine.size()-1,invalid)); });
    const std::string controls=" 1 120 1 6 1 1 ";
    const auto offset=expected.find(controls);
    require(offset!=std::string::npos,"Performance settings");
    for (const char* invalid : {"-1 120 1 6 1 1","1 0 1 6 1 1","1 90 1 6 1 1","1 60 2 6 1 1","1 60 1 -1 1 1",
                                "1 60 1 7 1 1","1 60 1","1 60 1 1 2 0","1 60 1 1 0 -1"})
        reject([&]{ Preferences::decode(std::string(expected).replace(offset+1,controls.size()-2,invalid)); });
    const auto newFields=offset+controls.size();
    require(expected.substr(newFields,21)=="1 20 1 1 1 1 1 1 1 1\n",
            "Decoupling, generation budget, SR, FSR, auto HUD and network controls");
    for (int field : {11,13,15,17,19})
        for (const char* invalid : {"2","-1","x",""})
            reject([&]{ Preferences::decode(std::string(expected).replace(newFields+field,1,invalid)); });
    for (const char* invalid : {"2 1 1","1 -1 1","1 1 2","1 1","1 1 x"})
        reject([&]{ Preferences::decode(std::string(expected).replace(newFields+5,5,invalid)); });
    for (const char* invalid : {"2 20","-1 20","1 -1","1 1","1 7","1 101","1 2147483648","1 bad","1"})
        reject([&]{ Preferences::decode(std::string(expected).replace(newFields,4,invalid)); });
    for (int bad : {-1,1,7,101}) {
        loaded=config;
        loaded.profiles[1].settings.generationBudgetMs=bad;
        reject([&]{ loaded.save(path); });
    }
    auto oldFile=expected;
    auto defaults=config;
    size_t cursor=lineAt+shortcutLine.size();
    for (auto* p : {&defaults.current,&defaults.profiles[0],&defaults.profiles[1],&defaults.profiles[2]}) {
        const auto end=oldFile.find('\n',cursor);
        oldFile.erase(end-2,2);
        cursor=end-1;
        p->settings.model.fast=false;
    }
    oldFile.replace(8,2,"13");
    require(Preferences::decode(oldFile).encode()==defaults.encode(),"Legacy v13 keeps the full network");
    cursor=lineAt+shortcutLine.size();
    for (auto* p : {&defaults.current,&defaults.profiles[0],&defaults.profiles[1],&defaults.profiles[2]}) {
        const auto end=oldFile.find('\n',cursor);
        oldFile.erase(end-2,2);
        cursor=end-1;
        p->settings.autoHud=false;
    }
    oldFile.replace(8,2,"12");
    require(Preferences::decode(oldFile).encode()==defaults.encode(),
            "Legacy v12 retains manual regions and FSR without enabling auto HUD");
    cursor=lineAt+shortcutLine.size();
    for (auto* p : {&defaults.current,&defaults.profiles[0],&defaults.profiles[1],&defaults.profiles[2]}) {
        const auto end=oldFile.find('\n',cursor);
        oldFile.erase(end-2,2);
        cursor=end-1;
        p->settings.fsr=p->settings.mfg!=1;
    }
    oldFile.replace(8,2,"11");
    const auto v11=Preferences::decode(oldFile);
    require(v11.encode()==defaults.encode() && v11.current.settings.fsr &&
            !v11.profiles[0].settings.fsr && v11.profiles[1].settings.fsr && v11.profiles[2].settings.fsr,
            "Legacy v11 must preserve Off and migrate Auto and 6x to FSR");
    cursor=lineAt+shortcutLine.size();
    for (auto* p : {&defaults.current,&defaults.profiles[0],&defaults.profiles[1],&defaults.profiles[2]}) {
        const auto end=oldFile.find('\n',cursor);
        oldFile.erase(end-2,2);
        cursor=end-1;
        p->settings.superResolution=false;
    }
    oldFile.replace(8,2,"10");
    require(Preferences::decode(oldFile).encode()==defaults.encode(),"Legacy v10 keeps DLSS SR off");
    cursor=oldFile.find(shortcutLine)+shortcutLine.size();
    for (auto* p : {&defaults.current,&defaults.profiles[0],&defaults.profiles[1],&defaults.profiles[2]}) {
        const auto end=oldFile.find('\n',cursor);
        oldFile.erase(end-2,2);
        cursor=end-1;
        p->settings.motionPriority=false;
    }
    oldFile.replace(8,2,"9");
    require(Preferences::decode(oldFile).encode()==defaults.encode(),"Legacy v9 keeps cadence without changing passes");
    cursor=oldFile.find(shortcutLine)+shortcutLine.size();
    for (auto* p : {&defaults.current,&defaults.profiles[0],&defaults.profiles[1],&defaults.profiles[2]}) {
        const auto end=oldFile.find('\n',cursor);
        oldFile.erase(end-6,6);
        cursor=end-5;
        p->settings.preferDuplication=p->settings.adaptiveCadence=p->settings.autoCalibrate=false;
    }
    const auto v8=Preferences::decode(std::string(oldFile).replace(8,1,"8"));
    require(v8.encode()==defaults.encode(),"Legacy v8 retains previous capture, cadence and scale");
    for (const std::string tail : {" 1 20\n"," 0 0\n"," 0 8\n"," 1 100\n"})
        oldFile.erase(oldFile.find(tail),tail.size()-1);
    for (auto* p : {&defaults.current,&defaults.profiles[0],&defaults.profiles[1],&defaults.profiles[2]}) {
        p->settings.decoupled=false;
        p->settings.generationBudgetMs=0;
    }
    const auto v7=Preferences::decode(std::string(oldFile).replace(8,1,"7"));
    require(v7.encode()==defaults.encode(),"Legacy v7 profiles keep original scheduling");
    cursor=oldFile.find(shortcutLine)+shortcutLine.size();
    for (auto* p : {&defaults.current,&defaults.profiles[0],&defaults.profiles[1],&defaults.profiles[2]}) {
        const auto end=oldFile.find('\n',cursor);
        oldFile.erase(end-4,4);
        cursor=end-3;
        p->settings.asyncGpu=p->settings.estimatedDepth=false;
    }
    const auto v6=Preferences::decode(std::string(oldFile).replace(8,1,"6"));
    require(v6.encode()==defaults.encode(),"Legacy v6 profiles must keep both V2 experiments off");
    for (const std::string tail : {" 1 120 1 6\n"," 0 60 0 1\n"," 0 30 1 0\n"," 1 120 1 6\n"})
        oldFile.erase(oldFile.find(tail),tail.size()-1);
    const auto v5=Preferences::decode(std::string(oldFile).replace(8,1,"5"));
    for (auto* p : {&defaults.current,&defaults.profiles[0],&defaults.profiles[1],&defaults.profiles[2]}) {
        p->settings.autoScale=p->settings.halfRate=false;
        p->settings.targetFps=60;
        p->settings.mfg=1;
        p->settings.fsr=true;
    }
    require(v5.encode()==defaults.encode(),"Legacy v5 profiles retain shortcut, indicators and manual rendering");
    const auto v4=Preferences::decode(oldFile.erase(oldFile.find(shortcutLine),shortcutLine.size()).replace(8,1,"4"));
    defaults.shortcut=Shortcut{};
    defaults.indicator=Indicator::Right;
    defaults.showEffect=defaults.metrics=false;
    require(v4.encode()==defaults.encode(),"Legacy v4 profiles retained with default shortcut and indicator");
    loaded=config;
    loaded.current.settings.hudCount=5;
    reject([&]{ loaded.encode(); });
    loaded=config;
    loaded.current.settings.hud[1].x0=1;
    reject([&]{ loaded.encode(); });
    loaded=config;
    loaded.current.settings.stability=-.01f;
    reject([&]{ loaded.encode(); });
    const std::string fields=" 2 16 16 0 1 99 ";
    const auto at=expected.find(fields);
    require(at!=std::string::npos,"Version 4 comparison fields");
    for (const char* invalid : {"-1 16 16 0 1 99", "3 16 16 0 1 99", "2 0 16 0 1 99", "2 17 16 0 1 99",
                                "2 16 0 0 1 99", "2 16 17 0 1 99", "2 16 16 -0.1 1 99", "2 16 16 0 1.1 99",
                                "2 16 16 0 1 -1", "2 16 16 0 1 100", "2 16 16 0 1"})
        reject([&]{ Preferences::decode(std::string(expected).replace(at+1,fields.size()-2,invalid)); });
    loaded=config;
    loaded.profiles[1].settings.comparison.zoom=std::numeric_limits<float>::quiet_NaN();
    reject([&]{ loaded.encode(); });
    const std::string base="0 1 1 1 0 1 0.25 1 0.5 0.5 10 5 5 1 0 1 1 0 0.5";
    const auto v1row=base+"\n";
    auto legacy=Preferences::decode("DLSS5IT 1\n1 2 1 1 1\n0 0 0 0\n"+v1row+v1row+v1row+v1row+"end\n");
    const auto& old=legacy.current.settings;
    require(legacy.english && old.motion && old.livePasses==5 && !old.optical && !old.stabilize && !old.protectHud &&
            old.feedback==1.f && legacy.profiles[2].settings.feedback==1.f &&
            legacy.profiles[2].settings.temporal && legacy.mode==ViewMode::Monitor,"Legacy profiles");
    const auto row=base+" 1 0 1 0.75 1 2 0 0 0.3 0.2 0.4 0.6 1 1\n";
    const auto body="-3210 -10 -1920 710\n"+row+row+row+row+"end\n";
    auto v2=Preferences::decode("DLSS5IT 2\n2 1 0 0 2\n"+body);
    auto v3=Preferences::decode("DLSS5IT 3\n2 1 0 0 2 0\n"+body);
    for (const auto* item : {&legacy,&v2,&v3})
        require(defaultPerformance(item->current.settings) && item->shortcut==Shortcut{} && item->indicator==Indicator::Right && !item->showEffect &&
                !item->metrics,"Legacy shortcut defaults");
    require(v2.english && !v3.english,"Legacy language preference");
    v2.english=false;
    require(v2.encode()==v3.encode() && v3.slot==2 && !v3.stats && v3.mode==ViewMode::Track &&
            EqualRect(&v3.manual,&config.manual),"Legacy geometry and session");
    for (const auto* profile : {&v3.current,&v3.profiles[0],&v3.profiles[1],&v3.profiles[2]}) {
        const auto& item=profile->settings;
        require(item.feedback==1.f && item.comparison==Comparison{} && item.referencePass==0 &&
                item.protectHud && item.hudCount==2 && item.hud[1].y0==.6f &&
                item.livePasses==5 && item.optical && item.opticalQuality,"Legacy Live settings");
    }
    require(Preferences::decode(v3.encode()).encode()==v3.encode(),"Migrated round trip");
    reject([&]{ Preferences::decode(header+"0\n"+body); });
    reject([&]{ Preferences::decode(std::string(expected).replace(10,1,"-1")); });
    reject([&]{ Preferences::decode(std::string(expected).replace(12,1,"3")); });
    require(Preferences::load(path).encode()==expected,"Validation protects previous settings");
    const auto lock = CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL,nullptr);
    require(lock!=INVALID_HANDLE_VALUE,"Simulate locked target");
    reject([&]{ Preferences{}.save(path); });
    CloseHandle(lock);
    require(Preferences::load(path).encode()==expected,"Atomic replacement");
    std::ofstream(path,std::ios::binary) << expected << std::string(8192,' ');
    reject([&]{ Preferences::load(path); });
    require(fs::remove(path) && fs::remove(root),"Temporary file cleanup");
    std::cout << "Preferences OK: v1-v13 migration, network choice, independent auto HUD, FSR default and fallback, Super Resolution, DXGI, calibration, adaptive cadence, decoupled rendering, generation budget, shortcut, indicator, Live comparisons, geometry, malformed data, atomic writes\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "FAIL " << e.what() << '\n';
    return 1;
}
