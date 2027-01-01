#include "live_worker_fixture.hpp"

namespace {
void publications(const fs::path& root,bool same) {
    duplicate=same;
    allowed=1;
    restarts=0;
    Studio s(root,{});
    auto v=viewport();
    Settings config;
    config.fsr=!same; // session request on a machine without AMD components
    config.halfRate=same;
    config.superResolution=same; // saved request on a machine without the SR DLL
    config.mfg=same ? 2 : 1;
    s.update(config,v);
    s.send(Task::Live);
    const auto first=wait(s,[](auto x){return x.firstFrame;});
    require(color==64 && first.inferences==1,"First input");
    if (same) {
        require(!first.srAvailable && !first.srActive && first.srMode==SrMode::Unavailable &&
                first.srError.find("nvngx_dlss.dll")!=std::string::npos,"Missing SR did not fall back");
        const auto rows=s.recentMeasurements();
        require(!rows.empty() && rows.back().srRequested && !rows.back().srActive &&
                rows.back().srMs==0,"Invalid SR telemetry after fallback");
    } else {
        require(!first.fsrAvailable && !first.fsrError.empty() && first.activeGenerator==FrameGenerator::Off,
                "Missing FSR did not fall back to real frames");
        const auto rows=s.recentMeasurements();
        require(!rows.empty() && rows.back().fsrRequested && !rows.back().fsrEvaluated &&
                !rows.back().fsrMs && !rows.back().generated,"Invalid FSR telemetry after fallback");
    }
    OffsetRect(&v.rect,7,5);
    s.update(config,v);
    const auto moved=wait(s,[&](auto x){return x.frames>first.frames;});
    require(moved.distinct==1 && moved.inferences==1 && color==64,"Translation reran the model");
    allowed=2;
    const auto next=wait(s,[&](auto x){return x.frames>moved.frames;});
    require(next.distinct==(same ? 1u : 2u) && next.inferences==2 && color==192,
            "Replacement did not reach the output exactly once");
    require(!next.reused && !next.generated && (!same || restarts==2),
            "Motion or frame generation spanned equal timestamps");
    std::cout<<"R1 same_time="<<same<<" output="<<color<<" stamps="<<next.distinct
             <<" evaluations="<<next.inferences<<" translation kept first frame\n";
}
void pausedLoop(const fs::path& root,bool half,int mfg,int ref) {
    duplicate=false;
    allowed=1;
    Studio s(root,{});
    Settings c;
    c.liveLoop=true;
    c.livePasses=3;
    c.hz=1;
    c.halfRate=half;
    c.mfg=mfg;
    c.compareLive=ref!=0;
    c.referencePass=ref;
    // Pause before a frame can arrive, even on a slow or suspended runner.
    auto starting=viewport();
    starting.paused=true;
    s.update(c,starting);
    s.send(Task::Live);
    wait(s,[](auto x){return x.live && x.paused;});
    s.send(Task::PauseLive);
    wait(s,[](auto x){return x.loopPaused;});
    s.update(c,viewport());
    wait(s,[](auto x){return x.firstFrame && x.iterations==1;});
    s.send(Task::Freeze);
    wait(s,[](auto x){return x.loopPaused && x.frozen;});
    for(unsigned i=2;i<=3;i++) {
        s.send(Task::StepLive);
        wait(s,[i](auto x){return x.iterations==i;});
    }
    auto prev=s.state();
    const auto held=displayed.load();
    for (int i=0;i<2;++i) {
        c.compareLive=!c.compareLive;
        s.update(c,viewport());
        const auto now=wait(s,[&](auto x){return x.frames>prev.frames;});
        require(now.frozen && now.loopPaused && now.iterations==3 && now.inferences==9 &&
                now.distinct==1,"Compare advanced the held loop");
        if (i==1) require(*displayed.load()==*held,"Compare round trip changed the held frame");
        prev=now;
    }
    c.referencePass=2;
    c.compareLive=true;
    s.update(c,viewport());
    const auto missing=wait(s,[&](auto x){return x.frames>prev.frames;});
    require(missing.inferences==12 && missing.loopPaused,"Missing reference was not computed");
    c.scale=.125f;
    s.update(c,viewport());
    const auto blocked=wait(s,[](auto x){return x.sizeBlocked;});
    require(blocked.loopPaused && blocked.frozen,"Fallback changed the user's pause");
    c.scale=1;
    s.update(c,viewport());
    const auto resumed=wait(s,[](auto x){return !x.sizeBlocked;});
    require(resumed.loopPaused && resumed.frozen && resumed.iterations==1 && resumed.inferences==15,
            "Recovery unexpectedly resumed the loop");
    std::cout<<"B1 half="<<half<<" mfg="<<mfg<<" ref="<<ref<<" iterations=3 calls=9 both ways\n";
}
void experiments(const fs::path& root) {
    allowed=1;
    duplicate=false;
    submissions=depthFrames=0;
    Studio s(root,{});
    Settings c;
    auto v=viewport();
    c.livePasses=3;
    s.update(c,v);
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame;});
    const auto flat=displayed.load();
    require(!submissions && !depthFrames,"Experiments enabled by default");
    // ProbeSink::flip() reads the pixels back with one extra list that
    // the real DXGI presenter does not submit. Compare like for like.
    const auto flatLists=s.recentMeasurements().back().submissions;
    require(flatLists==uint64_t(c.livePasses)+1,"Unexpected pass or probe readback count");
    c.asyncGpu=c.estimatedDepth=true;
    s.update(c,v);
    wait(s,[](auto x){return x.inferences==6;});
    require(depthFrames==1 && submissions==1 && *displayed.load()==*flat,"One map per evaluation chain");
    const auto active=s.recentMeasurements();
    require(active.size()==1 && active.front().asyncGpu && active.front().estimatedDepth &&
            active.front().submissions==flatLists && active.front().depthMs>0,"Depth required an extra submission");
    allowed=7;
    wait(s,[](auto x){return x.distinct==7;});
    auto samples=s.recentMeasurements();
    require(samples.size()==7 && s.recentMeasurements().size()==7 &&
            depthFrames==7 && submissions==7,"Diagnostic snapshot consumed frames");
    for (const auto& f:samples)
        require(f.presented && f.submissions==flatLists && f.depthMs>0 && f.depthMs<=f.gpuMs &&
                f.fenceMs>=0 && f.overlapMs>=0 && f.copyMs<=f.afterAcquireMs &&
                std::abs(f.captureMs+f.afterAcquireMs+f.flipMs-f.frameMs)<.00001,"Worker clock partition");
    s.send(Task::Freeze);
    const auto frozen=wait(s,[](auto x){return x.frozen;});
    require(!s.recentMeasurements().back().asyncGpu,"Frozen frame should use the synchronous path");
    c.asyncGpu=c.estimatedDepth=false;
    s.update(c,v);
    wait(s,[&](auto x){return x.frames>frozen.frames && x.inferences==frozen.inferences+3;});
    require(depthFrames==7 && submissions==7 && !s.recentMeasurements().back().estimatedDepth,
            "Could not return to the baseline");
    s.send(Task::CloseLive);
    wait(s,[](auto x){return !x.live;});
    require(!s.recentMeasurements().empty(),"Closing capture should keep the last run");
    auto other=viewport();
    other.paused=true;
    s.update(c,other);
    s.send(Task::Live);
    wait(s,[](auto x){return x.live && x.paused;});
    require(s.recentMeasurements().empty() && !s.takeMeasurements().empty(),
            "Waiting for a new target leaked or consumed the previous session");
    std::cout<<"Async and depth Live switches, three passes, frozen baseline, diagnostic series OK\n";
}
void detachedFrames(const fs::path& root) {
    allowed=1;
    duplicate=false;
    controlled=true;
    started=permitted=0;
    Studio s(root,{});
    struct Release { ~Release(){permitted=1000;} } release;
    Settings c;
    c.decoupled=c.halfRate=c.estimatedDepth=c.asyncGpu=true;
    auto v=viewport();
    s.update(c,v);
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame && started==1;});
    allowed=4;
    auto raw=wait(s,[](auto x){return x.distinct==4;});
    require(raw.decoupled && !raw.corrected && !raw.inferences && color==67 && started==1,
            "Display blocked behind a held inference or queued old captures");
    permitted=1;
    auto warped=wait(s,[](auto x){return x.corrected && started==2;});
    require(warped.reused && warped.inferences==1 && warped.correctionAgeMs>49 &&
            warped.correctionAgeMs<51 && color==94,"Wrong raw/NR pair or correction age");
    allowed=14;
    auto stale=wait(s,[](auto x){return x.distinct==14;});
    require(!stale.corrected && !stale.reused && color==77 && started==2,
            "Stale correction survived the age limit");
    // Discard the second result after a source switch. Even if serial
    // and stamp repeat, the old image must never become the new anchor.
    ++v.generation;
    allowed=1;
    s.update(c,v);
    wait(s,[&](auto x){return x.generation==v.generation && x.firstFrame && !x.corrected;});
    failAt=2;
    permitted=2;
    wait(s,[](auto){return started==3;});
    failAt=0;
    require(color==64 && s.state().inferences==1,"Old NR result crossed sources");
    permitted=3;
    auto still=wait(s,[](auto x){return x.corrected;});
    require(!still.reused && still.inferences==2 && color==93 && still.correctionAgeMs==0,
            "Still image never received its exact result");
    const auto f=s.recentMeasurements().back();
    require(f.decoupled && f.corrected && !f.fresh && f.depthMs>0 && f.evaluations==1,
            "Incorrect idle completion or missing depth");
    c.livePasses=100;
    s.update(c,v);
    wait(s,[](auto x){return started==4 && !x.corrected;});
    c.effect=false;
    s.update(c,v);
    auto off=wait(s,[](auto x){return x.livePasses==0;});
    require(!off.decoupled && !off.corrected && color==64,"Bypass waited for the held chain");
    permitted=1000;
    c.effect=true;
    c.livePasses=2;
    s.update(c,v);
    auto on=wait(s,[](auto x){return x.corrected;});
    require(on.inferences==4 && started==6 && color==96,"Cancelled passes leaked or stale state on resume");
    const int warmEngines=engines;
    s.send(Task::Freeze);
    auto frozen=wait(s,[](auto x){return x.frozen && !x.decoupled && !x.busy;});
    require(frozen.inferences==6 && color==98 && engines==warmEngines,"Freeze lost the exact source or reloaded NR");
    s.send(Task::Freeze);
    wait(s,[](auto x){return !x.frozen && x.decoupled && x.corrected;});
    require(engines==warmEngines && color==100,"Resume failed to reuse the warm session");
    s.send(Task::CloseLive);
    wait(s,[](auto x){return !x.live;});
    controlled=false;
    std::cout<<"Decoupled delayed model, raw progress, 50 ms pixel correction, expiry, generation, "
                "idle, 100-pass cancel, depth and freeze OK\n";
}
void detachedReplacements(const fs::path& root) {
    allowed=1;
    controlled=pairedStamps=true;
    started=permitted=0;
    Studio s(root,{});
    struct Release { ~Release(){permitted=1000;} } release;
    Settings c;
    c.decoupled=true;
    s.update(c,viewport());
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame && started==1;});
    allowed=6;
    wait(s,[](auto x){return x.frames==6;});
    permitted=1;
    // The second job starts before the display worker publishes the
    // correction. Observe the completed presentation, not just the gate.
    auto active=wait(s,[](auto x){return x.frames>6 && started==2;});
    require(active.corrected && active.reused && active.inferences==1 && active.distinct==3,
            "Repeated stamps starved a valid correction");
    failAt=2;
    permitted=2;
    wait(s,[](auto x){return !x.live && x.error=="Injected neural failure";});
    failAt=0;
    controlled=pairedStamps=false;
    std::cout<<"Repeated stamps across a held pass and propagation of active model errors OK\n";
}
void preemptGeneration(const fs::path& root) {
    allowed=4;
    period=666667;
    controlled=true;
    started=0;
    permitted=1000;
    Studio s(root,{});
    Settings c;
    c.mfg=6;
    c.generationBudgetMs=60;
    s.update(c,viewport());
    s.send(Task::Live);
    auto active=wait(s,[](auto x){return x.distinct==4;});
    auto samples=s.recentMeasurements();
    for (auto& f:samples)
        std::cout<<"preempt "<<f.frame<<" generated="<<f.generated<<" cancelled="<<f.cancelledGenerated
                 <<" after="<<f.afterAcquireMs<<" ms\n";
    require(samples.size()==4 && samples[1].cancelledGenerated && !samples[1].generated &&
            samples[2].cancelledGenerated && !samples[2].generated &&
            active.cancelledGenerated==uint64_t(samples[1].cancelledGenerated+samples[2].cancelledGenerated+
                                                 samples[3].cancelledGenerated) && color==94,
            "Pending input did not preempt interpolation or real endpoint lost");
    // Pending captures cancelled the first two pairs. The very first
    // unopposed pair must already have a usable synthesis pipeline.
    require(samples[3].generated>0,"First unopposed interpolation missed every slot");
    require(active.activeGenerator==FrameGenerator::Local &&
            active.activeMultiplier==1+samples[3].generated,"Active generator reports the requested factor");
    allowed=5;
    wait(s,[](auto x){return x.distinct==5;});
    require(s.recentMeasurements().back().generated && color==95,"No warm interpolation after preemption");
    c.mfg=1;
    s.update(c,viewport());
    allowed=6;
    const auto off=wait(s,[](auto x){return x.distinct==6;});
    require(off.activeGenerator==FrameGenerator::Off && off.activeMultiplier==1 &&
            !s.recentMeasurements().back().generated,"Stale local generation after disabling");
    s.send(Task::CloseLive);
    wait(s,[](auto x){return !x.live;});
    period=166667;
    controlled=false;
    std::cout<<"New captures cancel planned interpolations and preserve real endpoints OK\n";
}
void silentTarget(const fs::path& root,bool decoupled) {
    allowed=1;
    started=emptyReads=0;
    permitted=1000;
    controlled=true;
    Studio s(root,{});
    auto v=viewport();
    v.panelVisible=true;
    Settings c;
    c.decoupled=decoupled;
    c.asyncGpu=true;
    s.update(c,v);
    s.send(Task::Live);
    auto first=wait(s,[&](auto x){return x.firstFrame && (!decoupled || x.corrected);});
    require(color==91 && first.livePasses==1 && !first.image,"Missing first output or unexpected Live readback");
    allowed=0;
    v.target=reinterpret_cast<HWND>(3);
    ++v.generation;
    s.update(c,v);
    const auto pending=wait(s,[](auto){return emptyReads>=20;});
    require(pending.generation==v.generation && pending.live && !pending.firstFrame &&
            !pending.image && !pending.corrected && !pending.reused && !pending.livePasses &&
            !pending.width && !pending.presentedWidth && !pending.fps && !pending.ms &&
            s.recentMeasurements().empty(),"Silent target retained earlier output");
    allowed=1;
    const auto next=wait(s,[&](auto x){return x.firstFrame && x.generation==v.generation &&
                                              (!decoupled || x.corrected);});
    require(color==92 && started==2 && !next.image,"New target did not recover independently");
    controlled=false;
    std::cout<<"Silent target publishes waiting state and resumes, decoupled="<<decoupled<<" OK\n";
}

void retryStill(const fs::path& root,bool persistent) {
    controlled=true;
    allowed=1;
    started=permitted=flipCalls=acceptedFlips=rejectedFlips=0;
    Studio s(root,{});
    struct Release { ~Release(){permitted=1000; rejectedFlips=0;} } release;
    auto v=viewport();
    v.panelVisible=true;
    Settings c;
    c.decoupled=true;
    c.asyncGpu=persistent;
    s.update(c,v);
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame && started==1;});
    require(acceptedFlips==1 && color==64,"Missing original endpoint");
    rejectedFlips=persistent ? 100 : 1;
    permitted=1;
    if (persistent) {
        wait(s,[](auto x){return x.presentRejected && x.frames>=5;});
        Sleep(260);
        require(flipCalls==5 && acceptedFlips==1 && color==64,"Persistent refusal was not bounded");
        s.send({Task::SaveLive,0,root/"unpresented.png"});
        wait(s,[](auto x){return !x.exportError.empty();});
        require(!fs::exists(root/"unpresented.png"),"Saved a refused endpoint");
        rejectedFlips=0;
        s.send(Task::Refresh);
    }
    const auto resumed=wait(s,[](auto x){return x.corrected && !x.presentRejected && color==91;});
    const auto samples=s.recentMeasurements();
    require(acceptedFlips==2 && started==1 && resumed.distinct==1 && resumed.inferences==1 &&
            samples.size()==(persistent ? 6u : 3u) && !samples[1].presented &&
            samples.back().presented && !samples.back().fresh && !samples.back().evaluations,
            "Refused still missed its retry, duplicated NR or advanced the source");
    if (persistent) {
        s.send({Task::SaveLive,0,root/"retried.png"});
        wait(s,[](auto x){return x.savedAt!=0;});
        require(fs::file_size(root/"retried.png")>0,"Export still blocked after retry");
    }
    controlled=false;
    std::cout<<"Rejected still persistent="<<persistent<<" passes=1 accepted=2 PNG guard OK\n";
}

void repeatedDesktop(const fs::path& root,bool optical=false) {
    duplicate=false;
    repeatedPixels=true;
    allowed=5;
    Studio s(root,{});
    Settings c;
    c.optical=optical;
    c.mfg=2;
    const auto v=viewport();
    s.update(c,v);
    s.send(Task::Live);
    auto last=wait(s,[](auto x){return x.distinct>=3 && color==66;});
    require(last.distinct==3 && last.inferences==3,"Repeated desktop pixels consumed source slots");
    c.effect=false;
    s.update(c,v);
    const auto off=wait(s,[&](auto x){return x.frames>last.frames && !x.livePasses;});
    require(color==66 && off.activeMultiplier==1,"Duplicate check suppressed bypass");
    s.send(Task::CloseLive);
    wait(s,[](auto x){return !x.live;});
    repeatedPixels=false;
    std::cout<<"Five desktop publications, three distinct endpoints and bypass OK, optical="<<optical<<"\n";
}

void interruptedPair(const fs::path& root,bool freeze) {
    allowed=1;
    period=1000000;
    controlled=true;
    started=acceptedFlips=intermediateCount=holdAt=0;
    permitted=1000;
    Studio s(root,{});
    struct Release { ~Release(){holdAt=0; period=166667; controlled=false;} } release;
    Settings c;
    c.livePasses=3;
    c.mfg=4;
    c.generationBudgetMs=100;
    const auto v=viewport();
    s.update(c,v);
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame;});
    allowed=2;
    wait(s,[](auto x){return x.distinct==2;});
    const auto series=s.recentMeasurements().back().series;
    const int acceptedBefore=intermediateCount;
    const int at=freeze ? 1 : 2;
    holdAt=acceptedBefore+at;
    allowed=3;
    wait(s,[](auto){return inHold.load();});
    if (freeze) s.send(Task::Freeze);
    else {
        c.generationBudgetMs=8;
        s.update(c,v);
    }
    holdAt=0;
    const auto end=wait(s,[&](auto x){return x.distinct==3 && x.frozen==freeze;});
    std::vector<FrameSample> earlier;
    const auto current=s.recentMeasurements(&earlier);
    require(current.size()==1 && !current.back().interrupted && earlier.size()==1 &&
            earlier.front().series==series && earlier.front().generated==at,"Lost interrupted pair at export");
    const auto name=timing::save(root,current,earlier);
    const auto folder=root/"local"/"diagnostics";
    require(fs::file_size(folder/name)>0 &&
            fs::file_size(folder/(name.stem().string()+"-interruptions.csv"))>0,
            "Missing diagnostic companion file");
    auto other=v;
    ++other.generation;
    other.target=reinterpret_cast<HWND>(3);
    allowed=0;
    s.update(c,other);
    wait(s,[&](auto x){return x.generation==other.generation && !x.firstFrame;});
    require(s.recentMeasurements(&earlier).empty() && earlier.empty(),
            "Prior interruption leaked to another target");
    auto timeline=s.takeMeasurements();
    std::vector<FrameSample> all(timeline.begin(),timeline.end());
    const timing::Report report(all);
    int evaluations=0,cancelled=0;
    for (const auto& f:all) {
        evaluations+=f.evaluations;
        cancelled+=f.cancelledGenerated;
        if (f.interrupted)
            require(f.series==series && f.generated==at && !f.presented && !f.fresh &&
                    !f.presentQpc && f.evaluations==3,"Incorrect interrupted event");
    }
    require(report.interrupted==1 && report.n==3 && report.accepted==size_t(acceptedFlips.load()) &&
            report.generated==end.generated && report.generated==size_t(intermediateCount.load()) &&
            evaluations==started && cancelled==end.cancelledGenerated && end.distinct==3 &&
            all.back().series!=series,"Interrupted work lost or counted twice");
    std::cout<<"Interrupted MFG freeze="<<freeze<<" after="<<at<<" sends="<<report.accepted
             <<" cancelled="<<cancelled<<" passes="<<evaluations<<" OK\n";
}
// Another network needs a new feature. Live keeps its picture, restarts the
// history, and a refusal leaves the full network running.
void networks(const fs::path& root,bool decoupled) {
    duplicate=refused=builtFast=false;
    offered=true;
    features=engines=0;
    Settings c;
    c.decoupled=decoupled;
    const auto v=viewport();
    Studio s(root,{});
    const auto after=[&](uint64_t inferences) {
        return wait(s,[&](auto x){return x.firstFrame && x.inferences==inferences && (!decoupled || x.corrected);});
    };
    const auto choose=[&](bool fast) { c.model.fast=fast; s.update(c,v); };
    const auto start=[&] {
        s.send(Task::CloseLive);
        wait(s,[](auto x){return !x.live;});
        allowed=1;
        choose(false);
        s.send(Task::Live);
        require(wait(s,[](auto x){return x.live;}).fastAvailable==offered,"The first status of Live hides the choice");
        return after(1);
    };
    wait(s,[](auto x){return x.fastAvailable;}); // On offer before Live starts.
    require(start().fastAvailable && features==1 && !builtFast,"Live did not start on the full network");
    choose(true);
    const auto fast=after(2);
    require(fast.fastAvailable && features==2 && builtFast && fast.distinct==1 && engines==1,
            "The choice did not reach the still picture, or reloaded the model file");
    allowed=2;
    wait(s,[](auto x){return x.distinct==2 && x.inferences==3;});
    require(features==2,"A capture rebuilt an unchanged network");
    choose(false);
    after(4);
    require(features==3 && !builtFast,"Could not return to the full network");
    refused=true;
    choose(true);
    const auto kept=after(5);
    require(kept.live && kept.error.empty() && !kept.fastAvailable && features==4 && !builtFast,
            "A refusal stopped Live or stayed on offer");
    allowed=3;
    const auto next=wait(s,[](auto x){return x.distinct==3 && x.inferences==6;});
    require(features==4 && !next.fastAvailable,"A refused network was tried at each frame");
    // The refusal passes. A new scale builds the feature again, on request.
    const auto scale=[&](float value) { c.scale=value; s.update(c,v); };
    refused=false;
    scale(.75f);
    require(after(7).fastAvailable && builtFast && features==5,"The panel kept a refusal that was over");
    refused=true;
    scale(1.f);
    require(!after(8).fastAvailable && !builtFast,"A second refusal was not reported");
    choose(false);
    require(after(9).fastAvailable && !builtFast,"The full network must leave the other one on offer");
    // So does a new Live session.
    refused=false;
    require(start().fastAvailable && !builtFast,"A restart did not offer the network again");
    choose(true);
    require(after(2).fastAvailable && builtFast,"The network could not be used after a refusal");
    // An older file. The panel must not offer the choice, even before a try.
    offered=false;
    require(!start().fastAvailable && !builtFast,"A file without this network has it on offer");
    const int built=features;
    choose(true);
    require(!after(2).fastAvailable && features==built && !builtFast,"A saved choice was applied to a file without this network");
    offered=true;
    std::cout<<"Network choice in Live, refusal, restart and older file OK, decoupled="<<decoupled<<"\n";
}
void saveFailure(const fs::path& root) {
    allowed=1;
    duplicate=false;
    Studio s(root,{});
    s.update({},viewport());
    s.send(Task::Live);
    wait(s,[](auto x){return x.firstFrame;});
    s.send({Task::SaveLive,0,root/"absent/image.png"});
    wait(s,[](auto x){return !x.exportError.empty();});
    allowed=7;
    const auto last=wait(s,[](auto x){return x.distinct==7;});
    require(last.live && last.firstFrame && last.error.empty() && !last.exportError.empty() &&
            !last.savedAt && showIndicators(last,true,true,false),"Export failure hid indicators or stopped capture");
    require(last.showExportError(last.exportErrorAt+5999) && !last.showExportError(last.exportErrorAt+6000),
            "Export notice should expire while the error remains available");
    s.send({Task::SaveLive,0,root/"saved.png"});
    const auto recovered=wait(s,[](auto x){return x.savedAt!=0;});
    require(recovered.exportError.empty() && fs::file_size(root/"saved.png")>0,"Export retry failed");
    std::cout<<"B2 indicators available through frame 7, PNG retry OK\n";
}
void fineDetail(const fs::path& root) {
    // The identity model runs below full size. Every path must still show the
    // capture itself, down to one-pixel strokes.
    detailed=true;
    duplicate=controlled=false;
    const auto verify=[&](Studio& s,int number,const char* path,int tolerance=0) {
        wait(s,[&](auto x){return x.firstFrame && x.distinct==uint64_t(number);});
        const auto shown=displayed.load();
        const auto expected=strokes(number);
        int most=0;
        for (size_t i=0;i<expected.size();++i) most=std::max(most,std::abs(int((*shown)[i])-int(expected[i])));
        if (most>tolerance) throw std::runtime_error(std::format("{} lost the capture detail, frame {}: {} levels",path,number,most));
    };
    Settings base;
    base.scale=.75f;
    struct Path { const char* name; Settings settings; int tolerance=0; };
    std::vector<Path> paths{{"Serial",base},{"Three passes",base},{"Half Rate",base},{"Reference pass",base},
                            {"Automatic HUD",base},{"Stabilized",base,2}};
    paths[1].settings.livePasses=3;
    paths[1].settings.asyncGpu=true;
    paths[2].settings.halfRate=true;
    paths[3].settings.livePasses=3;
    paths[3].settings.compareLive=true;
    paths[3].settings.referencePass=1;
    paths[4].settings.autoHud=true;
    paths[5].settings.stabilize=true;
    for (const auto& path:paths) {
        allowed=1;
        Studio s(root,{});
        s.update(path.settings,viewport());
        s.send(Task::Live);
        for (int number=1;number<=4;++number) {
            allowed=number;
            verify(s,number,path.name,path.tolerance);
        }
        const auto samples=s.recentMeasurements();
        require(samples.size()==4 && samples[1].reused==path.settings.halfRate && samples[1].width==testWidth*3/4 &&
                samples[1].evaluations==(path.settings.halfRate ? 0 : path.settings.livePasses),"Detail fixture took another path");
    }
    {
        // A held second job leaves the first result as the anchor of capture 2.
        allowed=1;
        started=permitted=0;
        controlled=true;
        Studio s(root,{});
        struct Release { ~Release(){permitted=1000;} } release;
        auto c=base;
        c.decoupled=true;
        s.update(c,viewport());
        s.send(Task::Live);
        verify(s,1,"Uncorrected");
        permitted=1;
        wait(s,[](auto x){return x.corrected;});
        verify(s,1,"Exact correction");
        allowed=2;
        wait(s,[](auto x){return x.distinct==2 && x.corrected && x.reused && started==2;});
        verify(s,2,"Transported correction");
        s.send(Task::CloseLive);
        permitted=1000;
        wait(s,[](auto x){return !x.live;});
        controlled=false;
    }
    {
        // Other sizes, a black difference and the PNG during one session.
        allowed=1;
        Studio s(root,{});
        auto c=base;
        s.update(c,viewport());
        s.send(Task::Live);
        verify(s,1,"Before resizing");
        for (float scale:{1.f,.875f,.75f}) {
            const auto frames=s.state().frames;
            c.scale=scale;
            s.update(c,viewport());
            wait(s,[&](auto x){return x.frames>frames && x.width==unsigned(testWidth*scale);});
            verify(s,1,"Scale change");
        }
        s.send({Task::SaveLive,0,root/"detail.png"});
        wait(s,[](auto x){return x.savedAt!=0;});
        require(loadPng(root/"detail.png").rgba==strokes(1),"Export lost the capture detail");
        const auto frames=s.state().frames;
        c.compareLive=true;
        c.comparison={CompareView::Difference,16};
        s.update(c,viewport());
        wait(s,[&](auto x){return x.frames>frames;});
        Pixels black(4*testWidth*testHeight);
        for (size_t i=3;i<black.size();i+=4) black[i]=255;
        require(*displayed.load()==black,"Resizing counted as a difference");
    }
    detailed=false;
    std::cout<<"Identity model at 75%: six serial paths, decoupled, scale changes, PNG and difference OK\n";
}
void quarantine(const fs::path& root) {
    duplicate=false;
    allowed=1;
    engines=0;
    restarts=0;
    Studio s(root,{});
    Settings c;
    c.scale=.125f;
    c.livePasses=3;
    c.compareLive=true;
    c.comparison.view=CompareView::Difference;
    c.referencePass=1;
    c.halfRate=true;
    c.mfg=6;
    c.autoScale=true;
    s.update(c,viewport());
    s.send(Task::Live);
    const auto first=wait(s,[](auto x){return x.firstFrame;});
    require(first.live && first.sizeBlocked && !first.inferences && !first.livePasses && !engines &&
            !first.generated && color==64,"A1 blocked size did not bypass the engine");
    allowed=2;
    wait(s,[](auto x){return x.distinct==2;});
    require(!engines && color==192,"Blocked size did not update raw pixels");
    for (unsigned i=1;i<=2;++i) {
        c.scale=1;
        s.update(c,viewport());
        const auto active=wait(s,[](auto x){return !x.sizeBlocked && x.livePasses==3;});
        require(active.inferences==3*i && restarts==int(i),"A1 resume did not restart from raw");
        c.scale=.125f;
        s.update(c,viewport());
        const auto raw=wait(s,[](auto x){return x.sizeBlocked;});
        require(!raw.livePasses && raw.inferences==3*i && color==192,"A1 leaked history or comparison");
    }
    std::cout<<"A1 raw bypass, cadence bypass and two clean resumes OK\n";
}
} // namespace
int main() try {
    using namespace lens;
    const auto root=fs::canonical(fs::current_path())/
        std::format("live-test-{}-{}",GetCurrentProcessId(),GetTickCount64());
    require(fs::create_directory(root),"Test directory exists");
    quarantine(root);
    fineDetail(root);
    experiments(root);
    detachedFrames(root);
    detachedReplacements(root);
    preemptGeneration(root);
    for (bool variant : {false,true}) {
        silentTarget(root,variant);
        retryStill(root,variant);
        interruptedPair(root,variant);
    }
    repeatedDesktop(root);
#ifdef LENS_OPTICAL
    repeatedDesktop(root,true);
#endif
    publications(root,false);
    publications(root,true);
    for (bool variant : {false,true}) networks(root,variant);
    pausedLoop(root,false,1,0);
    pausedLoop(root,true,1,0);
    pausedLoop(root,false,2,0);
    pausedLoop(root,true,2,1);
    saveFailure(root);
    require(fs::canonical(root)==root,"Unexpected test directory");
    fs::remove_all(root);
} catch (const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1;}
