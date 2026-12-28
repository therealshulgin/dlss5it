// Included inside Panel. Keep the 1,024-frame window on the worker side.
// Snapshot at most twice a second and only while this panel is visible.
struct TimingView {
    std::vector<FrameSample> frames, earlierInterruptions;
    timing::Report report{std::span<const FrameSample>{}};
    ULONGLONG refresh=0;
    bool held=false, failed=false, savedInterruptions=false;
    std::string file;
} timingView;
#ifdef LENS_UI_TEST
bool revealExperiments=false;
ImVec2 timingPoints[5]{};
#endif

void diagnosticControls() {
    toggle(tr("Async GPU","GPU asynchrone"),settings.asyncGpu,
           tr("Experimental. Process pending Windows frames while the final GPU batch runs.\n"
              "Falls back to synchronous waits during loops, freeze and interpolation.",
              "Expérimental. Préparer la capture Windows pendant le dernier lot GPU.\n"
              "Retour synchrone en boucle, pendant le gel et sur les paires interpolées."));
#ifdef LENS_UI_TEST
    timingPoints[0]=itemCenter();
    if (revealExperiments) ui::SetScrollHereY(.25f);
#endif
    ui::BeginDisabled(!settings.effect);
    toggle(tr("Estimated depth","Profondeur estimée"),settings.estimatedDepth,
           tr("Experimental. Estimate relative depth from image cues before the first pass.\n"
              "Turn off to use constant depth. The estimate can be wrong.",
              "Expérimental. Estimer la profondeur relative avant la première passe.\n"
              "Désactiver pour revenir à une profondeur constante. L’estimation peut être erronée."));
#ifdef LENS_UI_TEST
    timingPoints[1]=itemCenter();
#endif
    ui::EndDisabled();
    auto& view=timingView;
    const auto name=tr("Frame timings###timings","Durées par image###timings");
    if (button(tr("Frame timings...","Durées par image..."),-1,0,31)) {
        view.refresh=0;
        view.held=false;
        view.file.clear();
        view.failed=false;
        ui::OpenPopup(name);
    }
#ifdef LENS_UI_TEST
    timingPoints[2]=itemCenter();
#endif
    const auto size=ui::GetIO().DisplaySize;
    ui::SetNextWindowSize({std::min(size.x-u(24),u(700)),std::min(size.y-u(24),u(608))});
    ui::SetNextWindowPos({size.x*.5f,size.y*.5f},ImGuiCond_Always,{.5f,.5f});
    if (!ui::BeginPopupModal(name,nullptr,ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoSavedSettings|
                                      ImGuiWindowFlags_NoMove)) return;
    if (!view.held && GetTickCount64()>=view.refresh) {
        view.frames=studio.recentMeasurements(&view.earlierInterruptions);
        view.report=timing::Report(view.frames);
        view.refresh=GetTickCount64()+500;
    }
    const auto& r=view.report;
    const auto& times=r.values[0];
    const auto third=(avail()-16)/3;
    ui::BeginDisabled(view.frames.empty());
    if (button(view.held ? tr("Resume chart","Actualiser") : tr("Hold chart","Figer la courbe"),third,0,30)) {
        view.held=!view.held;
        view.refresh=0;
    }
    ui::SameLine();
    if (button(tr("Export CSV","Exporter CSV"),third,1,30)) {
        view.file.clear();
        view.failed=false;
        try {
            view.file=timing::save(root,view.frames,view.earlierInterruptions).string();
            view.savedInterruptions=!view.earlierInterruptions.empty();
        }
        catch (const std::exception&) { view.failed=true; }
    }
#ifdef LENS_UI_TEST
    timingPoints[3]=itemCenter();
#endif
    ui::EndDisabled();
    ui::SameLine();
    if (button(tr("Close","Fermer"),-1,0,30)) ui::CloseCurrentPopup();
#ifdef LENS_UI_TEST
    timingPoints[4]=itemCenter();
#endif
    ui::PushFont(captionFont);
    if (view.failed) ui::TextColored(warn,"%s",tr("CSV export failed","Échec de l’export CSV"));
    if (!view.file.empty()) ui::TextColored(cyan,"local/diagnostics/%s%s",view.file.c_str(),
                                           view.savedInterruptions ? "  +  ...-interruptions.csv" : "");
    if (!r.n) {
        ui::TextWrapped("%s",tr("Start capture to measure frame timings. Up to 1,024 recent frames are kept in memory.",
                               "Lance la capture pour mesurer les durées. Jusqu’à 1 024 images récentes sont gardées en mémoire."));
    } else {
        const auto& s=view.frames.back();
        ui::TextColored(accent,"%s  ·  %u × %u  ·  %zu %s  ·  %s",
                        s.directGpu ? tr("Direct GPU","GPU direct") : tr("Windows capture","Capture Windows"),
                        s.sourceWidth,s.sourceHeight,r.n,tr("frames","images"),
                        view.held ? tr("Held","Courbe figée") : state.live ? tr("Live","Direct") : tr("Last run","Dernier essai"));
        ui::Text(tr("Source %.1f fps   Neural %.1f   Sent %.1f   Dropped %llu",
                    "Source %.1f i/s   Modèle %.1f   Envois %.1f   Pertes %llu"),
                 r.sourceFps,r.neuralFps,r.submitFps,r.dropped);
        if (times.count) {
            ui::Text(tr("Acquired to Present    %.1f%% under 20 ms    n = %zu",
                        "Acquisition → Present    %.1f %% sous 20 ms    n = %zu"),
                     100.*double(times.below20)/double(times.count),times.count);
            const float top=std::max(20.f,*std::max_element(r.history.begin(),r.history.end()));
            ui::PlotLines("##after",r.history.data(),int(r.history.size()),0,nullptr,0.f,top,{-1,u(66)});
            if (ui::BeginTable("##breakdown",4,ImGuiTableFlags_RowBg|ImGuiTableFlags_SizingStretchProp)) {
                ui::TableSetupColumn(tr("Stage","Étape"),0,2.4f);
                ui::TableSetupColumn(tr("Median ms","Médiane ms"),0,1.15f);
                ui::TableSetupColumn("P95 ms",0,1.f);
                ui::TableSetupColumn("N",0,.6f);
                ui::TableHeadersRow();
                for (size_t i=0;i<r.values.size();++i) {
                    const auto& v=r.values[i];
                    if (!v.count) continue;
                    ui::TableNextColumn();
                    ui::TextUnformatted(tr(timing::metrics[i].english,timing::metrics[i].french));
                    ui::TableNextColumn(); ui::Text("%.3f",v.median);
                    ui::TableNextColumn(); ui::Text("%.3f",v.p95);
                    ui::TableNextColumn(); ui::Text("%zu",v.count);
                }
                ui::EndTable();
            }
        } else ui::TextWrapped("%s",tr("Waiting for distinct, unfrozen source frames.",
                                      "En attente d’images source distinctes et non figées."));
        ui::TextWrapped("%s",tr("CPU and GPU intervals overlap. Sent counts DXGI submissions. Display and streaming delays are excluded.",
                               "Les intervalles CPU et GPU se recouvrent. Les envois comptent les présentations DXGI. Les délais de l’écran et du streaming sont exclus."));
    }
    ui::PopFont();
    ui::EndPopup();
}
