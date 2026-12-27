#include "preferences.hpp"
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
}

int main() try {
    auto root = fs::temp_directory_path() / ("DLSS5IT-preferences-" + std::to_string(GetCurrentProcessId())
                                            + "-" + std::to_string(GetTickCount64()));
    require(fs::create_directory(root),"Temporary directory");
    const auto path = root / L"préférences.txt";
    Preferences config = Preferences::load(path);
    require(!fs::exists(path) && config.english && config.current.settings.livePasses==1 &&
            config.profiles[1].settings.livePasses==10 && config.profiles[2].extended,"Factory settings");
    config.save(path);
    require(Preferences::load(path).english,"English saved");
    config.english = false;
    config.slot = 2;
    config.mode = ViewMode::Track;
    config.direct = false;
    config.stats = false;
    config.comparison = 2;
    config.manual = {-3210,-10,-1920,710};
    config.current.extended = true;
    auto& s = config.current.settings;
    s.temporal = s.compareLive = s.motion = s.liveLoop = true;
    s.effect = false;
    s.liveBeta = .87f; s.gain = 4; s.feedback = .875f;
    s.livePasses = 100; s.hz = 60; s.count = 50;
    s.model.style = 2; s.model.mask = 0;
    s.model.intensity = 10; s.model.tone = 5; s.model.structure = 7;
    s.scale = 1.f/3; s.split = .7f;
    s.comparison.view=CompareView::Difference;
    s.comparison.amplify=16.f;
    s.comparison.zoom=16.f;
    s.comparison.centerX=0.f;
    s.comparison.centerY=1.f;
    s.referencePass=99;
    s.optical = s.opticalQuality = s.stabilize = s.protectHud = true;
    s.stability=.35f;
    s.hudCount=4;
    s.hud={{{0,0,.2f,.2f},{.8f,0,1,.2f},{.1f,.88f,.4f,1},{.55f,.81f,.99f,.97f}}};
    config.profiles[2] = config.current;
    config.profiles[1].settings.scale = .125f;
    config.profiles[1].settings.comparison.view=CompareView::Pair;
    config.profiles[1].settings.comparison.amplify=1.f;
    config.profiles[1].settings.comparison.zoom=2.125f;
    config.profiles[1].settings.referencePass=3;
    config.profiles[0].settings.hz = 1;
    config.save(path);
    const auto expected = config.encode();
    auto loaded = Preferences::load(path);
    require(!loaded.english && loaded.encode()==expected && loaded.current.settings.scale==s.scale &&
            loaded.current.settings.comparison==s.comparison && loaded.current.settings.referencePass==99 &&
            loaded.current.settings.feedback==s.feedback &&
            loaded.profiles[1].settings.comparison==config.profiles[1].settings.comparison &&
            loaded.profiles[1].settings.referencePass==3 && !loaded.profiles[0].settings.referencePass &&
            loaded.mode==ViewMode::Track && EqualRect(&loaded.manual,&config.manual) &&
            loaded.profiles[0].settings.hz==1 && loaded.profiles[2].settings.livePasses==100,
            "Profiles and last session");
    loaded.mode = ViewMode::Monitor;
    require(Preferences::decode(loaded.encode()).mode==ViewMode::Monitor,"Monitor mode");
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
    reject([&]{ Preferences::decode(std::string(expected).replace(8,1,"5")); });
    const std::string header="DLSS5IT 4\n2 1 0 0 2 ";
    require(expected.starts_with(header+"0\n"),"French language marker");
    for (const char* value : {"2","-1","fr",""})
        reject([&]{ Preferences::decode(std::string(expected).replace(header.size(),1,value)); });
    loaded=config;
    loaded.current.settings.hudCount=5;
    reject([&]{ loaded.encode(); });
    loaded=config;
    loaded.current.settings.hud[1].x0=1;
    reject([&]{ loaded.encode(); });
    loaded=config;
    loaded.current.settings.stability=-.01f;
    reject([&]{ loaded.encode(); });
    const std::string fields=" 2 16 16 0 1 99\n";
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
    std::cout << "Preferences OK: v1-v3 migration, Live comparisons, geometry, malformed data, atomic writes\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "FAIL " << e.what() << '\n';
    return 1;
}
