# DLSS5IT 1.0 · Latence sur RTX 4090

[Accueil](../README.md) · [Guide du direct](STUDIO.md#effets) · [Architecture](TECHNIQUE.md#capture) · [Protocole initial](PERFORMANCES.md)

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
