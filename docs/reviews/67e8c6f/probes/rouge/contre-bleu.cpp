#include "blue-fixture.hpp"
namespace {
using namespace lens;
void smallObject(Gpu& gpu,const std::string& variant) {
    constexpr int n=160;
    Synthesis generator(gpu);
    auto a=gpu.make(n,n,testFormat), b=gpu.make(n,n,testFormat);
    auto output=gpu.make(n,n,testFormat,true);
    for (int ratio : {1,2}) for(int shift : {4,8,12,16,20}) {
        int side=n/ratio;
        auto flow=gpu.make(side,side,DXGI_FORMAT_R16G16_FLOAT);
        std::vector<HALF> v(side*side*2);
        Pixels first(n*n*4,255),last=first;
        auto square=[](int x,int y){return x>=48 && x<56 && y>=48 && y<56;};
        for(int y=0;y<n;y++) for(int x=0;x<n;x++) {
            const int k=4*(n*y+x);
            first[k]=square(x,y) ? 236 : 14;
            last[k]=square(x-shift,y-shift) ? 236 : 14;
            if(last[k]==236) {
                const int m=2*(side*(y/ratio)+x/ratio);
                v[m]=v[m+1]=XMConvertFloatToHalf(-float(shift)/ratio);
            }
        }
        gpu.upload(a.Get(),first);
        gpu.upload(b.Get(),last);
        gpu.upload(flow.Get(),{reinterpret_cast<const uint8_t*>(v.data()),sizeof(HALF)*v.size()});
        generator.interpolate(a.Get(),b.Get(),flow.Get(),output.Get(),.5f,{});
        auto pixels=gpu.read(output.Get());
        int missing=0,background=0,unexpected=0;
        for(int y=0;y<n;y++) for(int x=0;x<n;x++) {
            const auto red=pixels[4*(n*y+x)];
            if(square(x-shift/2,y-shift/2)) {missing+=red!=236; background+=red==14;}
            else unexpected+=red!=14;
        }
        std::cout<<"V1 "<<variant<<" grid="<<side<<" shift="<<shift<<" lost="<<missing
                 <<" background="<<background<<" outside="<<unexpected<<'\n';
    }
}
void threshold(const fs::path& home) {
    controlled=true; started=permitted=0; allowed=1; period=500000;
    Studio s(home,{});
    struct Release { ~Release(){permitted=1000;} } release;
    Settings c;
    c.livePasses=3; c.decoupled=c.asyncGpu=true;
    auto v=viewport();
    s.update(c,v);
    s.send(Task::Live);
    auto report=[&](const char* label,Status x){
        const auto on=indicator(x,ViewMode::Track,c);
        std::cout<<"V2 "<<label<<" passes="<<x.livePasses<<" completed_steps="<<x.inferences
                 <<" corrected="<<x.corrected<<" pixel="<<color<<" age="<<x.correctionAgeMs
                 <<" on="<<on<<" proposed_on="<<(on && (!x.decoupled || x.corrected))<<'\n';
    };
    report("cold",wait(s,[](auto x){return x.firstFrame && started==1;}));
    permitted=3;
    report("exact",wait(s,[](auto x){return x.corrected;}));
    allowed=4;
    report("150ms",wait(s,[](auto x){return x.distinct==4 && started==4;}));
    allowed=5;
    report("200ms",wait(s,[](auto x){return x.distinct==5;}));
    permitted=1000;
    s.send(Task::Freeze);
    report("sync_freeze",wait(s,[](auto x){return x.frozen && !x.decoupled;}));
}
void reportMixed(int count) {
    TestReport test;
    test.phase=TestReport::fast;
    test.width=128;test.height=96;test.view.preferDirect=true;
    Settings c; c.decoupled=true;
    Status s; s.width=128;s.height=96;s.inferences=1;
    for(int i=0;i<7;++i) {
        FrameSample f{};
        f.directGpu=f.fresh=f.decoupled=f.presented=true;
        f.width=128;f.height=96;f.passes=1;
        f.evaluations=i==0 && count>0;
        f.corrected=(i<count);
        f.reused=f.corrected && i!=0;
        f.correctionAgeMs=f.corrected ? 12*i : 0;
        f.gpuMs=2;f.synthesisMs=.5;f.neuralQueueMs=4;
        f.presentQpc=200000*(i+1);
        test.samples.push_back(f);
    }
    bool rejected=false;
    try {test.report(c,s);} catch(const std::runtime_error& e) {
        if (std::string(e.what()).find("no correction or reprojection")==std::string::npos) throw;
        rejected=true;
    }
    auto log=test.log.str();
    const auto tag=log.find("correctionAgeP50=");
    std::cout<<"V3 corrected="<<count<<"/7 "<<log.substr(tag,log.find(" afterAcquire",tag)-tag)
             <<" corrected_P50="<<(count ? std::to_string((count/2)*12) : "NA")<<" rejected="<<rejected<<'\n';
}
void persist(const fs::path& home,bool active,bool deny) {
    PanelProbe p;
    p.home=home;
    p.savePreferences();
    auto base=Preferences::load(p.preferencePath());
    auto id=ApplicationId::fromPath(L"C:/Example/Variation.exe");
    auto game=p.currentAppProfile();
    p.appProfiles.select(home,id,game);
    game.shortcut={VK_F9,0};
    p.appProfiles.link(home,game);
    p.applyAppProfile(p.appProfiles.reload(home));
    p.savePreferences();
    auto linked=Preferences::load(p.preferencePath());
    p.lens.enabled=active;
    p.lens.conflict=deny;
    auto previous=p.appProfiles.unlink(home);
    require(previous.has_value(),"Baseline not restored");
    p.applyAppProfile(*previous);
    p.prefs.metrics=true;
    p.savePreferences();
    auto end=Preferences::load(p.preferencePath());
    require(end.metrics,"Metrics not saved");
    std::cout<<"V4 active="<<active<<" deny="<<deny<<" initial="<<base.shortcut.label()
             <<" disk_linked="<<linked.shortcut.label()<<" runtime="<<p.prefs.shortcut.label()
             <<" disk_unlinked="<<end.shortcut.label()<<" metrics="<<end.metrics<<'\n';
}
void preempt(const fs::path& home,bool freeze) {
    controlled=true; period=1000000; allowed=2; started=intermediateFlips=0; permitted=1000;
    Studio s(home,{});
    Settings c; c.mfg=4; c.generationBudgetMs=100;
    s.update(c,viewport()); s.send(Task::Live);
    auto prior=wait(s,[](auto x){return x.distinct==2;});
    const int before=intermediateFlips;
    if(freeze) freezeOnFlip=&s;
    allowed=3;
    auto after=wait(s,[&](auto x){return freeze ? x.frozen : x.distinct==3;});
    int rows=0,cancels=0;
    for(auto& row:s.takeMeasurements()) if(row.frame>prior.frames) {
        rows+=row.generated;
        cancels+=row.cancelledGenerated;
    }
    std::cout<<"V5 mfg=4 budget=100 freeze="<<freeze<<" accepted="<<intermediateFlips-before
             <<" generated="<<after.generated-prior.generated<<" rows="<<rows
             <<" cancelled="<<after.cancelledGenerated-prior.cancelledGenerated<<" rows_cancelled="<<cancels<<'\n';
}
}
int main(int argc,char** argv) try {
    require(argc==2,"Expected variant");
    Gpu gpu(false);
    smallObject(gpu,argv[1]);
    if(std::string(argv[1])!="original") return 0;
    auto home=fs::current_path()/std::format("cross-{}-{}",GetCurrentProcessId(),GetTickCount64());
    require(fs::create_directory(home),"Unexpected folder");
    threshold(home);
    for(int count:{7,5,3,0}) reportMixed(count);
    for(bool active:{false,true}) for(bool deny:{false,true})
        persist(home/(std::to_string(active)+std::to_string(deny)),active,deny);
    for(bool freeze:{false,true}) preempt(home,freeze);
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
