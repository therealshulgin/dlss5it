// Only the panel receives input. Use the built-in Canal image and read the
// panel's own render target. No desktop capture or preference file is needed.
struct ExplorerTest {
    enum Phase { ready, enter, run, calculate, pickA, pickB, difference, zoom, pan,
                 wipe, split, fit, french, compact, leave, reset, reopen, live };
    Phase phase=ready;
    int frame=0;
    ULONGLONG since=GetTickCount64();
    Picture original;
    std::ofstream log;

    explicit ExplorerTest(Panel& p) : log(p.root/"local/ui-test.log") {
        p.direct=true;
        p.prefs.english=true;
        log<<std::unitbuf<<"Explorer "<<GetCurrentProcessId()<<" dpi="<<GetDpiForWindow(p.window)<<'\n';
    }

    void input(const Panel& p) {
        auto& io=ui::GetIO();
        io.ConfigInputTrickleEventQueue=false;
        io.ClearEventsQueue();
        auto click=[&](ImVec2 xy) {
            io.AddMousePosEvent(xy.x,xy.y);
            io.AddMouseButtonEvent(0,frame==1);
        };
        if (frame>3) {
            io.AddMousePosEvent(1,1);
            return;
        }
        switch (phase) {
        case enter: click(p.liveExplorerPoint); break;
        case run: click(p.runSeriesPoint); break;
        case pickA: click(p.explorerStagePoints[0][1]); break;
        case pickB: click(p.explorerStagePoints[1][4]); break;
        case difference: click(p.explorerViewPoints[2]); break;
        case wipe: click(p.explorerViewPoints[1]); break;
        case fit: click(p.explorerFitPoint); break;
        case french: click(p.languagePoints[1]); break;
        case leave: click(p.leaveExplorerPoint); break;
        case reopen: click(p.explorerPoint); break;
        case live: click(p.backToLivePoint); break;
        case zoom:
            io.AddMousePosEvent(p.explorerCanvasPoint.x,p.explorerCanvasPoint.y);
            if (frame==1) io.AddMouseWheelEvent(0,4);
            break;
        case pan: case split: {
            const auto c=p.explorerCanvasPoint;
            io.AddMousePosEvent(c.x+(frame>=2 ? u(54) : 0),c.y+(frame>=2 ? u(23) : 0));
            io.AddMouseButtonEvent(phase==pan ? 1 : 0,frame==1 || frame==2);
            break;
        }
        default: io.AddMousePosEvent(1,1); break;
        }
    }

    void check(Panel& p) {
        const auto& s=p.state;
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (!s.error.empty()) throw std::runtime_error(s.error);
        if (GetTickCount64()-since>30000)
            throw std::runtime_error(std::format("Explorer timeout at phase {}, pass {}",int(phase),s.latest));
        if (++frame<5) return;
        auto require=[](bool ok,const char* why) { if (!ok) throw std::runtime_error(why); };
        auto capture=[&](const char* view) {
            p.renderer.screenshot(p.root/"local"/std::format("explorer-{}-{}.png",view,GetCurrentProcessId()));
        };
        switch (phase) {
        case ready:
            if (!s.original || s.busy) return;
            original=s.original;
            break;
        case enter:
            require(!p.direct && p.explorer && !p.modelPage && !p.lens.active(),"Live to explorer");
            break;
        case run: break;
        case calculate:
            if (!s.exploring || s.running) return;
            require(s.latest==100 && s.stages==defaultStages && s.gallery.front()==original,"Explorer checkpoints");
            for (const auto& image : s.gallery) require(image && image->width==original->width &&
                image->height==original->height,"Missing checkpoint or size mismatch");
            require(p.explorerSelection[0]==0 && p.explorerSelection[1]==5,"Follow last checkpoint");
            break;
        case pickA: require(p.explorerSelection[0]==1,"Select A"); break;
        case pickB:
            require(p.explorerSelection[1]==4 && p.before.picture==s.gallery[1] &&
                    p.after.picture==s.gallery[4],"Side-by-side pair");
            capture("pair");
            break;
        case difference:
            require(p.explorerView==2 && p.explorerMap.picture &&
                    *p.explorerMap.picture==driftMap(*s.gallery[1],*s.gallery[4],p.explorerGain),"Difference map");
            capture("map");
            break;
        case zoom: require(p.explorerZoom>1,"Wheel zoom"); break;
        case pan: require(p.explorerOffset.x>0 || p.explorerOffset.y>0,"Right-drag pan"); break;
        case wipe: require(p.explorerView==1 && p.explorerZoom>1,"Wipe lost zoom"); break;
        case split:
            require(p.explorerSplit>.5f && p.explorerSplit<.99f,"Wipe drag");
            capture("wipe");
            break;
        case fit:
            require(p.explorerZoom==1 && !p.explorerOffset.x && !p.explorerOffset.y,"Fit image");
            break;
        case french:
            require(!p.prefs.english,"Switch to French");
            require(SetWindowPos(p.window,nullptr,0,0,int(u(965)),int(u(685)),
                                 SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOMOVE)!=FALSE,"Compact explorer");
            break;
        case compact:
            require(p.runSeriesPoint.y<ui::GetIO().DisplaySize.y-u(40),"Run button below viewport");
            capture("compact-fr");
            break;
        case leave: require(!p.explorer && !p.direct && !p.explorerMap.picture,"Leave explorer"); break;
        case reset:
            if (s.exploring) return;
            require(s.latest==0 && s.original==original,"Return to Series lost the source");
            break;
        case reopen: require(p.explorer && !p.direct && s.original==original,"Reopen from Series"); break;
        case live:
            require(!p.explorer && p.direct && !p.lens.active(),"Back to Live");
            log<<"PASS\n";
            p.close=true;
            return;
        }
        log<<"Phase "<<int(phase)<<" OK, pass "<<s.latest<<'\n';
        phase=Phase(int(phase)+1);
        frame=0;
        since=GetTickCount64();
    }
};
