// --features-test uses the marked video from tools/sources.ps1. Read only
// a patch inside the player, and log counts, never images of the desktop.
struct FeaturesTest {
    TestSource source;
    TestDisplay keepAwake;
    std::ofstream log;
    enum class Phase { Open, Ready, Warmup, Sample, Stopped };
    Phase phase=Phase::Open;
    ViewMode mode=ViewMode::Free;
    struct Step { unsigned flags; int passes; bool detailed=false, loop=false; };
    // Bits 1, 2 and 4 select Optical Flow, stabilization and HUD respectively.
    // Toggle each feature both ways, then use the real bypass/restore command.
    static constexpr Step plan[]{{0,1},{4,1},{3,1},{6,1},{1,1},{2,1},{5,1},{7,1},
                                 {7,3},{7,0},{7,3},{7,1,true},{7,10},{7,1,false,true}};
    size_t index=0;
    uint64_t since=GetTickCount64(),sampleAfter=0;
    int lastClip=-1;
    unsigned advances=0;
    RECT patch{},manual{};

    explicit FeaturesTest(Panel& p) : log(p.root/"local/ui-test.log") {
        if (source.kind!=L"video") throw std::runtime_error("Features test requires the marked video");
        log<<std::unitbuf<<"Features "<<GetCurrentProcessId()<<" source_pid="<<source.pid
           <<" dpi="<<GetDpiForWindow(p.window)<<'\n';
        p.direct=true;
        p.studio.measureClip(source.win);
    }

    void choosePatch(Panel& p) {
        const auto box=p.lens.view().rect, client=source.client();
        RECT overlap{};
        if (!IntersectRect(&overlap,&box,&client) || !EqualRect(&overlap,&client) ||
            client.right-client.left<800 || client.bottom-client.top<450)
            throw std::runtime_error("Video must fit inside the lens");
        // Cross colour transitions on each side, including the horizontal
        // band in the second shot. Avoid the time code and the passes badge.
        const auto x=client.left+(client.right-client.left)*5/12;
        const auto y=client.top+(client.bottom-client.top)*2/3;
        patch={x-256,y-96,x+256,y+96};
        const float w=float(box.right-box.left),h=float(box.bottom-box.top);
        p.settings.hudCount=1;
        p.settings.hud[0]={float(patch.left-box.left)/w,float(patch.top-box.top)/h,
                           float(x-box.left)/w,float(patch.bottom-box.top)/h};
    }

    void configure(Panel& p) {
        const auto step=plan[index];
        auto& c=p.settings;
        c.optical=(step.flags&1)!=0;
        c.stabilize=(step.flags&2)!=0;
        c.protectHud=(step.flags&4)!=0;
        c.opticalQuality=step.detailed;
        c.liveLoop=step.loop;
        c.hz=30;
        if (step.passes) c.livePasses=step.passes;
        if (c.effect!=(step.passes!=0)) {
            if (!p.lens.effectKey()) throw std::runtime_error("Effect shortcut unavailable");
            p.shortcut(716);
            if (c.effect!=(step.passes!=0)) throw std::runtime_error("Effect shortcut failed");
        }
        p.studio.update(c,p.lens.view());
        p.studio.takeMeasurements();
        advances=0;
        lastClip=-1;
        since=GetTickCount64();
        phase=Phase::Warmup;
    }

    void verify(const TestProbe& image,const FrameSample& f,const Status& s) {
        const auto [flags,passes,detailed,loop]=plan[index];
        log<<" detailed="<<detailed<<" loop="<<loop;
        const auto divisor=mode==ViewMode::Monitor && passes ? 2u : 1u;
        if (image.passes!=passes || f.passes!=passes || image.features!=flags ||
            f.width!=(s.presentedWidth+divisor-1)/divisor || f.height!=(s.presentedHeight+divisor-1)/divisor ||
            image.split!=0 || (passes ? !(f.ms>0) : f.ms!=0))
            throw std::runtime_error("Unexpected features, model size, split or inference");
        if (image.hasVectors!=bool(passes && (flags&3)) || image.stabilized!=bool(passes && (flags&2)))
            throw std::runtime_error("Unexpected motion vectors or temporal accumulation");
        if (!EqualRect(&patch,&image.screen) || image.width!=512 || image.height!=192 ||
            image.original.size()!=512*192*4 || image.displayed.size()!=image.original.size())
            throw std::runtime_error("Incorrect feature probe dimensions");
        unsigned changed[2]{};
        bool textured[2]{};
        for (unsigned y=0;y<image.height;++y) for (unsigned x=0;x<image.width;++x) {
            const auto half=x/(image.width/2);
            const auto i=4*(y*image.width+x);
            const auto* raw=&image.original[i];
            if (std::memcmp(raw,&image.original[4*half*(image.width/2)],3)) textured[half]=true;
            if (std::memcmp(raw,&image.displayed[i],3)) ++changed[half];
        }
        log<<" changedLeft="<<changed[0]<<" changedRight="<<changed[1]<<'\n';
        if (!textured[0] || !textured[1]) throw std::runtime_error("Uniform video patch");
        if (bool(changed[0])!=bool(passes && !(flags&4)) || bool(changed[1])!=bool(passes))
            throw std::runtime_error("Protected or processed RGB mismatch");
    }

    void poll(Panel& p) {
        const auto& s=p.state;
        const auto elapsed=GetTickCount64()-since;
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (!s.error.empty()) throw std::runtime_error(s.error);
        if (elapsed>20000) throw std::runtime_error(std::format(
            "Features timeout mode={} step={} phase={} frames={} advances={} clip={}",
            int(mode),index,int(phase),s.frames,advances,lastClip));
        switch (phase) {
        case Phase::Open:
            if (!s.original || s.busy || p.finishing) return;
            p.settings=Settings{};
            p.settings.scale=mode==ViewMode::Monitor ? .5f : 1.f;
            source.launch(p,mode);
            manual=p.lens.manualRect();
            since=GetTickCount64();
            phase=Phase::Ready;
            return;
        case Phase::Ready:
            if (!source.ready(p,mode) || !s.livePasses) return;
            choosePatch(p);
            index=0;
            log<<"Mode "<<char('A'+int(mode))<<" presented="<<s.presentedWidth<<'x'<<s.presentedHeight<<'\n';
            configure(p);
            return;
        case Phase::Warmup:
            if (!source.ready(p,mode)) return;
            for (const auto& f:p.studio.takeMeasurements()) {
                sampleAfter=f.frame;
                if (f.passes!=plan[index].passes || f.clip<0) continue;
                if (f.cut) advances=0;
                else if (lastClip>=0 && f.clip!=lastClip) ++advances;
                lastClip=f.clip;
            }
            if (advances<3) return;
            // Wait for the next presentation. Forcing a redraw can sample
            // an old frame with no fresh motion field.
            p.studio.probe(patch,false);
            phase=Phase::Sample;
            return;
        case Phase::Sample: {
            if (!source.ready(p,mode)) return;
            const auto image=p.studio.probe();
            if (!image) return;
            // Timing is published just before the worker checks the probe
            // request. Ignore an in-flight frame already drained in Warmup.
            if (image->frame<=sampleAfter) {
                p.studio.probe(patch,false);
                return;
            }
            const auto frames=p.studio.takeMeasurements();
            const auto f=std::find_if(frames.begin(),frames.end(),[&](const FrameSample& sample) {
                return sample.frame==image->frame;
            });
            if (f==frames.end()) throw std::runtime_error("Missing feature frame timing");
            if (f->cut || f->clip<0 || f->clip==lastClip) {
                advances=0;
                lastClip=f->clip;
                phase=Phase::Warmup;
                return;
            }
            log<<"Step "<<index<<" flags="<<image->features<<" passes="<<image->passes
               <<" vectors="<<image->hasVectors<<" stabilized="<<image->stabilized
               <<" frame="<<image->frame<<" clip="<<f->clip<<" size="<<f->width<<'x'<<f->height
               <<" nr_ms="<<f->ms<<" gpu_ms="<<f->gpuMs<<" elapsed_ms="<<elapsed;
            verify(*image,*f,s);
            if (++index<std::size(plan)) { configure(p); return; }
            p.shortcut(710);
            if (IsWindowVisible(p.lens.handle())) throw std::runtime_error("Overlay visible after stop");
            since=GetTickCount64();
            phase=Phase::Stopped;
            return;
        }
        case Phase::Stopped: {
            if (s.live || p.finishing) return;
            const auto restored=p.lens.manualRect();
            if (!EqualRect(&manual,&restored) || p.lens.active() || IsWindowVisible(p.lens.handle()))
                throw std::runtime_error("Feature test did not restore the lens");
            log<<"Stopped and restored\n";
            if (mode==ViewMode::Monitor) { log<<"OK\n"; p.close=true; return; }
            mode=mode==ViewMode::Free ? ViewMode::Track : ViewMode::Monitor;
            since=GetTickCount64();
            phase=Phase::Open;
            return;
        }
        }
    }
};
