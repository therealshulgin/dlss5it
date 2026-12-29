# DLSS5IT · Latence sur RTX 4090

[Accueil](../README.md) · [Guide du direct](STUDIO.md#effets) · [Architecture](TECHNIQUE.md#capture) · [Protocole initial](PERFORMANCES.md)

**Version 1.4.** Le [premier essai](PIPELINE.md#essai) mesurait un âge de texture supérieur à 21 ms. Le [nouveau banc Orbit](PIPELINE.md#orbit) associe les présentations du producteur et du lecteur à la même image. En déplaçant l’attente DXGI avant le dessin chez le producteur, le délai de présentation à présentation passe de 21,19 à 5,99 ms en médiane sur les deux séries courtes en GPU direct. Le lecteur 1.3 profite autant de ce changement que le 1.4. Les essais suivants sur Gate Run utilisent un autre producteur.

Les essais sur Gate Run et sur le lecteur vidéo en fenêtre flottante datent du développement de DLSS5IT 1.2. Ils mesurent les délais entre les appels de présentation des applications sur la configuration indiquée. Les mesures de la 1.0 en suivi de fenêtre figurent en fin de rapport. La latence physique à l’écran et les délais sur d’autres jeux restent à mesurer. [Pistes pour la V2](../ROADMAP.md#v2).

**Développement de la 1.3.** Le [banc de cadence](CADENCE.md#banc-anime) isole la demi-cadence, la résolution automatique et l’interpolation sur la source GPU Orbit. Son horloge de départ est la publication de la texture, différente du marqueur de présentation de Gate Run.

<a id="jeux-reels"></a>

## THE FINALS · Terrain d’entraînement

<a id="finals-live-4090"></a>
### Live sur RTX 4090 · 29 décembre 2026

**Pour cette scène, commencer par une passe à 50 % sur chaque axe, sans génération d’images.** Les deux passages à 1 920 × 1 080 internes donnent environ 60 images traitées/s pour une sortie 4K. En pleine définition, le débit descend à 26 images/s. Le [test séparé de SM86](VALIDATION.md#finals-sm86) explique pourquoi le MFG de la sortie ne résout pas ce ralentissement quand le jeu reçoit les commandes.

Windows 11, RTX 4090, pilote 621.01, écran 4K à 60 Hz. THE FINALS sur Steam, build 27392362, sans bordure, DLAA Transformer, synchronisation verticale et génération du jeu désactivées, limite de fréquence à zéro dans la configuration. Caméra au point de départ du terrain, face à la cour. La [compilation de test](../tests/real_game.hpp) de `dev/native-dlssg` suit la fenêtre via Windows Graphics Capture, avec une sortie visible et le jeu actif. Aucun mod SM86 sur ces deux séries. Le proxy Streamline est présent, DLSS-G désactivé.

Chaque bloc comprend cinq secondes de chauffe et quinze secondes mesurées. La première série suit l’ordre effet coupé, 50 %, découplé, Auto, 100 %. La seconde reprend les modes fixes dans l’ordre inverse. Les paires indiquent les mesures des séries A et B. Le délai part de l’acquisition de la texture et s’arrête juste avant la présentation. Le débit décrit les entrées distinctes de Live.

| Traitement | Images/s A · B | Médiane A · B (ms) | p95 A · B (ms) | Entrées sous 20 ms, cumul |
|---|---:|---:|---:|---:|
| Effet coupé | 60,00 · 60,00 | 11,40 · 2,59 | 13,95 · 5,03 | 1 802 / 1 802 |
| Une passe à 50 % | 59,86 · 59,73 | 6,39 · 8,80 | 9,73 · 15,54 | 1 786 / 1 796 |
| Une passe à 100 % | 26,30 · 26,14 | 36,57 · 36,04 | 42,91 · 43,84 | 0 / 790 |
| Découplé à 50 % | 59,93 · 59,86 | 5,69 · 15,60 | 8,81 · 17,46 | 1 790 / 1 799 |
| Découplé à 50 %, Auto local, budget 20 ms (A) | 60,00 | 5,74 | 7,67 | 902 / 902 |

En découplé fixe, 1 799 entrées sur 1 799 reçoivent une correction. Le calcul neuronal suit à 57,13 puis 47,40 inférences/s. L’âge des corrections atteint 16,67 ms en médiane et 33,34 ms au p95 sur les deux passages. En mode Auto, 902 entrées sur 902 sont corrigées, avec 58,66 inférences/s et un âge médian et p95 de 16,67 ms. Aucune interpolation locale ne s’est déclenchée dans ces blocs.

La variation du témoin sans effet invite à garder les deux mesures séparées. La durée après acquisition ne couvre ni l’attente dans la capture Windows ni le balayage de l’écran. Elle ne suffit pas pour conclure à une latence souris-écran inférieure à 20 ms. La scène est peu mobile et ne couvre pas les destructions, les combats ou les changements rapides de caméra.

### Première campagne · 28 décembre 2026

**Le ralentissement est reproductible en 4K.** Lors de la campagne initiale sur RTX 4090, à l’entrée du terrain d’entraînement, le suivi avec une passe à pleine définition tombe à 21,16 images distinctes par seconde. Sur la même scène, une passe à 50 % sur chaque axe donne environ 46 images/s avec une sortie toujours en 4K. La configuration exacte du premier signalement utilisateur reste inconnue.

### Conditions et périmètre

Essai local du 28 décembre 2026 avec la 1.4, Windows 11, pilote 621.01 et écran à 60 Hz. *THE FINALS* (Steam, build 27392362) est en mode sans bordure. La zone cliente et la sortie suivie font toutes deux 3 840 × 2 160. Qualité Épique, DLAA Transformer, éclairage global dynamique Épique, Reflex activé, VSync désactivée, fréquence illimitée et génération d’images du jeu désactivée. Le compteur natif du jeu seul a indiqué ponctuellement 52, 55 et 62 FPS. Ces lectures ponctuelles ne constituent pas une moyenne.

La caméra reste au point de départ, face à la cour, avec l’arme, les reflets, les animations, le HUD et le compteur de performances du jeu visibles. Le test porte sur le terrain d’entraînement en temps réel. Il ne couvre ni une partie multijoueur ni les destructions et rotations rapides en combat.

Le [banc de suivi](../tests/real_game.hpp) utilise la capture Windows de la seule fenêtre identifiée par son PID et son HWND. Aucune extension installée dans le jeu. Sortie visible, option **Bureau à distance** active, panneau de test réduit et verrouillé, aperçu inactif. Une passe synchrone, sans historique, génération, boucle, masque, stabilisation ni Optical Flow. La profondeur reste constante sauf mention contraire. Le témoin **effet coupé** continue de capturer, copier et présenter le jeu.

Les FPS désignent les images distinctes reçues par DLSS5IT. Les durées vont de la fin de l’acquisition au début du dernier appel à `Present` de DLSS5IT. La file de capture Windows, le délai de simulation du jeu, le balayage et la diffusion éventuelle restent hors mesure. Les images écartées comptent les rejets observés par le lecteur. Les valeurs d’Orbit entre deux appels à `Present` ne sont pas directement comparables.

### Trois répétitions d’une minute avec et sans effet

Chaque paire commence avec le suivi seul, puis active une passe à 50 %. Dix secondes de chauffe précèdent chaque relevé de 60 s. La sortie reste visible en 4K. Les percentiles regroupent les images individuelles de chaque réglage. Le débit regroupe les durées des blocs sans les intervalles de chauffe ni les transitions.

| Réglage | Images/s par bloc | Débit cumulé | Après acquisition, médiane / p95 | Sous 20 ms | Écartées |
|---|---|---:|---:|---:|---:|
| Effet coupé | 59,28 · 59,60 · 59,48 | 59,45 i/s | 2,29 / 6,39 ms | 10 703/10 705 | 1 |
| 50 % · 1 920 × 1 080 | 46,02 · 46,59 · 46,22 | 46,28 i/s | 18,96 / 26,56 ms | 4 671/8 335 | 1 950 |

En 1080p interne, le débit distinct baisse de **22,2 %** face au suivi sans effet. La médiane après acquisition passe sous 20 ms, mais seulement **56,0 % des images** y parviennent. Les temps médians du GPU et du rendu neuronal atteignent respectivement 14,75 et 14,54 ms. L’attente CPU de la clôture GPU atteint 17,01 ms et recouvre ce calcul. Les additionner surestimerait le délai. La lecture de capture de l’itération et l’appel à `Present` durent respectivement 0,51 et 1,29 ms en médiane.

La charge globale moyenne de la 4090 monte de 69,7 % à 92,3 %. Les 87 et 96 échantillons de `nvidia-smi` proviennent d’un relevé indépendant toutes les deux secondes environ, en écartant les dix premières secondes observées par bloc. La télémétrie a commencé pendant le premier bloc. Ces chiffres décrivent la charge de la machine, pas un coût attribuable intégralement à DLSS5IT.

**Réglage conseillé sur cette scène.** Commencer par une passe à 50 % pour conserver davantage de détail. Passer à 33 % pour mieux régulariser les délais. Aucun de ces réglages ne maintient 60 images/s avec effet, ni un p95 sous 20 ms. Ces mesures précèdent le [rendu découplé](CADENCE.md#rendu-decouple). La [seconde campagne](#finals-live-4090) compare ces modes à échelle constante. Les deux campagnes ont eu lieu à des dates et sur des compilations différentes. Elles ne suffisent pas à attribuer l’écart à une modification du code.

### Échelles et coût du traitement

Deux séries exploratoires. Cinq secondes de chauffe précèdent chaque bloc mesuré. Les résultats suivent l’ordre des essais. Le p95 est la durée sous laquelle se trouvent 95 % des observations.

| Calcul interne | Durée | Images/s | GPU médian (ms) | Après acquisition, médiane / p95 (ms) | Sous 20 ms | Écartées |
|---|---:|---:|---:|---:|---:|---:|
| Effet coupé | 12 s | 58,40 | 0,11 | 2,61 / 6,64 | 702/702 | 0 |
| 50 % · 1 920 × 1 080 | 12 s | 45,69 | 14,84 | 19,33 / 27,29 | 305/550 | 129 |
| 67 % · 2 560 × 1 440 | 12 s | 35,82 | 21,18 | 26,24 / 34,55 | 116/431 | 210 |
| 100 % · 3 840 × 2 160 | 12 s | 21,16 | 40,07 | 45,66 / 59,85 | 0/255 | 237 |
| 50 % · profondeur estimée | 12 s | 44,40 | 14,95 | 19,31 / 27,46 | 287/534 | 132 |
| 33 % · 1 280 × 720 | 15 s | 50,29 | 9,72 | 14,22 / 21,36 | 678/756 | 28 |
| 50 % · demi-cadence | 15 s | 49,68 | 3,85 | 13,71 / 28,70 | 532/747 | 99 |
| 50 % · 1 920 × 1 080 | 15 s | 45,68 | 13,69 | 18,04 / 26,56 | 429/687 | 120 |
| 33 % · 1 280 × 720 | 15 s | 50,18 | 10,83 | 14,75 / 21,50 | 669/754 | 41 |

En 4K native, la plage GPU du rendu neuronal atteint 39,67 ms en médiane et l’appel à `Present` 1,20 ms. Le temps GPU inclut la concurrence avec le jeu. La charge globale de la carte relevée par `nvidia-smi` approche 96 % en moyenne sur ce bloc. Le coût augmente fortement avec le nombre de pixels. La capture Windows ajoute aussi un délai en amont qui n’est pas quantifiable avec les seuls compteurs disponibles dans ce jeu.

En demi-cadence, DLSS5IT calcule **24,84 rendus neuronaux/s**. Sur 747 images distinctes, les 374 évaluées demandent 21,44 ms en médiane après acquisition et les 373 réutilisées 9,34 ms. Le p95 de toutes les images atteint encore 28,70 ms. À débit proche, les deux blocs à 33 % présentent des durées plus régulières, avec des détails et des textes visiblement moins nets. L’essai de profondeur mesure son coût sur cette scène, sans établir de gain visuel.

### Refaire la mesure sur une fenêtre de jeu

Utiliser PowerShell 7.4 ou ultérieur et la [compilation de test](VALIDATION.md#version-1-4). Ouvrir d’abord le jeu et charger une scène autorisée. Relever son identifiant de processus dans le Gestionnaire des tâches. Le [script](../tools/real-game.ps1) ne lance pas le jeu. Il ouvre la version de test de DLSS5IT, suit la fenêtre et réduit son propre panneau. Garder le jeu au premier plan. Ctrl + Alt + X arrête le suivi.

```powershell
$gameId = Read-Host 'PID du jeu'
.\tools\real-game.ps1 -GamePid $gameId -Phases off,50,67,100,depth -Seconds 12
.\tools\real-game.ps1 -GamePid $gameId -Phases 33,half,50,33 -Seconds 15
.\tools\real-game.ps1 -GamePid $gameId -Phases off,50,off,50,off,50 -Seconds 60
```

Le banc impose la voie Windows. Il vérifie le premier plan, la taille et la visibilité de la sortie et interrompt une série si les mesures perdent leur continuité. Les blocs de 60 s ou plus ont 10 s de chauffe. Le journal de chaque essai est dans `runs/wgc-game-*/measurements.log`. Les fichiers numériques par bloc restent dans `local/diagnostics/`. Le [lecteur des CSV](../tools/report-real-game.ps1) contrôle le chemin de capture et les dimensions avant de recalculer les percentiles. Les fichiers de mesure restent hors Git.

### Protocole pour la suite

1. Relever le GPU, le pilote, la définition et la fréquence de l’écran, la limite de FPS, la synchronisation, les réglages du jeu, le mode de présentation et la présence éventuelle d’une diffusion distante. Commencer en fenêtré sans bordure, avec la capture Windows et **Priorité au GPU direct** désactivée. Ne pas installer d’extension dans *THE FINALS*.
2. Choisir un parcours répétable, par exemple dans la zone d’entraînement. Répéter trois fois la même minute après échauffement. Garder la même définition et la même limite de FPS du jeu. Mesurer le jeu seul, puis DLSS5IT en suivi avec effet coupé, puis une passe à 1 920 × 1 080 internes. Sur une cible 4K, choisir 50 % sur chaque axe. Vérifier la taille de calcul annoncée. La sortie reste à la taille du jeu.
3. Couper **Boucle en direct**, historique, comparaison, protection du HUD, stabilisation et Optical Flow. La boucle limite aussi la fréquence d’acquisition, à 5 images/s dans son réglage initial. Comparer ensuite 50 %, 67 % et 100 % à une passe, puis réactiver une option à la fois. Refaire une série avec le panneau réduit manuellement. Pour tester la voie découplée à 50 % sans modifier le jeu, utiliser `-Phases off,50,decoupled,budget` dans [le banc Windows](../tools/real-game.ps1). La dernière phase active Auto avec un budget de 20 ms. Contrôler `Corrected`, `CorrectionAgeP50`, `CorrectionAgeP95`, `Generated` et les envois.
4. Consigner séparément les FPS du jeu, la cadence d’images distinctes de DLSS5IT, les ms GPU et le p95, le délai après acquisition et les images écartées. Noter les changements de cadence sur les rotations rapides et les soucis de HUD. Le compteur de la lentille ne mesure ni les FPS internes du moteur du jeu ni le délai entre la souris et l’écran. Pour ce dernier, utiliser une mesure physique.

Sur un jeu hors ligne compatible qui autorise ReShade, répéter le protocole avec [l’entrée GPU directe](FLUX-GPU.md#jeux). Confirmer la voie active dans la barre d’état à chaque essai.

<a id="jeux-explicites"></a>

## Gate Run · DirectX 12 et Vulkan

**En 1080p, les 540 images DirectX 12 et les 540 images Vulkan Mailbox à 58 images/s sont passées sous 20 ms en capture directe.** Vulkan en FIFO reste à 22,55 ms de médiane. Les deux essais Mailbox à 60 images/s divergent fortement. Le plafond de 58 images/s est un réglage du jeu de test sur cet écran à 60 Hz. L’extension laisse au jeu le choix de la présentation et de sa cadence.

Banc du 27 décembre 2026 sur RTX 4090, pilote 621.01, Windows 11, écran 4K SDR à 60 Hz et ReShade 6.8.0. [Gate Run](../tests/sources/game.cpp) dessine la même scène animée sur les deux API. Une passe neuronale à résolution native, sans historique, stabilisation, mouvement ni masque HUD. **Bureau à distance** reste coché pour isoler la même fenêtre. Les [contrôles de pixels et de reprise](VALIDATION.md#jeux-explicites) sont indépendants du chronométrage.

### Suivi de la zone cliente complète à 1 920 × 1 080

Les durées sont en millisecondes. Chaque paire indique la médiane puis le 95e percentile. Le débit correspond aux images distinctes présentées par DLSS5IT. Les colonnes Windows et GPU utilisent les mêmes réglages du jeu pour chaque ligne.

| Configuration du jeu | Windows, médiane / p95 | GPU direct, médiane / p95 | GPU sous 20 ms | Images/s GPU |
|---|---:|---:|---:|---:|
| DirectX 12, file limitée à une image | 25,43 / 30,83 | **6,34 / 8,12** | 540 / 540 | 59,99 |
| Vulkan Mailbox, plafond 58 | 20,43 / 28,83 | **6,44 / 8,48** | 540 / 540 | 57,99 |
| Vulkan FIFO | 58,47 / 64,10 | 22,55 / 24,74 | 0 / 360 | 60,00 |
| Vulkan Mailbox, plafond 60, essai A | 41,18 / 45,42 | 8,36 / 10,12 | 180 / 180 | 60,03 |
| Vulkan Mailbox, plafond 60, essai B | 26,80 / 32,12 | 39,31 / 41,19 | 0 / 180 | 59,98 |

Le débit seul masque le retard de l’essai B. À l’acquisition, l’âge médian de l’image GPU passe de 2,96 à 33,54 ms alors que la durée GPU mesurée dans DLSS5IT reste voisine de 4,5 ms. Pour les trois répétitions à 58 images/s, les médianes de bout en bout entre les deux présentations sont de 6,33, 6,61 et 6,44 ms. Le mode, la cadence et la phase par rapport au rafraîchissement peuvent compter. Ce banc ne permet pas de prédire le meilleur plafond sur un autre écran.

### Plein écran sans bordure à 3 840 × 2 160

| Configuration du jeu | Windows, médiane / p95 | GPU direct, médiane / p95 | GPU sous 20 ms | Images/s GPU |
|---|---:|---:|---:|---:|
| DirectX 12, file limitée à une image | 35,51 / 43,68 | 13,86 / 15,34 | 540 / 540 | 60,02 |
| Vulkan Mailbox, plafond 58 | 29,84 / 41,70 | 14,29 / 16,50 | 539 / 540 | 58,00 |
| Vulkan FIFO | 69,07 / 75,87 | 29,88 / 31,87 | 0 / 360 | 59,88 |
| Vulkan Mailbox, plafond 60, essai A | 52,82 / 60,33 | 19,67 / 28,51 | 122 / 180 | 59,82 |
| Vulkan Mailbox, plafond 60, essai B | 69,59 / 74,44 | 16,38 / 19,29 | 176 / 180 | 60,02 |

### Ce que mesure le banc

Le [scénario](../tests/game_benchmark.hpp) lit le code de chaque image et associe deux horodatages QPC. Le premier précède immédiatement `Present` ou `vkQueuePresentKHR` dans le jeu, le second précède `Present` dans DLSS5IT. Le délai exclut la simulation, les entrées, la présentation finale par Windows, la dalle et l’éventuelle diffusion à distance. Les séries courtes portent sur le jeu du dépôt. Un jeu tiers plus lourd doit être mesuré séparément.

[DirectX 12](../tests/sources/game_dx12.hpp) utilise une chaîne DXGI avec objet d’attente, une image en file et `Present(1,0)`. [Vulkan](../tests/sources/game_vk.hpp) utilise deux tampons en FIFO ou trois en Mailbox avec un minuteur avant la simulation. Son indicateur `queue=1` désigne la soumission graphique du jeu. Il ne donne pas la profondeur de la file de présentation. Voir les [modes de présentation Vulkan](https://docs.vulkan.org/refpages/latest/refpages/source/VkPresentModeKHR.html).

Après préchauffage, chaque essai mesure 180 codes distincts par couple mode/entrée, soit 720 au total. Ordre des mesures en suivi, GPU puis Windows, et en plein écran, Windows puis GPU. Retour au suivi puis arrêt du partage. La médiane et le p95 par rang sont recalculés sur l’ensemble des observations de chaque configuration. Les essais A et B restent séparés pour rendre la dispersion visible.

Pour reproduire ces séries, suivre le [guide Gate Run](FLUX-GPU.md#gate-run) avec `--game-benchmark`. Le journal indique le nom du CSV dans `local/cache`. Le [script de calcul](../tools/game-report.ps1) vérifie les marqueurs et recalcule les durées à partir des compteurs. Regrouper uniquement des traces de même API, même cadence et même mode. Exemple pour les trois séries Mailbox à 58 images/s sur la machine de test.

```powershell
$traces = 45748,57508,63808 | ForEach-Object { "local/cache/game-present-$_.csv" }
.\tools\game-report.ps1 -Path $traces | Format-Table
```

Les autres identifiants locaux sont 21256, 30612 et 53308 pour DirectX 12, 57812 et 35752 pour FIFO, 52864 et 64208 pour Mailbox à 60 images/s. Les CSV restent locaux.

<a id="gate-run"></a>

## Gate Run · capture directe d’un jeu Direct3D 11

Essais du 27 décembre 2026 avec une RTX 4090, Windows 11, écran 4K SDR à 60 Hz, ReShade 6.8.0 et le [jeu du dépôt](../tests/sources/game.cpp). Le jeu dessine une scène animée en RGBA8 et appelle `Present(1,0)`. DLSS5IT traite une passe à résolution native, sans historique, mouvement, stabilisation ni masque HUD. **Bureau à distance** reste coché pour isoler la fenêtre du jeu dans les deux modes.

Le tableau réunit deux sessions avec l’[option de file courte](FLUX-GPU.md#file-dxgi). L’extension réduit la file de trois images à une pendant le partage. En capture Windows, la file revient à trois. Chaque ligne regroupe 360 images distinctes. Les percentiles sont calculés sur l’ensemble de ces images.

| Mode | Entrée | Médiane | p95 | Sous 20 ms | Images distinctes/s par essai |
|---|---|---:|---:|---:|---:|
| Suivi 1 920 × 1 080 | Windows | 58,64 ms | 67,66 ms | 0/360 | 60,01 et 59,37 |
| Suivi 1 920 × 1 080 | GPU direct | **21,69 ms** | 23,65 ms | 1/360 | 59,97 et 59,97 |
| Sans bordure 3 840 × 2 160 | Windows | 68,25 ms | 73,93 ms | 0/360 | 60,12 et 59,97 |
| Sans bordure 3 840 × 2 160 | GPU direct | **29,06 ms** | 30,38 ms | 0/360 | 59,97 et 59,63 |

**Contrôle sans modification de la file.** Dans la même compilation avec l’option désactivée, Windows et le GPU gardent tous deux une file à trois. Sur 180 images par cas, la médiane en suivi 1080p passe de 60,11 à 21,57 ms, à environ 60 images/s. En 4K, elle passe de 68,86 à 44,81 ms, mais le débit tombe de 59,87 à 29,99 images/s en direct. Une série préliminaire avait aussi donné 30 images/s en 1080p sans limitation. Le gain de régularité de la file courte compte donc autant que son gain de temps en 4K. L’option reste désactivée par défaut, ses effets peuvent varier selon le jeu.

**Ce qui est chronométré.** Le [banc](../tests/game_benchmark.hpp) lit un numéro de 16 bits sur une ligne de l’entrée brute, sous le bandeau de démarrage de ReShade. Après chaque série, il associe ce numéro au relevé QPC du jeu. Le délai va de l’appel à `Present` du jeu à celui de DLSS5IT pour cette même image. Il inclut le passage dans ReShade et la copie du producteur. Il exclut les entrées, la simulation, le travail du jeu antérieur à cet appel, la composition suivante, le balayage et la retransmission réseau. Ni l’âge WGC ni le seul temps du modèle ne mesurent ce délai. Sur le chemin GPU à file courte, le travail GPU de DLSS5IT représente en médiane 4,54 ms en 1080p et 11,41 ms en 4K.

**Reproduction.** Préparer [Gate Run](FLUX-GPU.md#gate-run), laisser le bureau libre et lancer le test avec puis sans `LimitFrameQueue=1`. À chaque démarrage, le jeu suit la même trajectoire. Les phases successives du vol ont des contenus différents. Le test relève 180 codes croissants après au moins 1,2 s de chauffe par phase, GPU puis Windows en suivi, Windows puis GPU en plein écran. Après retour en fenêtre, il vérifie la restitution de la file initiale. La [comparaison des pixels](VALIDATION.md#jeu-d3d11) utilise un test distinct sur image immobile.

```powershell
.\tools\sources.ps1 -App .\build\Release-ON\Release\DLSS5IT.exe -Source game -GameDirectory .\local\GateRun -Argument '--game-benchmark'
```

Les relevés restent locaux dans `local/cache/game-present-<PID>.csv`, avec un journal par essai sous `runs/`. Les PID 47200 et 67464 correspondent à la file courte, dossiers `sources-20261227-114146-521-11828` et `sources-20261227-114324-096-53484`. Le témoin sans limitation porte le PID 69804, dossier `sources-20261227-114229-030-11828`. Ces séries courtes portent sur un seul jeu de test. L’objectif de 20 ms en médiane reste ouvert.

<a id="gpu-direct"></a>

## Comparaison locale du GPU direct et de la capture Windows

Le 27 décembre 2026, sur la RTX 4090, la [source de test](../tests/sources/source.cpp) diffuse une vidéo marquée en 1 920 × 1 080 à 60 images/s. Le lecteur conserve le partage activé pour les deux voies. Pour chaque paire, le même exécutable DLSS5IT lit d’abord une voie, puis l’autre, sans fermer le lecteur. L’ordre est inversé entre les essais. La fenêtre flottante verrouillée couvre la zone cliente exacte, à échelle native, sans historique, Optical Flow, stabilisation ni masque HUD. Chaque profil dure 3,5 s après 1,2 s de chauffe.

Le code visuel lu sur l’entrée permet de relier chaque image à l’horodatage du lecteur. Le délai va de l’appel à `Present` du lecteur à celui de DLSS5IT. La [publication de la texture](FLUX-GPU.md) précède ce premier appel. Cette mesure exclut donc le début du rendu du lecteur, la soumission de sa copie, l’affichage physique et la diffusion réseau. Elle inclut l’attente de la disponibilité de la texture si la copie GPU est encore en cours.

### Une passe, six comparaisons

Sur **1 260 images distinctes par voie**, la médiane entre appels passe de **38,82 à 14,38 ms**, soit 24,44 ms de moins. Le débit atteint 60 images/s dans les deux cas. Chaque voie passe trois fois en premier. Les six mesures GPU ont des médianes de 6,51 à 20,19 ms. Le seuil de 20 ms reste donc une cible et peut être dépassé même à une passe.

| Entrée | Avant acquisition, médiane | Après acquisition, médiane | Entre appels, médiane / p95 | Sous 20 ms | Jusqu’au retour, médiane / p95 | Charge GPU moyenne |
|---|---:|---:|---:|---:|---:|---:|
| Windows | 33,79 ms | 4,94 ms | 38,82 / 47,77 ms | 0 sur 1 260 | 43,99 / 51,47 ms | 34,58 % |
| GPU direct | 2,95 ms | 10,58 ms | 14,38 / 20,80 ms | 1 130 sur 1 260 (89,68 %) | 19,34 / 24,12 ms | 35,75 % |

Les médianes sont calculées séparément. Le gain vient de l’acquisition plus précoce. L’attente d’un tampon pour la présentation peut se reporter sur le temps mesuré après acquisition. Si on inclut le retour de `Present` de la lentille, 54,84 % des images du chemin GPU restent sous 20 ms. Le premier essai exploratoire à 9,35 ms de médiane a été réalisé avant les corrections de reconnexion. Les chiffres du tableau portent uniquement sur les six paires de la même compilation de test.

### Comparaison de 1 à 20 passes

Chaque ligne regroupe deux essais par voie. Les délais sont exprimés en ms et les débits en images distinctes par seconde. La charge moyenne NVML englobe tous les processus sur la carte.

| Passes | Windows médiane / p95 | GPU direct médiane / p95 | Débit Windows → GPU direct | Charge Windows → GPU direct |
|---|---:|---:|---:|---:|
| 1 | 39,61 / 46,36 | 17,62 / 22,03 | 60,00 → 60,00 | 35,44 → 35,69 % |
| 3 | 51,08 / 59,70 | 27,07 / 32,45 | 60,14 → 57,57 | 78,88 → 75,44 % |
| 10 | 92,93 / 105,23 | 61,71 / 69,73 | 19,43 → 18,71 | 82,94 → 78,75 % |
| 20 | 143,51 / 156,61 | 108,54 / 114,70 | 9,86 → 9,86 | 83,50 → 82,00 % |

À une passe, le délai médian avant acquisition descend de 34,67 à 1,62 ms. Celui après acquisition passe de 4,94 à 15,51 ms. 71,90 % des images du chemin direct passent sous 20 ms entre appels et 67,14 % jusqu’au retour de `Present`. À vingt passes, le rendu neuronal seul prend 79,89 ms de médiane en GPU direct. Le partage réduit le délai d’entrée, sans supprimer le coût des passes successives. Les deux voies utilisent le même lecteur en mode flip à deux tampons. Il conserve sa cadence et ne saute aucun indice sur les intervalles mesurés.

### Reproduire la comparaison

Après la [compilation de test](VALIDATION.md#direct-gpu), lancer les deux essais sur un bureau libre. Pour tester une passe seule, remplacer `--benchmark-float-latency-quick` par `--benchmark-float-latency-single-quick`. Chaque dossier de mesures contient `input.txt` et le test rejette tout changement de voie pendant la mesure.

```powershell
$app = 'build/Release-ON/Release/DLSS5IT.exe'
$options = @{
    App = $app
    CompareApp = $app
    Source = 'video'
    VideoWidth = 1920
    Argument = '--benchmark-float-latency-quick'
    DirectGpu = $true
}
.\tools\sources.ps1 @options -WindowsFirst
.\tools\sources.ps1 @options
```

Le [rapport](../tools/report-floating.py) vérifie que chaque paire partage le lecteur et que l’entrée reste cohérente au sein d’un groupe. Remplacer les quatre identifiants par ceux de la nouvelle exécution, en conservant l’ordre des paires.

```powershell
python tools/report-floating.py --before runs/bench-48716-515290390 runs/bench-55536-515362312 --after runs/bench-55352-515313968 runs/bench-51992-515338781
```

Le tableau à une passe réunit le premier profil de ces deux paires et quatre paires supplémentaires enregistrées avec le sélecteur à une passe. Voici la commande utilisée pour les traces locales.

```powershell
python -B tools/report-floating.py --one-pass --before runs/bench-48716-515290390 runs/bench-55536-515362312 runs/bench-67376-515404562 runs/bench-49712-515433531 runs/bench-66956-515453156 runs/bench-10384-515463687 --after runs/bench-55352-515313968 runs/bench-51992-515338781 runs/bench-61012-515414078 runs/bench-25740-515424140 runs/bench-64068-515443765 runs/bench-49564-515472890
```

<a id="capture-windows"></a>

## Capture Windows · une passe en 1080p

**La source détermine en grande partie le délai.** Avec le lecteur DirectX classique, les deux versions descendent sous 20 ms de médiane entre les appels à `Present`. Avec la file du lecteur moderne limitée à une image, la nouvelle version se situe autour de 25 ms. Elle reste proche de 42 ms avec la file par défaut sur cette série. Ces mesures concernent une fenêtre flottante verrouillée en mode Bureau à distance sur le PC hôte. Aucun jeu commercial ni client de diffusion n’intervient.

Essais du 27 décembre 2026, Windows 11, RTX 4090, écran 60 Hz. Le [lecteur D3D11](../tests/sources/source.cpp) diffuse une séquence marquée en SDR. La lentille produit du 1 920 × 1 080 natif avec une passe, sans historique ni effets supplémentaires. La référence est le moteur local `1417255` avec le sélecteur du test court à une passe. Chaque ligne regroupe deux comparaisons de 3,5 s après 1,2 s de chauffe. On garde le même lecteur ouvert pour les deux versions et on inverse l’ordre dans la seconde paire.

| Présentation du lecteur | Médiane avant → après | p95 après | Sous 20 ms après | Médiane jusqu’au retour après | Images distinctes/s après |
|---|---:|---:|---:|---:|---:|
| Flip, file ordinaire | 52,15 → 41,88 ms | 50,21 ms | 0 % | 47,66 ms | 60,00 |
| Flip, file limitée à une image | 25,01 → 24,61 ms | 31,88 ms | 7,14 % | 29,45 ms | 60,00 |
| Blt, copie classique | 17,10 → 17,95 ms | 23,87 ms | 73,30 % | 22,21 ms | 54,57 |

Le premier délai va de l’appel à `Present` du lecteur à celui de DLSS5IT. Le second inclut le temps passé dans l’appel de DLSS5IT. Les colonnes de retour et de proportion sous 20 ms utilisent la première présentation de chaque code vidéo. Le compteur de débit exclut les doublons. Les appels peuvent se terminer avant l’affichage. Les mesures excluent l’entrée du joueur, le balayage, l’encodage et la transmission réseau.

**Limites.** La durée médiane de `Present` du lecteur ordinaire varie elle-même de 6,50 à 0,29 ms entre les deux séries. L’écart de 10,27 ms entre les médianes de bout en bout ne peut donc pas être attribué à la seule optimisation. Le résultat Blt recule de 0,85 ms sur cette série. Limiter la file ou choisir [le mode de présentation](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/for-best-performance--use-dxgi-flip-model) est un réglage du lecteur de test. L’application ne modifie aucun jeu.

### Ce que fait le moteur

Le [chemin de capture](TECHNIQUE.md#capture) conserve une surface WGC pour le recadrage des fenêtres en diffusion, avec deux autres surfaces disponibles. Il évite une copie de la fenêtre complète à chaque image. La collecte CPU estimée passe de 0,26 à 0,23 ms sur le lecteur ordinaire et le lecteur cadencé, et de 0,28 à 0,23 ms en Blt. Le coût après acquisition se situe entre 4,73 et 5,19 ms. Le travail de copie GPU peut déborder sur cette dernière mesure.

Le [banc](../tests/benchmark.hpp) contrôle aussi le travail neuronal à chaque changement de code vidéo. Le relevé exploratoire `52528-513622546` contenait deux changements de code sans changement d’horodatage WGC. Le moteur laisse une collecte à une éventuelle remplaçante, puis traite les nouveaux pixels même à horodatage égal. L’image finale reste disponible sur une source qui cesse de dessiner.

Le réglage WGC à 1 ms seul et les essais de file DXGI limitée à une ou deux images côté lentille ne donnent pas de gain systématique. Le réglage WGC évite un cas d’initialisation sur Windows 11. La lentille conserve sa présentation existante. Avec le lecteur en flip à trois tampons, `ALLOW_TEARING` et une horloge demandée à 120 Hz, on mesure environ 60 appels/s, avec ou sans file limitée. Le rapport donne la cadence réellement produite.

### Diagnostic complémentaire à 120 appels par seconde

Avec le mode Blt et `DLSS5IT_TEST_SOURCE_HZ=120`, le lecteur accélère la séquence à 119,96 appels par seconde sur la même dalle de 60 Hz. La médiane entre appels passe de 22,25 à **18,07 ms**, le p95 de 28,50 à 29,35 ms et le débit de 56 à 55 codes distincts/s. La médiane jusqu’au retour de `Present` reste à **27,43 ms**. Ces mesures n’impliquent ni 120 images affichées par seconde ni un écran réglé sur 120 Hz.

Dans les deux traces de référence, quatre changements de code portent le même horodatage que la trame précédente et leur temps GPU total est inférieur au temps neuronal annoncé. Dans les deux traces finales, les trois changements de code à horodatage égal déclenchent bien le calcul neuronal. Le nouveau contrôle vérifie ce cas sur chaque changement de marqueur.

### Refaire les essais

Compiler la [source de test](SOURCES.md) et les deux applications avec les sondes. La version de référence nécessite le sélecteur `--benchmark-float-latency-single-quick` ajouté dans [benchmark.hpp](../tests/benchmark.hpp). Pour chaque profil, choisir les deux variables du lecteur dans un terminal dédié. Pour le lecteur ordinaire, mettre les deux à zéro. Pour le lecteur cadencé, mettre seulement `PACED_SOURCE` à 1. Pour le mode classique, mettre seulement `SOURCE_BLT` à 1.

```powershell
$env:DLSS5IT_TEST_PACED_SOURCE = '0'
$env:DLSS5IT_TEST_SOURCE_BLT = '0'
$a = 'build/Speed-AB/refsingle/DLSS5IT.exe'
$b = 'build/Speed-AB/finalcrop/DLSS5IT.exe'
foreach ($first in @($a, $b)) {
    $second = if ($first -eq $a) { $b } else { $a }
    .\tools\sources.ps1 -App $first -CompareApp $second -Source video -VideoWidth 1920 -Argument '--benchmark-float-latency-single-quick'
}
python -B tools/report-floating.py --before runs/bench-60544-513854062 runs/bench-47132-513889843 `
    --after runs/bench-20692-513863578 runs/bench-61084-513880312
```

Remplacer les dossiers de la dernière commande par ceux des essais, en conservant l’ordre des paires. Le [rapport](../tools/report-floating.py) vérifie la correspondance des marqueurs avec `video-present.csv`, les versions et les paramètres du lecteur. Les traces restent locales sous `runs/bench-*`.

| Source | Référence | Compilation intermédiaire |
|---|---|---|
| Flip | `60544-513854062`, `47132-513889843` | `20692-513863578`, `61084-513880312` |
| Flip cadencé | `40012-513840078`, `65748-513904078` | `48608-513830765`, `55032-513913906` |
| Blt | `61404-513807375`, `7852-513938328` | `18696-513816750`, `19688-513928531` |
| Blt, horloge 120 Hz | `38460-514019281`, `66652-514056140` | `62692-514029281`, `35980-514045640` |

<a id="flottante"></a>

## Fenêtre flottante · comparaison avec la version 1.1

Le [banc de test](../tests/benchmark.hpp) compare le moteur de la version publiée `v1.1` et une compilation intermédiaire de la 1.2 sur une RTX 4090, sous Windows 11. Le lecteur de test produit une vidéo SDR 1 920 × 1 080 à 60 Hz. La fenêtre flottante verrouillée couvre sa zone cliente à 100 %, en mode **Bureau à distance**. L’historique, Optical Flow, la stabilisation, le HUD et la boucle sont désactivés.

Chaque paire conserve le même lecteur ouvert pendant les deux exécutions. L’ordre est inversé pour la deuxième paire. Chaque configuration comporte 1,2 s de chauffe et 3,5 s de mesure par exécution. Le tableau regroupe les trois essais par version. Les valeurs sont la médiane et le 95ᵉ percentile en millisecondes.

| Passes | Essais | Lecteur → présentation | Avant acquisition | Après acquisition | NR GPU | Images distinctes/s |
|---|---:|---:|---:|---:|---:|---:|
| 1× · Avant | 3 | 54,54 / 59,89 | 45,70 / 52,99 | 5,72 / 14,53 | 3,64 / 5,37 | 60,00 |
| 1× · Après | 3 | 34,59 / 42,14 | 29,42 / 37,08 | 4,89 / 6,61 | 3,89 / 5,65 | 60,00 |
| 3× · Avant | 3 | 59,56 / 72,58 | 45,76 / 56,59 | 13,82 / 16,73 | 11,28 / 13,74 | 60,00 |
| 3× · Après | 3 | 43,74 / 56,09 | 30,60 / 41,45 | 13,58 / 16,10 | 11,45 / 13,64 | 59,81 |
| 10× · Avant | 3 | 111,21 / 124,19 | 65,51 / 76,91 | 45,84 / 49,39 | 39,89 / 41,62 | 21,33 |
| 10× · Après | 3 | 82,43 / 92,53 | 36,69 / 45,66 | 45,66 / 48,81 | 40,24 / 41,87 | 21,43 |
| 20× · Avant | 3 | 203,25 / 222,49 | 111,98 / 124,82 | 90,53 / 99,27 | 79,27 / 82,03 | 10,76 |
| 20× · Après | 3 | 131,19 / 140,23 | 36,36 / 46,31 | 93,63 / 101,26 | 80,47 / 83,45 | 10,57 |

**À 20 passes, le délai médian baisse de 72 ms, avec un débit proche de 10,6 images distinctes par seconde.** Les images sont plus récentes. Le traitement neuronal à lui seul reste proche de 80 ms. À une passe, le 95ᵉ percentile après acquisition passe de 14,53 à 6,61 ms.

La file du lecteur et le rythme de présentation de Windows rendent le résultat à une passe très variable. Les médianes de la version modifiée vont de 26,72 à 37,17 ms dans ces trois paires. Pour contrôler cette sensibilité, trois essais exploratoires par version avec redémarrage du lecteur entre les lancements donnent des médianes regroupées de 46,41 → 43,93 ms à 1×, 51,96 → 53,47 ms à 3×, 106,91 → 93,04 ms à 10× et 196,77 → 140,89 ms à 20×. À 1× et 3×, une réduction systématique du délai total reste à confirmer selon le jeu.

Le délai va de l’appel à `Present` du lecteur à celui de la lentille. La mesure inclut la file du lecteur et la capture Windows. Elle exclut les entrées, la composition après le dernier appel, le balayage physique et la diffusion réseau. Ces essais courts sur un clip ne prédisent donc pas la latence en jeu. Les résultats historiques ci-dessous portent sur le suivi de fenêtre avec des durées différentes.

Le moteur vérifie les arrivées Windows entre les passes longues. La série courante garde son image et la série suivante peut démarrer sur une capture plus récente. Le compteur WGC inclut les images écartées pendant le calcul. Le modèle exécute toujours toutes les passes demandées sur chaque image présentée. Le débit dépend surtout du coût de ces passes.

Sans stabilisation, la dernière passe partage son envoi GPU avec la composition et la copie. Le cinquième tampon DXGI laisse une surface supplémentaire disponible pendant que Windows utilise les précédentes, pour environ 8 Mio de plus en 1080p. Le délai de fin de copie reste inclus dans la mesure. La colonne CSV `before_copy_ms` s’arrête à l’enregistrement de la copie et peut donc précéder l’exécution de la dernière passe. Les temps NR sont mesurés séparément sur le GPU.

### Reproduire la comparaison

Compiler les deux versions avec les tests et Optical Flow. Le commit `938e202` permet de reconstruire la référence. Il reprend le moteur de `v1.1` avec le nouveau fichier `tests/benchmark.hpp` pour activer le même protocole. Garder chaque exécutable avec son propre adaptateur `lens-nvngx.dll`. Préparer les [sources de test](SOURCES.md) puis utiliser les chemins des deux compilations. La commande affiche un dossier par comparaison et un identifiant par exécution. Remplacer les exemples de dossiers du rapport par les identifiants obtenus dans l’ordre des paires.

```powershell
$a = 'build/Speed-AB/base/DLSS5IT.exe'
$b = 'build/Speed-AB/candidate/DLSS5IT.exe'
foreach ($first in @($a, $b, $a)) {
    $second = if ($first -eq $a) { $b } else { $a }
    .\tools\sources.ps1 -App $first -CompareApp $second -Source video -VideoWidth 1920 -Argument '--benchmark-float-latency-quick'
}
python -B tools/report-floating.py --before runs/bench-60748-512169640 runs/bench-63696-512239453 runs/bench-40268-512263140 `
    --after runs/bench-54464-512192875 runs/bench-47976-512216734 runs/bench-54980-512286140
```

Le [rapport de comparaison](../tools/report-floating.py) vérifie les dimensions, le nombre de passes, les codes vidéo, les temps de calcul, les empreintes des binaires et la correspondance des paires. Le tableau précède deux corrections apportées à la compilation instrumentée. Le moteur met désormais à jour le compteur des trames écartées à chaque collecte et conserve la dernière capture lorsqu’on fige une image en quittant le plein écran.

Un dernier contrôle lance la compilation corrigée en premier (`runs/bench-61452-512576765`), puis la 1.1 (`runs/bench-65152-512599640`). Les médianes de la 1.1 et de la compilation corrigée sont respectivement de 63,06 → 37,44 ms à 1×, 66,37 → 48,90 ms à 3×, 119,77 → 88,27 ms à 10× et 211,07 → 136,39 ms à 20×. Cet essai reste séparé du tableau pour ne pas regrouper des exécutables différents.

Les relevés exploratoires indépendants utilisent les dossiers `runs/bench-*` de référence `44296-511650671`, `65728-511914296` et `18480-511978109`. Ceux de la variante à cinq tampons sont `60676-511852500`, `12036-512063468` et `22888-512110906`.

## Suivi de fenêtre · version 1.0

**À 1080p et une passe, le délai médian entre le lecteur vidéo et la lentille passe de 64,53 à 56,96 ms.** Le gain est de 7,57 ms, soit 11,7 %. Après acquisition de l’image, le temps médian passe de 14,47 à 5,01 ms, soit une baisse de 65,4 %. Le débit reste proche de 60 images distinctes par seconde avant et après optimisation.

Pour démarrer en jeu, choisir une passe et un calcul interne à 1080p. Sur le moniteur 4K de ce poste, cela correspond à **50 %** en plein écran. Pour travailler sur le mouvement, essayer [Optical Flow équilibré](OPTICAL-FLOW.md) avec une stabilité de 0,60. Choisir le profil détaillé pour examiner des zones plus petites ou quand le débit importe moins.

## Comparaison à protocole constant

Les paires indiquent la médiane puis le 95ᵉ percentile, en millisecondes. Chaque configuration cumule trois périodes de 60 s, avec 10 s de chauffe avant chaque période. Le lecteur local affiche le même clip SDR marqué à 60 Hz en 1920 × 1080. La lentille suit sa zone cliente à échelle native avec une passe DLSS-NR, sans historique, mouvement, stabilisation ni masque. Le panneau est réduit. Windows 11 25H2, RTX 4090, pilote 621.01, un écran 3840 × 2160.

| Série | Lecteur → présentation | Lecteur → acquisition | Acquisition → présentation | Images distinctes | Écartées à la lecture |
|---|---:|---:|---:|---:|---:|
| Avant optimisation, ensemble | 64,53 / 65,02 | 50,07 / 51,37 | 14,47 / 15,33 | 10 800 | 0 |
| 1.0, essai 1 | 56,45 / 60,63 | 51,23 / 55,38 | 4,86 / 6,49 | 3 600 | 0 |
| 1.0, essai 2 | 57,28 / 61,73 | 51,70 / 56,36 | 5,07 / 6,85 | 3 600 | 0 |
| 1.0, essai 3 | 57,20 / 61,67 | 51,68 / 56,18 | 5,06 / 6,84 | 3 601 | 0 |
| **1.0, ensemble** | **56,96 / 61,39** | **51,53 / 56,03** | **5,01 / 6,76** | **10 801** | **0** |

Le [lecteur](../tests/sources/source.cpp) inscrit un identifiant dans chaque image et conserve l’heure QPC juste avant son appel à `Present`. Le [banc](../tests/benchmark.hpp) retrouve cet identifiant dans la capture et mesure le délai jusqu’à l’appel à `Present` de la lentille. Le [moteur](../src/studio.cpp) horodate l’acquisition après la publication du recadrage par WGC et D3D11. Le temps après capture vaut `age_ms − acquire_ms`. Les deux mesures utilisent la même référence WGC, dont le décalage s’annule. La partie amont vaut `source_ms` moins ce temps. Les percentiles sont calculés séparément sur les images, donc leurs sommes peuvent différer.

Cette mesure exclut les entrées du joueur, le calcul du jeu avant sa présentation, le délai du compositeur après présentation de la lentille et le balayage physique. Une file de présentation plus profonde peut déplacer une attente au-delà du dernier horodatage. Il faudrait une mesure optique pour quantifier le gain à l’écran. Aucun jeu commercial n’a servi de source à cette comparaison.

## Ce qui a changé

- La [capture](../src/capture.cpp) utilise deux surfaces WGC au lieu de trois. Elle conserve l’image disponible pendant une éventuelle resynchronisation. Après quatre arrivées tardives consécutives, le moteur peut attendre une trame plus récente au plus 8 ms, une fois par seconde au maximum. Il ignore ce rattrapage si le traitement est lent, en pause ou déjà en retard de plusieurs trames.
- La [présentation](../src/presenter.hpp) dispose de quatre tampons DXGI au lieu de deux. Une surface reste plus souvent disponible pendant que Windows utilise la précédente. Le moteur conserve la même file D3D12 et attend la fin de la copie avant `Present(0,0)`. La mémoire supplémentaire pour deux tampons RGBA8 représente environ 16 Mio en 1080p ou 63 Mio en 4K.
- La version instrumentée enregistre aussi le temps jusqu’à la soumission du dernier lot de copie et la durée de l’appel à `Present`. **Après capture** est visible dans les statistiques de l’application.

Une série intermédiaire de 10 800 images (`bench-62080-463002953`) a donné 56,52 ms entre présentations et 4,78 ms après acquisition. Le tableau retient la série de la version finale avec ses contrôles de rattrapage.

## Coût des options sur le même clip

Les essais suivants durent seulement 3,5 s après 1,2 s de chauffe. Ils servent à choisir un réglage. Chaque ligne utilise une passe, une source suivie en 1080p et le comportement de présentation normal du lecteur. Les variations inférieures à une milliseconde entre configurations proches restent difficiles à distinguer du bruit de mesure.

| Configuration | Images distinctes | Médiane après acquisition | Médiane entre présentations | p95 entre présentations |
|---|---:|---:|---:|---:|
| Aucune des trois options | 210 | 5,04 ms | 57,47 ms | 62,76 ms |
| Optical Flow équilibré | 210 | 6,51 ms | 58,31 ms | 62,45 ms |
| Stabilisation seule | 210 | 5,32 ms | 57,47 ms | 61,40 ms |
| Protection du HUD seule | 210 | 4,86 ms | 56,29 ms | 60,82 ms |
| Trois options, équilibré | 211 | 6,76 ms | 58,57 ms | 62,66 ms |
| Trois options, détaillé | 187 | 18,00 ms | 76,74 ms | 84,88 ms |

Deux essais courts isolent la sensibilité à la source. En plein écran 4K à 50 %, avec le lecteur ordinaire, la médiane entre présentations atteint 59,01 ms. En suivi 1080p, limiter la file du **lecteur de test** ramène cette médiane à 31,13 ms, dont 19,32 ms avant acquisition. Ce dernier essai modifie le producteur de l’image. DLSS5IT ne contrôle pas les files d’attente d’un jeu et ne modifie aucun programme tiers.

## Reproduire les mesures

Préparer les [sources de test](SOURCES.md) puis la [compilation instrumentée](STUDIO.md) avec `-Optical`. Laisser le bureau disponible pour chaque commande. Chaque lancement produit un nouveau dossier `runs/bench-*`. Le [rapport de latence](../tools/report-latency.py) demande les trois essais longs et contrôle le profil et les journaux. Remplacer le premier dossier par celui indiqué par le nouveau lancement.

```powershell
$app = (Resolve-Path .\build\Release-ON\Release\DLSS5IT.exe).Path
.\tools\sources.ps1 -App $app -Source video -VideoWidth 1920 -Timeout 420 -Argument '--benchmark-latency'
Get-Content .\local\ui-test.log
python -B tools/report-latency.py runs/bench-42992-463538250 --reference runs/bench-69396-440556546
.\tools\sources.ps1 -App $app -Source video -VideoWidth 1920 -Argument '--benchmark-latency-fx-quick'
```

Traces locales du 26 décembre 2026 sous `runs/`. Les références sont `bench-69396-440556546` (avant optimisation, configuration 1), `bench-42992-463538250` (1.0, configuration 0), `bench-53528-463762281` (options dans l’ordre du tableau), `bench-30128-463858906` (plein écran) et `bench-69780-463845515` (lecteur cadencé avec `DLSS5IT_TEST_PACED_SOURCE=1`).
