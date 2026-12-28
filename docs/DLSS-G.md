# DLSS5IT · Génération NVIDIA en sortie de Live

**Prototype local sur Windows 11 x64.** La [version publique 1.4.1](../README.md) conserve son interpolateur D3D12. La branche `dev/native-dlssg` ajoute un moteur NVIDIA facultatif sur la sortie de DLSS5IT. Aucun composant n’est installé dans le jeu.

## Essayer la sortie

1. Lancer `build/FG-Local/Release/DLSS5IT.exe` depuis la copie de travail. Utiliser une animation qui continue en arrière-plan. Pour une première vérification, lancer `DLSS5IT-Source.exe` du même dossier et appuyer sur **R** dans sa fenêtre.
2. Sélectionner la fenêtre source dans **Direct**, activer l’effet et ouvrir la sortie. Garder une passe et désactiver la comparaison, le gel et la boucle.
3. Dans **Direct → Rendu → Génération d’images**, choisir **NVIDIA DLSS-G 2×** et cliquer sur **Activer la sortie**. En anglais, utiliser **Live → Rendering → Frame generation → NVIDIA DLSS-G 2× → Focus output**.
4. Regarder les totaux de présentations et d’entrées sous le sélecteur. L’indication de facteur apparaît quand NVIDIA signale des présentations supplémentaires. Une source immobile ne suffit pas. La sélection native vaut pour la session en cours.

**Le focus est déterminant.** Sur la configuration testée, donner le clavier à la sortie permet au moteur NVIDIA d’interpoler. Le jeu peut se mettre en pause ou ignorer ses commandes. Cliquer sur le jeu ou y revenir avec Alt + Tab suspend la génération native. Le traitement neuronal continue tant que le jeu fournit des images. Pour jouer au clavier, sélectionner **GPU local** dans la liste puis **Auto** ou un facteur de **2× à 6×**. Les deux moteurs sont exclusifs. Le budget MFG concerne le moteur local.

## Matériel et mesures

Windows 11 x64, GeForce RTX 4090, pilote 621.01, écran 60 Hz. Le runtime [NVIDIA Streamline 2.14.16](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16) signale une image intermédiaire au maximum, le MFG dynamique indisponible et un minimum de 100 pixels par axe. Le sélecteur affiche les facteurs fixes de 2× à `min(6, 1 + numFramesToGenerateMax)`. Seul **2×** a été validé. La version signée de `nvngx_dlssg.dll` fournie localement, 310.9.16.0, est identique à celle du SDK.

Les compteurs proviennent de `slDLSSGGetState` sur le thread qui appelle `Present`. Les fenêtres de mesure excluent le démarrage. La mire isolée présente chaque image à Streamline, y compris sans focus. Le moteur Live suspend volontairement les appels de génération quand la sortie perd le focus.

| Essai | Images source | Présentations signalées par NVIDIA |
|---|---:|---:|
| Mire D3D12 au premier plan, 960 × 540 | 90 | 180 |
| Même mire en arrière-plan | 90 | 90 |
| Orbit et modèle réel, partage GPU, 960 × 540 | 60 | 120 |
| Orbit et modèle réel, capture Windows, 960 × 540 | 60 | 120 |
| Orbit et modèle réel, partage GPU, 1 920 × 1 080 | 60 | 120 |
| Orbit et modèle réel, capture Windows, 1 920 × 1 080 | 60 | 120 |

Orbit fournit environ 30 images/s. Le test Live vérifie une passe neuronale, aucune interpolation locale, une fermeture avec DLSS-G actif, une réouverture puis une désactivation et une reprise avec l’échelle auto plafonnée à 67 %. En phase désactivée et après retour du focus à la source, 30 inférences sur 30 captures distinctes progressent sans soumission à DLSS-G. Le compteur de **Statistiques** suit les appels acceptés de l’application à DXGI. Les présentations supplémentaires signalées par NVIDIA ont leur propre compteur. Ni l’un ni l’autre ne mesure le balayage de l’écran ou la latence manette-écran.

Les interruptions de plus de 100 ms lors de certains changements de mode ont provoqué une réinitialisation de la cadence par Streamline. Les résultats après stabilisation ne décrivent donc pas la fluidité de ces transitions. Un démarrage de contrôle sans le dossier Streamline a validé l’ouverture du panneau et la sélection du 6× local. Le motif d’indisponibilité de DLSS-G figurait dans le journal.

## Compiler et reproduire

Partir du [projet configuré](../README.md) avec MSVC 2022, NGX, Dear ImGui et le modèle privé `local/model/nvngx_dlssnr.dll`. Le script [get-streamline.ps1](../tools/get-streamline.ps1) vérifie le SHA-256 de l’archive NVIDIA, puis chaque fichier extrait. Ajouter `-Offline` si l’archive est déjà dans `local/streamline-2.14.16`. La compilation et le démarrage ne font aucun téléchargement de SDK. Les bibliothèques restent hors Git.

```powershell
.\tools\get-streamline.ps1
$flags = @('-G','Visual Studio 17 2022','-A','x64','-DLENS_NGX=ON','-DLENS_STUDIO=ON','-DLENS_DLSSG=ON')
cmake -S . -B build/FG-Local @flags -DBUILD_TESTING=OFF
cmake --build build/FG-Local --config Release --parallel 4
cmake -S . -B build/FG-Tests @flags -DBUILD_TESTING=ON
cmake --build build/FG-Tests --config Release --parallel 4
ctest --test-dir build/FG-Tests -C Release --output-on-failure
```

La machine de développement inclut aussi `-DLENS_OPTICAL=ON -DLENS_RESHADE=ON -DLENS_VULKAN=ON` avec leurs dépendances installées. Les contrôles graphiques suivants demandent un bureau interactif libre. Ils restent séparés de CTest. La première commande interroge uniquement la carte.

```powershell
$bin = "$PWD/build/FG-Tests/Release"
$sl = "$PWD/local/streamline-2.14.16/bin/x64"
& "$bin/native-fg-tests.exe" $sl
& "$bin/native-fg-tests.exe" $sl --foreground
& "$bin/native-fg-tests.exe" $sl --background
& "$bin/native-fg-live.exe" "$PWD" "$bin/DLSS5IT-Source.exe" --1080p
& "$bin/native-fg-live.exe" "$PWD" "$bin/DLSS5IT-Source.exe" --wgc --1080p
```

L’option `--1080p` agrandit la mire de 960 × 540 à 1 920 × 1 080. Le partage GPU republie sa texture pendant le redimensionnement. La capture Windows peut assurer la transition. Le test attend la reconnexion, puis exige que le chemin demandé reste actif durant toute la mesure. Définir `$env:DLSS5IT_SL_LOG = '1'` avant le lancement pour obtenir les messages détaillés de Streamline.

## Fonctionnement et limites

- [NativeFg](../src/native_fg.cpp) vérifie les composants Streamline et la signature Authenticode de `nvngx_dlssg.dll`. Les DLL `sl.interposer`, `sl.common`, `sl.reflex`, `sl.pcl`, `sl.dlss_g` et le moteur FG viennent du même dossier `bin/x64`. Le chargement des variantes communautaires de `nvngx_dlssnr.dll` conserve sa politique indépendante.
- La [file graphique](../src/gpu.cpp) et la [chaîne de présentation](../src/presenter.hpp) utilisent les interfaces Streamline correspondantes. Le panneau D3D11 reste indépendant. Si l’initialisation échoue, Live conserve son chemin ordinaire. Le motif figure dans `local/cache/studio-*.log`. La compilation expérimentale garde le proxy de présentation même lorsque le facteur est désactivé, ce qui peut ajouter un coût.
- Le [moteur Live](../src/studio.cpp) fournit des vecteurs de déplacement estimés entre captures consécutives, une profondeur estimée, une caméra virtuelle fixe et l’image finale SDR. Il signale les changements d’historique, active Reflex, balise le travail et lit les compteurs après présentation. Les redimensionnements et les coupures suspendent la génération. La copie asynchrone de fin de trame est suspendue pendant le traitement natif.
- Les données du moteur du jeu et les calques du HUD sont absents de la capture. L’interface est déjà mélangée à l’image couleur. Les silhouettes, les textes et les déplacements rapides demandent une évaluation visuelle. Ces mesures sur mire ne valident ni la jouabilité d’un titre commercial, ni la qualité des images générées.

Références NVIDIA — [Intégration DLSS-G](https://github.com/NVIDIA-RTX/Streamline/blob/v2.14.16/docs/ProgrammingGuideDLSS_G.md) et [interfaces D3D12 manuelles](https://github.com/NVIDIA-RTX/Streamline/blob/v2.14.16/docs/ProgrammingGuideManualHooking.md).
