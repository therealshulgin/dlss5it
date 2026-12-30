# DLSS5IT · Repères du projet

Lire [la mémoire de travail](MEMORY.md) pour retrouver la révision, les essais et la prochaine étape. La [roadmap](ROADMAP.md) suit les priorités. Le [rapport de validation](docs/VALIDATION.md) sépare les résultats par version.

## Choix de produit

- Dans tous les README et les textes d’interface, en français et en anglais, éviter le tiret cadratin (U+2014). Préférer une phrase courte, une virgule ou un point.

- Garder **Direct / Live** comme point d’entrée pour la fenêtre flottante, le suivi d’une fenêtre et le plein écran. Les expériences, la comparaison et les passes restent dans ce panneau. Conserver les commandes en français et en anglais.
- L’ouverture de la sortie laisse le panneau accessible. L’utilisateur choisit quand le réduire. La fenêtre flottante active reste au premier plan. Vérifier aussi le comportement en diffusion du bureau.
- Privilégier les réglages qui fonctionnent d’un jeu à l’autre sans imposer de plafond de FPS dans chaque jeu. Les profils par application restent facultatifs.
- Le README est en anglais. Les captures y montrent l’interface actuelle en anglais. Le [guide utilisateur](docs/STUDIO.md) et le [dossier technique](docs/TECHNIQUE.md) sont en français.

## Développement et preuves

- L’application native utilise C++, Win32, Dear ImGui et D3D12. La [capture Windows et le partage GPU](docs/FLUX-GPU.md) ont des contraintes différentes. Relever le chemin réellement actif dans chaque essai.
- Associer `DLSS5IT.exe` et `lens-nvngx.dll` de la même compilation. Le modèle privé `local/model/nvngx_dlssnr.dll` reste fourni séparément et hors Git. Les traces de la machine restent dans `local/`, `runs/` ou `build/`.
- Préserver la protection de la taille interne exacte **64 × 64**. Une [perte du périphérique](docs/reviews/2d2b5da/incident.md) a été observée avec le modèle réel. Vérifier le repli avec un modèle de substitution.
- Dans les résultats, distinguer captures récentes, calculs neuronaux terminés, envois acceptés par DXGI et images visibles. Indiquer les deux événements qui délimitent chaque mesure de latence.
