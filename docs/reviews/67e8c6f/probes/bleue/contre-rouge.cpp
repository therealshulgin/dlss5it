// The launcher prepends the red team's common fixture, including its namespace.
void waiting(bool switchPreference){
    resetProbe();
    permitted=1000;
    Studio s(fs::current_path(),{});
    Gates release;
    auto v=viewport();
    v.preview=true;
    Settings c;
    c.decoupled=c.asyncGpu=true;
    c.livePasses=3;
    s.update(c,v);
    s.send(Task::Live);
    auto old=wait(s,[](auto x){return x.firstFrame && x.corrected && x.image;});
    require(color==93 && old.generation==0,"First target");
    allowed=0;
    v.target=reinterpret_cast<HWND>(3);
    v.generation=7;
    if (switchPreference) v.preferDirect=!v.preferDirect;
    s.update(c,v);
    wait(s,[&](auto){return s.recentMeasurements().empty();});
    followPolls(s,180);
    auto b=s.state();
    std::cout<<"XR1 change_preference="<<switchPreference<<" polls>=180 passes=3 async=1 series="
             <<s.recentMeasurements().size()<<" old_preview="<<(b.image==old.image)
             <<" first="<<b.firstFrame<<" corrected="<<b.corrected<<" state_gen="<<b.generation
             <<" livePasses="<<b.livePasses<<" inferences="<<b.inferences;
    allowed=1;
    auto renewed=wait(s,[](auto x){return x.firstFrame && x.generation==7 && x.corrected && x.image;});
    require(color==96 && renewed.image!=old.image,"New target");
    std::cout<<" resumed_gen="<<renewed.generation<<" resumed_pixel="<<color<<'\n';
}
void refusal(bool deny){
    resetProbe();
    Studio s(fs::current_path(),{});
    Gates release;
    auto v=viewport();
    v.preview=true;
    Settings c;
    c.decoupled=true;
    c.livePasses=3;
    s.update(c,v);
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame && started==1 && x.image;});
    require(color==64 && accepted==1,"Missing raw source");
    refused=deny ? 1 : 0;
    permitted=3;
    wait(s,[](auto x){return x.corrected && attempts>=2;});
    followPolls(s,180);
    auto b=s.state();
    auto row=s.recentMeasurements().back();
    const int preview=b.image->rgba.front();
    std::cout<<"XR2 refused_exact="<<deny<<" polls>=180 passes="<<b.inferences
             <<" attempts="<<attempts<<" accepted="<<accepted<<" sink_pixel="<<color
             <<" preview_pixel="<<preview<<" presented="<<row.presented<<" corrected="<<b.corrected;
    v.preview=false;
    s.update(c,v);
    wait(s,[](auto){return attempts>=3 && color==93;});
    std::cout<<" hide_preview_pixel="<<color<<" final_passes="<<started<<'\n';
}
void account(bool change){
    resetProbe();
    period=1000000;
    permitted=1000;
    Settings c;
    c.mfg=4;
    c.generationBudgetMs=100;
    c.livePasses=3;
    c.asyncGpu=true;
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
    const int before=intermediateOk;
    holdAt=before+2;
    pauseIntermediate=true;
    allowed=5;
    wait(s,[&](auto){return intermediateOk>=holdAt;});
    if (change) c.generationBudgetMs=8;
    s.update(c,v);
    pauseIntermediate=false;
    auto end=wait(s,[](auto x){return x.distinct==5;});
    auto timeline=s.takeMeasurements();
    std::vector<FrameSample> all(timeline.begin(),timeline.end());
    timing::Report report(all);
    int cancelled=0,steps=0;
    for (auto& f:all){cancelled+=f.cancelledGenerated; steps+=f.evaluations;}
    std::cout<<"XR3 mfg=4 hold=2 budget=100->"<<c.generationBudgetMs<<" distinct="<<end.distinct
             <<" rows="<<all.size()<<" last_series_changed="<<(all.back().series!=all.front().series)
             <<" accepted_gap="<<accepted-report.accepted<<" generated_gap="<<intermediateOk-report.generated
             <<" cancelled_gap="<<end.cancelledGenerated-cancelled<<" passes_gap="<<started-steps
             <<" status_passes="<<end.inferences<<" sink_pixel="<<color<<'\n';
}
}
int main() try {
    std::cout<<std::unitbuf;
    for(bool change : {false,true}) waiting(change);
    for(bool deny : {false,true}) refusal(deny);
    for(bool change : {false,true}) account(change);
    return 0;
} catch (const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1;}
