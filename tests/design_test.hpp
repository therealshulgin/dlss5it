// Feed pointer events into this ImGui context only. No desktop capture,
// cursor movement, real keyboard input or user preferences are involved.
struct DesignTest {
    std::ofstream log;
    int frame=0;
    explicit DesignTest(Panel& p) : log(p.root/"local/ui-test.log") {
        log<<std::unitbuf<<"Design "<<GetCurrentProcessId()<<" dpi="<<GetDpiForWindow(p.window)<<'\n';
        p.direct=true;
        p.settings=Settings{};
    }
    void input(const Panel& p) {
        auto& io=ui::GetIO();
        io.ConfigInputTrickleEventQueue=false;
        io.ClearEventsQueue();
        auto move=[&](ImVec2 xy) { io.AddMousePosEvent(xy.x,xy.y); };
        auto click=[&](int i) {
            move(p.featureToggles[i/4]);
            io.AddMouseButtonEvent(0,i%4==1);
        };
        auto point=[&](float x,float y) {
            move({std::lerp(p.editorTop.x,p.editorBottom.x,x),std::lerp(p.editorTop.y,p.editorBottom.y,y)});
        };
        if (frame>=5 && frame<17) click(frame-5);
        else if (frame>=18 && frame<=21) {
            if (frame<20) point(.07f,.74f);
            else point(.32f,.92f);
            io.AddMouseButtonEvent(0,frame==19 || frame==20);
        } else if (frame>=26 && frame<38) click(frame-26);
        else move({1,1});
    }
    void check(Panel& p) {
        const auto& s=p.settings;
        if (frame==4 || frame==23) {
            p.renderer.screenshot(p.root/"local"/std::format("{}-{}.png",
                frame==4 ? "rendu" : "hud",GetCurrentProcessId()));
        }
        if (frame==23) {
            const auto& b=s.hud[0];
            if (!s.optical || !s.stabilize || !s.protectHud || !p.editHud || p.drawing ||
                std::abs(b.x0-.07f)>.005f || std::abs(b.y0-.74f)>.005f ||
                std::abs(b.x1-.32f)>.005f || std::abs(b.y1-.92f)>.005f)
                throw std::runtime_error("Effect controls or HUD drag failed");
            log<<"Enabled all, HUD drag OK "<<b.x0<<" "<<b.y0<<" "<<b.x1<<" "<<b.y1<<'\n';
        }
        if (frame==39) {
            if (s.optical || s.stabilize || s.protectHud || p.editHud || !s.effect)
                throw std::runtime_error("Disabling features changed main effect or left editor active");
            log<<"Disabled all, effect still active\nPASS\n";
            p.close=true;
        }
        ++frame;
    }
};
