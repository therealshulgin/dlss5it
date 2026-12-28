#include "worker.inc"
#include "app_profiles.hpp"
#include "diagnostics.hpp"
#include <DirectXPackedVector.h>

namespace {
using namespace lens;
using namespace DirectX::PackedVector;
void diagonal(Gpu& device) {
    Synthesis synth(device);
    constexpr int n=128,g=n/2;
    auto a=device.make(n,n,testFormat), b=device.make(n,n,testFormat);
    auto field=device.make(g,g,DXGI_FORMAT_R16G16_FLOAT), out=device.make(n,n,testFormat,true);
    for (int dy : {0,12,-12}) for (int width : {8,26}) {
        constexpr int dx=12;
        std::vector<uint8_t> p(n*n*4,255),q=p;
        std::vector<HALF> v(g*g*2);
        auto value=[&](int x,int y) { return x>=48 && x<48+width && (!dy || (y>=48 && y<48+width)) ? 236 : 14; };
        for (int y=0;y<n;y++) for (int x=0;x<n;x++) {
            const auto idx=4*(n*y+x);
            p[idx]=uint8_t(value(x,y));
            q[idx]=uint8_t(value(x-dx,y-dy));
            if (q[idx]==236) {
                const int m=2*(y/2*g+x/2);
                v[m]=XMConvertFloatToHalf(-dx*.5f);
                v[m+1]=XMConvertFloatToHalf(-dy*.5f);
            }
            if (y<4) { p[idx+1]=40; q[idx+1]=180; }
        }
        device.upload(a.Get(),p);
        device.upload(b.Get(),q);
        device.upload(field.Get(),{reinterpret_cast<const uint8_t*>(v.data()),v.size()*sizeof(HALF)});
        const HudRegion hud[]{ {0,0,1,4.f/n} };
        for (int factor : {2,3,4,5,6}) {
            int errors=0, protectedErrors=0, lost=0, ghost=0;
            for(int step=1;step<factor;step++) {
                const float t=float(step)/factor;
                synth.interpolate(a.Get(),b.Get(),field.Get(),out.Get(),t,hud);
                const auto result=device.read(out.Get());
                for (int y=0;y<n;y++) for (int x=0;x<n;x++) {
                    const int i=4*(n*y+x);
                    if(y<4) {
                        if(!std::equal(p.begin()+i,p.begin()+i+4,result.begin()+i)) ++protectedErrors;
                        continue;
                    }
                    // Only compare exact integer translations to an integer reference.
                    if (dx*step%factor || dy*step%factor) continue;
                    const int truth=value(x-dx*step/factor,y-dy*step/factor);
                    errors+=truth!=result[i];
                    if (step*2==factor) {
                        lost+=truth==236 && result[i]==14;
                        ghost+=truth==14 && result[i]==236;
                    }
                }
            }
            std::cout<<"B1 dx=12 dy="<<dy<<" width="<<width<<" factor="<<factor
                     <<" HUD_errors="<<protectedErrors;
            if (factor!=5) std::cout<<" integer_shift_errors="<<errors;
            if (factor%2==0) std::cout<<" midpoint_lost="<<lost<<" midpoint_trail="<<ghost;
            std::cout<<'\n';
        }
    }
}

bool indicator(const Status& state, ViewMode mode, const Settings& settings){
    Preferences prefs;
    prefs.showEffect=true;
    #include "badge.inc"
    return on && showIndicators(state,true,true,false);
}

void worker(const fs::path& home) {
    controlled=true;
    allowed=1;
    started=permitted=0;
    Studio s(home,{});
    struct Release { ~Release(){permitted=1000;} } release;
    Settings c;
    c.decoupled=true;
    auto v=viewport();
    s.update(c,v);
    s.send(Task::Live);
    auto logStatus=[&](const char* stage,const Status& state){
        std::cout<<"B2 "<<stage<<" distinct="<<state.distinct<<" processed="<<state.inferences
                 <<" passes="<<state.livePasses<<" corrected="<<state.corrected<<" pixel="<<color
                 <<" track_ON="<<indicator(state,ViewMode::Track,c)
                 <<" monitor_ON="<<indicator(state,ViewMode::Monitor,c)
                 <<" free_ON="<<indicator(state,ViewMode::Free,c)<<'\n';
    };
    logStatus("cold",wait(s,[](auto x){return x.firstFrame && started==1;}));
    permitted=1;
    logStatus("exact",wait(s,[](auto x){return x.corrected;}));
    allowed=12;
    logStatus("expired",wait(s,[](auto x){return x.distinct==12;}));
    c.scale=.5f;
    s.update(c,v);
    logStatus("64x64",wait(s,[](auto x){return x.sizeBlocked;}));
    permitted=1000;
    c.scale=1;
    s.update(c,v);
    logStatus("recovery",wait(s,[](auto x){return x.corrected;}));
    c.effect=false;
    s.update(c,v);
    logStatus("off",wait(s,[](auto x){return x.livePasses==0;}));
}

void interrupt(const fs::path& home,bool freeze) {
    controlled=true;
    started=intermediateFlips=0;
    allowed=2;
    permitted=1000;
    period=1000000;
    Studio s(home,{});
    Settings c;
    c.mfg=6;
    s.update(c,viewport());
    s.send(Task::Live);
    auto warm=wait(s,[](auto x){return x.distinct==2;});
    const int before=intermediateFlips;
    if (freeze) freezeOnFlip=&s;
    allowed=3;
    auto active=wait(s,[&](auto x){return freeze ? x.frozen : x.distinct==3;});
    auto frames=s.takeMeasurements();
    int generated=0,cancelled=0;
    for (const auto& f:frames) if(f.frame>warm.frames) {
        generated+=f.generated;
        cancelled+=f.cancelledGenerated;
    }
    std::cout<<"B5 freeze="<<freeze<<" intermediate_accepted="<<intermediateFlips-before
             <<" status_generated="<<active.generated-warm.generated
             <<" rows_generated="<<generated<<" status_cancelled="<<active.cancelledGenerated-warm.cancelledGenerated
             <<" rows_cancelled="<<cancelled<<'\n';
}

void matrix(){
    for (int mode : {0,2,3,4,5,6}) {
        std::cout<<"C1 mfg="<<mode<<" slots_last_pair_budget_off_8_20_100=";
        for(int budget : {0,8,20,100}) {
            Cadence cadence;
            Cadence::Plan plan;
            for (int i=1;i<=200;++i) {
                plan=cadence.next(mode,i*100.,100.,60.,0,1.5,budget);
                require(plan.frames>=1 && plan.frames<=(mode ? mode : 6),"bad slot count");
                if(budget) require((plan.frames-1)*plan.spacingMs+1.5<=budget+.00001,"over budget");
            }
            std::cout<<(budget ? "," : "")<<plan.frames-1;
        }
        std::cout<<'\n';
    }
}

struct TestReport {
    std::ostringstream log;
    #include "fields.inc"
    #include "report.inc"
};
void rates(int raw) {
    TestReport test;
    test.phase=TestReport::fast;
    test.width=128; test.height=96;
    test.view.preferDirect=false;
    Settings c;
    c.decoupled=true;
    Status s;
    s.width=128; s.height=96; s.inferences=1;
    for (int i=0;i<5;++i) {
        FrameSample f{};
        f.width=128; f.height=96;
        f.fresh=f.decoupled=f.presented=true;
        f.passes=1;
        f.evaluations=i==0;
        f.neuralQueueMs=4;
        f.corrected=f.reused=i<5-raw;
        f.correctionAgeMs=f.corrected ? 20*(i+1) : 0;
        f.presentQpc=200000*(i+1);
        f.gpuMs=2;
        f.synthesisMs=.5;
        test.samples.push_back(f);
    }
    test.report(c,s);
    const std::string log=test.log.str();
    const auto tag=log.find("correctionAgeP50=");
    std::cout<<"B3 corrected="<<5-raw<<"/5 "<<log.substr(tag,log.find(" afterAcquire",tag)-tag)
             <<" corrected_only_lower_median="<<20*((6-raw)/2)<<'\n';
}

struct PanelProbe {
    Preferences prefs;
    Settings settings;
    bool extreme=false,persistence=true,autoSave=true,showStats=true,drawing=false,editHud=false;
    int hudIndex=0;
    ViewMode mode=ViewMode::Track;
    std::string preferenceNotice,warning,lastSaved;
    ULONGLONG noticeUntil=0,listeningUntil=0;
    AppProfiles appProfiles;
    fs::path home;
    fs::path preferencePath() const { return home/"preferences-v8.txt"; }
    const char* tr(const char* en,const char* fr) const { return prefs.english ? en : fr; }
    enum class KeyProblem{ None,Taken } keyProblem{};
    struct {
        bool conflict=false;
        bool active() const { return true; }
        bool bindEffect(Shortcut choice) const { return !conflict || choice!=Shortcut{}; }
        RECT manualRect() const { return {}; }
    } lens;
    #include "profile.inc"
    #include "save.inc"
};
void shortcuts(const fs::path& home,bool conflict,bool unlink) {
    PanelProbe p;
    p.home=home;
    auto id=ApplicationId::fromPath(L"C:/Example/Blue.exe");
    auto base=p.currentAppProfile();
    p.appProfiles.select(home,id,base);
    auto game=base; game.shortcut={VK_F8,0};
    p.appProfiles.link(home,game);
    p.applyAppProfile(p.appProfiles.reload(home));
    p.lens.conflict=conflict;
    auto restore=unlink ? p.appProfiles.unlink(home) : p.appProfiles.select(home,{},game);
    require(restore.has_value(),"No baseline");
    p.applyAppProfile(*restore);
    p.savePreferences();
    require(p.warning.empty(),"Preferences not saved");
    auto persisted=Preferences::load(p.preferencePath());
    std::cout<<"B4 "<<(unlink?"unlink":"leave")<<" conflict="<<conflict
             <<" global_before="<<base.shortcut.label()<<" runtime="<<p.prefs.shortcut.label()
             <<" global_reloaded="<<persisted.shortcut.label()<<'\n';
}
}
int main() try {
    const auto run=fs::current_path()/std::format("run-{}-{}",GetCurrentProcessId(),GetTickCount64());
    require(fs::create_directory(run),"Unexpected test directory");
    Gpu device(false);
    diagonal(device);
    worker(run);
    for (int raw : {0,2,3}) rates(raw);
    for (bool conflict : {false,true}) for (bool unlink : {false,true})
        shortcuts(run/(std::to_string(conflict)+std::to_string(unlink)),conflict,unlink);
    for (bool freeze : {false,true}) interrupt(run,freeze);
    matrix();
    return 0;
} catch (const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1;}
