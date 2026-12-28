#include "doubles.hpp"
#include "diagnostics.hpp"
#include "gpu_feed.hpp"

namespace {
using namespace lens;
struct Gates {
    ~Gates() { permitted=1000; pauseIntermediate=false; }
};
void resetProbe(bool shared=false) {
    sharedFlag=shared;
    attempts=accepted=refused=polls=started=permitted=intermediateOk=0;
    inIntermediate=pauseIntermediate=duplicate=pairedStamps=false;
    controlled=true;
    period=166667;
    allowed=1;
    color=-1;
}
void followPolls(Studio& s,int count) {
    int last=polls+count;
    wait(s,[&](auto){ return polls>=last; });
}
void pendingTarget(bool direct,bool detached) {
    resetProbe(direct);
    permitted=1000;
    Studio s(fs::current_path(),{});
    Gates release;
    auto v=viewport();
    v.preview=true;
    v.preferDirect=direct;
    Settings c;
    c.decoupled=detached;
    s.update(c,v);
    s.send(Task::Live);
    auto a=wait(s,[&](auto x){ return x.firstFrame && x.image && (!detached || x.corrected); });
    require(color==91 && !s.recentMeasurements().empty(),"No original preview");
    allowed=0;
    ++v.generation;
    v.target=reinterpret_cast<HWND>(3);
    s.update(c,v);
    wait(s,[&](auto){return s.recentMeasurements().empty();});
    followPolls(s,140);
    auto b=s.state();
    std::cout<<"R1 sharedFlag="<<direct<<" detached="<<detached<<" target=1 empty_polls>=140"
             <<" report_rows="<<s.recentMeasurements().size()<<" state_gen="<<b.generation
             <<" first="<<b.firstFrame<<" corrected="<<b.corrected<<" same_preview="<<(b.image==a.image);
    s.send(Task::Refresh);
    auto empty=wait(s,[](auto x){return !x.firstFrame && !x.image;});
    allowed=1;
    auto current=wait(s,[&](auto x){return x.generation==1 && x.firstFrame && (!detached || x.corrected);});
    std::cout<<" refresh_first="<<empty.firstFrame<<" resumed_gen="<<current.generation
             <<" resumed_pixel="<<color<<'\n';
    require(color==92,"New source did not receive its own correction");
}
void idleDenied(bool direct,bool async,int mfg) {
    resetProbe(direct);
    Studio s(fs::current_path(),{});
    Gates release;
    auto v=viewport();
    v.preferDirect=direct;
    Settings c;
    c.decoupled=true; c.mfg=mfg; c.asyncGpu=async;
    s.update(c,v);
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame && started==1;});
    require(color==64 && accepted==1,"Missing raw endpoint");
    refused=1; permitted=1;
    wait(s,[](auto x){return x.corrected && attempts>=2;});
    followPolls(s,140);
    auto b=s.state();
    const auto samples=s.recentMeasurements();
    std::cout<<"R2 sharedFlag="<<direct<<" async="<<async<<" mfg="<<mfg
             <<" idle_polls>=140 attempts="<<attempts<<" accepted="<<accepted
             <<" accepted_pixel="<<color<<" last_presented="<<samples.back().presented
             <<" corrected="<<b.corrected<<" passes="<<b.inferences;
    s.send(Task::Refresh);
    wait(s,[](auto){return accepted>=2 && color==91;});
    std::cout<<" refresh_pixel="<<color<<" refresh_passes="<<started<<'\n';
}
void interruptMfg(bool change) {
    resetProbe();
    period=1000000; permitted=1000;
    Settings c; c.mfg=6; c.generationBudgetMs=100;
    Studio s(fs::current_path(),{});
    Gates release;
    auto v=viewport();
    s.update(c,v);
    s.send(Task::Live);
    wait(s,[](auto x){return x.distinct==1;});
    for (int i=2;i<=4;++i) {
        allowed=i;
        wait(s,[&](auto x){return x.distinct==i;});
    }
    const int prior=intermediateOk;
    pauseIntermediate=change;
    allowed=5;
    wait(s,[&](auto){return intermediateOk>prior;});
    if (change) {
        c.generationBudgetMs=20;
        s.update(c,v);
        pauseIntermediate=false;
    }
    auto end=wait(s,[](auto x){return x.distinct==5;});
    auto timeline=s.takeMeasurements();
    std::vector<FrameSample> all(timeline.begin(),timeline.end());
    timing::Report report(all);
    int cancelled=0,steps=0;
    for (auto& f:all) {cancelled+=f.cancelledGenerated; steps+=f.evaluations;}
    std::cout<<"R3 budget_change="<<change<<" sink_ok="<<accepted<<" report_ok="<<report.accepted
             <<" sink_intermediate="<<intermediateOk<<" state_generated="<<end.generated
             <<" report_generated="<<report.generated<<" state_cancelled="<<end.cancelledGenerated
             <<" rows_cancelled="<<cancelled<<" passes="<<started<<" rows_passes="<<steps<<'\n';
}
void closeChain(bool freeze) {
    resetProbe();
    Settings c;
    c.livePasses=100; c.decoupled=c.estimatedDepth=c.asyncGpu=true;
    auto v=viewport();
    Studio s(fs::current_path(),{});
    Gates release;
    s.update(c,v);
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame && started==1;});
    c.scale=.125f;
    s.update(c,v);
    wait(s,[](auto x){return x.sizeBlocked && !x.decoupled && !x.livePasses;});
    require(color==64 && started==1,"Quarantine failed");
    permitted=1;
    c.scale=1; c.livePasses=1;
    s.update(c,v);
    wait(s,[](auto){return started==2;});
    permitted=2;
    wait(s,[](auto x){return x.corrected && x.inferences==1;});
    require(color==92,"Invalidated result leaked");
    if(freeze) {
        permitted=1000;
        s.send(Task::Freeze);
        wait(s,[](auto x){return x.frozen && !x.decoupled && x.inferences==2;});
        require(color==93,"Invalid frozen frame");
    }
    s.send(Task::CloseLive);
    wait(s,[](auto x){return !x.live;});
    std::cout<<"C1 chain=100 guarded_64x64=raw resumed_pixel=92 freeze="<<freeze<<" steps="<<started<<" closed=1\n";
}
void checkFeed() {
    using Microsoft::WRL::ComPtr;
    struct Message {
        HWND hwnd=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,
                                  nullptr,GetModuleHandleW(nullptr),nullptr);
        ~Message(){if(hwnd) DestroyWindow(hwnd);}
    } msg;
    auto hardware=[](){
        ComPtr<ID3D11Device> d;
        feed::detail::check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,nullptr),"D3D11");
        return d;
    };
    auto a=hardware(),b=hardware();
    feed::Producer sender(msg.hwnd,a.Get());
    auto send=[&](UINT w,int64_t stamp){
        D3D11_TEXTURE2D_DESC d{};
        d.Width=w;d.Height=96;d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        ComPtr<ID3D11Texture2D> t;
        feed::detail::check(a->CreateTexture2D(&d,nullptr,&t),"texture");
        require(sender.publish(t.Get(),stamp),"publish");
    };
    const auto t=feed::detail::now();
    send(128,t);
    feed::Consumer reader(b.Get(),msg.hwnd);
    auto consume=[](feed::Consumer& r,int64_t expected){
        for (int i=0;i<100;++i)
            if (r.poll([&](auto*,int64_t ts){require(ts==expected,"Wrong time");})) return;
        throw std::runtime_error("No publication");
    };
    require(reader.framePending(),"Missing notification");
    consume(reader,t);
    require(!reader.framePending(),"Phantom notification");
    send(128,t);
    bool invalid=false;
    try {consume(reader,t);} catch(const std::runtime_error& e) {
        invalid=std::string(e.what())=="Invalid GPU feed timestamp";
    }
    require(invalid,"Duplicate timestamp accepted by reader");
    send(128,t+1);
    consume(reader,t+1);
    require(reader.dropped()==1,"Drop count");
    send(160,t+2);
    require(!reader.valid() && reader.framePending(),"Stale reader");
    feed::Consumer next(b.Get(),msg.hwnd);
    consume(next,t+2);
    require(next.width()==160 && !next.framePending(),"Resize");
    std::cout<<"C2 d3d11=two_devices pending=1 consumed=0 duplicate=rejected missed=1 resize=128->160 old_invalid=1 new_ok=1\n";
}
}
int main(int argc,char** argv) try {
    const std::string mode=argc>1 ? argv[1] : "all";
    std::cout<<std::unitbuf;
    if(mode=="all" || mode=="R1") {
        pendingTarget(false,true); pendingTarget(true,true); pendingTarget(false,false);
    }
    if(mode=="all" || mode=="R2") {
        idleDenied(false,false,1); idleDenied(true,true,6);
    }
    if(mode=="all" || mode=="R3") { interruptMfg(false); interruptMfg(true); }
    if(mode=="all" || mode=="C1") { closeChain(false); closeChain(true); }
    if(mode=="all" || mode=="C2") checkFeed();
} catch (const std::exception& e) {std::cerr<<e.what()<<'\n'; return 1;}
