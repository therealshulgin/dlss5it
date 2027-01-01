# DLSS Super Resolution en capture externe

[Guide de Direct](STUDIO.md#moteurs) · [Validation](VALIDATION.md#dlss-sr) · [Feuille de route](../ROADMAP.md)

Fonction expérimentale, disponible depuis DLSS5IT 1.7. Dans **Direct → Résolution de calcul**, le choix du filtre s’applique à la fenêtre flottante, au suivi et au plein écran.

## Premier essai

1. Conserver [le modèle DLSS NR](../README.md#add-your-own-dll) dans `local/model/nvngx_dlssnr.dll` et son adaptateur `lens-nvngx.dll` à côté de l’exécutable.
2. Fermer DLSS5IT. Placer sa copie x64 signée de **`nvngx_dlss.dll`** dans `local/streamline-2.14.16/bin/x64/`, sous la racine de l’application. Les compilations du dépôt utilisent le dossier `local/` à la racine du dépôt. Le ZIP et le dépôt ne contiennent aucune DLL NVIDIA. Le [SDK Streamline 2.14.16](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16) fournit le fichier dans `bin\x64\`. Seule la [génération NVIDIA](DLSS-G.md) utilise `nvngx_dlssg.dll`.
3. Relancer, choisir **DLSS Super Resolution**, puis **Qualité**. Pour isoler le filtre, choisir une passe, désactiver la génération, l’échelle auto et la calibration. Ouvrir la fenêtre sur une scène animée.
4. Vérifier les dimensions **actuelles** et le nom du moteur affiché. Pour comparer à échelle égale, revenir à **Détail d’origine**, nommé **Bilinéaire GPU** dans la 1.7, sans toucher au curseur. Regarder les détails en déplacement, le texte du HUD et les contours après un changement de plan.

| Bouton | Échelle demandée | Calcul DLSS NR pour une sortie 1920 × 1080 |
| --- | ---: | ---: |
| Ultra perf. | ⅓ | 640 × 360 |
| Performance | 50 % | 960 × 540 |
| Équilibré | 58 % | 1114 × 626 |
| Qualité | ⅔ | 1280 × 720 |
| Natif | 100 % | 1920 × 1080, sans reconstruction |

En sélectionnant DLSS SR à 100 %, on démarre en **Qualité**. Le curseur reste libre. Avec échelle auto ou calibration, ce réglage devient un plafond. Le moteur vérifie les dimensions réellement obtenues auprès de NGX. Un rapport arbitraire ou une petite fenêtre peuvent être refusés. Dans ce cas, Direct garde le [détail d’origine](TECHNIQUE.md#detail) de la capture. Essayer **Qualité** ou agrandir la fenêtre. La capture et la résolution du jeu restent inchangées.

## Comprendre l’état affiché

- **Indisponible**. Survoler le bouton pour lire la cause. Vérifier le fichier, sa signature Authenticode, le pilote et le GPU. Redémarrer après remplacement. Le réglage par défaut, **Détail d’origine**, fonctionne sans cette DLL.
- **En attente**. L’effet est coupé ou la nouvelle image attend une correction du moteur découplé. L’original peut alors passer directement en sortie. Le cas exact 64 × 64 reste protégé.
- **En pause**. La boucle et la comparaison de passes conservent leur chemin habituel. En 1:1, aucune reconstruction n’est nécessaire. Une image déjà reconstruite peut être réaffichée sans faire avancer son historique.
- **Échec**. Après un refus de création ou d’évaluation, Direct continue avec le détail d’origine. Après correction du problème, changer la taille ou désactiver puis réactiver le choix. Une perte du périphérique GPU reste une erreur de session.

## Traitement et limites

Le [moteur DLSS NR](../src/nr.cpp) travaille à taille constante. Le [module de reconstruction](../src/super_resolution.cpp) utilise la dernière passe, après stabilisation éventuelle, puis rend à la taille de sortie avant le mélange, la protection du HUD et la génération d’images. Il ne réinjecte rien dans la passe suivante. La file d’affichage possède l’historique, y compris lorsque la correction neuronale tourne sur une autre file.

L’application fournit à [NGX D3D12](https://github.com/NVIDIA/DLSS/blob/9981c6350dc58c0ce21f024fd65e31e851c31689/include/nvsdk_ngx_helpers_d3d.h) la couleur SDR en RGBA16F, une [profondeur inversée estimée](PROFONDEUR.md) et les déplacements de l’image courante vers la précédente en pixels internes. Le mouvement vient de l’analyse GPU ou du [flux optique](OPTICAL-FLOW.md) sélectionné. DLSS SR demande ces entrées même si les options correspondantes de DLSS NR sont coupées. Une coupure, un changement de dimensions ou des vecteurs absents réinitialisent l’historique.

La capture externe ne donne accès ni à la géométrie du moteur du jeu, ni au décalage sous-pixel de sa caméra. DLSS5IT fournit un décalage nul. Les [entrées temporelles décrites par NVIDIA](https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuideDLSS.md) sont donc approximatives. Surveiller les traînées, les détails fins instables et les zones découvertes en mouvement. À échelle identique, la reconstruction ajoute du travail GPU. Un gain éventuel vient notamment de la baisse de la résolution interne de DLSS NR.

Les [diagnostics](PIPELINE.md) distinguent la demande, le moteur actif et le temps GPU de la seule évaluation SR. Comparer aussi l’âge des corrections, le temps total et les images réellement présentées.
