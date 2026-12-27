# DLSS5IT · Performances sur RTX 4090

[Accueil](../README.md) · [Guide](STUDIO.md) · [Mouvement](MOUVEMENT.md) · [Validation](VALIDATION.md)

**DLSS5IT 1.0 · [Mesures après optimisation](LATENCE.md)**. À une passe en 1080p, la médiane entre applications descend à 56,96 ms. Avec les trois options en profil équilibré, l’essai court donne 58,57 ms. Les tableaux ci-dessous présentent les mesures de référence du jalon J5, avant optimisation de la latence.

**À une passe en suivi 1080p, la lentille a présenté 60 images vidéo distinctes par seconde.** Les trois essais ont chacun atteint 3 600 images distinctes sur 60 s. Le temps GPU médian est de 3,68 ms. Le délai médian entre l’appel de présentation du lecteur et celui de la lentille est de 64,53 ms, proche de quatre périodes d’affichage à 60 Hz. Une cadence régulière peut donc coexister avec un retard sensible aux commandes.

## Réglages de départ

| Usage | Choix conseillé sur ce poste | À surveiller |
|---|---|---|
| Jeu ancien ou émulateur | Fenêtre suivie, 1× à la résolution de la fenêtre, gain 1. Activer l’historique et l’estimation du mouvement sur un panoramique lent. | Comparer les contours et le HUD avec Ctrl + Alt + E. Couper l’historique en présence de traînées. Le retard mesuré sur le lecteur invite à la prudence pour les jeux de rythme, de combat et de tir. |
| Vidéo | 1× avec historique et mouvement, suivi 1080p ou plein écran à 67 % sur ce moniteur 4K. | Le son de l’application source reste indépendant. Vérifier la synchronisation sur les dialogues. Le clip de mesure est muet. |
| Photographie | Fenêtre flottante à 100 %, 1 puis 3 passes. Sur la branche locale, [figer la source et comparer dans Direct](STUDIO.md#comparer) avant d’augmenter le nombre de passes. | Inspecter au zoom les textures, le grain et les lignes fines. Les détails produits par le modèle ne constituent pas une restauration fidèle documentée. |
| Bureau complet | Plein écran à 67 % pour commencer, puis 100 % si les petits caractères deviennent mous et que la marge GPU le permet. | À 1440p interne la carte était occupée à 37,75 % en moyenne. En natif, 68,87 % dans les mêmes conditions. Ces valeurs incluent le lecteur et le reste du poste. |
| Expérimentation | Commencer sur une zone de 400 à 720 px, comparer 1, 5, 10 et 20 passes avant 50 ou 100. Boucle à β = 1 pour suivre une dérive, β = 0 pour vérifier le retour à la source. | 100 passes à 400 × 400 ont demandé 220,69 ms NR sur une image. Réduire volontairement la zone ou l’échelle pour accélérer. Le moteur respecte le nombre demandé. |

## Interprétation

- **Coût et délai.** En suivi 1080p à une passe, le délai médian mesuré avant l’acquisition atteint 50,07 ms et l’intervalle entre l’acquisition et la présentation atteint 14,47 ms. En capture seule, le délai total est déjà de 64,26 ms. Le premier intervalle inclut le lecteur, la composition et la disponibilité de l’image dans Windows Graphics Capture. Ce banc ne permet pas de répartir précisément leurs contributions. Il ne mesure ni la souris ni le balayage physique. Les médianes de plusieurs intervalles ne s’additionnent pas exactement.
- **Cadence.** Le test vise 30 images vidéo distinctes par seconde à 720p. Le plus lent des trois essais à une passe a atteint 59,98. Les 60 Hz de la source plafonnent ce que ce test peut prouver. Une application 3D lourde peut disputer le GPU à la lentille. Les chiffres ne prédisent donc pas les FPS d’un jeu donné.
- **Guidage.** À 1080p, l’analyse de mouvement et la détection des coupes coûtent ensemble 0,09 ms GPU en médiane. Le profil guidé détecte les 45 coupes attendues au bon instant à chaque résolution suivie, sur ce montage très contrasté. Le [contrôle visuel séparé](MOUVEMENT.md) montre moins de variations sur les panoramiques et les textes défilants, avec des défauts résiduels.
- **Plein écran.** La sortie couvre 3840 × 2160 dans les quatre essais d’échelle. Le lecteur 1920 × 1080 reste visible à l’intérieur du bureau. Les numéros de trame mesurés proviennent de son image. En 4K natif, 10 797 codes distincts sur les trois minutes, trois trames WGC écartées et 1 599 Mio de mémoire vidéo au pic. À 720p interne, le p95 du délai monte à 81,49 ms malgré le moindre coût GPU. La plus petite échelle n’assure donc pas le meilleur délai.
- **Fortes charges.** Un essai court distinct sur mire animée 720p dans le cadre libre, journal `local/cache/smoke-44084.log`, a donné 60,00, 59,67, 29,67 et 15,25 présentations/s à 1, 3, 10 et 20 passes, sur environ trois secondes par réglage. Ces débits de présentation servent de repères. Les 48 relevés longs ci-dessous comptent séparément les codes vidéo.

## Protocole et vérification

26 décembre 2026, Windows 11 x64, écran SDR 3840 × 2160 à 250 %, pilote 621.01, RTX 4090, Release MSVC, modèle local 310.8.0.0. Le [lecteur D3D11 instrumenté](SOURCES.md) décode un Y4M local de huit secondes à 60 images/s. Le marqueur de trame dans la capture et la mémoire partagée du lecteur identifient la même image avant et après calcul. La sonde entraîne une petite copie supplémentaire. Les mesures de la lentille n’incluent aucune sauvegarde d’image.

Le moteur de `06fcb80` utilise une attente pilotée par l’arrivée des trames, retient la plus récente disponible et regroupe la composition et la copie vers la surface de présentation. Sur les Windows qui l’acceptent, il demande un [intervalle minimal de capture](https://learn.microsoft.com/en-us/uwp/api/windows.graphics.capture.graphicscapturesession.minupdateinterval?view=winrt-26100) nul. Les premiers [essais courts](STUDIO.md#multipasse) se situaient vers 39 présentations/s à une passe en 720p. Plusieurs éléments ayant changé, le gain observé ne peut être attribué à cette seule option. Le [repère temporel WGC](https://learn.microsoft.com/en-us/uwp/api/windows.graphics.capture.direct3d11captureframe.systemrelativetime?view=winrt-26100) peut ici dépasser l’horloge relevée à l’acquisition. Le tableau conserve son signe et fournit aussi l’intervalle mesuré par le lecteur.

Chaque paire de profil et de résolution totalise 180 s utiles. Les 48 essais représentent 48 min de mesure et 8 min de chauffe, hors arrêts. Les deux séries exploratoires `bench-54804-436919937` et `bench-48852-437173781` sont exclues. Lors du suivi 1080p, une perte du premier plan a suspendu le douzième essai. Les onze essais complets sont conservés. Le banc de `3683569` a recommencé le douzième par dix secondes de chauffe et mesuré les six derniers. La reprise conserve les réglages, vérifie les journaux des deux processus, exclut les tentatives partielles et rejette les doublons.

Pour reconstruire la partie chiffrée depuis la racine du dépôt, utiliser les fichiers bruts locaux.

```powershell
python -B tools/report-bench.py runs/bench-65712-439291656 runs/bench-69396-440556546 runs/bench-16600-442138453 --resume runs/bench-69396-440556546 runs/bench-45784-441643375 -o runs/mesures-j5.md
```

Pour refaire les essais, préparer les [sources de test](SOURCES.md), réserver le premier plan au lecteur et lancer ces trois commandes successivement.

```powershell
$app = (Resolve-Path .\build\Release-ON\Release\DLSS5IT.exe).Path
.\tools\sources.ps1 -App $app -Source video -VideoWidth 1280 -Argument '--benchmark'
.\tools\sources.ps1 -App $app -Source video -VideoWidth 1920 -Argument '--benchmark'
.\tools\sources.ps1 -App $app -Source video -VideoWidth 1920 -Argument '--benchmark-full'
```

## Mesures instrumentées

Trois essais de 60 s par profil, chacun après 10 s de chauffe.

Le lecteur local déroule une vidéo à 60 Hz. Le débit utile compte les codes vidéo distincts qui parviennent à la lentille. Le minimum est le plus faible débit moyen parmi les essais du profil. Les temps en ms sont donnés en médiane / p95.

| Mode | Profil | Clip/s | Min/s | GPU total | NR total | Source → lentille | VRAM Mio |
|---|---:|---:|---:|---:|---:|---:|---:|
| B · Fenêtre 1280 × 720 | Capture | 59,99 | 59,98 | 0,02 / 0,02 | — | 63,60 / 64,92 | 111 |
| B · Fenêtre 1280 × 720 | 1× | 59,99 | 59,98 | 2,76 / 2,97 | 2,73 / 2,94 | 64,50 / 64,99 | 512 |
| B · Fenêtre 1280 × 720 | 2× | 59,99 | 59,98 | 5,40 / 5,63 | 5,37 / 5,60 | 64,46 / 64,97 | 507 |
| B · Fenêtre 1280 × 720 | 3× | 60,00 | 60,00 | 7,80 / 8,02 | 7,77 / 7,98 | 64,49 / 64,98 | 507 |
| B · Fenêtre 1280 × 720 | 1× historique, vecteurs nuls | 60,00 | 60,00 | 2,79 / 3,06 | 2,74 / 3,01 | 64,50 / 65,04 | 520 |
| B · Fenêtre 1280 × 720 | 1× historique, mouvement | 60,00 | 60,00 | 2,81 / 2,85 | 2,73 / 2,77 | 64,51 / 65,00 | 515 |
| B · Fenêtre 1920 × 1080 | Capture | 59,99 | 59,98 | 0,03 / 0,04 | — | 64,26 / 64,95 | 144 |
| B · Fenêtre 1920 × 1080 | 1× | 60,00 | 60,00 | 3,68 / 3,90 | 3,62 / 3,85 | 64,53 / 65,02 | 692 |
| B · Fenêtre 1920 × 1080 | 2× | 60,00 | 60,00 | 7,13 / 7,33 | 7,08 / 7,28 | 64,52 / 65,01 | 682 |
| B · Fenêtre 1920 × 1080 | 3× | 59,99 | 59,98 | 10,72 / 11,11 | 10,67 / 11,06 | 64,38 / 65,00 | 729 |
| B · Fenêtre 1920 × 1080 | 1× historique, vecteurs nuls | 60,00 | 60,00 | 3,74 / 3,77 | 3,66 / 3,70 | 64,47 / 64,99 | 737 |
| B · Fenêtre 1920 × 1080 | 1× historique, mouvement | 60,00 | 60,00 | 3,79 / 4,00 | 3,65 / 3,87 | 64,50 / 65,00 | 699 |
| C · Plein écran | 720p · 1× | 60,00 | 60,00 | 2,86 / 3,25 | 2,73 / 3,12 | 64,66 / 81,49 | 767 |
| C · Plein écran | 1080p · 1× | 59,99 | 59,98 | 3,76 / 3,79 | 3,63 / 3,65 | 64,50 / 65,00 | 886 |
| C · Plein écran | 1440p · 1× | 59,96 | 59,93 | 5,24 / 5,26 | 5,09 / 5,11 | 62,51 / 64,93 | 1060 |
| C · Plein écran | 2160p · 1× | 59,98 | 59,97 | 10,48 / 10,54 | 10,32 / 10,38 | 64,50 / 65,01 | 1599 |

### Lecture des mesures

- **Comptage.** Chaque image porte un compteur vidéo sur 16 bits, indépendant du bouclage des 480 images du fichier. WGC compte les horodatages distincts de Windows Graphics Capture. Prés. compte les appels à Present de la lentille. L’horloge mesure la progression du lecteur, y compris les indices qu’il saute.
- **Écarts.** Les indices absents sont les trous entre codes successifs, après passage éventuel de 65535 à 0. Ils peuvent venir du lecteur, de Windows ou du traitement. Les WGC écartées correspondent à la variation du compteur de trames abandonnées par la lentille entre la première et la dernière présentation. Ces deux nombres peuvent se recouvrir. Les coupes comptent les déclenchements du détecteur actif avec historique. Une détection alignée tombe sur la première image reçue après un changement du clip, qui en comporte un tous les 240 indices. La vérification ignore les frontières entre essais.
- **Calcul.** Le temps GPU couvre les soumissions D3D12 chronométrées. L’analyse comprend la détection des coupes et, si elle est activée, l’estimation du mouvement. Les coûts NR et analyse portent sur les captures WGC distinctes. Le coût moyen d’une passe est le temps NR d’une image divisé par le nombre de passes demandé. La durée de trame va du début de la tentative de capture au retour de Present. La capture seule conserve la composition et la présentation.
- **Délais.** Le délai source → lentille relie les appels à Present du lecteur et de la lentille pour le même code. Il exclut le balayage de l’écran. Le délai source → acquisition s’obtient pour chaque image en retranchant l’intervalle entre l’acquisition et la présentation par la lentille. Les temps WGC sont les différences signées entre l’horloge QPC et le repère fourni par Windows, à l’acquisition puis juste avant Present. Une valeur négative indique un repère WGC dans le futur. Les codes sans horodatage associé sont exclus du délai source.
- **Ressources.** Les pics de mémoire sont les maxima observés pour le jeu de travail en RAM et la mémoire locale DXGI. La charge CPU divise le temps processeur du processus par la capacité mesurée. La charge GPU est la moyenne des relevés NVML valides de toute la carte. La durée moyenne des relevés système par essai peut dépasser la fenêtre de mesure des trames, car le dernier relevé est pris au premier contrôle après échéance.
- **Agrégation.** Les comptes s’additionnent sans relier les essais entre eux. Les débits divisent les comptes par la durée nominale cumulée. Médianes et p95 sont calculés sur les observations réunies. Le rang du p95 correspond à 95 % de l’effectif arrondi à l’entier supérieur. Un tiret signifie donnée indisponible ou mesure sans objet.

### B · Fenêtre 1280 × 720

Dossier `bench-65712-439291656`. Fenêtre 1280x720. Série `bench-65712-439291656`, 18 essai(s) complet(s), journal `sources-20261226-130833-899-68160/1-video/ui-test.log`.  Sur toute la session, chauffe incluse, le lecteur a appelé Present 75848 fois et son horloge a sauté 8 indices. Charge CPU rapportée aux 32 processeurs logiques.

**Débit** en images par seconde et nombre de trames sur la période.

| Profil | Essai | Clip/s | WGC/s | Prés./s | Horloge Hz | Codes | WGC | Prés. |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Capture | 1 | 59,98 | 59,98 | 59,98 | 60,00 | 3599 | 3599 | 3599 |
| Capture | 2 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| Capture | 3 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| **Capture** | **Tous** | 59,99 | 59,99 | 59,99 | 59,99 | 10799 | 10799 | 10799 |
| 1× | 1 | 59,98 | 59,98 | 59,98 | 60,00 | 3599 | 3599 | 3599 |
| 1× | 2 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| 1× | 3 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| **1×** | **Tous** | 59,99 | 59,99 | 59,99 | 60,00 | 10799 | 10799 | 10799 |
| 2× | 1 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| 2× | 2 | 59,98 | 59,98 | 59,98 | 60,02 | 3599 | 3599 | 3599 |
| 2× | 3 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| **2×** | **Tous** | 59,99 | 59,99 | 59,99 | 60,00 | 10799 | 10799 | 10799 |
| 3× | 1 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| 3× | 2 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| 3× | 3 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| **3×** | **Tous** | 60,00 | 60,00 | 60,00 | 59,99 | 10800 | 10800 | 10800 |
| 1× historique, vecteurs nuls | 1 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| 1× historique, vecteurs nuls | 2 | 60,00 | 60,00 | 60,00 | 60,02 | 3600 | 3600 | 3600 |
| 1× historique, vecteurs nuls | 3 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| **1× historique, vecteurs nuls** | **Tous** | 60,00 | 60,00 | 60,00 | 60,00 | 10800 | 10800 | 10800 |
| 1× historique, mouvement | 1 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| 1× historique, mouvement | 2 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| 1× historique, mouvement | 3 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| **1× historique, mouvement** | **Tous** | 60,00 | 60,00 | 60,00 | 59,99 | 10800 | 10800 | 10800 |

**Écarts** entre la chronologie du lecteur, les surfaces capturées et les présentations.

| Profil | Essai | Indices absents | Codes répétés | WGC écartées | WGC répétées | Coupes | Alignées / attendues |
|---|---:|---:|---:|---:|---:|---:|---:|
| Capture | 1 | 0 | 0 | 0 | 0 | — | — |
| Capture | 2 | 0 | 0 | 0 | 0 | — | — |
| Capture | 3 | 0 | 0 | 0 | 0 | — | — |
| **Capture** | **Tous** | 0 | 0 | 0 | 0 | — | — |
| 1× | 1 | 0 | 0 | 0 | 0 | — | — |
| 1× | 2 | 0 | 0 | 0 | 0 | — | — |
| 1× | 3 | 0 | 0 | 0 | 0 | — | — |
| **1×** | **Tous** | 0 | 0 | 0 | 0 | — | — |
| 2× | 1 | 0 | 0 | 0 | 0 | — | — |
| 2× | 2 | 1 | 0 | 0 | 0 | — | — |
| 2× | 3 | 0 | 0 | 0 | 0 | — | — |
| **2×** | **Tous** | 1 | 0 | 0 | 0 | — | — |
| 3× | 1 | 0 | 0 | 0 | 0 | — | — |
| 3× | 2 | 0 | 0 | 0 | 0 | — | — |
| 3× | 3 | 0 | 0 | 0 | 0 | — | — |
| **3×** | **Tous** | 0 | 0 | 0 | 0 | — | — |
| 1× historique, vecteurs nuls | 1 | 1 | 0 | 1 | 0 | 15 | 15 / 15 |
| 1× historique, vecteurs nuls | 2 | 1 | 0 | 0 | 0 | 15 | 15 / 15 |
| 1× historique, vecteurs nuls | 3 | 0 | 0 | 0 | 0 | 15 | 15 / 15 |
| **1× historique, vecteurs nuls** | **Tous** | 2 | 0 | 1 | 0 | 45 | 45 / 45 |
| 1× historique, mouvement | 1 | 0 | 0 | 0 | 0 | 15 | 15 / 15 |
| 1× historique, mouvement | 2 | 0 | 0 | 0 | 0 | 15 | 15 / 15 |
| 1× historique, mouvement | 3 | 0 | 0 | 0 | 0 | 15 | 15 / 15 |
| **1× historique, mouvement** | **Tous** | 0 | 0 | 0 | 0 | 45 | 45 / 45 |

**Calcul** en ms, médiane / p95.

| Profil | Essai | GPU total | NR total | NR par passe | Analyse | Durée trame |
|---|---:|---:|---:|---:|---:|---:|
| Capture | 1 | 0,02 / 0,02 | — | — | — | 14,77 / 15,66 |
| Capture | 2 | 0,02 / 0,02 | — | — | — | 14,73 / 15,67 |
| Capture | 3 | 0,02 / 0,02 | — | — | — | 14,75 / 15,69 |
| **Capture** | **Tous** | 0,02 / 0,02 | — | — | — | 14,75 / 15,68 |
| 1× | 1 | 2,76 / 2,98 | 2,73 / 2,95 | 2,73 / 2,95 | — | 14,49 / 15,52 |
| 1× | 2 | 2,76 / 2,80 | 2,73 / 2,77 | 2,73 / 2,77 | — | 14,51 / 15,50 |
| 1× | 3 | 2,76 / 2,97 | 2,73 / 2,94 | 2,73 / 2,94 | — | 14,56 / 15,54 |
| **1×** | **Tous** | 2,76 / 2,97 | 2,73 / 2,94 | 2,73 / 2,94 | — | 14,52 / 15,52 |
| 2× | 1 | 5,41 / 5,67 | 5,38 / 5,64 | 2,69 / 2,82 | — | 14,58 / 15,56 |
| 2× | 2 | 5,41 / 5,64 | 5,38 / 5,61 | 2,69 / 2,81 | — | 14,61 / 15,57 |
| 2× | 3 | 5,39 / 5,56 | 5,35 / 5,53 | 2,68 / 2,76 | — | 14,18 / 15,42 |
| **2×** | **Tous** | 5,40 / 5,63 | 5,37 / 5,60 | 2,69 / 2,80 | — | 14,50 / 15,53 |
| 3× | 1 | 7,79 / 7,99 | 7,76 / 7,96 | 2,59 / 2,65 | — | 14,41 / 15,47 |
| 3× | 2 | 7,80 / 8,02 | 7,77 / 7,99 | 2,59 / 2,66 | — | 14,56 / 15,52 |
| 3× | 3 | 7,80 / 8,02 | 7,77 / 8,00 | 2,59 / 2,67 | — | 14,56 / 15,54 |
| **3×** | **Tous** | 7,80 / 8,02 | 7,77 / 7,98 | 2,59 / 2,66 | — | 14,52 / 15,52 |
| 1× historique, vecteurs nuls | 1 | 2,79 / 3,28 | 2,74 / 3,22 | 2,74 / 3,22 | 0,02 / 0,02 | 14,66 / 16,66 |
| 1× historique, vecteurs nuls | 2 | 2,78 / 2,82 | 2,73 / 2,77 | 2,73 / 2,77 | 0,02 / 0,02 | 14,60 / 15,57 |
| 1× historique, vecteurs nuls | 3 | 2,79 / 2,82 | 2,73 / 2,77 | 2,73 / 2,77 | 0,02 / 0,02 | 14,61 / 15,55 |
| **1× historique, vecteurs nuls** | **Tous** | 2,79 / 3,06 | 2,74 / 3,01 | 2,74 / 3,01 | 0,02 / 0,02 | 14,62 / 15,69 |
| 1× historique, mouvement | 1 | 2,81 / 2,85 | 2,73 / 2,77 | 2,73 / 2,77 | 0,05 / 0,05 | 14,58 / 15,56 |
| 1× historique, mouvement | 2 | 2,81 / 2,85 | 2,73 / 2,77 | 2,73 / 2,77 | 0,05 / 0,05 | 14,60 / 15,55 |
| 1× historique, mouvement | 3 | 2,81 / 2,85 | 2,73 / 2,76 | 2,73 / 2,76 | 0,05 / 0,05 | 14,58 / 15,56 |
| **1× historique, mouvement** | **Tous** | 2,81 / 2,85 | 2,73 / 2,77 | 2,73 / 2,77 | 0,05 / 0,05 | 14,58 / 15,56 |

**Délais** en ms, médiane / p95. Les deux dernières colonnes donnent des nombres d’images.

| Profil | Essai | Source → lentille | Source → acquisition | WGC → acquisition | Acquisition → Present | Âge WGC | Âge < 0 | Source absente |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Capture | 1 | 60,95 / 62,08 | 46,65 / 48,36 | -13,77 / -12,39 | 14,32 / 15,25 | 0,56 / 0,68 | 0 | 0 |
| Capture | 2 | 63,61 / 64,61 | 49,44 / 51,20 | -13,70 / -12,04 | 14,26 / 15,25 | 0,56 / 0,67 | 0 | 0 |
| Capture | 3 | 64,54 / 65,02 | 50,26 / 51,56 | -13,74 / -12,37 | 14,30 / 15,27 | 0,56 / 0,64 | 0 | 0 |
| **Capture** | **Tous** | 63,60 / 64,92 | 49,28 / 51,23 | -13,73 / -12,25 | 14,29 / 15,26 | 0,56 / 0,67 | 0 | 0 |
| 1× | 1 | 64,49 / 64,99 | 50,45 / 51,97 | -13,59 / -12,02 | 14,05 / 15,10 | 0,45 / 0,58 | 0 | 0 |
| 1× | 2 | 64,49 / 64,98 | 50,47 / 51,87 | -13,60 / -12,08 | 14,06 / 15,09 | 0,45 / 0,56 | 0 | 0 |
| 1× | 3 | 64,52 / 65,00 | 50,41 / 51,78 | -13,65 / -12,19 | 14,12 / 15,12 | 0,45 / 0,57 | 0 | 0 |
| **1×** | **Tous** | 64,50 / 64,99 | 50,44 / 51,88 | -13,61 / -12,09 | 14,07 / 15,10 | 0,45 / 0,57 | 0 | 0 |
| 2× | 1 | 64,51 / 65,01 | 50,38 / 51,75 | -13,69 / -12,26 | 14,14 / 15,15 | 0,44 / 0,57 | 0 | 0 |
| 2× | 2 | 64,44 / 64,95 | 50,24 / 51,63 | -13,72 / -12,33 | 14,17 / 15,15 | 0,44 / 0,56 | 0 | 0 |
| 2× | 3 | 64,41 / 64,92 | 50,70 / 52,08 | -13,24 / -11,76 | 13,69 / 15,00 | 0,45 / 0,54 | 0 | 0 |
| **2×** | **Tous** | 64,46 / 64,97 | 50,43 / 51,87 | -13,60 / -12,06 | 14,05 / 15,12 | 0,44 / 0,56 | 0 | 0 |
| 3× | 1 | 64,46 / 64,96 | 50,54 / 51,81 | -13,53 / -12,15 | 13,96 / 15,05 | 0,43 / 0,50 | 0 | 0 |
| 3× | 2 | 64,50 / 65,00 | 50,39 / 51,80 | -13,69 / -12,30 | 14,12 / 15,10 | 0,43 / 0,49 | 0 | 0 |
| 3× | 3 | 64,51 / 64,99 | 50,39 / 51,77 | -13,69 / -12,33 | 14,12 / 15,11 | 0,43 / 0,49 | 0 | 0 |
| **3×** | **Tous** | 64,49 / 64,98 | 50,44 / 51,79 | -13,65 / -12,25 | 14,08 / 15,09 | 0,43 / 0,49 | 0 | 0 |
| 1× historique, vecteurs nuls | 1 | 64,55 / 81,08 | 50,44 / 64,96 | -13,65 / 0,95 | 14,23 / 16,15 | 0,44 / 17,11 | 0 | 0 |
| 1× historique, vecteurs nuls | 2 | 64,40 / 64,95 | 50,18 / 51,59 | -13,71 / -12,36 | 14,16 / 15,15 | 0,44 / 0,51 | 0 | 0 |
| 1× historique, vecteurs nuls | 3 | 64,52 / 65,00 | 50,35 / 51,62 | -13,73 / -12,45 | 14,17 / 15,13 | 0,44 / 0,51 | 0 | 0 |
| **1× historique, vecteurs nuls** | **Tous** | 64,50 / 65,04 | 50,32 / 52,06 | -13,70 / -11,92 | 14,18 / 15,23 | 0,44 / 0,56 | 0 | 0 |
| 1× historique, mouvement | 1 | 64,52 / 65,01 | 50,38 / 51,71 | -13,70 / -12,28 | 14,14 / 15,15 | 0,44 / 0,51 | 0 | 0 |
| 1× historique, mouvement | 2 | 64,50 / 64,98 | 50,33 / 51,65 | -13,71 / -12,41 | 14,16 / 15,13 | 0,44 / 0,51 | 0 | 0 |
| 1× historique, mouvement | 3 | 64,52 / 65,00 | 50,38 / 51,79 | -13,70 / -12,26 | 14,14 / 15,14 | 0,44 / 0,52 | 0 | 0 |
| **1× historique, mouvement** | **Tous** | 64,51 / 65,00 | 50,36 / 51,72 | -13,70 / -12,31 | 14,15 / 15,14 | 0,44 / 0,51 | 0 | 0 |

**Ressources** du processus et charge globale du GPU.

| Profil | Essai | CPU % | GPU % | Max GPU % | RAM Mio | VRAM Mio | NVML / relevés | Intervalle max ms | Durée moy. s |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Capture | 1 | 0,16 | 6,66 | 9 | 161 | 111 | 121 / 121 | 500 | 60,00 |
| Capture | 2 | 0,13 | 6,49 | 9 | 162 | 111 | 121 / 121 | 516 | 60,00 |
| Capture | 3 | 0,15 | 6,45 | 8 | 162 | 83 | 121 / 121 | 516 | 60,00 |
| **Capture** | **Tous** | 0,15 | 6,53 | 9 | 162 | 111 | 363 / 363 | 516 | 60,00 |
| 1× | 1 | 0,23 | 23,51 | 27 | 619 | 512 | 121 / 121 | 500 | 60,00 |
| 1× | 2 | 0,23 | 23,25 | 28 | 479 | 512 | 121 / 121 | 516 | 60,00 |
| 1× | 3 | 0,24 | 23,42 | 26 | 480 | 507 | 121 / 121 | 500 | 60,00 |
| **1×** | **Tous** | 0,23 | 23,39 | 28 | 619 | 512 | 363 / 363 | 516 | 60,00 |
| 2× | 1 | 0,29 | 39,16 | 43 | 480 | 507 | 121 / 121 | 516 | 60,00 |
| 2× | 2 | 0,26 | 39,39 | 43 | 480 | 507 | 121 / 121 | 516 | 60,00 |
| 2× | 3 | 0,32 | 39,21 | 43 | 480 | 507 | 121 / 121 | 500 | 60,00 |
| **2×** | **Tous** | 0,29 | 39,25 | 43 | 480 | 507 | 363 / 363 | 516 | 60,00 |
| 3× | 1 | 0,40 | 53,23 | 56 | 480 | 507 | 121 / 121 | 500 | 60,00 |
| 3× | 2 | 0,33 | 53,38 | 57 | 480 | 507 | 121 / 121 | 500 | 60,00 |
| 3× | 3 | 0,32 | 53,49 | 56 | 480 | 507 | 121 / 121 | 516 | 60,00 |
| **3×** | **Tous** | 0,35 | 53,37 | 57 | 480 | 507 | 363 / 363 | 516 | 60,00 |
| 1× historique, vecteurs nuls | 1 | 0,22 | 23,58 | 28 | 480 | 520 | 121 / 121 | 500 | 60,00 |
| 1× historique, vecteurs nuls | 2 | 0,29 | 23,40 | 26 | 480 | 520 | 121 / 121 | 500 | 60,00 |
| 1× historique, vecteurs nuls | 3 | 0,23 | 23,64 | 27 | 480 | 511 | 121 / 121 | 500 | 60,00 |
| **1× historique, vecteurs nuls** | **Tous** | 0,25 | 23,54 | 28 | 480 | 520 | 363 / 363 | 500 | 60,00 |
| 1× historique, mouvement | 1 | 0,25 | 23,78 | 27 | 481 | 515 | 121 / 121 | 500 | 60,00 |
| 1× historique, mouvement | 2 | 0,24 | 23,80 | 26 | 481 | 515 | 121 / 121 | 500 | 60,00 |
| 1× historique, mouvement | 3 | 0,28 | 23,69 | 27 | 481 | 515 | 121 / 121 | 500 | 60,00 |
| **1× historique, mouvement** | **Tous** | 0,26 | 23,75 | 27 | 481 | 515 | 363 / 363 | 500 | 60,00 |

### B · Fenêtre 1920 × 1080

Dossier `bench-69396-440556546`. Fenêtre 1920x1080. Série `bench-69396-440556546`, 11 essai(s) complet(s), journal `sources-20261226-132938-487-68160/1-video/ui-test.log`. Série `bench-45784-441643375`, 7 essai(s) complet(s), journal `sources-20261226-134745-177-61236/1-video/ui-test.log`. Le banc a écarté 5 tentative(s) interrompue(s). Charge CPU rapportée aux 32 processeurs logiques.

**Débit** en images par seconde et nombre de trames sur la période.

| Profil | Essai | Clip/s | WGC/s | Prés./s | Horloge Hz | Codes | WGC | Prés. |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Capture | 1 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| Capture | 2 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| Capture | 3 | 59,98 | 59,98 | 59,98 | 60,00 | 3599 | 3599 | 3599 |
| **Capture** | **Tous** | 59,99 | 59,99 | 59,99 | 59,99 | 10799 | 10799 | 10799 |
| 1× | 1 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| 1× | 2 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| 1× | 3 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| **1×** | **Tous** | 60,00 | 60,00 | 60,00 | 59,99 | 10800 | 10800 | 10800 |
| 2× | 1 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| 2× | 2 | 60,00 | 60,00 | 60,00 | 60,02 | 3600 | 3600 | 3600 |
| 2× | 3 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| **2×** | **Tous** | 60,00 | 60,00 | 60,00 | 60,00 | 10800 | 10800 | 10800 |
| 3× | 1 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| 3× | 2 | 59,98 | 59,98 | 59,98 | 60,00 | 3599 | 3599 | 3599 |
| 3× | 3 | 60,00 | 60,00 | 60,00 | 60,02 | 3600 | 3600 | 3600 |
| **3×** | **Tous** | 59,99 | 59,99 | 59,99 | 60,01 | 10799 | 10799 | 10799 |
| 1× historique, vecteurs nuls | 1 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| 1× historique, vecteurs nuls | 2 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| 1× historique, vecteurs nuls | 3 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| **1× historique, vecteurs nuls** | **Tous** | 60,00 | 60,00 | 60,00 | 59,99 | 10800 | 10800 | 10800 |
| 1× historique, mouvement | 1 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| 1× historique, mouvement | 2 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| 1× historique, mouvement | 3 | 60,00 | 60,00 | 60,00 | 60,02 | 3600 | 3600 | 3600 |
| **1× historique, mouvement** | **Tous** | 60,00 | 60,00 | 60,00 | 60,00 | 10800 | 10800 | 10800 |

**Écarts** entre la chronologie du lecteur, les surfaces capturées et les présentations.

| Profil | Essai | Indices absents | Codes répétés | WGC écartées | WGC répétées | Coupes | Alignées / attendues |
|---|---:|---:|---:|---:|---:|---:|---:|
| Capture | 1 | 0 | 0 | 0 | 0 | — | — |
| Capture | 2 | 0 | 0 | 0 | 0 | — | — |
| Capture | 3 | 0 | 0 | 0 | 0 | — | — |
| **Capture** | **Tous** | 0 | 0 | 0 | 0 | — | — |
| 1× | 1 | 0 | 0 | 0 | 0 | — | — |
| 1× | 2 | 0 | 0 | 0 | 0 | — | — |
| 1× | 3 | 0 | 0 | 0 | 0 | — | — |
| **1×** | **Tous** | 0 | 0 | 0 | 0 | — | — |
| 2× | 1 | 0 | 0 | 0 | 0 | — | — |
| 2× | 2 | 1 | 0 | 0 | 0 | — | — |
| 2× | 3 | 0 | 0 | 0 | 0 | — | — |
| **2×** | **Tous** | 1 | 0 | 0 | 0 | — | — |
| 3× | 1 | 0 | 0 | 0 | 0 | — | — |
| 3× | 2 | 0 | 0 | 0 | 0 | — | — |
| 3× | 3 | 0 | 0 | 0 | 0 | — | — |
| **3×** | **Tous** | 0 | 0 | 0 | 0 | — | — |
| 1× historique, vecteurs nuls | 1 | 0 | 0 | 0 | 0 | 15 | 15 / 15 |
| 1× historique, vecteurs nuls | 2 | 0 | 0 | 0 | 0 | 15 | 15 / 15 |
| 1× historique, vecteurs nuls | 3 | 0 | 0 | 0 | 0 | 15 | 15 / 15 |
| **1× historique, vecteurs nuls** | **Tous** | 0 | 0 | 0 | 0 | 45 | 45 / 45 |
| 1× historique, mouvement | 1 | 0 | 0 | 0 | 0 | 15 | 15 / 15 |
| 1× historique, mouvement | 2 | 0 | 0 | 0 | 0 | 15 | 15 / 15 |
| 1× historique, mouvement | 3 | 1 | 0 | 0 | 0 | 15 | 15 / 15 |
| **1× historique, mouvement** | **Tous** | 1 | 0 | 0 | 0 | 45 | 45 / 45 |

**Calcul** en ms, médiane / p95.

| Profil | Essai | GPU total | NR total | NR par passe | Analyse | Durée trame |
|---|---:|---:|---:|---:|---:|---:|
| Capture | 1 | 0,03 / 0,04 | — | — | — | 14,96 / 15,77 |
| Capture | 2 | 0,03 / 0,04 | — | — | — | 14,99 / 15,78 |
| Capture | 3 | 0,03 / 0,04 | — | — | — | 14,97 / 15,80 |
| **Capture** | **Tous** | 0,03 / 0,04 | — | — | — | 14,98 / 15,79 |
| 1× | 1 | 3,68 / 3,91 | 3,63 / 3,86 | 3,63 / 3,86 | — | 14,84 / 15,69 |
| 1× | 2 | 3,68 / 3,90 | 3,62 / 3,84 | 3,62 / 3,84 | — | 14,86 / 15,69 |
| 1× | 3 | 3,68 / 3,90 | 3,62 / 3,84 | 3,62 / 3,84 | — | 14,91 / 15,72 |
| **1×** | **Tous** | 3,68 / 3,90 | 3,62 / 3,85 | 3,62 / 3,85 | — | 14,87 / 15,70 |
| 2× | 1 | 7,12 / 7,33 | 7,07 / 7,28 | 3,54 / 3,64 | — | 14,86 / 15,69 |
| 2× | 2 | 7,13 / 7,32 | 7,08 / 7,27 | 3,54 / 3,63 | — | 14,88 / 15,70 |
| 2× | 3 | 7,13 / 7,33 | 7,08 / 7,28 | 3,54 / 3,64 | — | 14,86 / 15,69 |
| **2×** | **Tous** | 7,13 / 7,33 | 7,08 / 7,28 | 3,54 / 3,64 | — | 14,87 / 15,70 |
| 3× | 1 | 10,72 / 11,14 | 10,67 / 11,09 | 3,56 / 3,70 | — | 14,84 / 15,68 |
| 3× | 2 | 10,73 / 11,02 | 10,68 / 10,98 | 3,56 / 3,66 | — | 14,86 / 15,67 |
| 3× | 3 | 10,68 / 11,10 | 10,63 / 11,05 | 3,54 / 3,68 | — | 14,97 / 15,54 |
| **3×** | **Tous** | 10,72 / 11,11 | 10,67 / 11,06 | 3,56 / 3,69 | — | 14,90 / 15,65 |
| 1× historique, vecteurs nuls | 1 | 3,74 / 3,77 | 3,66 / 3,70 | 3,66 / 3,70 | 0,03 / 0,03 | 14,97 / 15,53 |
| 1× historique, vecteurs nuls | 2 | 3,74 / 3,77 | 3,66 / 3,69 | 3,66 / 3,69 | 0,03 / 0,03 | 14,96 / 15,56 |
| 1× historique, vecteurs nuls | 3 | 3,74 / 3,77 | 3,66 / 3,70 | 3,66 / 3,70 | 0,03 / 0,03 | 14,95 / 15,55 |
| **1× historique, vecteurs nuls** | **Tous** | 3,74 / 3,77 | 3,66 / 3,70 | 3,66 / 3,70 | 0,03 / 0,03 | 14,96 / 15,55 |
| 1× historique, mouvement | 1 | 3,79 / 4,03 | 3,65 / 3,89 | 3,65 / 3,89 | 0,09 / 0,09 | 14,96 / 15,53 |
| 1× historique, mouvement | 2 | 3,79 / 3,99 | 3,65 / 3,85 | 3,65 / 3,85 | 0,09 / 0,09 | 14,99 / 15,53 |
| 1× historique, mouvement | 3 | 3,79 / 3,82 | 3,65 / 3,68 | 3,65 / 3,68 | 0,09 / 0,09 | 14,96 / 15,53 |
| **1× historique, mouvement** | **Tous** | 3,79 / 4,00 | 3,65 / 3,87 | 3,65 / 3,87 | 0,09 / 0,09 | 14,97 / 15,53 |

**Délais** en ms, médiane / p95. Les deux dernières colonnes donnent des nombres d’images.

| Profil | Essai | Source → lentille | Source → acquisition | WGC → acquisition | Acquisition → Present | Âge WGC | Âge < 0 | Source absente |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Capture | 1 | 61,96 / 63,09 | 47,42 / 48,87 | -14,00 / -12,77 | 14,57 / 15,41 | 0,57 / 0,67 | 0 | 0 |
| Capture | 2 | 64,41 / 64,95 | 49,73 / 50,99 | -14,04 / -12,79 | 14,61 / 15,41 | 0,57 / 0,63 | 0 | 0 |
| Capture | 3 | 64,53 / 65,01 | 49,95 / 51,24 | -14,01 / -12,68 | 14,58 / 15,41 | 0,57 / 0,63 | 0 | 0 |
| **Capture** | **Tous** | 64,26 / 64,95 | 49,40 / 50,91 | -14,01 / -12,75 | 14,59 / 15,41 | 0,57 / 0,64 | 0 | 0 |
| 1× | 1 | 64,53 / 65,02 | 50,10 / 51,41 | -13,97 / -12,58 | 14,44 / 15,32 | 0,46 / 0,58 | 0 | 0 |
| 1× | 2 | 64,53 / 65,03 | 50,07 / 51,39 | -13,99 / -12,60 | 14,47 / 15,31 | 0,46 / 0,58 | 0 | 0 |
| 1× | 3 | 64,53 / 65,01 | 50,04 / 51,32 | -14,03 / -12,71 | 14,50 / 15,35 | 0,46 / 0,58 | 0 | 0 |
| **1×** | **Tous** | 64,53 / 65,02 | 50,07 / 51,37 | -13,99 / -12,64 | 14,47 / 15,33 | 0,46 / 0,58 | 0 | 0 |
| 2× | 1 | 64,54 / 65,01 | 50,09 / 51,34 | -14,01 / -12,67 | 14,47 / 15,32 | 0,45 / 0,56 | 0 | 0 |
| 2× | 2 | 64,46 / 64,98 | 49,97 / 51,36 | -14,03 / -12,57 | 14,49 / 15,33 | 0,45 / 0,56 | 0 | 0 |
| 2× | 3 | 64,54 / 65,03 | 50,10 / 51,33 | -14,01 / -12,75 | 14,48 / 15,33 | 0,45 / 0,56 | 0 | 0 |
| **2×** | **Tous** | 64,52 / 65,01 | 50,06 / 51,35 | -14,02 / -12,66 | 14,48 / 15,33 | 0,45 / 0,56 | 0 | 0 |
| 3× | 1 | 64,54 / 65,06 | 50,10 / 51,39 | -13,99 / -12,58 | 14,45 / 15,31 | 0,45 / 0,58 | 0 | 0 |
| 3× | 2 | 64,53 / 65,01 | 50,08 / 51,33 | -14,01 / -12,69 | 14,47 / 15,30 | 0,45 / 0,57 | 0 | 0 |
| 3× | 3 | 62,13 / 63,28 | 47,65 / 49,00 | -14,10 / -13,09 | 14,55 / 15,09 | 0,45 / 0,54 | 0 | 0 |
| **3×** | **Tous** | 64,38 / 65,00 | 49,70 / 51,14 | -14,04 / -12,79 | 14,49 / 15,27 | 0,45 / 0,57 | 0 | 0 |
| 1× historique, vecteurs nuls | 1 | 64,40 / 64,97 | 49,89 / 51,12 | -14,05 / -12,81 | 14,52 / 15,10 | 0,46 / 0,57 | 0 | 0 |
| 1× historique, vecteurs nuls | 2 | 64,49 / 65,00 | 50,01 / 51,18 | -14,04 / -12,86 | 14,51 / 15,10 | 0,46 / 0,57 | 0 | 0 |
| 1× historique, vecteurs nuls | 3 | 64,49 / 65,00 | 50,06 / 51,23 | -14,02 / -12,80 | 14,49 / 15,11 | 0,46 / 0,54 | 0 | 0 |
| **1× historique, vecteurs nuls** | **Tous** | 64,47 / 64,99 | 49,99 / 51,18 | -14,04 / -12,81 | 14,51 / 15,10 | 0,46 / 0,57 | 0 | 0 |
| 1× historique, mouvement | 1 | 64,52 / 65,01 | 50,06 / 51,22 | -14,04 / -12,81 | 14,50 / 15,09 | 0,46 / 0,52 | 0 | 0 |
| 1× historique, mouvement | 2 | 64,50 / 65,00 | 50,03 / 51,15 | -14,07 / -12,82 | 14,53 / 15,10 | 0,45 / 0,52 | 0 | 0 |
| 1× historique, mouvement | 3 | 64,48 / 64,99 | 49,99 / 51,18 | -14,05 / -12,84 | 14,52 / 15,10 | 0,45 / 0,53 | 0 | 0 |
| **1× historique, mouvement** | **Tous** | 64,50 / 65,00 | 50,03 / 51,19 | -14,05 / -12,82 | 14,52 / 15,10 | 0,46 / 0,52 | 0 | 0 |

**Ressources** du processus et charge globale du GPU.

| Profil | Essai | CPU % | GPU % | Max GPU % | RAM Mio | VRAM Mio | NVML / relevés | Intervalle max ms | Durée moy. s |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Capture | 1 | 0,13 | 6,67 | 9 | 162 | 144 | 121 / 121 | 500 | 60,00 |
| Capture | 2 | 0,16 | 6,79 | 9 | 163 | 144 | 121 / 121 | 500 | 60,00 |
| Capture | 3 | 0,09 | 6,58 | 8 | 163 | 144 | 121 / 121 | 500 | 60,00 |
| **Capture** | **Tous** | 0,13 | 6,68 | 9 | 163 | 144 | 363 / 363 | 500 | 60,00 |
| 1× | 1 | 0,20 | 28,78 | 32 | 622 | 692 | 121 / 121 | 500 | 60,00 |
| 1× | 2 | 0,19 | 28,38 | 33 | 482 | 692 | 121 / 121 | 500 | 60,00 |
| 1× | 3 | 0,19 | 28,73 | 32 | 482 | 682 | 121 / 121 | 500 | 60,00 |
| **1×** | **Tous** | 0,19 | 28,63 | 33 | 622 | 692 | 363 / 363 | 500 | 60,00 |
| 2× | 1 | 0,27 | 49,36 | 53 | 482 | 682 | 121 / 121 | 500 | 60,00 |
| 2× | 2 | 0,29 | 49,11 | 53 | 482 | 682 | 121 / 121 | 516 | 60,00 |
| 2× | 3 | 0,24 | 49,35 | 53 | 482 | 682 | 121 / 121 | 516 | 60,00 |
| **2×** | **Tous** | 0,27 | 49,27 | 53 | 482 | 682 | 363 / 363 | 516 | 60,00 |
| 3× | 1 | 0,35 | 71,21 | 76 | 482 | 682 | 121 / 121 | 500 | 60,00 |
| 3× | 2 | 0,34 | 71,02 | 75 | 482 | 682 | 121 / 121 | 500 | 60,00 |
| 3× | 3 | 0,35 | 70,60 | 75 | 619 | 729 | 121 / 121 | 500 | 60,00 |
| **3×** | **Tous** | 0,35 | 70,95 | 76 | 619 | 729 | 363 / 363 | 500 | 60,00 |
| 1× historique, vecteurs nuls | 1 | 0,27 | 29,21 | 35 | 478 | 737 | 121 / 121 | 500 | 60,00 |
| 1× historique, vecteurs nuls | 2 | 0,23 | 29,39 | 33 | 479 | 737 | 121 / 121 | 500 | 60,00 |
| 1× historique, vecteurs nuls | 3 | 0,26 | 29,27 | 34 | 479 | 690 | 121 / 121 | 516 | 60,00 |
| **1× historique, vecteurs nuls** | **Tous** | 0,26 | 29,29 | 35 | 479 | 737 | 363 / 363 | 516 | 60,00 |
| 1× historique, mouvement | 1 | 0,24 | 29,49 | 33 | 479 | 699 | 121 / 121 | 500 | 60,00 |
| 1× historique, mouvement | 2 | 0,23 | 29,34 | 33 | 479 | 699 | 121 / 121 | 500 | 60,00 |
| 1× historique, mouvement | 3 | 0,26 | 29,52 | 33 | 479 | 699 | 121 / 121 | 500 | 60,00 |
| **1× historique, mouvement** | **Tous** | 0,24 | 29,45 | 33 | 479 | 699 | 363 / 363 | 500 | 60,00 |

### C · Plein écran

Dossier `bench-16600-442138453`. Fenêtre 1920x1080. Série `bench-16600-442138453`, 12 essai(s) complet(s), journal `sources-20261226-135600-393-61236/1-video/ui-test.log`.  Sur toute la session, chauffe incluse, le lecteur a appelé Present 50676 fois et son horloge a sauté 8 indices. Charge CPU rapportée aux 32 processeurs logiques.

**Débit** en images par seconde et nombre de trames sur la période.

| Profil | Essai | Clip/s | WGC/s | Prés./s | Horloge Hz | Codes | WGC | Prés. |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 720p · 1× | 1 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| 720p · 1× | 2 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| 720p · 1× | 3 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| **720p · 1×** | **Tous** | 60,00 | 60,00 | 60,00 | 59,99 | 10800 | 10800 | 10800 |
| 1080p · 1× | 1 | 60,00 | 60,00 | 60,00 | 60,00 | 3600 | 3600 | 3600 |
| 1080p · 1× | 2 | 59,98 | 59,98 | 59,98 | 59,98 | 3599 | 3599 | 3599 |
| 1080p · 1× | 3 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| **1080p · 1×** | **Tous** | 59,99 | 59,99 | 59,99 | 59,99 | 10799 | 10799 | 10799 |
| 1440p · 1× | 1 | 59,98 | 59,98 | 59,98 | 59,98 | 3599 | 3599 | 3599 |
| 1440p · 1× | 2 | 59,93 | 59,93 | 59,93 | 60,02 | 3596 | 3596 | 3596 |
| 1440p · 1× | 3 | 59,97 | 59,97 | 59,97 | 60,00 | 3598 | 3598 | 3598 |
| **1440p · 1×** | **Tous** | 59,96 | 59,96 | 59,96 | 60,00 | 10793 | 10793 | 10793 |
| 2160p · 1× | 1 | 60,00 | 60,00 | 60,00 | 59,98 | 3600 | 3600 | 3600 |
| 2160p · 1× | 2 | 59,98 | 59,98 | 59,98 | 60,00 | 3599 | 3599 | 3599 |
| 2160p · 1× | 3 | 59,97 | 59,97 | 59,97 | 59,98 | 3598 | 3598 | 3598 |
| **2160p · 1×** | **Tous** | 59,98 | 59,98 | 59,98 | 59,99 | 10797 | 10797 | 10797 |

**Écarts** entre la chronologie du lecteur, les surfaces capturées et les présentations.

| Profil | Essai | Indices absents | Codes répétés | WGC écartées | WGC répétées | Coupes | Alignées / attendues |
|---|---:|---:|---:|---:|---:|---:|---:|
| 720p · 1× | 1 | 1 | 0 | 1 | 0 | — | — |
| 720p · 1× | 2 | 0 | 0 | 0 | 0 | — | — |
| 720p · 1× | 3 | 0 | 0 | 0 | 0 | — | — |
| **720p · 1×** | **Tous** | 1 | 0 | 1 | 0 | — | — |
| 1080p · 1× | 1 | 1 | 0 | 1 | 0 | — | — |
| 1080p · 1× | 2 | 0 | 0 | 0 | 0 | — | — |
| 1080p · 1× | 3 | 0 | 0 | 0 | 0 | — | — |
| **1080p · 1×** | **Tous** | 1 | 0 | 1 | 0 | — | — |
| 1440p · 1× | 1 | 1 | 0 | 1 | 0 | — | — |
| 1440p · 1× | 2 | 5 | 0 | 4 | 0 | — | — |
| 1440p · 1× | 3 | 2 | 0 | 2 | 0 | — | — |
| **1440p · 1×** | **Tous** | 8 | 0 | 7 | 0 | — | — |
| 2160p · 1× | 1 | 0 | 0 | 0 | 0 | — | — |
| 2160p · 1× | 2 | 1 | 0 | 1 | 0 | — | — |
| 2160p · 1× | 3 | 2 | 0 | 2 | 0 | — | — |
| **2160p · 1×** | **Tous** | 3 | 0 | 3 | 0 | — | — |

**Calcul** en ms, médiane / p95.

| Profil | Essai | GPU total | NR total | NR par passe | Analyse | Durée trame |
|---|---:|---:|---:|---:|---:|---:|
| 720p · 1× | 1 | 3,18 / 3,56 | 3,05 / 3,43 | 3,05 / 3,43 | — | 16,59 / 16,87 |
| 720p · 1× | 2 | 2,85 / 2,89 | 2,72 / 2,76 | 2,72 / 2,76 | — | 14,41 / 15,01 |
| 720p · 1× | 3 | 2,85 / 2,88 | 2,72 / 2,75 | 2,72 / 2,75 | — | 14,43 / 14,95 |
| **720p · 1×** | **Tous** | 2,86 / 3,25 | 2,73 / 3,12 | 2,73 / 3,12 | — | 14,57 / 16,75 |
| 1080p · 1× | 1 | 3,76 / 3,79 | 3,63 / 3,65 | 3,63 / 3,65 | — | 14,47 / 14,95 |
| 1080p · 1× | 2 | 3,76 / 3,79 | 3,63 / 3,65 | 3,63 / 3,65 | — | 14,47 / 14,95 |
| 1080p · 1× | 3 | 3,77 / 3,79 | 3,63 / 3,65 | 3,63 / 3,65 | — | 14,45 / 14,94 |
| **1080p · 1×** | **Tous** | 3,76 / 3,79 | 3,63 / 3,65 | 3,63 / 3,65 | — | 14,46 / 14,95 |
| 1440p · 1× | 1 | 5,24 / 5,26 | 5,09 / 5,11 | 5,09 / 5,11 | — | 14,38 / 14,90 |
| 1440p · 1× | 2 | 5,24 / 5,56 | 5,09 / 5,41 | 5,09 / 5,41 | — | 14,59 / 15,74 |
| 1440p · 1× | 3 | 5,24 / 5,26 | 5,09 / 5,11 | 5,09 / 5,11 | — | 14,55 / 15,03 |
| **1440p · 1×** | **Tous** | 5,24 / 5,26 | 5,09 / 5,11 | 5,09 / 5,11 | — | 14,52 / 15,05 |
| 2160p · 1× | 1 | 10,47 / 10,65 | 10,31 / 10,49 | 10,31 / 10,49 | — | 14,36 / 14,97 |
| 2160p · 1× | 2 | 10,48 / 10,54 | 10,32 / 10,38 | 10,32 / 10,38 | — | 14,37 / 14,97 |
| 2160p · 1× | 3 | 10,49 / 10,53 | 10,33 / 10,37 | 10,33 / 10,37 | — | 14,39 / 15,00 |
| **2160p · 1×** | **Tous** | 10,48 / 10,54 | 10,32 / 10,38 | 10,32 / 10,38 | — | 14,37 / 14,98 |

**Délais** en ms, médiane / p95. Les deux dernières colonnes donnent des nombres d’images.

| Profil | Essai | Source → lentille | Source → acquisition | WGC → acquisition | Acquisition → Present | Âge WGC | Âge < 0 | Source absente |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 720p · 1× | 1 | 81,00 / 81,66 | 64,86 / 65,55 | 1,01 / 1,40 | 16,07 / 16,28 | 17,20 / 17,34 | 0 | 0 |
| 720p · 1× | 2 | 64,53 / 65,01 | 50,59 / 51,87 | -13,45 / -12,08 | 13,99 / 14,53 | 0,54 / 0,62 | 0 | 0 |
| 720p · 1× | 3 | 64,52 / 65,01 | 50,60 / 51,89 | -13,46 / -12,02 | 14,00 / 14,48 | 0,54 / 0,62 | 0 | 0 |
| **720p · 1×** | **Tous** | 64,66 / 81,49 | 50,82 / 65,38 | -13,27 / 1,20 | 14,14 / 16,22 | 0,55 / 17,25 | 0 | 0 |
| 1080p · 1× | 1 | 64,44 / 64,96 | 50,45 / 51,68 | -13,50 / -12,16 | 14,05 / 14,48 | 0,53 / 0,62 | 0 | 0 |
| 1080p · 1× | 2 | 64,53 / 65,01 | 50,57 / 51,83 | -13,50 / -12,07 | 14,04 / 14,49 | 0,54 / 0,62 | 0 | 0 |
| 1080p · 1× | 3 | 64,54 / 65,01 | 50,60 / 51,80 | -13,49 / -12,18 | 14,02 / 14,47 | 0,54 / 0,62 | 0 | 0 |
| **1080p · 1×** | **Tous** | 64,50 / 65,00 | 50,55 / 51,78 | -13,50 / -12,14 | 14,04 / 14,48 | 0,54 / 0,62 | 0 | 0 |
| 1440p · 1× | 1 | 64,50 / 65,00 | 50,63 / 51,88 | -13,42 / -12,06 | 13,96 / 14,42 | 0,54 / 0,62 | 0 | 0 |
| 1440p · 1× | 2 | 59,71 / 61,09 | 45,65 / 47,85 | -13,62 / -11,75 | 14,19 / 14,71 | 0,53 / 0,69 | 0 | 0 |
| 1440p · 1× | 3 | 62,40 / 63,46 | 48,36 / 49,86 | -13,60 / -12,41 | 14,14 / 14,60 | 0,53 / 0,61 | 0 | 0 |
| **1440p · 1×** | **Tous** | 62,51 / 64,93 | 48,47 / 51,51 | -13,55 / -12,15 | 14,10 / 14,59 | 0,53 / 0,63 | 0 | 0 |
| 2160p · 1× | 1 | 64,47 / 65,01 | 50,59 / 51,90 | -13,42 / -12,04 | 13,94 / 14,50 | 0,51 / 0,61 | 0 | 0 |
| 2160p · 1× | 2 | 64,52 / 65,02 | 50,63 / 51,84 | -13,42 / -12,14 | 13,94 / 14,51 | 0,52 / 0,61 | 0 | 0 |
| 2160p · 1× | 3 | 64,51 / 64,99 | 50,59 / 51,88 | -13,46 / -12,12 | 13,97 / 14,52 | 0,51 / 0,61 | 0 | 0 |
| **2160p · 1×** | **Tous** | 64,50 / 65,01 | 50,60 / 51,88 | -13,43 / -12,10 | 13,95 / 14,51 | 0,51 / 0,61 | 0 | 0 |

**Ressources** du processus et charge globale du GPU.

| Profil | Essai | CPU % | GPU % | Max GPU % | RAM Mio | VRAM Mio | NVML / relevés | Intervalle max ms | Durée moy. s |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 720p · 1× | 1 | 0,23 | 24,39 | 28 | 621 | 767 | 121 / 121 | 516 | 60,00 |
| 720p · 1× | 2 | 0,23 | 23,26 | 26 | 480 | 767 | 121 / 121 | 500 | 60,00 |
| 720p · 1× | 3 | 0,25 | 23,49 | 26 | 481 | 707 | 121 / 121 | 500 | 60,00 |
| **720p · 1×** | **Tous** | 0,24 | 23,71 | 28 | 621 | 767 | 363 / 363 | 516 | 60,00 |
| 1080p · 1× | 1 | 0,26 | 28,79 | 32 | 621 | 886 | 121 / 121 | 500 | 60,00 |
| 1080p · 1× | 2 | 0,26 | 28,67 | 32 | 482 | 886 | 121 / 121 | 500 | 60,00 |
| 1080p · 1× | 3 | 0,24 | 29,12 | 32 | 482 | 886 | 121 / 121 | 516 | 60,00 |
| **1080p · 1×** | **Tous** | 0,25 | 28,86 | 32 | 621 | 886 | 363 / 363 | 516 | 60,00 |
| 1440p · 1× | 1 | 0,24 | 37,62 | 41 | 622 | 1060 | 121 / 121 | 500 | 60,00 |
| 1440p · 1× | 2 | 0,24 | 37,97 | 41 | 482 | 1060 | 121 / 121 | 515 | 60,00 |
| 1440p · 1× | 3 | 0,23 | 37,67 | 41 | 482 | 1028 | 121 / 121 | 500 | 60,00 |
| **1440p · 1×** | **Tous** | 0,24 | 37,75 | 41 | 622 | 1060 | 363 / 363 | 515 | 60,00 |
| 2160p · 1× | 1 | 0,22 | 68,66 | 72 | 623 | 1599 | 121 / 121 | 515 | 60,00 |
| 2160p · 1× | 2 | 0,23 | 68,96 | 72 | 482 | 1599 | 121 / 121 | 500 | 60,00 |
| 2160p · 1× | 3 | 0,24 | 68,98 | 73 | 483 | 1567 | 121 / 121 | 500 | 60,00 |
| **2160p · 1×** | **Tous** | 0,23 | 68,87 | 73 | 623 | 1599 | 363 / 363 | 515 | 60,00 |
