// Included inside Panel. A profile never starts or stops capture.
AppProfile currentAppProfile() const {
    return {{settings,extreme},prefs.shortcut,prefs.indicator,prefs.showEffect,prefs.metrics};
}

void appNotice(const char* english,const char* french) {
    preferenceNotice=tr(english,french);
    noticeUntil=GetTickCount64()+3000;
}

void applyAppProfile(AppProfile profile) {
    const bool keyOk=profile.tryShortcut(prefs.shortcut,[&](Shortcut requested) {
        // An inactive panel needs no binding to restore its global settings.
        return (!lens.active() && !appProfiles.linked()) || lens.bindEffect(requested);
    });
    keyProblem=keyOk ? KeyProblem::None : KeyProblem::Taken;
    listeningUntil=0;
    profile.apply(prefs);
    settings=profile.current.settings;
    extreme=profile.current.extended;
    drawing=editHud=false;
    hudIndex=0;
    if (!keyOk) appNotice("Key in use. Previous key kept.","Touche occupée. Raccourci conservé.");
    else if (appProfiles.linked()) appNotice("App profile loaded","Profil de l’application chargé");
    else appNotice("Previous settings restored","Réglages précédents rétablis");
}

void syncAppProfile() {
    if (!persistence) return;
    const auto port=lens.view();
    if (port.dragging) return;
    // Never infer an application from the foreground window in desktop mode.
    const auto target=mode==ViewMode::Track
        ? (selectedWindow.exists() ? selectedWindow.handle : nullptr)
        : (lens.active() && port.streaming ? port.target : nullptr);
    const auto current=AppWindow::inspect(target);
    if (current==profileWindow) return;
    profileWindow=current;
    if (const auto next=appProfiles.select(preferencePath().parent_path(),current.identify(),currentAppProfile()))
        applyAppProfile(*next);
    if (appProfiles.unreadable())
        appNotice("Cannot read the app profile.","Profil de l’application illisible.");
}

void appProfileControls() {
    ui::PushID("appProfile");
    ui::PushFont(captionFont);
    const auto& id=appProfiles.target();
    if (!id) {
        if (profileWindow.window)
            ui::TextWrapped("%s",tr("Cannot identify this application.","Application non identifiable."));
        else
            ui::TextWrapped("%s",tr("Choose a window to link its settings.",
                                     "Choisir une fenêtre pour lier ses réglages."));
    } else {
        ui::TextColored(appProfiles.linked() ? cyan : muted,"%s",
                        appProfiles.linked() ? "Auto" : tr("Unlinked","Non lié"));
        ui::SameLine();
        ui::TextWrapped("%s",id.name().c_str());
        if (appProfiles.unreadable())
            ui::TextColored(warn,"%s",tr("Profile unreadable.","Profil illisible."));
        else if (!appProfiles.linked())
            ui::TextWrapped("%s",tr("Link to restore these settings when this app is selected.",
                                    "Lier pour rappeler ces réglages à chaque sélection."));
    }
    ui::PopFont();
    if (id) {
        const auto local=preferencePath().parent_path();
        const auto linked=appProfiles.linked();
        const auto width=(avail()-16)/3;
        const auto save=linked ? tr("Update","Sauver") :
            appProfiles.unreadable() ? tr("Replace profile","Remplacer le profil") :
                                       tr("Link current settings","Lier les réglages actuels");
        const bool write=button(save,linked ? width : -1,1,29);
        if (ui::IsItemHovered())
            ui::SetTooltip("%s",tr("Remember rendering, HUD, indicators and effect key.\nUse Update to save changes.",
                                   "Mémoriser le rendu, le HUD, les indicateurs et le raccourci.\nSauver pour conserver les changements."));
        bool reload=false,remove=false;
        if (linked) {
            ui::SameLine();
            reload=button(tr("Reload","Recharger"),width,0,29);
            ui::SameLine();
            remove=button(tr("Unlink","Délier"),-1,0,29);
            if (ui::IsItemHovered())
                ui::SetTooltip("%s",tr("Remove this link and restore your previous settings.",
                                       "Supprimer le lien et rétablir les réglages précédents."));
        }
        try {
            if (write || reload || remove) {
                if (profileWindow.identify()!=id)
                    appNotice("Application changed. Try again.","Application modifiée. Réessayer.");
                else if (write) {
                    appProfiles.link(local,currentAppProfile());
                    appNotice("App profile saved","Profil de l’application enregistré");
                } else if (reload) applyAppProfile(appProfiles.reload(local));
                else if (const auto previous=appProfiles.unlink(local)) applyAppProfile(*previous);
            }
        } catch (const std::exception&) {
            appNotice("App profile action failed.","Opération sur le profil impossible.");
        }
    }
    ui::PopID();
}
