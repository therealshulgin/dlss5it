"""Replay decisions from 2d2b5da, no desktop activity. Run python blue.py <repo> <new work directory>."""
from pathlib import Path
import sys, subprocess, shutil, os

repo = Path(sys.argv[1]).resolve()
work = Path(sys.argv[2]).resolve()
work.mkdir(exist_ok=True, parents=True)
studio = (repo/'src/studio.cpp').read_text(encoding='utf-8')
app = (repo/'src/app.cpp').read_text(encoding='utf-8')
def part(src, start, end):
    a=src.index(start)
    return src[a:src.index(end,a)]

# The loop and the badge use different fragments of the same Live frame.
# Keep the real decisions and substitute the physical I/O only.
code=r'''
#include "preferences.hpp"
#include <iostream>
using namespace lens;
using Clock=std::chrono::steady_clock;
@@CHANGED@@
void replay(bool half,int mfg,bool compare) {
    Settings used;
    used.livePasses=3;
    used.halfRate=half;
    used.mfg=mfg;
    used.liveLoop=true;
    used.compareLive=compare;
    Settings config=used;
    config.compareLive=!used.compareLive;
    Status s;
    s.live=s.loopPaused=s.frozen=s.firstFrame=true;
    s.iterations=3;
    s.livePasses=3;
    s.presentedWidth=s.presentedHeight=640;
    unsigned w=640,h=640;
    bool single=false,resetLive=false,redraw=true,changed=false;
    const int cachedPass=0;
    Clock::time_point badgeUntil{},nextLoop{};
    Viewport port;
    @@EVAL@@
    bool fresh=false;
    const int64_t lastTime=100,stamp=100;
    @@EARLY@@ throw std::logic_error("unexpected early exit");
    @@INPUT@@
    @@MOVING@@
    bool evaluated=false;
    @@DECIDE@@
        evaluated=true;
        @@STEP@@
    }
    std::cout<<"B1 half="<<half<<" mfg="<<mfg<<" compare="<<compare<<"->"<<config.compareLive
             <<" paused="<<s.loopPaused<<" loop="<<loop<<" halfEffective="<<halfEffective
             <<" mfgEffective="<<interpolate<<" poll="<<pollNow<<" eval="<<evaluated
             <<" iterations=3->"<<s.iterations<<"\n";
}
struct Sim {
    struct Lens {bool current(const Status& s){return s.live && s.firstFrame;} HWND handle(){return nullptr;} Viewport view(){return {};} } lens;
    struct Badge {bool visible=false; void sync(HWND,Indicator,bool,bool,bool,double,double){visible=true;} void hide(){visible=false;}} badge;
    Status state;
    Settings settings;
    ViewMode mode=ViewMode::Track;
    bool streaming=true;
    Preferences prefs;
    bool IsWindowVisible(HWND){return true;}
    void tick(){
        @@BADGE@@
    }
    void save(){
        Status& s = state;
        struct Target {int target(unsigned,unsigned){return 1;}} out;
        auto* output=&out;
        auto pixels=[](int){return std::make_shared<Image>(Image{1,1,{50,70,100,255}});};
        Request r(Task::SaveLive,0,fs::current_path()/"missing-directory"/"sample.png");
        if (fs::exists(r.file.parent_path())) throw std::logic_error("Use an empty working directory");
        Viewport port;
        RECT last{};
        @@SAVE@@
    }
    void test(){
        state.live=state.firstFrame=true;
        state.presentedWidth=state.presentedHeight=1;
        state.livePasses=1;
        prefs.metrics=prefs.showEffect=true;
        tick();
        std::cout<<"B2 badge before="<<badge.visible;
        save();
        tick();
        std::cout<<" after="<<badge.visible<<" live="<<state.live<<" error="<<state.error<<"\n";
    }
};
void fullPending(){
    struct Dummy{bool active(){return true;} bool suspended(){return true;} bool current(Status&){return false;}} lens;
    ViewMode mode=ViewMode::Monitor;
    bool streaming=true,showStats=false;
    Status state;
    state.paused=state.live=true;
    uint64_t launched=0;
    for (uint64_t t=10;t<=90000;t+=10) {
        auto GetTickCount64=[&]{return t;};
        @@TIME@@
        @@CHECK@@
        if(timeout) throw std::logic_error("unexpected timeout");
    }
    @@STATE@@
    bool disabled=false;
    auto disabledGroup=[&](bool v){disabled=v;};
    @@BACK@@
    std::cout<<"B3 full="<<full<<" suspended="<<lens.suspended()<<" backDisabled="<<disabled
             <<" waitingFor="<<90000<<"ms timeoutAge="<<(90000-launched)<<"ms\n";
}
int main(){
    if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return 2;
    for (bool compare : {false,true}){
        replay(false,1,compare);
        replay(true,1,compare);
        replay(false,2,compare);
    }
    Sim{}.test();fullPending();
    CoUninitialize();
}
'''
code=(code.replace('@@CHANGED@@',part(studio,'bool different(','unsigned memoryMiB'))
    .replace('@@EVAL@@',part(studio,'if (config.reference() &&','bool fresh=false;'))
    .replace('@@EARLY@@',part(studio,'if (!fresh && (!lastTime',' {\n            if (previewPending'))
    .replace('@@INPUT@@',part(studio,'const bool distinct = stamp','const double acquired ='))
    .replace('@@MOVING@@',part(studio,'const bool moving=config.effect','const bool needFlow').replace('bool half=', 'bool halfEffective='))
    .replace('@@DECIDE@@',part(studio,'if (newInput || resetLive || advance)', 'ensure(s.width,'))
    .replace('@@STEP@@',part(studio,'if (loop) {\n                    if (resetLive)', 'nextLoop=start+')+'}')
    .replace('@@BADGE@@',part(app,'const bool on=prefs.showEffect','updateWorker();'))
    .replace('@@TIME@@',part(app,'if (lens.suspended() || state.passesDone','if (lens.current(state) && !IsWindowVisible'))
    .replace('@@CHECK@@',part(app,'const bool timeout=!lens.suspended()', 'if (timeout && state.live'))
    .replace('@@STATE@@',part(app,'const bool active=lens.active(), ready=', 'const bool stats=ready'))
    .replace('@@BACK@@',part(app,'ui::BeginDisabled(!ready && !tracking);','if (button(tracking || full').replace('ui::BeginDisabled','disabledGroup'))
    .replace('@@SAVE@@',part(studio,'s.error.clear();','if (r.task==Task::PauseLive')))
assert 's.error' not in part(studio,'void capture() {','void command(const Request& r)')
(work/'probe.cpp').write_text(code,encoding='utf-8')
(work/'CMakeLists.txt').write_text('''cmake_minimum_required(VERSION 3.24)
project(Blue LANGUAGES CXX)
add_executable(probe probe.cpp "'''+repo.as_posix()+'''/src/image.cpp")
target_compile_features(probe PRIVATE cxx_std_20)
target_compile_definitions(probe PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
target_compile_options(probe PRIVATE /utf-8 /permissive- /EHsc)
target_link_libraries(probe PRIVATE shlwapi windowscodecs ole32)
target_include_directories(probe PRIVATE "'''+repo.as_posix()+'''/src")
''',encoding='utf-8')
cmake = shutil.which('cmake') or os.path.join(os.environ['ProgramFiles(x86)'],'Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe')
subprocess.run([cmake,'-S',work,'-B',work/'cmake','-G','Visual Studio 17 2022','-A','x64'],check=True)
subprocess.run([cmake,'--build',work/'cmake','--config','Release','--parallel','1'],check=True)
subprocess.run([work/'cmake/Release/probe.exe'],cwd=work,check=True)
