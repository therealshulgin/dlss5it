// Included inside Panel. Keep comparison state independent of Live and Series.
    bool explorer=false, followNewest=true, resetExplorerScroll=false;
    Stages explorerStages=defaultStages;
    int explorerView=0, explorerSelection[2]{};
    float explorerZoom=1, explorerSplit=.5f, explorerGain=4;
    ImVec2 explorerOffset{}; // Fraction of the image, shared by both panes.
    std::weak_ptr<const Image> explorerSource, mappedA, mappedB;
    Visual explorerMap;
    float mappedGain=0;
#ifdef LENS_UI_TEST
    ImVec2 liveExplorerPoint{}, explorerPoint{}, leaveExplorerPoint{}, runSeriesPoint{}, backToLivePoint{};
    ImVec2 explorerViewPoints[3]{}, explorerStagePoints[2][6]{}, explorerCanvasPoint{}, explorerFitPoint{};
    static ImVec2 explorerItemCenter() {
        const auto a=ui::GetItemRectMin(), b=ui::GetItemRectMax();
        return {(a.x+b.x)*.5f,(a.y+b.y)*.5f};
    }
#endif

    void fitExplorer() {
        explorerZoom=1;
        explorerOffset={};
    }
    void openExplorer() {
        explorer=resetExplorerScroll=true;
        if (lens.active()) stopLens(true);
        direct=modelPage=false;
    }
    void resetExplorer() {
        fitExplorer();
        explorerView=0;
        explorerGain=4;
        explorerSplit=.5f;
        explorerStages=defaultStages;
        explorerSelection[0]=explorerSelection[1]=0;
        followNewest=true;
    }
    void releaseExplorer() {
        before={};
        after={};
        explorerMap={};
    }

    void explorerControls(const auto& group) {
        if (resetExplorerScroll) {
            ui::SetScrollY(0);
            resetExplorerScroll=false;
        }
        group(tr("PASSES TO KEEP","PASSES À CONSERVER"));
        ui::BeginDisabled(state.running || state.busy);
        const float width=(avail()-32)/5;
        for (int i=0;i<5;++i) {
            if (i) ui::SameLine();
            ui::PushID(i);
            ui::SetNextItemWidth(i==4 ? -1.f : u(width));
            ui::DragInt("##checkpoint",&explorerStages[i],.25f,1,100,"%d",ImGuiSliderFlags_AlwaysClamp);
            if (ui::IsItemHovered())
                ui::SetTooltip("%s",tr("Drag or double-click to type a pass number.",
                                       "Glisser ou double-cliquer pour saisir une passe."));
            ui::PopID();
        }
        const float third=(avail()-16)/3;
        if (button(tr("Default","Défaut"),third,0,28)) explorerStages=defaultStages;
        ui::SameLine();
        if (button("1 → 5",third,0,28)) explorerStages={1,2,3,4,5};
        ui::SameLine();
        if (button("10 → 50",-1,0,28)) explorerStages={10,20,30,40,50};
        ui::EndDisabled();
        ui::PushFont(captionFont);
        if (!validStages(explorerStages))
            ui::TextColored(warn,"%s",tr("Use five increasing values, 1 to 100.","Cinq valeurs croissantes de 1 à 100."));
        else if (state.exploring && explorerStages!=state.stages)
            ui::TextColored(warn,"%s",tr("Run again to apply these passes.","Relancer pour appliquer ces passes."));
        else caption(tr("Drag or double-click to edit.","Glisser ou double-cliquer pour éditer."));
        ui::PopFont();

        group(tr("DIFFERENCE MAP","CARTE DES ÉCARTS"));
        slider(tr("Amplify","Amplifier"),explorerGain,1,16,"%.1f ×");
        ui::PushFont(captionFont);
        ui::TextWrapped("%s",tr("Black means the pixels match. Color shows the absolute difference in each channel.",
                                "Le noir indique des pixels identiques. La couleur montre l’écart absolu par canal."));
        ui::PopFont();

        group(tr("SHEET AND RECIPE","PLANCHE ET RECETTE"));
        ui::BeginDisabled(state.running || state.busy || state.live || finishing);
        ui::BeginDisabled(!state.exploring || !state.gallery.back());
        if (button(tr("Export sheet","Exporter la planche"),-1)) explorerDialog(false);
        ui::EndDisabled();
        if (ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ui::SetTooltip("%s",tr("Save all five checkpoints with the original PNG and the JSON recipe.",
                                   "Enregistrer les cinq jalons, le PNG original et la recette JSON."));
        if (button(tr("Replay recipe","Rejouer la recette"),-1)) explorerDialog(true);
        if (ui::IsItemHovered())
            ui::SetTooltip("%s",tr("Open a JSON recipe to load the original image, restore settings and rerun.",
                                   "Ouvrir un JSON pour charger l’original, restaurer les réglages et relancer."));
        ui::EndDisabled();
        ui::PushFont(captionFont);
        caption(tr("Keep the PNGs and JSON together.","Garder les PNG et le JSON ensemble."));
        ui::PopFont();
    }

    // Rebuild only for a new pair or a committed gain change. Reuse the map
    // while zooming, panning or dragging the gain control on large images.
    ImTextureID differenceTexture(const Picture& a,const Picture& b) {
        if (!explorerMap.picture || a!=mappedA.lock() || b!=mappedB.lock() ||
            (mappedGain!=explorerGain && !ui::IsAnyItemActive())) {
            explorerMap.get(renderer,std::make_shared<Image>(driftMap(*a,*b,explorerGain)));
            mappedA=a;
            mappedB=b;
            mappedGain=explorerGain;
        }
        return reinterpret_cast<ImTextureID>(explorerMap.view.Get());
    }

    void explorerCanvas(const Gallery& images,bool ready,float height) {
        const bool pair=ready && explorerView==0, wipe=ready && explorerView==1;
        const auto& a=images[explorerSelection[0]];
        const auto& b=images[explorerSelection[1]];
        const auto start=ui::GetCursorScreenPos();
        const ImVec2 size{ui::GetContentRegionAvail().x,std::max(height,u(106))};
        const ImVec2 end{start.x+size.x,start.y+size.y};
        const float width=pair ? std::floor((size.x-u(8))*.5f) : size.x;
        const float gap=size.x-width;
        ui::InvisibleButton("##explorerCanvas",size,ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight);
#ifdef LENS_UI_TEST
        explorerCanvasPoint=explorerItemCenter();
#endif
        const auto& io=ui::GetIO();
        const auto mouse=io.MousePos;
        const float fit=std::min(width/a->width,size.y/a->height);
        const ImVec2 base{a->width*fit,a->height*fit};
        if (ui::IsItemHovered() && io.MouseWheel) {
            const float was=explorerZoom;
            explorerZoom=std::clamp(was*std::pow(1.18f,io.MouseWheel),1.f,16.f);
            const float x=start.x+(pair && mouse.x>=start.x+gap ? gap : 0);
            const float delta=1/explorerZoom-1/was;
            explorerOffset.x+=(mouse.x-x-width*.5f)/base.x*delta;
            explorerOffset.y+=(mouse.y-start.y-size.y*.5f)/base.y*delta;
        }
        const ImVec2 extent{base.x*explorerZoom,base.y*explorerZoom};
        if (ui::IsItemActive() && ui::IsMouseDragging(ImGuiMouseButton_Right)) {
            explorerOffset.x+=io.MouseDelta.x/extent.x;
            explorerOffset.y+=io.MouseDelta.y/extent.y;
        }
        const float dx=std::max(0.f,(1-width/extent.x)*.5f);
        const float dy=std::max(0.f,(1-size.y/extent.y)*.5f);
        explorerOffset.x=std::clamp(explorerOffset.x,-dx,dx);
        explorerOffset.y=std::clamp(explorerOffset.y,-dy,dy);
        const ImVec2 p{start.x+width*.5f+(explorerOffset.x-.5f)*extent.x,
                       start.y+size.y*.5f+(explorerOffset.y-.5f)*extent.y};
        const ImVec2 q{p.x+extent.x,p.y+extent.y};
        auto* draw=ui::GetWindowDrawList();
        draw->AddRectFilled(start,end,IM_COL32(6,7,9,255));
        draw->PushClipRect(start,end,true);
        if (ready && explorerView==2) {
            draw->AddImage(differenceTexture(a,b),p,q);
        } else if (wipe) {
            const float left=std::max(start.x,p.x),right=std::min(end.x,q.x);
            if (ui::IsItemHovered()) ui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            if (ui::IsItemActive() && ui::IsMouseDown(ImGuiMouseButton_Left))
                explorerSplit=std::clamp((mouse.x-left)/(right-left),.01f,.99f);
            const float cut=left+(right-left)*explorerSplit;
            draw->AddImage(after.get(renderer,b),p,q);
            draw->PushClipRect(start,{cut,end.y},true);
            draw->AddImage(before.get(renderer,a),p,q);
            draw->PopClipRect();
            draw->AddLine({cut,std::max(start.y,p.y)},{cut,std::min(end.y,q.y)},ui::GetColorU32(ink),u(2));
            const float cy=start.y+size.y*.5f;
            draw->AddRectFilled({cut-u(16),cy-u(12)},{cut+u(16),cy+u(12)},ui::GetColorU32(accent));
            draw->AddText({cut-ui::CalcTextSize("↔").x*.5f,cy-ui::GetFontSize()*.5f},ui::GetColorU32(dark),"↔");
        } else {
            draw->PushClipRect(start,{start.x+width,end.y},true);
            draw->AddImage(before.get(renderer,a),p,q);
            draw->PopClipRect();
            if (pair) {
                draw->PushClipRect({start.x+gap,start.y},end,true);
                draw->AddImage(after.get(renderer,b),{p.x+gap,p.y},{q.x+gap,q.y});
                draw->PopClipRect();
            }
        }
        auto tag=[&](int side) {
            const int index=explorerSelection[side];
            const auto label=std::format("{}  {}",side ? "B" : "A",
                index ? std::format("{} {}",tr("Pass","Passe"),state.stages[index-1]) : "Original");
            const auto w=ui::CalcTextSize(label.c_str()).x+u(16);
            const ImVec2 top{side ? end.x-u(10)-w : start.x+u(10),start.y+u(10)};
            draw->AddRectFilled(top,{top.x+w,top.y+u(26)},IM_COL32(12,14,18,225));
            draw->AddText({top.x+u(8),top.y+u(5)},ui::GetColorU32(side ? accent : cyan),label.c_str());
        };
        tag(0);
        if (ready) tag(1);
        draw->PopClipRect();
    }

    void explorerPanel() {
        if (!state.original || state.live) return;
        if (explorerSource.lock()!=state.original) {
            releaseExplorer();
            fitExplorer();
            explorerSource=state.original;
            explorerSelection[0]=explorerSelection[1]=0;
            followNewest=true;
            if (state.exploring) explorerStages=state.stages;
        }
        Gallery images=state.gallery;
        images[0]=state.original;
        int newest=0;
        for (int i=1;i<6;++i) if (images[i]) newest=i;
        if (!images[explorerSelection[0]]) explorerSelection[0]=0;
        if (followNewest || !images[explorerSelection[1]]) explorerSelection[1]=newest;

        const char* modes[]{tr("Side by side","Côte à côte"),tr("Wipe","Rideau"),tr("Difference","Écarts")};
        const float span=(avail()-116)/3;
        for (int i=0;i<3;++i) {
            if (button(modes[i],span,explorerView==i ? 2 : 0,30)) explorerView=i;
#ifdef LENS_UI_TEST
            explorerViewPoints[i]=explorerItemCenter();
#endif
            ui::SameLine();
        }
        if (button(std::format("{:.0f} %##fit",explorerZoom*100).c_str(),-1,0,30)) fitExplorer();
#ifdef LENS_UI_TEST
        explorerFitPoint=explorerItemCenter();
#endif
        if (ui::IsItemHovered()) ui::SetTooltip("%s",tr("Fit the image.","Recadrer l’image."));
        explorerCanvas(images,newest>0,ui::GetContentRegionAvail().y-u(150));

        const auto& passes=state.exploring ? state.stages : explorerStages;
        const float cell=(avail()-72)/6;
        for (int row=0;row<2;++row) {
            ui::PushID(row);
            ui::AlignTextToFramePadding();
            ui::TextColored(row ? accent : cyan,"%s",row ? "B" : "A");
            for (int i=0;i<6;++i) {
                ui::SameLine(i ? 0 : u(32));
                ui::PushID(i);
                ui::BeginDisabled(!images[i] || (row && !newest));
                const bool active=explorerSelection[row]==i && (!row || newest);
                const auto label=std::format("{}",i ? passes[i-1] : 0);
                if (button(label.c_str(),i==5 ? -1.f : cell,active ? row ? 1 : 2 : 0,30)) {
                    explorerSelection[row]=i;
                    if (row) followNewest=false;
                }
#ifdef LENS_UI_TEST
                explorerStagePoints[row][i]=explorerItemCenter();
#endif
                ui::EndDisabled();
                if (!i && ui::IsItemHovered()) ui::SetTooltip("%s",tr("Original image","Image originale"));
                ui::PopID();
            }
            ui::PopID();
        }
        ui::BeginDisabled(!state.running && (state.busy || !validStages(explorerStages)));
        const bool progressing=state.exploring && state.running;
        if (button(state.running ? tr("Stop","Arrêter") : tr("Run series","Lancer la série"),
                   progressing ? 148.f : -1.f,1,39)) {
            if (state.running) request(Task::Stop);
            else {
                explorerSelection[0]=0;
                followNewest=true;
                Request req{Task::Explore};
                req.stages=explorerStages;
                request(std::move(req));
            }
        }
#ifdef LENS_UI_TEST
        runSeriesPoint=explorerItemCenter();
#endif
        ui::EndDisabled();
        if (progressing) {
            ui::SameLine();
            const int goal=std::max(1,state.goal);
            const auto progress=std::format("{} {} / {}",tr("Pass","Passe"),state.latest,goal);
            ui::PushStyleColor(ImGuiCol_PlotHistogram,selected);
            ui::ProgressBar(float(state.latest)/goal,{-1,u(39)},progress.c_str());
            ui::PopStyleColor();
        }
        ui::PushFont(captionFont);
        if (!newest) caption(tr("Run the series to compare A and B. Pass 0 is the original.",
                                "Lancer la série pour comparer A et B. La passe 0 est l’original."));
        else if (explorerView==1) caption(tr("Drag to wipe  ·  Wheel to zoom  ·  Right-drag to pan",
                                             "Glisser le rideau  ·  Zoom à la molette  ·  Déplacer au clic droit"));
        else caption(tr("Wheel to zoom  ·  Right-drag to pan  ·  Click % to fit",
                        "Zoom à la molette  ·  Déplacer au clic droit  ·  % pour recadrer"));
        ui::PopFont();
    }
