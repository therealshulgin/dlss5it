# DLSS5IT 1.1 · Dossier technique

[Accueil](../README.md) · [Guide utilisateur](STUDIO.md) · [Feuille de route](../ROADMAP.md) · [Nouveautés de la 1.1](../ROADMAP.md#version-1-1)

**DLSS5IT traite les pixels que Windows autorise à capturer.** La fenêtre flottante restitue l’image traitée au même emplacement que la source, avec une opacité réglable de 0 à 100 %. Une fois verrouillée, elle laisse passer les clics. L’impression de transparence dépend de l’alignement spatial et du délai entre la capture et la présentation. Le modèle reçoit l’image finale avec son texte et son interface. Il n’a pas accès à la scène 3D du jeu.

Les [mesures de latence de la version 1.0](LATENCE.md) distinguent le délai côté source du traitement après capture. Le [plan d’essais de la 1.0](PLAN-1.0.md) fixe le périmètre initial. Les [jalons](../ROADMAP.md) et le [rapport de validation de la 1.1](VALIDATION.md#version-1-1) précisent les contrôles exécutés et leurs limites. Les cibles [nvof-tests](OPTICAL-FLOW.md) et [lens-hud](DERIVES.md) isolent les expériences hors écran. L’option `LENS_OPTICAL=ON` active le chemin matériel dans l’application. Elle requiert les en-têtes NVIDIA Optical Flow et le kit CUDA à la compilation.

[Modes](#usages) · [Inventaire](#inventaire) · [Architecture](#architecture) · [Capture et rendu](#capture) · [Modèle](#modele) · [Expériences](#experiences) · [Protocole](#protocole) · [Mesures](#mesures) · [Limites et reprise](#risques)

## Développement local après la 1.1

**Entrée par texture partagée.** Sur une cible Win32, [Capture](../src/capture.cpp) cherche un [producteur volontaire](FLUX-GPU.md). Le lecteur reçoit une texture BGRA8 du même adaptateur, puis soumet la copie de la zone à la passerelle D3D11 → D3D12 existante. Les clôtures GPU protègent la réutilisation de la destination. Si la zone est mobile et partielle, un instantané GPU de la zone cliente permet de la redécouper pendant la pause. La capture Windows du même HWND prend le relais si le partage disparaît ou si le rectangle inclut le titre. Une nouvelle tentative est possible toutes les 250 ms. Le changement de voie réinitialise le suivi temporel. La capture d’un moniteur entier reste sur WGC. [Mesures](LATENCE.md#gpu-direct).

**Séries comparées.** Le [worker](../src/studio.cpp) fige les réglages au départ, enchaîne les évaluations FP16 et ne relit que les cinq jalons choisis. Le contrôle d’arrêt intervient entre les passes. La galerie contient six images RGBA8 immuables, original compris, soit environ 47,5 Mio en 1080p ou 384 Mio à la limite de 16 777 216 pixels, hors mémoire de travail, textures d’affichage et carte des écarts. La série classique conserve son historique FP16 séparé. La vue A/B partage un centre et un facteur de zoom. Elle recalcule la carte uniquement si la paire ou son amplification change.

Le [format DLSS5IT-EXPLORER-1](../src/explorer.cpp) décrit la taille, les cinq passes, le feedback, l’historique, l’intensité, la tonalité, la structure, le style et le masque. Le rendu utilise le gain unitaire. Le JSON ne désigne aucun fichier à ouvrir. Le lecteur déduit le nom du PNG source à partir du nom de la recette et contrôle ses dimensions. La planche 3 × 2 est destinée à la consultation. Pour rejouer une série, garder le PNG source inchangé et le même modèle. La recette ne vérifie pas l’identité des pixels ni du pilote.

<a id="usages"></a>

## 1. Sources, commandes et transitions

Les trois modes du panneau **Direct** partagent le même moteur de traitement. La source Windows et la manière de définir le rectangle varient.

| Mode | Objet capturé | Comportement |
|---|---|---|
| A · Fenêtre flottante | Application sous la fenêtre en diffusion, zone du moniteur en capture locale | Déplacer la fenêtre par sa barre de titre, ajuster ses dimensions par les bords ou déplacer une autre application dessous. En diffusion, les clics traversent le centre dès l’ouverture. |
| B · Fenêtre suivie | Fenêtre choisie par son identifiant Win32, puis zone cliente | Suivre position et taille. Les clics passent même avec le panneau ouvert. La capture se suspend si la cible perd le premier plan au profit d’une autre application. |
| C · Plein écran | Application au centre en diffusion, moniteur entier en capture locale | La lentille couvre `rcMonitor` et reste traversante. Le panneau se réduit. L’utilisateur peut changer d’application sous la lentille. |

**Au démarrage**, l’application prépare la scène Canal en mémoire. Un lancement ordinaire ou avec `--direct` restaure les réglages et affiche **Direct** sans capturer d’image, même si les anciennes préférences désignaient l’onglet Lab. Cet onglet a été retiré. `--demo` ouvre directement la vue d’inspection et calcule dix passes sur Canal avec les valeurs de référence.

**Pendant la capture**, le panneau reçoit les raccourcis globaux `Ctrl + Alt`. X ferme la lentille. L verrouille ou déverrouille la fenêtre flottante et agit sur le panneau dans les deux autres modes. F bascule en plein écran et C fige l’image pour l’inspection. Ces quatre combinaisons sont réservées avant l’ouverture. En cas de conflit, un message indique la combinaison occupée et l’ouverture s’interrompt. E bascule l’effet et Page haut ou Page bas change le nombre de passes. Si ces raccourcis facultatifs sont indisponibles, leurs contrôles restent accessibles dans le panneau. Le [guide](STUDIO.md#suivi) détaille les interactions.

**Passage en plein écran.** La [surcouche](../src/overlay.hpp) conserve le rectangle libre, le verrouillage et, le cas échéant, la cible suivie. Un second F rétablit le mode précédent. Depuis un suivi, il vérifie d’abord que la cible existe encore. En cas de fermeture, il arrête la session et demande une nouvelle sélection. Une ouverture directe en C revient à la fenêtre flottante. L’arrêt libère les raccourcis et restaure le rectangle manuel.

**Inspection d’une image.** `Figer l’image` lit la dernière texture brute du rectangle à sa résolution d’affichage, avant l’échelle de calcul, les passes, le gain et le séparateur. Cette capture devient l’original en mémoire. Le moteur calcule la première passe. `Retour au direct` ouvre une session neuve dans le mode quitté, avec la cible suivie si elle existe toujours. Après `--demo`, le bouton ouvre simplement le panneau Direct. La reprise de la capture efface les passes de l’image fixe. Pour conserver un résultat, l’exporter avant de revenir au direct.

<a id="inventaire"></a>

## 2. Inventaire local et dépendances

| Élément | Relevé du 26 décembre 2026 |
|---|---|
| Système | Windows 11 25H2, build 26200.10251, x64 |
| GPU | GeForce RTX 4090, 24 564 Mio signalés par `nvidia-smi`, pilote 621.01 |
| Outils | Visual Studio Build Tools 2022, MSVC 19.44, CMake 3.31.6, Windows SDK 10.0.26100.0 |
| Shaders | DXC 1.8.2502.11 installé. Le projet compile ses shaders HLSL avec `D3DCompile`, cible `cs_5_1`. |
| Intégration | API NGX 0x15, fonctionnalité 18, Dear ImGui 1.91.9b |

L’inventaire initial des archives privées hors dépôt s’est fait en lecture seule. Les empreintes portent sur les fichiers décompressés. Les [essais J1](BANC.md) documentent ensuite le chargement effectif de la variante retenue.

| Archive abrégée | Fichier | Version | Utilisation |
|---|---|---|---|
| `Renodx Dlss5 for 20-30-40-50…rar` | `nvngx_dlssnr.dll` | 310.8.0.0 | Variante communautaire utilisée localement sur la 4090 |
| `Streamline…zip` | `streamline/nvngx_dlssnr.dll` | 310.8.0.0 | Variante distincte exclue par le contrôle d’empreinte |
| `Streamline…zip` | `streamline/sl.dlss_nr.dll` | 2.13.0.0 | Plugin absent du chemin d’exécution |
| `Dlss5 For Rtx 40…rar` | `renodx-dlss5.addon64` | 0.2026.827.2036 | Module ReShade inutilisé |

Les deux DLL de même nom mesurent 165 840 496 octets. Leurs SHA-256 permettent de les distinguer.

```text
RAR communautaire   8270b350cd82de5ce89806872cdd6b6a9249b80836b91bbeb3573470744cc206
ZIP Streamline      e16bcf15e16e13f527491cdf7845b2fe6521a738d8f7c9c721866a8496e1fc8e
```

Le [contrôle du fichier](../src/model_file.cpp) résout le chemin canonique, exige le nom `nvngx_dlssnr.dll`, ouvre le fichier avec partage en lecture seule et vérifie l’empreinte communautaire puis l’en-tête PE x64. Le fichier reste ouvert durant la session. Le contrôle Authenticode utilise le cache local sans requête de révocation et consigne `HashMismatch` pour cette DLL modifiée. L’empreinte établit l’identité du fichier. Elle ne garantit pas sa sûreté.

L’interface recherche la racine en remontant depuis l’exécutable jusqu’à `local/model/nvngx_dlssnr.dll` ou `tools/lab.ps1`. Le banc accepte un chemin explicite via `--model`. [get-ngx.ps1](../tools/get-ngx.ps1) et [get-imgui.ps1](../tools/get-imgui.ps1) vérifient les dépendances de compilation dans `local/`. Le modèle est fourni séparément et reste hors Git.

### Origine des choix techniques

La documentation initiale s’appuyait sur la [présentation de NVIDIA Research](https://research.nvidia.com/labs/adlr/DLSS5/), les [contrôles d’Omniverse](https://github.com/NVIDIA-Omniverse/ovrtx/blob/main/docs/sensors/cameras/render_modes/dlss_nr.rst#controls) et des expériences communautaires. La [discussion DLSS5-Feeder](https://github.com/jlrouzies-fr/DLSS5-Feeder/issues/131) a servi à comparer les empreintes. [Full-Screen DLSS5 Wrapper](https://github.com/ThioJoe/Full-Screen-DLSS5-Wrapper/blob/main/Readme_Advanced.md) et [DLSS5-AnyWindow](https://github.com/Shangyuwang11/DLSS5-AnyWindow#dlssnr-ai-filter) ont orienté les essais de capture et de réglages. La compatibilité décrite ici repose sur les exécutions locales avec le matériel et le binaire identifiés ci-dessus.

<a id="architecture"></a>

## 3. Architecture Windows x64

Le choix de C++20 simplifie l’interopérabilité entre Win32, C++/WinRT, Direct3D et NGX. Le [projet CMake](../CMakeLists.txt) construit `lens-bench.exe` pour les expériences reproductibles et, avec `LENS_STUDIO=ON`, `DLSS5IT.exe` pour les usages interactifs. L’interface requiert `LENS_NGX=ON`. Le banc peut aussi être compilé avec NGX désactivé pour isoler les contrôles d’image et de conversion.

```text
Moniteur ou fenêtre → WGC / D3D11 → rectangle BGRA8 partagé ─┐
Producteur D3D11 → texture BGRA8 → zone cliente partagée ───┤
                                                          ├→ préparation de l’entrée
PNG ou scène interne → WIC / CPU → original RGBA16F ────────┘         │
                                                                    ▼
                                   guidage → DLSS-NR, deux textures RGBA16F
                                                     │              │
                                             direct  ▼              ▼  inspection
                                     composition et DXGI     historique CPU et export
```

| Composant | Responsabilité |
|---|---|
| [Panneau](../src/app.cpp), [surcouche](../src/overlay.hpp), [sélection](../src/window_source.hpp) | Fenêtres, raccourcis, géométrie, interface Dear ImGui et rendu D3D11 du panneau |
| [Studio](../src/studio.cpp) | Commandes, état de la session, cadence, historique des passes, statistiques et reprise |
| [Capture](../src/capture.cpp) | Acquisition D3D11, recadrage, partage avec D3D12 et comptage des trames écartées |
| [GPU](../src/gpu.cpp), [mélange](../src/blend.cpp), [présentation](../src/presenter.hpp) | File D3D12, textures, conversions, gain, comparaison, copie et affichage |
| [Mouvement](../src/motion.cpp), [hôte NR](../src/nr.cpp) | Détection de coupe, estimation 2D et évaluation du modèle |
| [Images](../src/image.cpp), [trames](../src/frames.cpp), [banc](../src/main.cpp) | Scènes, décodage et encodage PNG, conversion FP16, mesures d’écart et séries T1 à T4 |

### Deux fils d’exécution

Le fil Win32 utilise un appartement COM STA. Il gère les fenêtres du panneau, du rendu et de la barre de titre, l’interface et les messages du système. Le fil de travail initialise WinRT en MTA et possède la capture, la file GPU, le modèle et la présentation de la lentille. Le [contrat de Studio](../src/studio.hpp) sépare les paramètres `Settings`, la géométrie `Viewport`, les commandes `Request` et l’état publié `Status`. Les aperçus sont immuables.

La file ordinaire accepte 12 commandes. Les sélections de passe successives se regroupent. L’arrêt ou le gel du direct remplace les commandes en attente. Un arrêt de la série sur image fixe préserve une demande de fermeture ou de gel déjà reçue. Le fil vérifie les interruptions entre évaluations. La fermeture de l’application continue de traiter les messages Win32 jusqu’à la libération des ressources du fil de travail, car DXGI peut encore solliciter sa fenêtre.

### Profils et état persistant

Les [préférences](../src/preferences.hpp) enregistrent séparément les valeurs courantes et trois profils nommés. **Direct** commence à une passe en direct, **Image fixe** à dix et **Expérimental** à vingt avec une échelle de 50 % et la plage de forces étendue. Chaque profil contient les réglages des deux usages. Charger un profil ne démarre aucune capture. **Sauver** remplace le profil sélectionné. Le deuxième profil conserve son emplacement et ses valeurs malgré le changement de nom. À la sauvegarde, le panneau fixe le champ `direct` à vrai et conserve le mode de capture, le rectangle libre, l’affichage des statistiques et la vue de comparaison.

Le format `DLSS5IT 3` ajoute à la ligne des paramètres globaux la langue de l’interface (1 pour EN, 0 pour FR). La langue est enregistrée au changement et reste commune aux trois profils. La version 2 a introduit les options de mouvement, la force de stabilisation et jusqu’à quatre rectangles par profil. Les formats 1 et 2 restent lisibles et prennent l’anglais par défaut. Le fichier est limité à 8 192 octets. La lecture vérifie les domaines numériques, les dimensions, le marqueur final et l’absence de données supplémentaires. L’application lit en priorité `local/preferences-v3.txt`, puis en son absence `local/preferences-v2.txt` ou `local/preferences-v1.txt`. Seul `local/preferences-v3.txt` est remplacé après écriture et vidage d’un fichier temporaire voisin. Un fichier invalide suspend la sauvegarde automatique jusqu’à un enregistrement explicite. Aucun titre d’application, chemin d’image, identifiant de fenêtre ou pixel n’y figure. Le suivi requiert une nouvelle sélection après redémarrage.

<a id="capture"></a>

## 4. Capture, synchronisation et présentation

### Coordonnées et exclusion

Les [ressources Windows](../src/app.rc) intègrent l’icône de l’application. Le [panneau](../src/app.cpp) privilégie les fontes Windows Cascadia Mono et Consolas. La nouvelle présentation s’inspire de [Radicle](https://radicle.dev/). Le rose indique l’action principale, le lilas les sélections et le cyan les rubriques. Le [paysage](../src/landscape.hpp) dessiné en mémoire montre le placement de la fenêtre avant capture. Cette image sert aussi au tracé initial des zones de protection du HUD. Elle reste indépendante des pixels traités.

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
- **C · Plein écran.** La lentille adopte les limites du moniteur qui la contient. Le raccourci L agit sur le panneau tout en laissant les clics traverser la lentille. La bascule F garde sa destination de retour même après l’inspection d’une image.

En B, `GetClientRect` puis `MapWindowPoints` déterminent la zone cliente. Le code confronte la surface reçue aux dimensions de `DWMWA_EXTENDED_FRAME_BOUNDS`, puis si nécessaire à `GetWindowRect`. Il exige une correspondance exacte sur les deux axes avant de retirer les marges. Six trames incompatibles successives peuvent déclencher une reconnexion. Une simple translation préserve la texture de la cible. Un redimensionnement masque la lentille et attend 100 ms de stabilité lorsque la taille précédente est connue. Le pool de capture est recréé si `ContentSize` change.

Le suivi se suspend lorsque la cible est réduite, masquée, hors de tous les moniteurs, inférieure à 64 px sur un axe ou quand le premier plan appartient à une autre fenêtre que la cible ou le panneau. Le fil de travail libère alors la capture. Il rouvre la même source lorsque les conditions redeviennent favorables.

### Acquisition et transfert entre API

[Windows Graphics Capture](https://learn.microsoft.com/en-us/windows/apps/develop/media-authoring-processing/screen-capture) utilise `CreateForMonitor` en A et C locaux. Le mode B et les trois modes en diffusion utilisent [`CreateForWindow`](https://learn.microsoft.com/en-us/windows/win32/api/windows.graphics.capture.interop/nf-windows-graphics-capture-interop-igraphicscaptureiteminterop-createforwindow). La session désactive la capture du curseur et demande la suppression de la bordure lorsque l’API le permet. Windows peut conserver son indicateur. Si `IGraphicsCaptureSession5` est disponible, le code demande un [intervalle minimal](https://learn.microsoft.com/en-us/uwp/api/windows.graphics.capture.graphicscapturesession.minupdateinterval?view=winrt-26100) de 1 ms. Cette valeur évite le [cas où Windows ignore une première demande à zéro](https://github.com/robmikh/Win32CaptureSample/issues/92). La cadence effective dépend toujours de la source et du système.

Le contexte `CaptureContext` appartient au fil de travail. Il permet de réutiliser le périphérique D3D11 et la synchronisation entre les ouvertures. Chaque source possède sa propre session. L’arrêt libère la session et ses textures de recadrage. Une reconnexion après erreur recrée aussi le contexte.

Le pool `CreateFreeThreaded` réserve deux surfaces BGRA8 pour les arrivées. `FrameArrived` signale un événement. En direct ordinaire, le fil attend au plus 8 ms avant de réexaminer l’état. Il retire au plus la capacité du pool à chaque collecte, garde la dernière trame reçue et compte les abandons. Après quatre arrivées traitées en retard, il peut attendre une trame plus récente pendant 8 ms au maximum, une fois par seconde au plus. Il conserve l’image disponible pendant cette attente. La [mesure du retard](../src/capture.cpp) repose sur l’heure du signal de capture.

En diffusion, A et C réservent une troisième surface pour garder la dernière fenêtre complète. Le moteur copie directement le rectangle utile vers la texture partagée et peut recadrer une photo immobile. Il libère l’ancienne trame lors de son remplacement, de la recréation du pool et de la fermeture. Si une nouvelle trame porte le même horodatage sur le même rectangle, il la conserve jusqu’à la collecte suivante pour laisser arriver une éventuelle remplaçante. La dernière image est traitée même si la source s’arrête. Deux trames au même horodatage peuvent avoir des pixels différents. Le compteur de cadence continue de compter les horodatages distincts. En local, A conserve une copie du moniteur et C réutilise la texture partagée. En B, seul le rectangle client est publié.

Le [sélecteur GPU](../src/gpu.cpp) parcourt les cartes selon l’ordre de performance de DXGI. Il [privilégie](../src/adapter_selection.hpp) les GeForce RTX série 40 ou plus récentes. À défaut, il retient la première GeForce RTX série 30. Le moteur demande ensuite D3D12 au niveau 12_0. La [fiche de compatibilité](COMPATIBILITE.md#gpu) précise le matériel testé. Le périphérique D3D11 de capture utilise le même identifiant d’adaptateur `LUID`. Une texture BGRA8 et une [barrière de synchronisation partagée](https://learn.microsoft.com/en-us/windows/win32/api/d3d11_4/nf-d3d11_4-id3d11device5-opensharedfence) suffisent pour le transfert.

1. La file D3D12 signale la fin de lecture de la texture.
2. D3D11 attend ce signal, exécute `CopySubresourceRegion`, signale la nouvelle valeur du compteur et appelle `Flush`.
3. D3D12 attend la publication avant de lire la texture. Celle-ci reste inchangée pendant toutes les passes.

Pendant une série longue en direct, le moteur vérifie les arrivées WGC entre deux passes dès que 8 ms se sont écoulées depuis la dernière vérification. Il garde au plus une image en attente pour la série suivante et rend les surfaces périmées à Windows. Ce délai sert de seuil de vérification, sans attente supplémentaire. Le recadrage publié pour la série en cours reste intact. Le contrôle des interruptions s’exécute toujours entre les passes.

### Couleur, échelle et présentation

Le chemin SDR traite les composantes RGB comme des valeurs sRGB. Les textures de travail RGBA16F conservent les valeurs encodées. Pour le redimensionnement bilinéaire et le mélange, le shader décode les composantes, calcule en lumière linéaire et réencode. À dimensions identiques, il lit directement le pixel. L’écriture FP16 arrondit les mantisses des valeurs normales au plus proche avec départage au pair. La sortie d’affichage borne les valeurs sur 8 bits et force l’opacité.

L’échelle interne du direct va de 12,5 à 100 %. Chaque dimension est arrondie indépendamment puis bornée entre 64 et 8 192 px. Sur une source de 3 840 × 2 160, les préréglages ⅓, ½, ⅔ et 1 donnent 720p, 1080p, 1440p et 2160p. Le modèle garde la même résolution en entrée et en sortie. Le shader remet le résultat à la taille exacte du rectangle pour la présentation.

La préparation de l’entrée et la première passe neuronale partagent une liste de commandes D3D12. En direct, sans stabilisation, la dernière passe, la composition et la copie vers DXGI partagent aussi une liste. Une seule soumission suffit donc au rendu courant à une passe sans analyse de mouvement. Deux tables de descripteurs distinctes évitent que la composition écrase les liaisons de la préparation. Les horodatages GPU délimitent la partie neuronale à l’intérieur de ce lot. La stabilisation nécessite la sortie de la dernière passe avant la composition et conserve sa propre soumission.

La chaîne de la lentille utilise cinq tampons RGBA8 en `FLIP_DISCARD`. Le moteur attend toujours la fin de la copie avant `Present(0, 0)`. Le cinquième tampon coûte environ 8 Mio en 1080p et 32 Mio en 4K. Le [banc de latence](LATENCE.md#flottante) mesure aussi l’âge des images en multipasse. Le panneau D3D11 a sa propre chaîne avec `Present(1, 0)`. Lorsque le panneau est ouvert, le moteur lui transmet un aperçu CPU limité à 640 × 420 px, environ toutes les 250 ms et lors des changements. Le verrouillage supprime cette lecture. Une source immobile permet de redessiner à partir des textures conservées.

<a id="modele"></a>

## 5. Contrat de traitement neuronal

### Chargement et cycle de vie

Les essais initiaux ont relevé `0xBAD00002` à l’initialisation depuis le processus principal et `0xBAD0000B` à la création via le chargeur officiel. Le [journal J1](BANC.md) décrit le chemin fonctionnel retenu. L’hôte `lens-nvngx.dll`, construit avec le projet, doit rester à côté de l’exécutable. Son nom fait partie des conditions de compatibilité observées. Aucun module ne s’installe dans le processus du jeu.

Le Studio charge le modèle à la première évaluation. L’effet désactivé présente explicitement la capture témoin. Une erreur de chargement est signalée à l’utilisateur. Le projet ne simule aucune passe neuronale.

1. L’hôte initialise NGX par `NVSDK_NGX_D3D12_Init_with_ProjectID` avec le moteur personnalisé `dlss5it-1.1` et l’identifiant `6146f5c2-6180-4b79-9c46-a10897749730`. La [version du projet CMake](../CMakeLists.txt) détermine à la fois ce suffixe et la version affichée par Windows pour les exécutables et l’adaptateur. `AllocateParameters` fournit le bloc de paramètres.
2. Il ouvre la DLL vérifiée par son chemin absolu avec `LoadLibraryExW` et `LOAD_LIBRARY_SEARCH_SYSTEM32`, puis appelle ses exports D3D12 `Init_Ext` et `CreateFeature` pour `NVSDK_NGX_Feature_Reserved18`. La création demande `Balanced`, `DLSSNR.Hint.Render.Preset = 1`, `Upscaling = 0` et des rapports d’échelle de 1.
3. `EvaluateFeature` réutilise le même objet tant que les dimensions de calcul restent stables. Un changement de taille libère cet objet, vide les paramètres et recrée les textures et la fonctionnalité.
4. À la fermeture, le module NR traite `ReleaseFeature` et `Shutdown1` avant son déchargement. Le noyau NGX gère séparément `DestroyParameters` et son propre `Shutdown1`. Le journal conserve les codes de retour.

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

Ce contrat expérimental est propre à la DLL identifiée. L’hôte ne transmet ni masque de contrôle local ni paramètre spécifique à la peau. La profondeur uniforme ne renseigne ni les distances ni les occultations. Le texte et les éléments du HUD font partie de la couleur soumise au modèle.

### Mouvement et coupes

En estimation standard, le shader compare deux captures brutes successives. Par bloc de 16 × 16 px de calcul, il cherche un déplacement entier de −7 à +7 sur chaque axe à partir de 64 échantillons de luminance. Un résultat peu fiable revient à zéro. Le vecteur indique la direction **du pixel courant vers son emplacement dans l’image précédente**, en pixels de calcul. Le moteur le transmet à la première passe avec historique temporel, hors remise à zéro, si l’estimation est activée. Les passes suivantes observent la même capture et utilisent zéro.

En boucle vivante ou en direct simple passe avec historique, le moteur contrôle aussi les coupes, même lorsque les vecteurs sont désactivés. Il compare 256 zones de 16 échantillons RGB et ne rapatrie qu’un score de quatre octets. À partir de 0,16, il réinitialise la chaîne avant l’évaluation. Un flash peut déclencher une fausse coupe. Un mouvement trop rapide, une occultation ou deux objets dans le même bloc peuvent fausser les vecteurs.

### Mouvement, filtrage et restauration du HUD en direct

Les modes A, B et C partagent les mêmes étapes. Les paramètres sont indépendants du choix de source.

1. Quand [Optical Flow](OPTICAL-FLOW.md) est actif, le champ matériel remplace les vecteurs par blocs. Le modèle garde un historique sur la première passe. En multipasse hors boucle, une session distincte suit les premières passes consécutives. La deuxième passe réinitialise la session ordinaire et conserve la couleur réinjectée. Le choix de profil, un changement de dimensions et une coupe invalident la référence.
2. La [stabilisation](../src/stabilizer.cpp) est facultative. Sans Optical Flow, elle demande à l’estimateur standard le déplacement nécessaire à la reprojection. Elle travaille à la résolution de calcul sur la dernière sortie et le résultat filtré précédent. Le poids historique maximal vaut 0,8 fois la force. Il décroît entre 0,008 et 0,07 d’écart maximal RGB entre captures brutes alignées. Le filtre limite l’historique aux couleurs des quatre voisins et du centre avec une marge de 0,018 et un écart maximal de 0,09 au centre. Un point projeté hors champ ou une référence absente laisse la sortie intacte. La boucle réinjecte la sortie du réseau avant filtrage.
3. Le [compositeur](../src/blend.cpp) convertit les coordonnées normalisées des zones protégées à la taille de présentation. Il restitue le RGB de la source dans leur union, même à échelle réduite ou avec gain, comparaison et indicateur de passes. Aucun masque du HUD n’entre dans les vecteurs, le modèle ou le filtre. Un changement de rectangle peut donc être affiché sans relancer le réseau.

Les [essais de mouvement](MOUVEMENT.md) comparent les vecteurs nuls, estimés, inversés et doublés. Face aux vecteurs nuls, la variation RGB après compensation diminue de 62 % sur le panoramique synthétique et de 30 % sur le texte défilant. Ces séquences courtes isolent la convention des vecteurs. La qualité en jeu doit être évaluée séparément.

<a id="experiences"></a>

## 6. Quatre mécanismes à isoler

### A. Forces internes

L’interface propose par défaut les intervalles 0 à 1. Le mode étendu ouvre les trois forces jusqu’à 10 et signale les valeurs au-delà de 1. Le banc en ligne de commande accepte de −10 à 10. Les bornes sont celles de l’application. La réponse du modèle peut saturer. Sur Canal, les dix PNG à intensité 1 et 2 étaient identiques. Une tonalité de 4 ou une structure de 5 changeait la première passe. Pour isoler chaque effet, conserver les autres réglages, le style et le masque, puis comparer avec [les séries de référence](BANC.md#laboratoire).

### B. Passes successives sur une capture

Le direct accepte **1 à 100 passes par image**. La première reçoit la capture courante. Chaque suivante reprend la sortie FP16 de la précédente par échange des deux textures, sans copie supplémentaire et sans conversion en PNG. L’image n’est présentée qu’une fois la série achevée. Pendant les longues séries, le fil publie la progression environ toutes les 50 ms entre deux évaluations.

En direct ordinaire sans Optical Flow, une seule passe avec historique permet au modèle de réutiliser son état d’une capture à l’autre. Avec plusieurs passes, la première remet cet état à zéro à chaque nouvelle capture. La case d’historique s’applique alors aux passes d’une même image. La désactiver impose `Reset = 1` à toutes les passes.

La charge peut réduire le débit. Le moteur conserve le nombre de passes et l’échelle choisis. Si les paramètres de calcul ou la source changent, l’interruption entre deux évaluations évite de publier une série devenue obsolète. Une évaluation GPU déjà soumise doit finir.

### C. Réinjection et boucle vivante

Le coefficient de retour β décrit quelle part de la sortie précédente revient à l’entrée. L’historique temporel du réseau est un réglage indépendant. Pour une capture courante S et une sortie précédente X, les opérations s’écrivent ainsi en lumière linéaire avant réencodage.

```text
entrée de la première passe = (1 − β) × S + β × X
entrée des passes suivantes = sortie de la passe précédente
```

Au démarrage et après réinitialisation, la première passe reçoit S seule. L’inspection garde la même source S et utilise `feedback`, initialement 1, à chaque étape. Le direct ordinaire repart de la nouvelle capture. Le mode **Boucle** du direct active `liveBeta`, initialement 0,5, entre deux séries de N passes. Avec β = 1, il peut continuer à transformer la dernière sortie même si l’écran reste immobile. Avec β = 0, la capture fournit toute la première entrée. L’historique, s’il est actif en boucle, peut traverser les séries même pour N supérieur à 1.

La cadence réglable de 1 à 60 étapes par seconde donne une limite de programmation. Elle dépend du coût total d’une étape. En boucle vivante, la pause conserve la source et le résultat pour la comparaison. Entre deux étapes, le moteur continue de vider le pool WGC et garde au plus une image récente en attente, sans modifier la paire affichée. Cela évite de reprendre sur une ancienne image après une coupe pendant la pause. L’avance unitaire réalise une nouvelle série puis reste en pause. La remise à zéro repart de la capture.

Un changement de source, de génération, de rectangle libre, d’échelle, de forces, de style, de masque, d’historique, de nombre de passes, d’effet, de guidage ou de réinjection invalide le calcul. Une reprise de capture, une coupe détectée ou un horodatage qui recule réinitialisent aussi la chaîne. Hors boucle, un écart supérieur à 500 ms entre deux horodatages distincts déclenche cette précaution.

### D. Gain de sortie et comparaison

Le shader applique le gain externe g, réglable de 0 à 4, selon `S + g × (X − S)` en lumière linéaire. À 0, il affiche l’original tout en gardant le coût des évaluations si l’effet est actif. À 1, il restitue le résultat. Au-delà, les valeurs peuvent dépasser la plage d’affichage. La réinjection utilise toujours X avant le gain.

En direct, le séparateur vertical juxtapose à gauche la capture et à droite son traitement. Les deux côtés proviennent du même rectangle conservé pendant la série. Changer le gain ou la séparation demande un nouveau rendu. Cela n’invalide aucune passe. La barre de titre reste extérieure au rendu. En position verrouillée, le [shader de composition](../src/blend.cpp) affiche le nouveau nombre de passes pendant 1,4 s après présentation du résultat et préserve les zones protégées.

En inspection, les vues **Avant**, **Après** et **Comparer** partagent le même zoom et déplacement. Le zoom de 1 à 16 est relatif au cadrage initial ajusté à l’espace disponible. Le niveau 100 % désigne cet ajustement. Pour une mesure au pixel près, utiliser le PNG exporté à la résolution de la source.

<a id="protocole"></a>

## 7. Inspection d’images et protocole reproductible

### Trois historiques distincts

Le mode d’inspection accepte un PNG, une scène interne ou une capture figée de 64 à 8 192 px par côté, dans la limite de 16 777 216 pixels. Il garde l’original, la dernière sortie du modèle et une sélection des sorties récentes. Cette organisation distingue trois usages.

| État | Conservation et utilisation |
|---|---|
| État temporel de NR | Géré par la DLL et réinitialisé via `Reset`. Son contenu interne n’est pas exporté. |
| Sortie servant à la réinjection | Dernière sortie brute en VRAM. Le moteur continue depuis cette étape lorsque la série reprend. |
| Historique de consultation | Jusqu’à 100 sorties FP16 en RAM et 384 Mio de pixels, à 8 octets par pixel. Les sorties les plus anciennes sont évincées en premier. La passe 0 reste disponible séparément. |

La sélection d’une ancienne passe suspend le calcul et change l’affichage. La reprise repart de la dernière passe calculée. Un changement de modèle, d’historique temporel ou de coefficient de retour recommence une série au prochain calcul. Pour retrouver une étape évincée, rejouer depuis l’original avec les mêmes réglages. La série bornée va de 1 à 100. La boucle permet de poursuivre au-delà.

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
- **Image fixe.** L’export enregistre le PNG de la passe sélectionnée avec son gain à pleine résolution et un fichier voisin `.png.json` de format `DLSS5IT-1`. Il indique dimensions, passe, gain, coefficient de retour, historique, cadence, forces, style, masque, profondeur, mouvement nul et temps GPU de la passe. Les deux fichiers sont créés séparément sans écraser un résultat existant. Si le JSON échoue, le PNG peut déjà exister. Pour rejouer une capture personnelle, exporter aussi l’original.
- **Direct.** Le fonctionnement normal n’enregistre aucune image automatiquement. Le journal de session `local/cache/studio-*.log` aide à retrouver les dimensions, créations du modèle, erreurs et arrêts. Les expériences et captures volontaires restent locales.

<a id="mesures"></a>

## 8. Mesures de performance

**Le critère de départ est de présenter au moins 30 images vidéo distinctes par seconde à 1 280 × 720 avec une passe sur chacun des trois essais.** Ce seuil correspond à un budget moyen de 33,3 ms par image. Atteindre 60 images par seconde ramène ce budget à 16,7 ms. Le temps neuronal seul ne suffit pas pour conclure.

### Signification des compteurs

Le panneau permet de masquer les statistiques. Le fil de travail distingue les présentations, les horodatages de capture successifs et les itérations de boucle. Il conserve jusqu’à 1 024 enregistrements à retirer via `Studio::takeMeasurements`. Le p95 affiché porte sur les temps GPU des 240 dernières présentations au maximum depuis la dernière réinitialisation de la chaîne. Le rapport du banc calcule ses quantiles sur les essais complets.

| Mesure | Couverture |
|---|---|
| `nr_ms` | Somme des temps GPU des appels à NR pour l’image. Un simple rafraîchissement peut conserver la dernière valeur. Le rapport filtre les nouvelles captures pour analyser NR. Le quotient par N donne le coût moyen des passes dans cette image. |
| `motion_ms` | Analyse des captures, y compris le contrôle de coupe lorsqu’il est actif. |
| `gpu_ms` | Somme des lots D3D12 chronométrés depuis l’acquisition jusqu’à la copie de présentation. Les copies D3D11, l’attente de WGC et le balayage de l’écran sont hors de ce compteur. |
| `frame_ms` | Temps écoulé sur le fil de travail depuis l’interrogation de capture jusqu’au retour de `Present`. L’attente préalable de l’événement et la lecture ultérieure de l’aperçu en sont exclues. |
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
| DLL absente, variante inconnue ou erreur NR | L’initialisation ou l’évaluation s’arrête avec un diagnostic. Vérifier le fichier local, son empreinte et la présence de l’hôte à côté de l’exécutable. Le témoin reste un choix explicite. |
| Capture interrompue | Si le périphérique est encore valide, le moteur tente de rouvrir la même source après 250, 500 puis 750 ms. Une trame exploitable remet le compteur d’échecs à zéro. |
| Attente de la première présentation | Le panneau contrôle une limite de 20 s hors suspension, renouvelée si une série progresse. Une image déjà valide sur une source immobile peut rester affichée. |
| Perte du périphérique D3D12 | Si `GetDeviceRemovedReason` signale la perte, **Réinitialiser le moteur** recrée les ressources graphiques sur le fil de travail. Le moteur récupère l’image d’origine si elle est encore disponible en RAM. Les passes sont effacées et le direct doit être rouvert. Une défaillance du rendu D3D11 du panneau peut imposer de relancer l’application. |
| Pression mémoire ou coût excessif | Arrêter entre deux passes, puis choisir une résolution de calcul ou une série plus courte. Les ressources réutilisables du modèle et de la capture peuvent rester en mémoire entre deux sessions. Une allocation persistante doit être examinée sur plusieurs cycles à configuration comparable. |

La configuration testée associe un bureau SDR avec composition Windows et une RTX 4090. Une configuration HDR, plusieurs adaptateurs, des moniteurs à densités différentes ou un plein écran exclusif demandent des essais dédiés. En A et C, la capture reste limitée à un moniteur. Une application protégée peut refuser la capture ou fournir du noir. Une surface noire valide ne permet pas de reconnaître automatiquement un refus. Le programme ne tente aucun contournement. La compatibilité avec les règles et protections des jeux dépend de chaque titre.

### Portée des contrôles

Avec `BUILD_TESTING=ON`, les définitions `LENS_STUDIO_PROBES` et `LENS_UI_TEST` activent les [sondes de pixels](../tests/worker_checks.hpp) et les scénarios d’interface. Après `Present`, une sonde peut comparer deux extraits superposables de 512 × 512 px au maximum, issus de la capture et de la texture composée. Ce contrôle vérifie les pixels envoyés à DXGI. Une observation à l’écran reste nécessaire pour apprécier la présentation finale. Une perte de périphérique simulée exerce le chemin d’erreur logiciel. Elle ne démontre pas à elle seule une reprise après panne matérielle.

Le [scénario d’endurance](../tests/soak.hpp) alterne les trois modes, plusieurs charges, la boucle vivante et le retour du laboratoire. Ses quatre cycles de six séquences ont cumulé 1 802,625 s de traitement actif hors interruptions. Les [résultats](VALIDATION.md) détaillent les transitions, la mémoire et les ressources Windows relevées par le [script d’analyse](../tools/report-soak.py). La [matrice](COMPATIBILITE.md) distingue les mires, les applications et le programme de test exécuté sous Snes9x. Aucune partie sur un jeu commercial n’a été mesurée.

Les archives, DLL, données personnelles et résultats bruts restent hors Git. Une éventuelle distribution requiert un examen distinct des licences et des dépendances.

**Suivi des vérifications** · [Feuille de route et critères d’acceptation](../ROADMAP.md).
