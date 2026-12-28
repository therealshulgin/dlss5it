#include "app_profiles.hpp"
#include <iostream>

namespace {
using namespace lens;
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
template<class F> void reject(F attempt) {
    try { attempt(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error("Expected failure");
}

void exercise(const fs::path& local) {
    const auto a=ApplicationId::fromPath(L"C:\\Émulation\\One\\Game.exe");
    const auto again=ApplicationId::fromPath(L"c:/émulation/one/GAME.EXE");
    const auto b=ApplicationId::fromPath(L"C:\\Émulation\\Two\\Game.exe");
    const auto other=ApplicationId::fromPath(L"C:\\Player.exe");
    require(a && a==again && a!=b && a.name()=="Game.exe","Wrong executable identity");
    require(!AppWindow::inspect(nullptr).identify(),"A desktop capture inferred an app");
    require(!ApplicationId::fromPath(L"") && !ApplicationId::fromPath(L"C:\\dir\\"),
            "Empty identity accepted");
    require(a.file(local).stem().native().size()==64 && a.file(local).parent_path()==local/"app-profiles",
            "Identity was not stored as a fixed local digest");
    AppProfiles links;
    Preferences prefs;
    prefs.english=false;
    prefs.mode=ViewMode::Monitor;
    prefs.manual={20,20,530,320};
    prefs.slot=2;
    prefs.profiles[2].settings.livePasses=27;
    const auto original=prefs.encode();
    const auto base=AppProfile::from(prefs);
    auto one=base;
    auto& settings=one.current.settings;
    settings.scale=.5f;
    settings.livePasses=4;
    settings.autoScale=settings.halfRate=settings.optical=settings.stabilize=true;
    settings.mfg=6;
    settings.asyncGpu=settings.estimatedDepth=true;
    settings.decoupled=true;
    settings.generationBudgetMs=20;
    settings.protectHud=true;
    settings.hudCount=2;
    settings.hud[1]={.4f,.3f,.6f,.7f};
    one.shortcut={VK_F8,0};
    one.indicator=Indicator::Left;
    one.metrics=one.showEffect=true;
    auto two=base;
    two.current.settings.livePasses=18;
    two.shortcut={VK_F9,MOD_SHIFT};

    reject([&]{links.link(local,one);});
    require(!links.select(local,a,base) && !links.linked() && fs::is_empty(local),
            "Selecting a source created a profile");
    links.link(local,one);
    require(links.forDisk(prefs).encode()==original,"First link leaked the game's settings to global defaults");
    require(!links.select(local,again,two),"Reapplied a profile after a move");
    auto record=Preferences::load(a.file(local));
    require(record.english && !record.manual.right && record.slot==0 &&
            record.profiles[2].settings.livePasses==20,"Saved unrelated session data");
    require(links.select(local,b,two)->current.settings.livePasses==1,
            "Session settings not restored on switching to an unlinked title");
    links.link(local,two);
    std::cout<<"Explicit association and separate profiles for equal executable names OK\n";

    // A new session selects independently. A later manual adjustment stays
    // in the panel until the user chooses Update or Reload.
    AppProfiles session;
    const auto first=session.select(local,again,base);
    require(first && session.linked() && first->shortcut==one.shortcut && first->metrics &&
            first->showEffect && first->indicator==Indicator::Left,"Profile did not survive restart");
    const auto& s=first->current.settings;
    require(s.livePasses==4 && s.hudCount==2 && s.hud==settings.hud && s.protectHud &&
            s.autoScale && s.targetFps==60 && s.mfg==6 && s.optical && s.stabilize && s.halfRate &&
            s.asyncGpu && s.estimatedDepth && s.decoupled && s.generationBudgetMs==20 &&
            s.scale==.5f,"Lost a per-app rendering setting");
    first->apply(prefs);
    require(!prefs.english && prefs.manual.left==20 && prefs.mode==ViewMode::Monitor &&
            prefs.slot==2 && prefs.profiles[2].settings.livePasses==27,"App changed global controls");
    prefs.current.settings.livePasses=35;
    require(!session.select(local,a,AppProfile::from(prefs)) &&
            session.reload(local).current.settings.livePasses==4 &&
            session.forDisk(prefs).encode()==original,"Transient changes altered saved settings");
    const auto second=session.select(local,b,one);
    require(second && second->shortcut==two.shortcut && second->current.settings.livePasses==18,
            "Failed to switch linked apps");
    auto conflict=*second;
    require(!conflict.tryShortcut(one.shortcut,[](Shortcut){return false;}) &&
            conflict.shortcut==one.shortcut && session.reload(local).shortcut==two.shortcut,
            "Key conflict lost the previous shortcut or rewrote the linked profile");
    require(session.select(local,other,two)->shortcut==base.shortcut && !session.linked(),
            "An unlinked program inherited the prior shortcut");
    std::cout<<"Reload, change of source, global isolation and key conflict OK\n";

    session.select(local,a,base);
    auto invalid=one;
    invalid.current.settings.livePasses=0;
    reject([&]{session.link(local,invalid);});
    const auto held=CreateFileW(a.file(local).c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,
                                OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    require(held!=INVALID_HANDLE_VALUE,"Cannot hold a profile open for the sharing test");
    bool denied=false;
    try { session.link(local,two); }
    catch (const std::exception&) { denied=true; }
    CloseHandle(held);
    require(denied,"Replaced a profile held open without delete sharing");
    require(session.reload(local).current.settings.livePasses==4,"Failed update destroyed the old file");
    for (const auto& file:fs::directory_iterator(a.file(local).parent_path()))
        require(file.path().extension()==".txt","A failed update left a temporary file");
    std::ofstream(b.file(local),std::ios::trunc)<<"bad";
    const auto fallback=session.select(local,b,one);
    require(fallback && fallback->current.settings.livePasses==1 && !session.linked() &&
            session.unreadable() && fs::file_size(b.file(local))==3,"Damaged file was applied or overwritten");
    session.link(local,two);
    require(session.linked() && !session.unreadable(),"Explicit replacement did not recover");
    session.select(local,a,two);
    const auto restored=session.unlink(local);
    require(restored && restored->shortcut==base.shortcut && !session.linked() &&
            !fs::exists(a.file(local)) && fs::exists(b.file(local)),"Unlink affected another application");
    require(session.select(local,b,base).has_value() &&
            session.select(local,{},two)->current.settings.livePasses==1,"Lost source kept a binding active");
    std::cout<<"Invalid save, damaged file, replacement, unlink and source loss OK\n";
}
}

int main() try {
    using namespace lens;
    const auto root=fs::canonical(fs::current_path())/
        std::format("profiles-{}-{}",GetCurrentProcessId(),GetTickCount64());
    require(fs::create_directory(root),"Test directory already exists");
    exercise(root);
    require(fs::canonical(root)==root,"Unexpected test directory");
    fs::remove_all(root);
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
