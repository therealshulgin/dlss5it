# Durées par image et GPU asynchrone · DLSS5IT 1.4

[Guide de Direct](STUDIO.md) · [Feuille de route](../ROADMAP.md#version-1-4) · [Mesures sur Gate Run](LATENCE.md) · [Tests](VALIDATION.md#version-1-4)

**Le délai entre l’acquisition et `Present` mesure la partie de la chaîne que contrôle DLSS5IT.** Une texture peut déjà avoir plusieurs millisecondes lorsqu’elle arrive. L’écran et la diffusion à distance ajoutent encore leur propre délai. L’essai ci-dessous montre l’importance de choisir le même point de départ pour comparer deux configurations.

## Lire le panneau

1. Dans **Direct → Rendu → Performances** (*Live → Rendering → Performance*), ouvrir **Durées par image** (*Frame timings*). Le panneau fonctionne avec les trois modes de capture. Utiliser une source animée.
2. Repérer le chemin réellement utilisé, les dimensions de la source, la médiane, le p95 et le nombre d’observations **N**. La courbe représente le délai entre la fin de l’acquisition et le début du dernier appel à `Present` de chaque image distincte. Le pourcentage indique la part strictement sous 20 ms pour ce seul intervalle.
3. Choisir **Figer la courbe** pour examiner un instantané tout en laissant tourner la capture. **Exporter CSV** écrit cet instantané dans `local/diagnostics/`. **Actualiser** reprend la mise à jour automatique. Le gel de la source par Ctrl + Alt + C reste indépendant.
4. Pour un essai A/B, commencer en synchrone avec une seule passe, échelle fixe, sans demi-cadence, génération ni profondeur estimée. Enregistrer une série après chauffe. Fermer le panneau de mesures, cocher **GPU asynchrone** et refaire le même trajet. Vérifier la colonne `async` avant de comparer.

La fenêtre conserve au plus 1 024 itérations, y compris les rafraîchissements sans nouvelle image. Elle lit le tampon deux fois par seconde au maximum pendant l’affichage du graphique. Une nouvelle cible, une reprise après interruption, une nouvelle taille de source, le gel ou le changement d’une option expérimentale isolent les séries. Après fermeture de la capture, la dernière série reste disponible jusqu’à la prochaine session. Un graphique volontairement figé reste sur son instantané.

Les débits **Source**, **Modèle** et **Envois** comptent respectivement les images distinctes reçues, les images qui ont demandé au moins une évaluation neuronale et les présentations acceptées par DXGI, intermédiaires compris. Les débits utilisent le temps écoulé entre la première et la dernière fin d’itération présentée, en excluant les événements de la première ligne. Les pertes signalées par le lecteur ne recensent pas toutes les images que le jeu ou le compositeur a pu écarter.

## Ce que contient le CSV

Une ligne décrit une itération qui atteint le dernier appel à `Present`. Les images répétées, figées ou refusées restent dans le fichier. Pour reproduire la courbe, conserver `distinct=1`, `frozen=0` et `presented=1`. Écarter les valeurs absentes, trier les durées et prendre le rang arrondi au supérieur de 0,95 × N pour le p95. La médiane de deux valeurs centrales est leur moyenne.

| Colonnes | Interprétation |
|---|---|
| `row`, `elapsed_ms`, `input` | Index à partir de 1, temps depuis la fin du premier appel et chemin effectif `windows` ou `shared`. |
| `source_w/h`, `render_w/h`, `passes` | Taille capturée, taille interne et nombre de passes choisi pour cette image. Les suffixes `_w` et `_h` ont chacun leur colonne. |
| `distinct`, `frozen`, `loop`, `async`, `estimated_depth` | État du traitement. `async` reflète la voie empruntée. La profondeur peut rester sélectionnée pendant une réutilisation sans évaluation. |
| `presented`, `evaluations`, `reused`, `generated`, `dropped`, `submissions` | Envoi final accepté, évaluations, réutilisation Half Rate, intermédiaires envoyés, pertes depuis la dernière image distincte et lots D3D12 du moteur. |
| `capture_ms` | Du début du cycle de lecture à l’acquisition. Exclut l’attente du réveil Windows en amont et le temps déjà passé dans la source. |
| `prepare_ms`, `final_batch_ms` | De l’acquisition à l’envoi du lot final, puis de cet envoi au début de `Present`. La préparation peut inclure plusieurs passes ou l’envoi d’intermédiaires. |
| `after_acquire_ms`, `present_ms`, `iteration_ms` | Somme des deux phases précédentes, durée du dernier appel, puis total du cycle incluant la lecture et ce dernier appel. |
| `preview_ms` | Lecture de l’aperçu après présentation, hors du cycle chronométré. La vue ne calcule ses percentiles que sur les lectures effectuées. |
| `gpu_ms`, `nr_ms`, `motion_ms`, `depth_ms`, `stability_ms`, `synthesis_ms` | Durées GPU et sous-étapes. Un cycle sans évaluation indique zéro pour le rendu neuronal. Les percentiles neuronaux excluent ces cycles. |
| `cpu_fence_ms`, `cpu_in_flight_ms` | Attente CPU des clôtures GPU et travail CPU tenté pendant la soumission différée. Ces intervalles recouvrent le travail GPU. |
| `shared_age_at_acquire_ms`, `shared_age_before_present_ms` | Depuis l’horodatage du producteur compatible. Cellules vides pour Windows et les horodatages absents, invalides ou incohérents. |
| `vram_mib`, `ram_mib` | Dernier relevé mémoire disponible en Mio. |

Les temps CPU et GPU se recouvrent. Les additionner surestime le délai. L’export utilise un schéma fixe, sans image, horodatage absolu, titre de fenêtre, chemin de jeu, identifiant de processus ou modèle. Les résolutions et mesures de charge restent visibles. Le journal de test est un autre fichier et peut contenir des identifiants locaux.

## Implémentation

[Le moteur](../src/studio.cpp) publie les mesures sous verrou après présentation. [Le lecteur](../src/diagnostics.hpp) travaille sur une copie de la dernière série, sans vider la file du banc. [Le panneau](../src/diagnostic_controls.hpp) calcule les percentiles à l’ouverture puis au plus toutes les 500 ms.

[Gpu::submit](../src/gpu.cpp) remet un objet qui conserve les références de la copie finale jusqu’au signal de la file. Un seul lot peut rester en vol. La voie synchrone enchaîne soumission et attente. La voie asynchrone vérifie les demandes d’interruption et peut préparer une capture Windows en attente dans un emplacement séparé. Le partage direct ne bénéficie pas de cette préparation. Le moteur attend toujours la clôture avant de réutiliser les ressources ou de présenter. Si le lot sort de portée pendant une exception, le moteur termine l’attente. La boucle, le gel et les paires interpolées empruntent la voie synchrone.

<a id="essai"></a>

## Premier comparatif sur RTX 4090

**Résultat.** L’option asynchrone reste désactivée par défaut. Le p95 après acquisition ne baisse sur aucun des deux chemins. Les modalités de capture donnent des âges de départ différents. La comparaison utile se fait entre les deux lignes d’une même source.

Le [test de copie](../tests/async_gpu_tests.cpp) combine huit copies de texture 1080p et un histogramme CPU. Sur huit séries de 40 cycles par voie, les 320 soumissions différées ont rendu la main avant la fin du lot. Les médianes de temps total vont de 0,249 à 0,285 ms en synchrone et de 0,146 à 0,174 ms en différé. Les pixels RGBA sont identiques. Ce test fournit délibérément du travail CPU à recouvrir.

Le [scénario Direct](../tests/rate_smoke.hpp) utilise la fenêtre animée autonome Orbit à 1 920 × 1 080, environ 60 i/s, avec le modèle local, une passe à pleine échelle et aucune interpolation. Deux exécutions, chacune en ordre AB, BA, AB par chemin, fournissent six séries de 100 images par condition. Les 650 premières millisecondes de chaque condition sont écartées. Les statistiques agrègent les 600 mesures individuelles par ligne. Le second passage inclut la correction d’isolation des séries à la reconnexion.

| Chemin | Voie | Après acquisition médiane / p95 (ms) | Sous 20 ms | Attente CPU médiane (ms) | GPU médian (ms) | Pertes signalées |
|---|---|---:|---:|---:|---:|---:|
| GPU direct | Synchrone | 16,084 / 18,089 | 595/600 | 15,383 | 4,416 | 1 |
| GPU direct | Asynchrone | 16,053 / 18,152 | 599/600 | 15,371 | 4,351 | 0 |
| Windows | Synchrone | 4,599 / 6,216 | 600/600 | 3,874 | 3,686 | 0 |
| Windows | Asynchrone | 4,603 / 6,224 | 600/600 | 3,873 | 3,686 | 0 |

Depuis l’horodatage de la texture partagée jusqu’au dernier appel à `Present`, la médiane et le p95 atteignent **21,302 et 23,183 ms** en synchrone (14/600 sous 20 ms), puis **21,192 et 23,132 ms** en différé (21/600 sous 20 ms). La capture Windows ne fournit pas ce même repère. Les 4,6 ms après acquisition Windows ne permettent donc pas de la classer devant le partage direct.

Ces séries courtes comparent les deux voies du prototype de la 1.4 avant correction de son numéro de version (commit `fea1a23`). La comparaison avec le binaire 1.3 et la qualification en jeu restent à faire. Prochaine mesure sur source marquée, avec trois séries de 60 s après 10 s de chauffe par condition. Isoler la synchronisation avec le producteur et la disponibilité du tampon de présentation avant de modifier la profondeur de file.

## Reproduire localement

Compiler avec `BUILD_TESTING=ON`, `LENS_NGX=ON` et `LENS_STUDIO=ON`. Les tests CTest ne chargent pas le modèle privé. Le scénario Orbit exige le modèle local, un bureau interactif et une zone de travail pouvant contenir le client 1080p. Le script affiche le répertoire de chaque essai.

```powershell
ctest --test-dir build/1.4-Tests -C Release -R '^(diagnostics|gpu-async|gpu-live-worker)$' --output-on-failure
.\tools\sources.ps1 -Source gpu -App build/1.4-Tests/Release/DLSS5IT.exe -Argument --pipeline-test -Timeout 120
```

Dans PowerShell 7, remplacer les deux noms de répertoires par ceux des essais. Un seul journal suffit pour un passage. [Le script](../tools/report-pipeline.ps1) lit les fichiers de `local/diagnostics/` référencés par les journaux, vérifie les conditions et rejette les séries incomplètes ou dupliquées.

```powershell
$logs = 'runs/essai-a/1-gpu/ui-test.log', 'runs/essai-b/1-gpu/ui-test.log'
.\tools\report-pipeline.ps1 -Log $logs | Format-List
```
