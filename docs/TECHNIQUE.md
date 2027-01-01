# DLSS5IT · Dossier technique

**Depuis la 1.7** · [Capture du moniteur par DXGI, cadence neuronale et calibration](ADAPTATION.md). Le guide décrit la sélection de la source, le traitement des résultats asynchrones et le budget de calcul par écran.

Le [panneau Direct](STUDIO.md#moteurs) distingue le générateur demandé et les intermédiaires réellement envoyés. Dans [`Status`](../src/studio.hpp), `activeGenerator` identifie le moteur du groupe envoyé et `activeMultiplier` son facteur. Un envoi de l’image réelle seule vaut 1× avec `FrameGenerator::Off`. Les envois acceptés par DXGI ne permettent pas de compter les images visibles sur l’écran.

[Accueil](../README.md) · [Guide utilisateur](STUDIO.md) · [Feuille de route](../ROADMAP.md) · [Version 1.8](https://github.com/therealshulgin/dlss5it/releases/tag/v1.8)

**DLSS5IT traite les images capturées par Windows ou partagées directement sur le GPU par une source compatible.** La fenêtre flottante restitue l’image traitée au même emplacement que la source, avec une opacité réglable de 0 à 100 %. Une fois verrouillée, elle laisse passer les clics. L’impression de transparence dépend de l’alignement spatial et du délai entre la capture et la présentation. Le modèle reçoit l’image finale avec son texte et son interface. Il n’a pas accès à la scène 3D du jeu.

Les [mesures de latence](LATENCE.md) distinguent les essais sur le jeu de test Gate Run, le lecteur vidéo et la capture Windows. Le [plan d’essais de la 1.0](PLAN-1.0.md) fixe le périmètre initial. Les [jalons](../ROADMAP.md) et le [rapport de validation](VALIDATION.md) précisent les contrôles exécutés et leurs limites. Les cibles [nvof-tests](OPTICAL-FLOW.md) et [lens-hud](DERIVES.md) isolent les expériences hors écran. L’option `LENS_OPTICAL=ON` active le chemin matériel dans l’application. Elle requiert les en-têtes NVIDIA Optical Flow et le kit CUDA à la compilation.

[Modes](#usages) · [Inventaire](#inventaire) · [Architecture](#architecture) · [Capture et rendu](#capture) · [Modèle](#modele) · [Expériences](#experiences) · [Protocole](#protocole) · [Mesures](#mesures) · [Limites et reprise](#risques)

### Interpolation depuis la version 1.7

À la première ouverture, DLSS5IT sélectionne AMD FSR 3.1 FG à 2× quand le composant vérifié est disponible. La [préférence](../src/preferences.hpp) enregistrée au format 14 survit à son absence. Le [sélecteur de Direct](../src/live_controls.hpp) transmet alors une génération désactivée. Le choix NVIDIA vaut pour la session en cours. La diffusion se compile avec `LENS_FSR=ON`, `LENS_LOCAL_FG=OFF` et `BUILD_TESTING=OFF`. Les compilations de test conservent l’interpolation GPU locale pour les mesures. Le panneau ne l’affiche que sur demande explicite avec `LENS_LOCAL_FG=ON`. La demi-cadence et la reprojection en rendu découplé restent disponibles.

Le [moteur FSR 3.1 FG](FSR-FG.md) et le [générateur GPU local](CADENCE.md#trajectoires) partagent la planification, l’interruption dès qu’une capture plus récente devient prioritaire et la même sortie. AMD prend en charge le milieu de la paire. Depuis la 1.8, le module FSR trouve ses propres vecteurs avec [FarMotion](../src/far_motion.hpp) et protège l’interface fixe avec [OverlayGuard](../src/overlay_guard.hpp), à partir des deux captures d’origine. [Fonctionnement et limites](FSR-FG.md#mouvement-rapide). Le générateur local garde la plage 2× à 6× et prépare une seule fois les trajectoires utiles à toutes les phases. Le module NVIDIA DLSS-G conserve sa propre file. La reconstruction de la réelle avec DLSS SR reste indépendante.

Quand une source réémet les mêmes pixels avec une nouvelle date, le chemin séquentiel par blocs peut conserver la paire existante. Après le test d’activité sur 4 096 points, `Motion::analyze` compare le RVB de chaque texel à la taille de capture si l’activité échantillonnée est nulle. Un drapeau de quatre octets rejoint les deux scores sur la même soumission GPU. Le test ne lit aucune image sur le CPU. L’instant de la dernière vraie modification reste la référence pour la cadence. Les changements de paramètres, les reprises, les interruptions et les corrections en attente sur une image fixe restent prioritaires. Le chemin [FSR avec Optical Flow NVIDIA](FSR-FG.md) vérifie lui aussi les répétitions. La présentation DLSS-G conserve sa propre cadence.

Les objectifs de fluidité sur mouvements rapides, de stabilité des contours et de coût réduit des intermédiaires suivantes sont inspirés de [l’annonce publique de LSFG 4](https://steamcommunity.com/app/993090/allnews/). Le code HLSL est propre au projet. Aucun logiciel, modèle ou fichier de Lossless Scaling n’est requis. Les [mesures](VALIDATION.md#fsr31) comparent les versions du générateur de DLSS5IT.

## Version 1.8

La 1.8 charge les [modèles communautaires compatibles](STUDIO.md#changer-de-modèle-communautaire) dès la première demande de rendu neuronal. Les contrôles portent sur le format x64 et l’interface NGX D3D12 requise. L’empreinte SHA-256 et le statut Authenticode restent disponibles pour le diagnostic.

CMake fixe la version à `1.8` pour les métadonnées Windows et la ligne de commande. Le nom transmis à NGX est `dlss5it-1.8`. Le marqueur interne [AdapterV4](../src/nr.hpp), AdapterV3 dans la 1.7, modifie les symboles importés pour détecter au démarrage un adaptateur compilé avant l’ajout du choix du réseau. Utiliser `DLSS5IT.exe` et `lens-nvngx.dll` de la même compilation.

- [Génération NVIDIA sur textures](DLSS-G.md). La compilation de l’archive active `LENS_DLSSG=ON`. En mode NVIDIA, NGX calcule les intermédiaires et DLSS5IT les présente sur sa propre sortie DXGI. Le jeu peut garder le focus. Le facteur, le MFG adaptatif et la génération découplée sont des choix de session. Les [correctifs de la revue](VALIDATION.md#correctifs-f55fa91) couvrent notamment la reprise après surcharge, le coût GPU de sortie et la protection du HUD.
- [Mesures et soumission GPU](PIPELINE.md). Une file de 1 024 observations alimente le graphique et l’export local. Le dernier lot peut avancer pendant la préparation de la prochaine capture Windows. La clôture précède la présentation et la réutilisation des ressources.
- [Rendu découplé et génération](CADENCE.md#rendu-decouple). Le format 8 ajoute `decoupled` et `generationBudgetMs` aux profils. [NeuralStream](../src/neural_stream.hpp) possède un contexte indépendant sur le même périphérique D3D12. La disposition mémoire de `Gpu` reste inchangée. L’adaptateur exporte désormais `Engine::bindQueue` pour transférer la session après clôture des deux files. Un seul moteur neuronal est actif à la fois. [AnchorMotion](../src/anchor_motion.hpp) calcule le déplacement entre la capture du résultat et la capture présentée.
- [Profils par application](PROFILS.md). La sélection d’une fenêtre identifie le chemin de son exécutable et recherche son empreinte dans le dossier local. Le rappel préserve les réglages globaux. Le format 7 ajoute `asyncGpu` et `estimatedDepth` aux profils. La migration des formats antérieurs les désactive.
- [Profondeur](PROFONDEUR.md). Une passe de calcul D3D12 génère une carte relative avant la chaîne neuronale. La carte est calculée dans la première liste de commandes puis partagée entre les passes de la même évaluation. L’adaptateur garde le témoin constant en l’absence de carte.

Les [contrôles de la 1.4](VALIDATION.md#version-1-4) précisent les limites des essais avant et après les [correctifs de la revue](VALIDATION.md#correctifs-14).

## Cadence, partage GPU et comparaison

L’[archive Windows x64](https://github.com/therealshulgin/dlss5it/releases/download/v1.8/DLSS5IT-1.8-windows-x64.zip) fournit `DLSS5IT.exe`, son adaptateur `lens-nvngx.dll` et la source autonome `DLSS5IT-Source.exe`. La bibliothèque AMD se trouve dans `local/fsr/amd_fidelityfx_dx12.dll` et sa licence dans `licenses/LICENSE-AMD.txt`. L’extension facultative `ReShade/DLSS5IT-Game.addon64` et sa licence `ReShade/LICENSE-ReShade.txt` sont regroupées dans le sous-dossier `ReShade`. Le [modèle](../README.md#add-your-own-dll), la [DLL de génération NVIDIA](../README.md#nvidia-frame-generation), la [DLL de reconstruction](SUPER-RESOLUTION.md) et ReShade lui-même restent à fournir séparément.

**Cadence de rendu.** Les trois modes permettent d’activer séparément l’échelle automatique, la demi-cadence et la génération d’images. AMD propose 2× et NVIDIA jusqu’à 6× selon le moteur détecté. Pour les essais du générateur GPU local, le [contrôleur de MFG-Unlocker](../third_party/MFG-Unlocker) détermine le nombre d’intermédiaires en mode Auto. L’interpolateur local calcule ces images sur D3D12 sans dépendre de DLSS-G ni de XeFG. Le [banc de cadence](CADENCE.md#banc-anime) mesure le coût de cette interpolation sur une source contrôlée.

**Entrée par texture partagée.** Sur une cible Win32, [Capture](../src/capture.cpp) cherche un [producteur volontaire](FLUX-GPU.md). Le lecteur reçoit une texture BGRA8 du même adaptateur, puis soumet la copie de la zone à la passerelle D3D11 → D3D12 existante. Les clôtures GPU protègent la réutilisation de la destination. Si la zone est mobile et partielle, un instantané GPU de la zone cliente permet de la redécouper pendant la pause. La capture Windows du même HWND prend le relais si le partage disparaît ou si le rectangle inclut le titre. Une nouvelle tentative est possible toutes les 250 ms. Le changement de voie réinitialise le suivi temporel. Pour un moniteur, la capture utilise WGC ou, sur demande, la [duplication DXGI](ADAPTATION.md) quand elle est prise en charge. [Mesures](LATENCE.md#gpu-direct).

**Jeux DirectX 11, DirectX 12 et Vulkan.** L’[extension facultative](../src/reshade_game.cpp) utilise les événements de l’[API ReShade 6.8.0](https://github.com/crosire/reshade/blob/v6.8.0/REFERENCE.md). Elle associe un producteur au contexte ReShade en DirectX ou à la chaîne de présentation en Vulkan. Pendant les présentations, elle vérifie environ toutes les 150 ms une [demande locale](../src/game_request.hpp) identifiée par le processus, la fenêtre, le LUID et les dimensions physiques de la zone cliente. Le dernier lecteur libère la demande en fermant son handle. En l’absence de demande compatible, le jeu économise la conversion et les copies. Le protocole de texture reste utilisable sans ces événements par les sources autonomes.

**[DirectX 12](../src/game_dx12.hpp).** Après le rendu ReShade, la file graphique copie le tampon dans une des deux textures D3D12 partagées puis rétablit l’état de présentation. Le [périphérique D3D11.4 privé](../src/game_bridge.hpp) attend sur le GPU la valeur de clôture associée à la copie. Il publie la couleur et signale la fin de sa lecture. Si la prochaine texture reste occupée, le producteur saute l’image. Ce chemin ne modifie pas la file DXGI du jeu.

**[Vulkan](../src/game_vulkan.hpp).** L’[import Win32](../src/game_vk_import.hpp) vérifie le LUID et la famille graphique puis associe trois allocations D3D12 à des images Vulkan. L’événement `present` enregistre la copie avant les effets. ReShade soumet la liste en tenant compte des sémaphores du jeu. L’extension restitue le tampon de présentation et transfère l’image copiée en disposition `GENERAL` à la famille externe. Après le retour de `vkQueuePresentKHR`, `finish_present` demande un signal de chronologie sur cette même file. Un fil attend ce signal et publie via D3D11 sans rapatrier les pixels en mémoire centrale. La clôture de lecture autorise la réutilisation de la texture. Les trois emplacements occupés entraînent l’abandon d’une image. L’attente liée à la présentation reste visible dans les [mesures par mode](LATENCE.md#jeux-explicites).

Le [convertisseur](../src/game_frame.hpp) conserve les codes SDR des tampons BGRA8 ou RGBA8 à un échantillon. Pour le RGBA, la liste de commandes est enregistrée pour une taille donnée, puis rejouée avec restauration de l’état D3D11. Le convertisseur libère toute référence au tampon du jeu avant le retour de l’événement. Les deux shaders compilés restent en cache durant la vie du module. La prise de temps précède la conversion. Le [banc de jeu](../tests/game_benchmark.hpp) utilise un repère distinct, relevé par le jeu juste avant son appel à `Present`.

**Comparaison dans Direct.** Le [moteur](../src/studio.cpp) traite l’image courante ou figée avec les mêmes commandes. Pour N passes, la référence peut être l’original ou l’une des N − 1 premières sorties. Le tracé des zones du HUD suspend temporairement l’affichage de la comparaison. Le [shader de composition](../src/blend.hlsl) affiche le rideau, les deux images côte à côte ou les écarts amplifiés. Le panneau partage les paramètres de cadrage entre les deux vues. [Procédure d’utilisation](STUDIO.md#comparer).

<a id="usages"></a>

## 1. Sources, commandes et transitions

Les trois modes du panneau **Direct** partagent le même moteur de traitement. La source Windows et la manière de définir le rectangle varient.

| Mode | Objet capturé | Comportement |
|---|---|---|
| A · Fenêtre flottante | Application sous la fenêtre en diffusion, zone du moniteur en capture locale | Déplacer la fenêtre par sa barre de titre, ajuster ses dimensions par les bords ou déplacer une autre application dessous. En diffusion, les clics traversent le centre dès l’ouverture. |
| B · Fenêtre suivie | Fenêtre choisie par son identifiant Win32, puis zone cliente | Suivre position et taille. Les clics passent même avec le panneau ouvert. La capture se suspend si la cible perd le premier plan au profit d’une autre application. |
| C · Plein écran | Application au centre en diffusion, moniteur entier en capture locale | La lentille couvre `rcMonitor` et reste traversante. Le panneau reste ouvert jusqu’à ce que l’utilisateur le masque. L’utilisateur peut changer d’application sous la lentille. |

**Au démarrage**, l’application [signale les DLL manquantes](STUDIO.md#dll-au-démarrage), puis restaure les réglages et affiche **Direct** sans lancer de capture. Les préférences des anciennes versions ne changent pas cette destination. Pour une démonstration autonome ou un PNG, utiliser [DLSS5IT-Source.exe](FLUX-GPU.md).

**Pendant la capture**, le panneau reçoit les raccourcis globaux `Ctrl + Alt`. X ferme la lentille. L verrouille ou déverrouille la fenêtre flottante et agit sur le panneau dans les deux autres modes. F bascule en plein écran et C fige la source ou reprend la capture. Ces quatre combinaisons sont réservées avant l’ouverture. En cas de conflit, un message indique la combinaison occupée et l’ouverture s’interrompt. La touche de bascule de l’effet est configurable, avec `Ctrl + Alt + E` par défaut. `Ctrl + Alt + Page haut` ou `Page bas` change le nombre de passes. Si ces raccourcis facultatifs sont indisponibles, leurs contrôles restent accessibles dans le panneau. Le [guide](STUDIO.md#suivi) détaille les interactions.

**Passage en plein écran.** La [surcouche](../src/overlay.hpp) conserve le rectangle libre, le verrouillage et, le cas échéant, la cible suivie. Un second F rétablit le mode précédent. **Retour** reste disponible même sans source en plein écran diffusé. Depuis un suivi, il vérifie d’abord que la cible existe encore. En cas de fermeture, il arrête la session et demande une nouvelle sélection. Une ouverture directe en C revient à la fenêtre flottante. L’arrêt libère les raccourcis et restaure le rectangle manuel.

**Gel de la source.** `Figer l’image` garde la texture d’entrée sur le GPU. Le moteur continue de libérer les trames en attente sans changer la source du calcul. Les réglages de calcul et de comparaison restent disponibles. `Reprendre` rétablit les images courantes. Un changement de source, de géométrie de capture ou de mode annule le gel. Le zoom et les coordonnées du centre modifient uniquement le cadrage de comparaison.

<a id="inventaire"></a>

## 2. Inventaire local et dépendances

| Élément | Relevé du 26 décembre 2026 |
|---|---|
| Système | Windows 11 25H2, build 26200.10251, x64 |
| GPU | GeForce RTX 4090, 24 564 Mio signalés par `nvidia-smi`, pilote 621.01 |
| Outils | Visual Studio Build Tools 2022, MSVC 19.44, CMake 3.31.6, Windows SDK 10.0.26100.0 |
| Shaders | Cible `cs_5_1`. CMake précompile la [composition](../src/blend.hlsl), la [synthèse](../src/synthesis.hlsl), la [recherche longue portée](../src/far_motion.hlsl) et la [protection de l’interface fixe](../src/overlay_guard.hlsl) avec `fxc.exe` du SDK Windows. Le code généré est intégré au binaire. Les autres shaders utilisent `D3DCompile`. |
| Intégration | API NGX 0x15, fonctionnalité 18, Dear ImGui 1.91.9b |

Les [essais J1](BANC.md) sur RTX 4090 utilisaient la DLL communautaire 310.8.0.0. DLSS5IT accepte également d’autres modèles x64 qui prennent en charge la [fonctionnalité 18 de NGX sous D3D12](#modele). Le chargement ne dépend d’aucune liste de versions ou d’empreintes.

Le [contrôle du fichier](../src/model_file.cpp) résout le chemin canonique, exige le nom `nvngx_dlssnr.dll` et vérifie l’en-tête PE x64. Le fichier reste ouvert durant la session avec partage en lecture seule. Le journal conserve l’empreinte SHA-256 et le statut Authenticode obtenu depuis le cache local pour identifier la DLL lors des essais. Ces informations servent uniquement au diagnostic. La DLL exécute du code dans le processus de DLSS5IT.

Dans le dossier extrait, DLSS5IT utilise `local/model/nvngx_dlssnr.dll`. L’application ignore les modèles placés dans un répertoire parent. Pour une compilation personnelle sous `build/`, le même chemin est relatif à la racine du dépôt si aucun dossier `local/` ne se trouve à côté de l’exécutable. La présence de `CMakeCache.txt` dans le dossier de l’exécutable ou son parent permet alors de rechercher la racine qui contient `CMakeLists.txt` et `tools/lab.ps1`. Le banc accepte un chemin explicite via `--model`. [get-ngx.ps1](../tools/get-ngx.ps1) et [get-imgui.ps1](../tools/get-imgui.ps1) vérifient les dépendances de compilation dans `local/`. Aucun script ne télécharge le modèle.

### Origine des choix techniques

La documentation initiale s’appuyait sur la [présentation de NVIDIA Research](https://research.nvidia.com/labs/adlr/DLSS5/), les [contrôles d’Omniverse](https://github.com/NVIDIA-Omniverse/ovrtx/blob/main/docs/sensors/cameras/render_modes/dlss_nr.rst#controls) et des expériences communautaires. La [discussion DLSS5-Feeder](https://github.com/jlrouzies-fr/DLSS5-Feeder/issues/131) a servi à comparer les empreintes. [Full-Screen DLSS5 Wrapper](https://github.com/ThioJoe/Full-Screen-DLSS5-Wrapper/blob/main/Readme_Advanced.md) et [DLSS5-AnyWindow](https://github.com/Shangyuwang11/DLSS5-AnyWindow#dlssnr-ai-filter) ont orienté les essais de capture et de réglages. La compatibilité décrite ici repose sur les exécutions locales avec le matériel et le binaire identifiés ci-dessus.

<a id="architecture"></a>

## 3. Architecture Windows x64

Le choix de C++20 simplifie l’interopérabilité entre Win32, C++/WinRT, Direct3D et NGX. Le [projet CMake](../CMakeLists.txt) construit `lens-bench.exe` pour les expériences reproductibles et, avec `LENS_STUDIO=ON`, `DLSS5IT.exe` pour les usages interactifs. L’interface requiert `LENS_NGX=ON`. Le banc peut aussi être compilé avec NGX désactivé pour isoler les contrôles d’image et de conversion. La [source autonome](../examples/gpu_source.cpp) se compile sans NGX. L’[extension pour les jeux](FLUX-GPU.md#jeux) requiert `LENS_RESHADE=ON` et, pour Vulkan, `LENS_VULKAN=ON`.

```text
Moniteur ou fenêtre → WGC / D3D11 ───┐
Producteur D3D11 → texture partagée ─┤
                                     ▼
                      recadrage BGRA8 → source courante ou figée
                                           │               │
                                           │       guidage et DLSS-NR
                                           ▼               ▼
                                      composition et comparaison
                                                     │
                                      présentation DXGI / PNG sur demande
```

| Composant | Responsabilité |
|---|---|
| [Panneau](../src/app.cpp), [surcouche](../src/overlay.hpp), [sélection](../src/window_source.hpp) | Fenêtres, raccourcis, géométrie, interface Dear ImGui et rendu D3D11 du panneau |
| [Studio](../src/studio.cpp) | Commandes, état de la session, cadence, gel de la source, référence de comparaison, statistiques et reprise |
| [Capture](../src/capture.cpp) | Acquisition D3D11, recadrage, partage avec D3D12 et comptage des trames écartées |
| [GPU](../src/gpu.cpp), [mélange](../src/blend.cpp), [présentation](../src/presenter.hpp) | File D3D12, textures, conversions, gain, comparaison, copie et affichage |
| [Mouvement](../src/motion.cpp), [hôte NR](../src/nr.cpp) | Détection de coupe, estimation 2D et évaluation du modèle |
| [Images](../src/image.cpp), [trames](../src/frames.cpp), [banc](../src/main.cpp) | Scènes, décodage et encodage PNG, conversion FP16, mesures d’écart et séries T1 à T4 |

### Deux fils d’exécution

Le fil Win32 utilise un appartement COM STA. Il gère les fenêtres du panneau, du rendu et de la barre de titre, l’interface et les messages du système. Le fil de travail initialise WinRT en MTA et possède la capture, la file GPU, le modèle et la présentation de la lentille. Le [contrat de Studio](../src/studio.hpp) sépare les paramètres `Settings`, la géométrie `Viewport`, les commandes `Request` et l’état publié `Status`. En fonctionnement normal, l’état de Direct communique les mesures et les dimensions au panneau sans lui transmettre les pixels de la sortie.

Le fil de travail vérifie les interruptions entre évaluations. La fermeture de l’application continue de traiter les messages Win32 jusqu’à la libération des ressources du fil de travail, car DXGI peut encore solliciter sa fenêtre.

### Cadence et présentation en local

Le [dossier de conception et de validation](CADENCE.md) précise les budgets GPU, la réutilisation de la correction neuronale et l’ordonnancement des images intermédiaires. Le traitement se fait dans le processus de DLSS5IT, après acquisition de la texture, quelle que soit la voie d’entrée.

### Profils et état persistant

Les [préférences](../src/preferences.hpp) enregistrent séparément les valeurs courantes et trois profils nommés. **Direct** commence à une passe en direct, **Image fixe** à dix et **Expérimental** à vingt avec une échelle de 50 % et la plage de forces étendue. Charger un profil ne démarre aucune capture. **Sauver** remplace le profil sélectionné. Le deuxième profil conserve son emplacement et ses valeurs. Le gel de la source ne fait pas partie des profils.

Le format local `DLSS5IT 6` ajoute à chaque profil les champs `autoScale targetFps halfRate mfg`. La valeur 0 de `mfg` sélectionne Auto, 1 coupe la génération et 2 à 6 fixent le multiplicateur. La migration lit les formats 1 à 5 sans les écraser, avec les nouvelles options désactivées. Le format 5 avait ajouté après la géométrie le code de touche virtuel, le masque Ctrl/Alt/Maj, le coin et les deux interrupteurs d’affichage. Les profils ne changent pas ces préférences globales. La [bascule de l’effet](../src/shortcut.hpp) utilise `RegisterHotKey` avec `MOD_NOREPEAT` uniquement pendant la capture. Une nouvelle affectation est réservée avant de libérer l’ancienne. Les raccourcis fixes, dont l’arrêt d’urgence, restent distincts.

Le plein écran change la géométrie et le passage des clics sans modifier la visibilité du panneau. L’[indicateur](../src/effect_badge.hpp) est une fenêtre Win32 traversante sans activation. Elle suit le client du rendu et ne lit aucun pixel du jeu. Elle exige `WDA_EXCLUDEFROMCAPTURE` en capture locale et utilise `WDA_NONE` en capture d’une application pour la diffusion. Sa valeur provient de `Status::fps` et de `Status::gpuMs`, rafraîchie au plus quatre fois par seconde en régime stable. Le témoin exige une image traitée dans la génération courante.

Le format `DLSS5IT 14` ajoute le choix du réseau à la fin de chaque profil. Les formats 1 à 13 gardent le réseau complet.

Le format `DLSS5IT 4` mémorise la vue de comparaison, l’amplification des écarts, le zoom, le centre du cadrage et la passe de référence pour chaque profil et les réglages courants. À la lecture des formats 1 à 3, la réinjection entre passes est fixée à 1 pour conserver le comportement historique du direct. L’ancienne valeur ne s’appliquait qu’aux essais hors ligne. Le coefficient de boucle reste indépendant.

Le format `DLSS5IT 3` a ajouté à la ligne des paramètres globaux la langue de l’interface (1 pour EN, 0 pour FR). La langue est enregistrée au changement et reste commune aux trois profils. La version 2 a introduit les options de mouvement, la force de stabilisation et jusqu’à quatre rectangles par profil. Les formats 1 et 2 restent lisibles et prennent l’anglais par défaut. Le fichier est limité à 8 192 octets. La lecture vérifie les domaines numériques, les dimensions, le marqueur final et l’absence de données supplémentaires. L’application lit en priorité `local/preferences-v14.txt`. En son absence, elle cherche les formats 13 à 1 du plus récent au plus ancien, y compris le format 13 de la 1.7 et le format 8 de la 1.6. Seul `local/preferences-v14.txt` est remplacé après écriture et vidage d’un fichier temporaire voisin. Un fichier invalide suspend la sauvegarde automatique jusqu’à un enregistrement explicite. Aucun titre d’application, chemin d’image, identifiant de fenêtre ou pixel n’y figure. Le suivi requiert une nouvelle sélection après redémarrage.

<a id="capture"></a>

## 4. Capture, synchronisation et présentation

### Coordonnées et exclusion

Les [ressources Windows](../src/app.rc) intègrent l’icône de l’application. Le [panneau](../src/app.cpp) privilégie les fontes Windows Cascadia Mono et Consolas. La nouvelle présentation s’inspire de [Radicle](https://radicle.dev/). Le rose indique l’action principale, le lilas les sélections et le cyan les rubriques. Depuis la version 1.7, la sélection du moteur de génération et le réglage de la résolution occupent l’espace auparavant réservé à l’illustration et à l’aperçu.

Le lancement exige le contexte [Per Monitor V2](https://learn.microsoft.com/en-us/windows/win32/hidpi/high-dpi-desktop-application-development-on-windows). Les coordonnées du rectangle sont des pixels physiques du bureau virtuel. Elles peuvent être négatives. Après `WM_DPICHANGED` ou `WM_DISPLAYCHANGE`, le panneau réévalue sa taille de police selon la densité et l’espace disponible. La lentille masque l’ancienne présentation et change de génération. Le panneau ne l’affiche de nouveau qu’après confirmation d’une image de la génération courante.

Le rendu DXGI utilise une surface `WS_POPUP | WS_THICKFRAME` sans bordure interne, avec `WS_EX_TOPMOST`, `WS_EX_NOACTIVATE`, `WS_EX_TOOLWINDOW` et `WS_EX_LAYERED`. Le mode A ajoute une fenêtre Win32 indépendante avec barre de titre, croix, bordures de redimensionnement et style `WS_EX_APPWINDOW`. Seule sa surface GDI utilise la clé de transparence `LWA_COLORKEY`. Les couleurs du rendu n’y participent pas. La barre peut recouvrir le haut de l’image au bord du moniteur pour rester accessible sans déplacer le recadrage.

L’opacité `LWA_ALPHA` de la surface DXGI est indépendante de la barre. En mode A, elle vaut zéro si le traitement est coupé ou pendant le déplacement. Le curseur commande le mélange du résultat avec l’arrière-plan par DWM sans toucher aux textures du moteur. En mode A, `pinFloating` vérifie l’ordre des fenêtres et replace si nécessaire le rendu et la barre au-dessus du panneau sans changer la fenêtre active. En B et C il repasse au-dessus du rendu pour permettre les réglages. Le verrouillage masque la barre. En mode traversant, `WS_EX_TRANSPARENT` et `HTTRANSPARENT` permettent d’interagir avec le contenu sous-jacent.

**Diffusion activée par défaut.** Le panneau, la fenêtre et le rendu utilisent `WDA_NONE`. Le moteur exige une fenêtre externe avant toute capture. Il n’ouvre aucune session de moniteur dans ce mode. En A et C, l’interface recherche environ toutes les 33 ms une fenêtre visible sous le centre de la zone. À défaut, elle retient la première intersection compatible d’au moins 64 × 64 px. Le rendu se limite à l’intersection avec les limites DWM de cette fenêtre. L’extérieur reste transparent. Cela permet de diffuser le résultat sans le réintroduire dans la source. Il s’agit du contenu d’une seule application, qui peut inclure des parties masquées par une autre fenêtre.

**Priorité en fenêtre flottante.** Si le panneau passe sous le centre de la lentille, `findUnderlay` peut conserver la source active tant qu’elle reste compatible. Il ne choisit aucune nouvelle application cachée derrière le panneau. Déplacer la lentille elle-même réinitialise la source. Si elle aboutit sur le panneau sans autre source active, le rendu se suspend pour éviter l’autocapture.

Quand la fenêtre vidéo glisse sous la lentille, `syncUnderlay` compare la source, ses dimensions et le rectangle couvert. Si seule la position de la source change, le moteur recalcule les décalages de lecture de la texture sans masquer le rendu. Le verrouillage et le passage des clics restent inchangés.

**Capture locale.** Si l’utilisateur désactive **Bureau à distance**, les trois fenêtres utilisent [`WDA_EXCLUDEFROMCAPTURE`](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwindowdisplayaffinity) pour éviter la récursion lors de la capture du bureau. La diffusion peut alors les faire disparaître toutes les trois. L’interface contrôle l’attribut demandé avant ouverture et affichage, puis environ chaque seconde. Le moteur le contrôle sur la sortie à chaque interrogation. Une divergence arrête le traitement. La fermeture rétablit `WDA_NONE`.

### Du rectangle à la texture

- **A · Fenêtre flottante.** La taille minimale de manipulation est de 192 × 144 px. En diffusion, le centre laisse passer les clics dès l’ouverture. En local, le bord actif du rendu mesure 12 px. Le déplacement ou redimensionnement interactif suspend le calcul entre `WM_ENTERSIZEMOVE` et `WM_EXITSIZEMOVE`. À la fin du geste, le cadre tient entièrement sur le moniteur le plus proche. La barre apparaît immédiatement et reste visible sans source. Le déplacement suspend le rendu sans redimensionner la fenêtre en fonction de la source.
- **B · Fenêtre suivie.** `EnumWindows` énumère les fenêtres principales visibles. Les filtres écartent notamment les fenêtres outils, celles de DLSS5IT et celles masquées par DWM. Le nom de l’exécutable, si accessible, et le titre servent de libellé. L’identité contrôlée associe `HWND`, identifiants de processus et de fil, et atome de classe. Un titre variable convient. Si l’identité disparaît, le suivi s’arrête sans basculer sur le bureau.
- **C · Plein écran.** La lentille adopte les limites du moniteur qui la contient. Le raccourci L agit sur le panneau tout en laissant les clics traverser la lentille. La bascule F garde sa destination de retour.

En B, `GetClientRect` puis `MapWindowPoints` déterminent la zone cliente. Le code confronte la surface reçue aux dimensions de `DWMWA_EXTENDED_FRAME_BOUNDS`, puis si nécessaire à `GetWindowRect`. Il exige une correspondance exacte sur les deux axes avant de retirer les marges. Six trames incompatibles successives peuvent déclencher une reconnexion. Une simple translation préserve la texture de la cible. Un redimensionnement masque la lentille et attend 100 ms de stabilité lorsque la taille précédente est connue. Le pool de capture est recréé si `ContentSize` change.

Le suivi se suspend lorsque la cible est réduite, masquée, hors de tous les moniteurs, inférieure à 64 px sur un axe ou quand le premier plan appartient à une autre fenêtre que la cible ou le panneau. Le fil de travail libère alors la capture. Il rouvre la même source lorsque les conditions redeviennent favorables.

### Acquisition et transfert entre API

[Windows Graphics Capture](https://learn.microsoft.com/en-us/windows/apps/develop/media-authoring-processing/screen-capture) utilise `CreateForMonitor` en A et C locaux. Le mode B et les trois modes en diffusion utilisent [`CreateForWindow`](https://learn.microsoft.com/en-us/windows/win32/api/windows.graphics.capture.interop/nf-windows-graphics-capture-interop-igraphicscaptureiteminterop-createforwindow). La session désactive la capture du curseur et demande la suppression de la bordure lorsque l’API le permet. Windows peut conserver son indicateur. Si `IGraphicsCaptureSession5` est disponible, le code demande un [intervalle minimal](https://learn.microsoft.com/en-us/uwp/api/windows.graphics.capture.graphicscapturesession.minupdateinterval?view=winrt-26100) de 1 ms. Cette valeur évite le [cas où Windows ignore une première demande à zéro](https://github.com/robmikh/Win32CaptureSample/issues/92). La cadence effective dépend toujours de la source et du système.

Le contexte `CaptureContext` appartient au fil de travail. Il permet de réutiliser le périphérique D3D11 et la synchronisation entre les ouvertures. Chaque source possède sa propre session. L’arrêt libère la session et ses textures de recadrage. Une reconnexion après erreur recrée aussi le contexte. Depuis la 1.4, Direct ne lit la texture que par le contexte GPU géré. Quand sa clôture confirme que toutes les lectures sont terminées et qu’aucune liste n’est ouverte, la copie suivante peut se passer du second signal de libération D3D12 et de l’attente correspondante côté D3D11. Les clients utilisant directement la file gardent cette synchronisation. Le signal D3D11 après la copie et son attente D3D12 avant la lecture restent obligatoires dans les deux cas.

Le pool `CreateFreeThreaded` réserve deux surfaces BGRA8 pour les arrivées. `FrameArrived` signale un événement. En direct ordinaire, le fil attend au plus 8 ms avant de réexaminer l’état. Il retire au plus la capacité du pool à chaque collecte, garde la dernière trame reçue et compte les abandons. Après quatre arrivées traitées en retard, il peut attendre une trame plus récente pendant 8 ms au maximum, une fois par seconde au plus. Il conserve l’image disponible pendant cette attente. La [mesure du retard](../src/capture.cpp) repose sur l’heure du signal de capture.

En diffusion, A et C réservent une troisième surface pour garder la dernière fenêtre complète. Le moteur copie directement le rectangle utile vers la texture partagée et peut recadrer une photo immobile. Il libère l’ancienne trame lors de son remplacement, de la recréation du pool et de la fermeture. Si une nouvelle trame porte le même horodatage sur le même rectangle, il la conserve jusqu’à la collecte suivante pour laisser arriver une éventuelle remplaçante. La dernière image est traitée même si la source s’arrête. Deux trames au même horodatage peuvent avoir des pixels différents. Une nouvelle copie fait avancer le numéro de contenu et déclenche un recalcul, même à horodatage égal. Une translation à cadrage local inchangé réutilise la texture. La cadence source compte les horodatages distincts. En local, A conserve une copie du moniteur et C réutilise la texture partagée. En B, seul le rectangle client est publié.

Le [sélecteur GPU](../src/gpu.cpp) parcourt les cartes selon l’ordre de performance de DXGI. Il [privilégie](../src/adapter_selection.hpp) les GeForce RTX série 40 ou plus récentes. À défaut, il retient la première GeForce RTX série 30. Le moteur demande ensuite D3D12 au niveau 12_0. La [fiche de compatibilité](COMPATIBILITE.md#gpu) précise le matériel testé. Le périphérique D3D11 de capture utilise le même identifiant d’adaptateur `LUID`. Une texture BGRA8 et une [barrière de synchronisation partagée](https://learn.microsoft.com/en-us/windows/win32/api/d3d11_4/nf-d3d11_4-id3d11device5-opensharedfence) suffisent pour le transfert.

1. Le moteur vérifie la fin de la lecture précédente. Si elle reste à confirmer ou si le client soumet des lectures hors du contexte géré, la file D3D12 émet un signal de libération.
2. D3D11 attend ce signal quand il est nécessaire, exécute `CopySubresourceRegion`, signale la nouvelle valeur du compteur et appelle `Flush`.
3. D3D12 attend la publication avant de lire la texture. Celle-ci reste inchangée pendant toutes les passes.

Pendant une série longue en direct, le moteur vérifie les arrivées WGC entre deux passes dès que 8 ms se sont écoulées depuis la dernière vérification. Il garde au plus une image en attente pour la série suivante et rend les surfaces périmées à Windows. Ce délai sert de seuil de vérification, sans attente supplémentaire. Le recadrage publié pour la série en cours reste intact. Le contrôle des interruptions s’exécute toujours entre les passes.

### Couleur, échelle et présentation

Le chemin SDR traite les composantes RGB comme des valeurs sRGB. Les textures de travail RGBA16F conservent les valeurs encodées. Pour le redimensionnement bilinéaire et le mélange, le shader décode les composantes, calcule en lumière linéaire et réencode. À dimensions identiques, il lit directement le pixel. L’écriture FP16 arrondit les mantisses des valeurs normales au plus proche avec départage au pair. La sortie d’affichage borne les valeurs sur 8 bits et force l’opacité.

L’échelle interne du direct va de 12,5 à 100 %. Chaque dimension est arrondie indépendamment puis bornée entre 64 et 8 192 px. Sur une source de 3 840 × 2 160, les préréglages ⅓, ½, ⅔ et 1 donnent 720p, 1080p, 1440p et 2160p. Le [modèle DLSS NR](../src/nr.cpp) garde la même résolution en entrée et en sortie avec `DLSSNR.Upscaling = 0`. Depuis la 1.7, [DLSS Super Resolution](SUPER-RESOLUTION.md) peut prendre la suite. Sans reconstruction, la 1.7 agrandissait toute l’image du modèle par interpolation bilinéaire. Depuis la 1.8, le [shader de composition](../src/blend.hlsl) garde la capture à la taille du rectangle et y ajoute les changements du modèle. Seule la boucle de Direct agrandit encore l’image entière.

<a id="detail"></a>

**Détail d’origine sous 100 %.** Le shader réduit la capture exactement comme l’entrée du modèle, puis agrandit seulement l’écart entre le résultat et cette réduction. Pour une capture C, sa réduction R et un résultat X, il affiche `C + A(X − R) + p × (C − A(R))`, où A est l’agrandissement bilinéaire. La pente p est commune aux trois canaux. Elle vient de la régression de `X − R` sur R dans les quatre texels voisins, avec une borne entre −1 et 0. Elle reste à 0 quand le modèle garde le contraste local. Elle se rapproche de −1 quand il l’efface, ce qui limite les contours sombres dès trois passes. Le détail n’est jamais amplifié.

Un modèle qui ne change rien restitue la capture exacte. Le calcul couvre le résultat, la passe de référence, les écarts, la protection automatique du HUD et l’export PNG. En demi-cadence et en rendu découplé, le [shader de réutilisation](../src/synthesis.hlsl) part de la même réduction pour ne pas confondre un changement du modèle avec une différence de filtrage. À 100 %, les pixels sont ceux de la version 1.7.

[DLSS SR](../src/super_resolution.cpp) et [DLSS-G par textures](../src/texture_fg.cpp) partagent une [session NGX](../src/ngx_session.hpp) par périphérique D3D12. Le moteur de Direct la rejoint et la garde ouverte jusqu’à la fermeture de l’application. L’accès aux fonctions NGX est sérialisé, y compris pour les appels du module NR au même noyau. Les attentes GPU ont lieu hors du verrou. Chaque fonction garde ses paramètres et son historique. Le [contrôleur de Direct](../src/live_upscaler.hpp) mémorise un refus pour les dimensions courantes et conserve la dernière texture afin de réafficher une image fixe sans nouvelle évaluation.

Le [contrôle de taille](../src/nr_size.hpp) écarte la paire exacte 64 × 64 à la suite d’un [incident D3D12](VALIDATION.md#stabilite). L’échelle automatique évite cette paire tant que le plafond manuel le permet. Sinon, le moteur présente la source et garde les réglages accessibles. L’adaptateur contrôle également la capacité à la création et les dimensions des textures avant l’évaluation.

La préparation de l’entrée et la première passe neuronale partagent une liste de commandes D3D12. En direct, sans stabilisation, la dernière passe, la composition et la copie vers DXGI partagent aussi une liste. Une seule soumission suffit donc au rendu courant à une passe sans analyse de mouvement. Deux tables de descripteurs distinctes évitent que la composition écrase les liaisons de la préparation. Les horodatages GPU délimitent la partie neuronale à l’intérieur de ce lot. La stabilisation nécessite la sortie de la dernière passe avant la composition et conserve sa propre soumission.

La chaîne de la lentille utilise cinq tampons RGBA8 en `FLIP_DISCARD`. Le moteur attend toujours la fin de la copie avant `Present(0, 0)`. Le cinquième tampon coûte environ 8 Mio en 1080p et 32 Mio en 4K. Le [banc de latence](LATENCE.md#flottante) mesure aussi l’âge des images en multipasse. Le panneau D3D11 a sa propre chaîne avec `Present(1, 0)`. Depuis la version 1.7, le panneau n’exige plus de lecture GPU vers CPU de l’image toutes les 250 ms, ni de texture D3D11 pour l’aperçu. Le tracé des zones du HUD utilise une grille de coordonnées normalisées. Une source immobile permet de redessiner à partir des textures conservées.

<a id="modele"></a>

## 5. Contrat de traitement neuronal

### Chargement et cycle de vie

Les essais initiaux ont relevé `0xBAD00002` à l’initialisation depuis le processus principal et `0xBAD0000B` à la création via le chargeur officiel. Le [journal J1](BANC.md) décrit le chemin fonctionnel retenu. L’hôte `lens-nvngx.dll`, construit avec le projet, doit rester à côté de l’exécutable. Son nom fait partie des conditions de compatibilité observées. Le modèle et son adaptateur restent dans DLSS5IT. Quand l’utilisateur installe l’extension facultative, ReShade charge cette extension dans le jeu pour partager les images.

Le Studio charge le modèle à la première évaluation. L’effet désactivé présente explicitement la capture témoin. Une erreur de chargement est signalée à l’utilisateur. Le projet ne simule aucune passe neuronale.

1. L’hôte initialise NGX par `NVSDK_NGX_D3D12_Init_with_ProjectID` avec le moteur personnalisé `dlss5it-1.8` et l’identifiant `6146f5c2-6180-4b79-9c46-a10897749730`. La [version du projet CMake](../CMakeLists.txt) détermine à la fois ce suffixe et la version affichée par Windows pour les exécutables et l’adaptateur. `AllocateParameters` fournit le bloc de paramètres.
2. Il ouvre la DLL locale par son chemin absolu avec `LoadLibraryExW` et `LOAD_LIBRARY_SEARCH_SYSTEM32`. Avant d’initialiser le modèle, l’adaptateur vérifie la présence des cinq fonctions `NVSDK_NGX_D3D12_*` nécessaires, `Init_Ext`, `CreateFeature`, `EvaluateFeature`, `ReleaseFeature` et `Shutdown1`. La création de `NVSDK_NGX_Feature_Reserved18` demande `Balanced`, `Upscaling = 0` et des rapports d’échelle de 1. `DLSSNR.Hint.Render.Preset` vaut 1 pour le réseau complet et 2 pour le [réseau rapide](#reseau).
3. `EvaluateFeature` réutilise le même objet tant que la capacité reste stable. En mode automatique, le plafond manuel fixe la capacité. Les changements de palier recréent les textures de travail et réinitialisent l’historique. Un changement de capacité ou de réseau recrée aussi la fonctionnalité.
4. À la fermeture, le module NR traite `ReleaseFeature` et `Shutdown1` pour le modèle avant de décharger sa DLL, puis `DestroyParameters` pour le noyau NGX. Le `Shutdown1` du noyau vaut pour tout le périphérique D3D12. Il détruit aussi les fonctions que DLSS SR et DLSS-G ont créées depuis l’exécutable. Le module NR ne l’appelle donc que si aucune session commune n’est ouverte. Sinon, la dernière référence de cette session ferme le noyau. Le [test du noyau partagé](../tests/shared_core_tests.cpp) couvre une erreur de calcul, un échec au démarrage et une fermeture normale, dans les deux modes de rendu. Le journal conserve les codes de retour.

<a id="reseau"></a>

### Choix du réseau

Le fichier 310.8.0.0 contient un seul réseau. Le fichier 310.9.16.0 contient le même, octet pour octet, et un second plus petit. Le [contrôle du fichier](../src/model_file.cpp) cherche la ressource `WEIGHTS_CC_SMALL_FP8` sans exécuter la DLL ni relire son contenu, en moins d’une demi-milliseconde.

La création ne permet pas de détecter le second réseau. Le fichier 310.8.0.0 répond succès à la valeur 2, note dans son journal qu’il revient au préréglage 1 et rend les mêmes pixels. La valeur 0 change de sens. Elle désigne le réseau complet dans 310.8.0.0 et le réseau rapide dans 310.9.16.0. L’adaptateur envoie donc toujours 1 ou 2, et 2 uniquement si la ressource est présente.

Un refus à la création du réseau rapide est noté `nr.create.fast` dans le journal. L’adaptateur annule la liste de commandes, recrée la fonctionnalité avec le réseau complet et Direct continue. Il réessaie au changement de capacité suivant ou à la prochaine activation du choix. La fonctionnalité séparée d’Optical Flow utilise le même réseau que la chaîne principale.

### Paramètres d’évaluation

Les clés suivantes portent le préfixe `DLSSNR.`. Les quatre textures utilisent leur surface entière avec une origine à (0, 0). L’hôte fait passer les ressources depuis `COMMON` vers `NON_PIXEL_SHADER_RESOURCE` en lecture ou `UNORDERED_ACCESS` en écriture et les ramène à `COMMON` après l’appel.

| Clés | Valeurs envoyées |
|---|---|
| `Color`, `Output` | Deux textures distinctes RGBA16F à la résolution de calcul |
| `MVec`, `MVecScaleX`, `MVecScaleY` | RG16F, vecteurs nuls ou estimés, deux facteurs à 1 |
| `Depth`, `DepthInverted` | R32F constant à 0,5 et indicateur à 1 |
| `Intensity`, `LocalToneStrength`, `LocalStructureStrength` | Trois flottants indépendants |
| `Style`, `UseAutoMask` | Entier de 0 à 2 et masque automatique 0 ou 1 |
| `Enabled`, `UICorrection` | 1 et 0 |
| `Reset` | 1 au démarrage d’une série, après invalidation ou pour chaque passe sans historique temporel |

Les essais décrivent les paramètres de la DLL utilisée pour les mesures. D’autres versions peuvent les interpréter différemment. L’hôte ne transmet ni masque de contrôle local ni paramètre spécifique à la peau. La profondeur uniforme ne renseigne ni les distances ni les occultations. Le texte et les éléments du HUD font partie de la couleur soumise au modèle.

### Mouvement et coupes

En estimation standard, le shader compare deux captures brutes successives. Par bloc de 16 × 16 px de calcul, il cherche un déplacement entier de −7 à +7 sur chaque axe à partir de 64 échantillons de luminance. Un résultat peu fiable revient à zéro. Le vecteur indique la direction **du pixel courant vers son emplacement dans l’image précédente**, en pixels de calcul. Le moteur le transmet à la première passe avec historique temporel, hors remise à zéro, si l’estimation est activée. Les passes suivantes observent la même capture et utilisent zéro.

En boucle vivante ou en direct simple passe avec historique, le moteur contrôle aussi les coupes, même lorsque les vecteurs sont désactivés. Il compare 256 zones de 16 échantillons RGB et ne rapatrie qu’un score de quatre octets. À partir de 0,16, il réinitialise la chaîne avant l’évaluation. Un flash peut déclencher une fausse coupe. Un mouvement trop rapide, une occultation ou deux objets dans le même bloc peuvent fausser les vecteurs.

### Mouvement, filtrage et restauration du HUD en direct

Les modes A, B et C partagent les mêmes étapes. Les paramètres sont indépendants du choix de source.

1. Quand [Optical Flow](OPTICAL-FLOW.md) est actif, le champ matériel remplace les vecteurs par blocs. Le modèle garde un historique sur la première passe. En multipasse hors boucle, une session distincte suit les premières passes consécutives. La deuxième passe réinitialise la session ordinaire et conserve la couleur réinjectée. Le choix de profil, un changement de dimensions et une coupe invalident la référence.
2. La [stabilisation](../src/stabilizer.cpp) est facultative. Sans Optical Flow, elle demande à l’estimateur standard le déplacement nécessaire à la reprojection. À la résolution de calcul, elle ajoute à la sortie précédente la variation de la capture brute alignée. Cela conserve immédiatement une variation de luminosité. Le poids historique maximal vaut 0,8 fois la force. Il décroît entre 0,008 et 0,07 d’écart maximal RGB. Une rupture de contraste par rapport aux quatre voisins réduit aussi le poids. Pour un déplacement fractionnaire, un mélange de couleurs opposées peut produire la bonne moyenne. Le filtre tient alors compte du texel le plus proche et de l’écart avec la sortie neuve. Il limite ensuite l’historique aux couleurs des quatre voisins et du centre avec une marge de 0,018 et un écart maximal de 0,09 au centre. Un déplacement non fini, un point hors champ ou une référence absente conserve la sortie neuve. La boucle réinjecte la sortie du réseau avant filtrage.
3. Le [compositeur](../src/blend.cpp) convertit les coordonnées normalisées des zones protégées à la taille de présentation. Il restitue le RGB de la source dans leur union, même à échelle réduite ou avec gain, comparaison et indicateur de passes. Aucun masque du HUD n’entre dans les vecteurs, le modèle ou le filtre. Un changement de rectangle peut donc être affiché sans relancer le réseau.

La protection automatique utilise le contraste et la stabilité des pixels dans la capture, indépendamment des rectangles. Le chemin des traits fins recherche une couleur fixe sur un fond qui varie. Pour un trait clair bordé de sombre, le détecteur vérifie trois sections alignées. Un point clair doit présenter un contraste sur les deux axes et un liseré ou un changement du voisinage. La confiance atteint son maximum après trois transitions au minimum. La tolérance de dix niveaux par canal pour le nouvel apprentissage peut atteindre 28 pour maintenir un point déjà confirmé. L’option peut donc aussi conserver une partie du décor. Le masque utilise la couleur de la capture courante.

En rendu découplé, la [reconstruction de la correction](../src/synthesis.hlsl) compare la capture récente à celle qui a servi au calcul neuronal. Deux voisins opposés en désaccord sur un même axe réduisent la confiance, même si les couleurs centrales coïncident. Un seul voisin différent reste compatible avec une silhouette valide. Sur une bande de 16 pixels de calcul au bord, un vecteur nul peut masquer une sortie de champ. Pour rejeter la correction, il faut alors retrouver le déplacement vers l’intérieur et la couleur de l’ancien pixel à sa nouvelle position. En cas de rejet, on conserve le pixel brut récent. Half Rate garde son propre chemin. Les [mires de contrôle](VALIDATION.md#finals-hud) couvrent les surfaces découvertes, la translation, le sous-pixel et la stabilité à l’arrêt.

Les [essais de mouvement](MOUVEMENT.md) comparent les vecteurs nuls, estimés, inversés et doublés. Face aux vecteurs nuls, la variation RGB après compensation diminue de 62 % sur le panoramique synthétique et de 30 % sur le texte défilant. Ces séquences courtes isolent la convention des vecteurs. La qualité en jeu doit être évaluée séparément.

<a id="experiences"></a>

## 6. Quatre mécanismes à isoler

### A. Forces internes

L’interface propose par défaut les intervalles 0 à 1. Le mode étendu ouvre les trois forces jusqu’à 10 et signale les valeurs au-delà de 1. Le banc en ligne de commande accepte de −10 à 10. Les bornes sont celles de l’application. La réponse du modèle peut saturer. Sur Canal, les dix PNG à intensité 1 et 2 étaient identiques. Une tonalité de 4 ou une structure de 5 changeait la première passe. Pour isoler chaque effet, conserver les autres réglages, le style et le masque, puis comparer avec [les séries de référence](BANC.md#laboratoire).

### B. Passes successives sur une capture

Le direct accepte **1 à 100 passes par image**. Hors boucle, la première reçoit la source courante ou figée. À réinjection complète, chaque passe suivante reprend la sortie FP16 de la précédente par échange des deux textures. À une valeur inférieure, le moteur mélange la source et la sortie précédente sur le GPU. L’image n’est présentée qu’une fois la série achevée. Pendant les longues séries, le fil publie la progression environ toutes les 50 ms entre deux évaluations.

En direct ordinaire sans Optical Flow, une seule passe avec historique permet au modèle de réutiliser son état d’une capture à l’autre. Avec plusieurs passes, la première remet cet état à zéro à chaque nouvelle capture. La case d’historique s’applique alors aux passes d’une même image. La désactiver impose `Reset = 1` à toutes les passes.

La charge peut réduire le débit. Le moteur conserve le nombre de passes demandé pour chaque évaluation complète. L’échelle reste fixe, sauf si l’utilisateur active son ajustement automatique. Si les paramètres de calcul ou la source changent, l’interruption entre deux évaluations évite de publier une série devenue obsolète. Une évaluation GPU déjà soumise doit finir.

### C. Réinjection et boucle vivante

Deux coefficients indépendants, compris entre 0 et 1, règlent le retour de la sortie vers l’entrée. Pour une capture S, une sortie finale précédente X et une sortie intermédiaire P, le [mélange](../src/blend.hlsl) s’effectue en lumière linéaire avant réencodage.

```text
entrée de la première passe = (1 − β) × S + β × X
entrée de la passe i > 1    = (1 − α) × S + α × P(i − 1)
```

- **Réinjection** α (`feedback`, initialement 1) règle le mélange entre deux passes de la même image. Avec α = 0, chaque passe après la première reçoit S. Avec α = 1, la sortie précédente fournit toute l’entrée.
- **Boucle en direct** β (`liveBeta`, initialement 0,5) agit entre deux images. Hors boucle, au démarrage ou après réinitialisation, la première passe reçoit S seule. Avec β = 1, la boucle peut continuer à transformer la dernière sortie même si l’écran reste immobile.

L’historique temporel du réseau reste indépendant des deux coefficients. En boucle, il peut traverser les séries même pour N supérieur à 1.

La cadence réglable de 1 à 60 étapes par seconde donne une limite de programmation. Elle dépend du coût total d’une étape. En boucle vivante, la pause conserve la source et le résultat pour la comparaison. Entre deux étapes, le moteur continue de vider le pool WGC et garde au plus une image récente en attente, sans modifier la paire affichée. Cela évite de reprendre sur une ancienne image après une coupe pendant la pause. L’avance unitaire réalise une nouvelle série puis reste en pause. La remise à zéro repart de la capture.

Un changement de source, de génération, de rectangle libre, d’échelle, de forces, de style, de masque, d’historique, de nombre de passes, d’effet, de guidage ou de réinjection invalide le calcul. Une reprise de capture, une coupe détectée ou un horodatage qui recule réinitialisent aussi la chaîne. Hors boucle, un écart supérieur à 500 ms entre deux horodatages distincts déclenche cette précaution.

### D. Gain de sortie et comparaison

Le gain externe g, réglable de 0 à 4, agit à la composition. Pour la source S et la sortie X, le [shader](../src/blend.hlsl) calcule `S + g × (X − S)` en lumière linéaire, quelle que soit la passe de référence. À 0, il affiche l’original tout en gardant le coût des évaluations si l’effet est actif. À 1, il restitue le résultat. Au-delà, les valeurs peuvent dépasser la plage d’affichage. La réinjection utilise toujours X avant le gain.

Avec **Comparer**, choisir le gain 1 pour isoler les changements dus aux passes. Le **Rideau** juxtapose les deux vues au même emplacement. **Côte à côte** ajuste les deux images à deux zones de largeur identique en conservant leurs proportions. **Écarts** calcule les différences absolues par canal RVB après quantification SDR sur 8 bits, puis les amplifie jusqu’à saturation. Les zones protégées conservent les pixels de la source. Cette carte est distincte des mesures flottantes du banc.

Le zoom de 1× à 16× et le centre du cadrage sont communs aux deux vues. Régler **Centre X** et **Centre Y** au-delà de 1× et revenir à 1× pour afficher le cadre entier. La barre de titre reste extérieure au rendu. En position verrouillée, le shader affiche le nouveau nombre de passes pendant 1,4 s après présentation du résultat et préserve les zones protégées.

<a id="protocole"></a>

## 7. Comparaison interactive et protocole reproductible

### Conserver une référence en direct

Pour examiner une photographie, ouvrir une visionneuse ou déposer le PNG dans [DLSS5IT-Source](FLUX-GPU.md). La fenêtre flottante permet de choisir le détail à traiter. Figer sa source avant de modifier les paramètres. Pour comparer une passe n à une passe ultérieure N, régler **Passes** sur N et **Référence** sur n.

Une référence intermédiaire nécessite une texture FP16 supplémentaire à la résolution de calcul. Le moteur ajoute sa copie GPU à la liste de commandes de la passe choisie. La passe suivante peut ainsi réutiliser la texture de travail sans attente supplémentaire sur la file. À 1 920 × 1 080 et 8 octets par pixel, la référence occupe environ 15,8 Mio. La référence 0 utilise la source déjà disponible.

Le moteur conserve la référence jusqu’à l’évaluation suivante. Masquer puis réafficher la même comparaison laisse une boucle en pause sur la même itération. Choisir une autre passe intermédiaire exige de recalculer la série depuis la source. Le moteur lit les pixels pour l’export PNG à la demande. Les comparaisons de pixels du banc sur de petites mires utilisent une lecture distincte, réservée aux compilations de test avec `LENS_STUDIO_PROBES` et `Viewport::testReadback` activé.

Le nombre de passes détermine le calcul à effectuer sur l’image. L’historique temporel interne du modèle est piloté par `Reset`. Pour conserver une trace de chaque étape avec les paramètres et les mesures, utiliser le banc hors ligne.

### Témoins et séries du banc

Le [banc](BANC.md) et le Studio partagent `Session::apply`. Le banc pilote lui-même les entrées, les contrôles et les sorties de chaque série. Son invocation sans `--model` ne charge aucun modèle. Pour le premier essai, choisir dix étapes par série avec vecteurs nuls, profondeur 0,5, forces à 1, style 0 et masque actif.

| Série | Entrée | Historique NR | Question |
|---|---|---|---|
| T0 | Original, copie D3D12 et conversion FP16 | Aucun | L’aller-retour depuis le PNG préserve-t-il les composantes 8 bits ? |
| T1 | Toujours l’original | Remis à zéro à chaque passe | Quelle est la variabilité de répétition ? |
| T2 | Sortie précédente après la première passe | Remis à zéro à chaque passe | Quelle dérive produit la réinjection seule ? |
| T3 | Toujours l’original | Conservé après la première passe | Que change l’état temporel seul ? |
| T4 | Sortie précédente après la première passe | Conservé après la première passe | Comment les deux mécanismes interagissent-ils ? |

Le banc remplit la destination de valeurs non numériques avant chaque évaluation. La lecture refuse toute composante non finie, ce qui détecte aussi les pixels laissés intacts. Lorsque plusieurs séries sont exécutées ensemble, l’écart absolu moyen RGB entre leurs premières passes et la première référence doit rester inférieur ou égal à 10⁻⁶. L’essai du modèle sans série compare également la première sortie à cinq répétitions et produit la carte `delta-x8.png`.

`mesures.csv` consigne par étape le temps GPU neuronal, les écarts absolus moyens à l’original et à l’étape précédente, la proportion de composantes RGB en dehors de [0, 1], la remise à zéro et la mémoire locale DXGI. Les écarts proviennent des valeurs flottantes avant quantification. Une modification de luminosité peut suffire à augmenter l’écart moyen. Pour étudier l’apparition d’un détail, relever sa position et la première passe où il change, puis vérifier les étapes voisines à cadrage constant.

Le [corpus](CORPUS.md) et les [séries longues](DERIVES.md) montrent comment comparer des zones précises. Sur l’image de Wesnoth, le compteur reste lisible à 20 passes et devient illisible à 50. La photo de Curiosity montre d’autres formes de dérive. Ces observations localisées ne définissent aucun seuil universel d’hallucination.

### Sorties locales

- **Banc.** Chaque expérience exige un dossier neuf. `source.png`, `control.png` et `run.log` accompagnent les mesures et les fichiers `T2/pass-000.png`, `T2/pass-001.png` et suivants pour les séries choisies. [lab.ps1](../tools/lab.ps1) ajoute `manifest.json` avec révision Git, empreintes, état de signature, source, GPU, réglages et nombre d’évaluations accomplies. Il contrôle le code de retour, le nombre de lignes et la fin du journal. [compare.ps1](../tools/compare.ps1) produit la comparaison HTML sauf option `-NoHtml`.
- **Direct.** Le fonctionnement normal n’enregistre aucune image automatiquement. **Enregistrer PNG** écrit l’image présentée, avec le cadrage et la comparaison actifs. Le PNG est autonome. Aucun fichier de réglages ne l’accompagne. Le journal de session `local/cache/studio-*.log` aide à retrouver les dimensions, créations du modèle, erreurs et arrêts.

<a id="mesures"></a>

## 8. Mesures de performance

**Le critère de départ est de présenter au moins 30 images vidéo distinctes par seconde à 1 280 × 720 avec une passe sur chacun des trois essais.** Ce seuil correspond à un budget moyen de 33,3 ms par image. Atteindre 60 images par seconde ramène ce budget à 16,7 ms. Le temps neuronal seul ne suffit pas pour conclure.

### Signification des compteurs

Le panneau permet de masquer les statistiques. Le fil de travail distingue les présentations, les horodatages de capture successifs et les itérations de boucle. Il conserve jusqu’à 1 024 enregistrements à retirer via `Studio::takeMeasurements`. Le p95 affiché porte sur les temps GPU des 240 dernières images réelles acceptées au maximum depuis la dernière réinitialisation de la chaîne. Le rapport du banc calcule ses quantiles sur les essais complets.

| Mesure | Couverture |
|---|---|
| `nr_ms` | Somme des temps GPU des appels à NR pour l’image. Un simple rafraîchissement peut conserver la dernière valeur. Le rapport filtre les nouvelles captures pour analyser NR. Le quotient par N donne le coût moyen des passes dans cette image. |
| `motion_ms` | Analyse des captures, y compris le contrôle de coupe lorsqu’il est actif. |
| `gpu_ms` | Somme des lots D3D12 chronométrés du rendu et de la sortie, y compris les intermédiaires et la copie de présentation. Le [panneau et le p95](../src/frame_costs.hpp) utilisent cette valeur une fois la réelle acceptée. Les copies D3D11, l’attente de WGC et le balayage de l’écran sont hors de ce compteur. |
| `neural_queue_ms` | Coût séparé d’une mise à jour neuronale en rendu découplé. Le contrôleur d’échelle l’ajoute une fois au travail GPU de cette entrée. Le cumul peut dépasser le temps écoulé si les files se chevauchent. |
| `frame_ms` | Temps écoulé sur le fil de travail depuis l’interrogation de capture jusqu’au retour de `Present`. L’attente préalable de l’événement en est exclue. |
| `acquire_ms` et `age_ms` | Âge depuis [`SystemRelativeTime`](https://learn.microsoft.com/en-us/uwp/api/windows.graphics.capture.direct3d11captureframe.systemrelativetime?view=winrt-26100) pour WGC ou depuis le repère fourni par le producteur GPU, en unités de 100 ns sur la base de `QueryPerformanceCounter`. Mesure à l’acquisition puis juste avant `Present`. Le signe est conservé si l’horodatage WGC devance la lecture locale. |
| `source_ms` | Pour le clip instrumenté, délai entre les lectures de l’horloge haute résolution avant la présentation du lecteur et avant celle de DLSS5IT. Les temps d’affichage physique restent inconnus. |
| RAM et VRAM | Mémoire résidente du processus et [utilisation du segment local DXGI](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgiadapter3-queryvideomemoryinfo), en Mio. Échantillonnage environ toutes les 500 ms pendant les mesures. |
| CPU et GPU | Temps noyau et utilisateur du processus rapporté au nombre de processeurs logiques. La charge GPU vient de NVML si disponible et englobe tous les usages de l’adaptateur d’indice 0. |

Les [horodatages D3D12](https://learn.microsoft.com/en-us/windows/win32/direct3d12/timing) utilisent la fréquence de la file directe. `Gpu::finish` attend la fin de chaque lot sur le fil de travail avant de lire les compteurs. Cette synchronisation simplifie la réutilisation des textures et la mesure de chaque évaluation. Elle limite également le recouvrement des travaux CPU et GPU.

### Protocole vidéo

Le [lecteur de test](SOURCES.md) affiche un fichier YUV4MPEG2 local de 480 images à une cadence cible de 60 images par seconde, avec une coupe à 240 et au retour au début. Le compteur visuel 16 bits continue de progresser à travers les boucles. La [sonde](../src/clip_counter.hpp) lit une ligne de 128 px du rectangle brut dans le lot de présentation. Un tableau partagé du lecteur associe chaque code à son instant de présentation demandé.

Le [banc vidéo](../tests/benchmark.hpp) prévoit **trois essais de 60 s chacun après 10 s de chauffe par essai et par configuration**. Le mode court de 3,5 s après 1,2 s de chauffe vérifie l’instrumentation. Il est exclu des résultats du protocole.

| Mode | Configurations des [48 essais réalisés](PERFORMANCES.md) |
|---|---|
| B · Fenêtre de 1 280 × 720 puis 1 920 × 1 080 | Capture seule, 1, 2 et 3 passes sans historique. Puis 1 passe avec historique à vecteurs nuls et 1 passe avec estimation. |
| C · Moniteur entier | 1 passe, hauteur interne de 720, 1 080 et 1 440 px dans les limites du moniteur, puis résolution native sans doublon. |

Le débit utile compte les codes vidéo distincts dans chaque fenêtre de mesure. Le débit WGC compte les horodatages distincts consécutifs. Le débit de présentation compte tous les appels réussis, y compris les rafraîchissements. Les trous dans les indices vidéo peuvent provenir du lecteur, du compositeur ou de la capture. Les abandons WGC comptent uniquement les surfaces que le moteur a explicitement écartées. Additionner ces deux compteurs ferait courir un risque de double comptage.

Les fichiers `runs/bench-*/frames.csv` et `resources.csv` alimentent [report-bench.py](../tools/report-bench.py). Le script vérifie les profils, les répétitions, la continuité des identifiants, les dimensions, les horodatages et les échantillons de ressources. Il croise ces données avec le journal de session quand celui-ci est disponible. Les tableaux présentent la médiane et le p95, les débits distincts, les répétitions, les coupes, les charges et les pics observés.

<a id="risques"></a>

## 9. Arrêt, reprise et limites

| Incident | Comportement et action possible |
|---|---|
| DLL absente, incompatible ou erreur NR | Vérifier le chemin, le format x64, les fonctions NGX et la présence de l’hôte à côté de l’exécutable. Si l’échec suit un changement de DLL, fermer l’application et rétablir le modèle précédent. |
| Capture interrompue | Si le périphérique est encore valide, le moteur tente de rouvrir la même source après 250, 500 puis 750 ms. Une trame exploitable remet le compteur d’échecs à zéro. |
| Attente de la première présentation | Le panneau contrôle une limite de 20 s hors suspension, renouvelée si une série progresse. Une image déjà valide sur une source immobile peut rester affichée. |
| Perte du périphérique D3D12 | Si `GetDeviceRemovedReason` signale la perte, **Réinitialiser le moteur** recrée les ressources graphiques sur le fil de travail. Relancer ensuite la capture. Une défaillance du rendu D3D11 du panneau peut imposer de relancer l’application. |
| Pression mémoire ou coût excessif | Arrêter entre deux passes, puis choisir une résolution de calcul ou une série plus courte. Les ressources réutilisables du modèle et de la capture peuvent rester en mémoire entre deux sessions. Une allocation persistante doit être examinée sur plusieurs cycles à configuration comparable. |

La configuration testée associe un bureau SDR avec composition Windows et une RTX 4090. Une configuration HDR, plusieurs adaptateurs, des moniteurs à densités différentes ou un plein écran exclusif demandent des essais dédiés. En A et C, la capture reste limitée à un moniteur. Une application protégée peut refuser la capture ou fournir du noir. Une surface noire valide ne permet pas de reconnaître automatiquement un refus. Le programme ne tente aucun contournement. La compatibilité avec les règles et protections des jeux dépend de chaque titre.

### Portée des contrôles

Avec `BUILD_TESTING=ON`, les définitions `LENS_STUDIO_PROBES` et `LENS_UI_TEST` activent les [sondes de pixels](../tests/worker_checks.hpp) et les scénarios d’interface. Après `Present`, une sonde peut comparer deux extraits superposables de 512 × 512 px au maximum, issus de la capture et de la texture composée. Ce contrôle vérifie les pixels envoyés à DXGI. Une observation à l’écran reste nécessaire pour apprécier la présentation finale. Une perte de périphérique simulée exerce le chemin d’erreur logiciel. Elle ne démontre pas à elle seule une reprise après panne matérielle.

Dans les archives 1.0, le [scénario d’endurance](../tests/soak.hpp) alternait les trois modes, plusieurs charges, la boucle vivante et le retour du laboratoire. Ses quatre cycles de six séquences ont cumulé 1 802,625 s de traitement actif hors interruptions. Les [résultats](VALIDATION.md) détaillent les transitions, la mémoire et les ressources Windows relevées par le [script d’analyse](../tools/report-soak.py). La [matrice](COMPATIBILITE.md) distingue les mires, les applications et le programme de test exécuté sous Snes9x. Aucune partie sur un jeu commercial n’a été mesurée.

Les archives, les DLL, les données personnelles et les résultats bruts restent hors Git. Le ZIP de la version 1.8 exclut le modèle tiers, les DLL NVIDIA, les extensions communautaires, les journaux et les réglages de l’utilisateur.

**Suivi des vérifications** · [Feuille de route et critères d’acceptation](../ROADMAP.md).
