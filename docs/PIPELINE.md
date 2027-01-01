# Durées par image et GPU asynchrone · DLSS5IT 1.4

Depuis la version 1.7, le panneau ne relit plus la sortie pour construire un aperçu. La colonne `preview_ms` disparaît des nouveaux exports. Pour comparer des fichiers issus des deux versions, repérer les colonnes par leur nom.

Les nouveaux CSV ajoutent trois colonnes pour [DLSS Super Resolution](SUPER-RESOLUTION.md). `sr_requested` vaut 1 lorsque le profil demande DLSS SR, `sr_active` vaut 1 si la composition utilise une image reconstruite. Filtrer aussi sur `presented` pour compter les envois acceptés. `sr_gpu_ms` mesure l’évaluation sur la file d’affichage. La cellule reste vide si le moteur ne tourne pas ou si une image déjà reconstruite est simplement réaffichée. L’analyse du mouvement, l’estimation de profondeur et les attentes de synchronisation sont à considérer séparément. Éviter d’additionner ce temps au total GPU, qui l’inclut déjà.

[Guide de Direct](STUDIO.md) · [Feuille de route](../ROADMAP.md#version-1-4) · [Mesures sur Gate Run](LATENCE.md) · [Tests](VALIDATION.md#version-1-4)

**Le délai entre l’acquisition et `Present` mesure la partie de la chaîne que contrôle DLSS5IT.** Une texture peut déjà avoir plusieurs millisecondes lorsqu’elle arrive. L’écran et la diffusion à distance ajoutent encore leur propre délai. L’essai ci-dessous montre l’importance de choisir le même point de départ pour comparer deux configurations.

Pour [AMD FSR 3.1 FG](FSR-FG.md), `fsr_requested` indique la demande transmise au moteur après vérification de sa disponibilité au lancement et `fsr_evaluated` le calcul effectif d’une intermédiaire. `fsr_gpu_ms` reste vide en l’absence de mesure. Cette durée inclut l’amorçage éventuel du moteur et la remise en place du HUD. Depuis la 1.8, elle couvre aussi la [recherche de mouvement et la protection de l’interface fixe](FSR-FG.md#mouvement-rapide) propres à FSR. Elle fait partie de `synthesis_ms` et du total GPU. Une échéance dépassée peut encore annuler la présentation. Compter les intermédiaires acceptées avec `generated` sur les lignes FSR, puis compter séparément les réelles avec `presented`.

En génération locale ou FSR sans Optical Flow NVIDIA, deux publications horodatées différemment peuvent contenir exactement les mêmes pixels. Quand la paire est stable, le comparateur GPU écarte les doublons RVB avant l’inférence. Ces répétitions ne produisent pas de ligne. Les statistiques de cadence indiquent donc les images sources conservées. Les compteurs de pertes du système de capture restent indépendants.

## Lire le panneau

1. Dans **Direct → Rendu → Performances** (*Live → Rendering → Performance*), ouvrir **Durées par image** (*Frame timings*). Le panneau fonctionne avec les trois modes de capture. Utiliser une source animée.
2. Repérer le chemin réellement utilisé, les dimensions de la source, la médiane, le p95 et le nombre d’observations **N**. La courbe représente le délai entre la fin de l’acquisition et le début du dernier appel à `Present` de chaque image distincte. Le pourcentage indique la part strictement sous 20 ms pour ce seul intervalle.
3. Choisir **Figer la courbe** pour examiner un instantané tout en laissant tourner la capture. **Exporter CSV** écrit cet instantané dans `local/diagnostics/`. **Actualiser** reprend la mise à jour automatique. Le gel de la source par Ctrl + Alt + C reste indépendant.
4. Pour un essai A/B, commencer en synchrone avec une seule passe, échelle fixe, sans demi-cadence, génération ni profondeur estimée. Enregistrer une série après chauffe. Fermer le panneau de mesures, cocher **GPU asynchrone** et refaire le même trajet. Vérifier la colonne `async` avant de comparer.

La fenêtre conserve au plus 1 024 enregistrements, y compris les rafraîchissements sans nouvelle image et les paires interrompues. Elle lit le tampon deux fois par seconde au maximum pendant l’affichage du graphique. Une nouvelle cible, une reprise après interruption, une nouvelle taille de source, le gel ou le changement d’une option expérimentale isolent les séries. Après fermeture de la capture, la dernière série reste disponible jusqu’à la prochaine session. Un graphique volontairement figé reste sur son instantané.

Les débits **Source**, **Modèle** et **Envois** comptent respectivement les images distinctes reçues, les résultats neuronaux terminés et récupérés, et les présentations acceptées par DXGI, intermédiaires compris. Un calcul de cinq passes produit un seul résultat. Les débits utilisent le temps écoulé entre la première et la dernière fin d’itération présentée, en excluant les événements de la première ligne. Les pertes signalées par le lecteur ne recensent pas toutes les images que le jeu ou le compositeur a pu écarter.

## Ce que contient le CSV

Une ligne ordinaire décrit une itération qui atteint le dernier appel à `Present`. Les images répétées, figées ou refusées restent dans le fichier. Pour reproduire la courbe, conserver `distinct=1`, `frozen=0` et `presented=1`. Écarter les valeurs absentes, trier les durées et prendre le rang arrondi au supérieur de 0,95 × N pour le p95. La médiane de deux valeurs centrales est leur moyenne.

Quand un gel ou une modification interrompt une paire après sa planification, une ligne `interrupted=1` conserve les envois intermédiaires acceptés, les annulations et les passes terminées. Les durées de présentation restent vides et cette ligne n’ajoute aucune capture distincte. La reprise compte l’image une seule fois. La courbe reste limitée à la série courante.

Si une paire interrompue appartient déjà à une série antérieure de la même source, **Exporter CSV** crée aussi un fichier `-interruptions.csv` à côté du fichier principal. Il contient uniquement les interruptions antérieures encore présentes dans le tampon. Les deux fichiers sont issus du même instantané, sans doublons. Un changement de cible ou une reconnexion exclut les événements de la source précédente. Ce complément permet d’expliquer les écarts de compteurs à la transition. Il ne contient pas les images ordinaires des séries antérieures.

| Colonnes | Interprétation |
|---|---|
| `row`, `elapsed_ms`, `input` | Index à partir de 1, temps depuis le premier événement du fichier et chemin effectif `windows` ou `shared`. |
| `interrupted`, `series` | Paire abandonnée avant l’appel final, puis numéro de série local au moteur. Une interruption a `presented=0` et `distinct=0`. |
| `source_w/h`, `render_w/h`, `passes` | Taille capturée, taille interne et nombre de passes choisi pour cette image. Les suffixes `_w` et `_h` ont chacun leur colonne. |
| `distinct`, `frozen`, `loop`, `async`, `estimated_depth` | État du traitement. `async` reflète la voie empruntée. La profondeur peut rester sélectionnée pendant une réutilisation sans évaluation. |
| `presented`, `evaluations`, `reused`, `generated`, `dropped`, `submissions` | Envoi final accepté, passes des calculs terminés et récupérés, correction reprojetée, intermédiaires envoyés, pertes depuis la dernière image distincte et lots de la file d’affichage. |
| `decoupled`, `corrected`, `correction_age_ms` | Mode découplé, correction disponible dans ce mode et écart des horodatages source en ms. La cellule d’âge reste vide hors mode découplé ou si l’image reste brute. Le décalage vaut zéro pour le résultat exact sur image fixe. |
| `neural_queue_ms`, `cancelled_generated` | Durée GPU du calcul récupéré sur la file séparée, puis nombre de créneaux planifiés abandonnés avant envoi. Les créneaux écartés dès la planification ne sont pas comptés. |
| `capture_ms` | Du début du cycle de lecture à l’acquisition. Exclut l’attente du réveil Windows en amont et le temps déjà passé dans la source. |
| `prepare_ms`, `final_batch_ms` | De l’acquisition à l’envoi du lot final, puis de cet envoi au début de `Present`. La préparation peut inclure plusieurs passes ou l’envoi d’intermédiaires. |
| `after_acquire_ms`, `present_ms`, `iteration_ms` | Somme des deux phases précédentes, durée du dernier appel, puis total du cycle incluant la lecture et ce dernier appel. |
| `gpu_ms`, `nr_ms`, `motion_ms`, `depth_ms`, `stability_ms`, `synthesis_ms` | Durée GPU sur la file d’affichage et sous-étapes. En découplé, le modèle et la profondeur appartiennent à la file neuronale et concernent la capture précédente traitée. Les deux files peuvent se recouvrir. Ne pas additionner ces durées pour déduire une latence. Les percentiles neuronaux excluent les cycles sans résultat. |
| `cpu_fence_ms`, `cpu_in_flight_ms` | Attente CPU des clôtures GPU et travail CPU tenté pendant la soumission différée. Ces intervalles recouvrent le travail GPU. |
| `shared_age_at_acquire_ms`, `shared_age_before_present_ms` | Depuis l’horodatage du producteur compatible. Cellules vides pour Windows et les horodatages absents, invalides ou incohérents. |
| `vram_mib`, `ram_mib` | Dernier relevé mémoire disponible en Mio. |

Les temps CPU et GPU se recouvrent. Les additionner surestime le délai. L’export utilise un schéma fixe, sans image, horodatage absolu, titre de fenêtre, chemin de jeu, identifiant de processus ou modèle. Les résolutions et mesures de charge restent visibles. Le journal de test est un autre fichier et peut contenir des identifiants locaux.

## Implémentation

[Le moteur](../src/studio.cpp) publie les mesures sous verrou après présentation. [Le lecteur](../src/diagnostics.hpp) travaille sur une copie de la dernière série, sans vider la file du banc. [Le panneau](../src/diagnostic_controls.hpp) calcule les percentiles à l’ouverture puis au plus toutes les 500 ms.

[Gpu::submit](../src/gpu.cpp) remet un objet qui conserve les références de la copie finale jusqu’au signal de la file. Un seul lot par contexte peut rester en vol. **GPU asynchrone** permet de vérifier les demandes d’interruption et de préparer une capture Windows dans un emplacement séparé pendant ce lot. Le partage direct ne bénéficie pas de cette préparation. Le moteur attend toujours la clôture de la copie avant de réutiliser les ressources ou de présenter. Si le lot sort de portée pendant une exception, le moteur termine l’attente. La boucle, le gel et les paires interpolées attendent chaque copie immédiatement.

**Rendu découplé** donne au modèle son propre contexte. La clôture de la file d’affichage suffit pour présenter la capture courante. Une correction peut être utilisée après la clôture de la file neuronale. Cette distinction permet de garder le calcul neuronal en parallèle même quand une paire interpolée demande des copies synchrones. Voir le [cycle de vie des deux files](CADENCE.md#rendu-decouple).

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

Ces séries courtes comparent les deux voies du prototype de la 1.4 avant correction de son numéro de version (commit `fea1a23`). La comparaison sur source marquée figure dans la section [Orbit](#orbit). La qualification en jeu reste à faire.

## Reproduire le premier comparatif

Compiler avec `BUILD_TESTING=ON`, `LENS_NGX=ON` et `LENS_STUDIO=ON`. Les tests CTest ne chargent pas le modèle privé. Le scénario Orbit exige le modèle local, un bureau interactif et une zone de travail pouvant contenir le client 1080p. Le script affiche le répertoire de chaque essai.

```powershell
ctest --test-dir build/1.4-Tests -C Release -R '^(diagnostics|gpu-async|gpu-live-worker)$' --output-on-failure
.\tools\sources.ps1 -Source gpu -App build/1.4-Tests/Release/DLSS5IT.exe -LegacyGpuSource -Argument --pipeline-test -Timeout 120
```

Dans PowerShell 7, remplacer les deux noms de répertoires par ceux des essais. Un seul journal suffit pour un passage. [Le script](../tools/report-pipeline.ps1) lit les fichiers de `local/diagnostics/` référencés par les journaux, vérifie les conditions et rejette les séries incomplètes ou dupliquées.

```powershell
$logs = 'runs/essai-a/1-gpu/ui-test.log', 'runs/essai-b/1-gpu/ui-test.log'
.\tools\report-pipeline.ps1 -Log $logs | Format-List
```

<a id="orbit"></a>

## Orbit · Délai mesuré entre les deux présentations

La source de démonstration dessinait dans le tampon DXGI avant d’en vérifier la disponibilité. À 60 Hz, la durée de calcul GPU tournait autour de 4,3 ms, alors que la texture partagée arrivait à `Present` avec environ 21 ms d’âge. Ce décalage d’environ un rafraîchissement nous a conduits à tester la cadence du producteur.

La nouvelle [source autonome](../examples/gpu_source.cpp) demande une chaîne DXGI avec événement de disponibilité et limite la file à une image. Elle traite les messages de la fenêtre pendant l’attente, puis dessine et partage la même texture BGRA8 avant `Present(1,0)`. En cas d’indisponibilité de la chaîne avec événement, la source reprend le chemin précédent. L’extension de jeu et les réglages de présentation des applications tierces restent inchangés.

Le [banc Orbit](../tests/orbit_latency.hpp) lit un code de 16 bits sur une ligne de la capture brute. L’horodatage du producteur est relevé immédiatement avant son appel à `Present`, après la publication. Le lecteur prend son horodatage juste avant son propre appel à `Present`. La correspondance avec le compteur du producteur est demandée après chaque bloc. Le script recalcule chaque différence de temps avec la fréquence QPC. Aucun décalage de temps de la capture Windows n’est utilisé. Les intervalles excluent le début de la simulation, l’attente du producteur avant le dessin, la composition suivante, le balayage de l’écran et le streaming.

La capture cible exclusivement la fenêtre Orbit de 1 920 × 1 080 sur RTX 4090, en SDR, avec le modèle local à une passe, échelle native, sans historique ni génération. La source produit environ 60 images par seconde, sauf mention contraire. Le moteur de présentation fonctionne dans une fenêtre de test masquée. Les mesures ne qualifient donc pas une session de jeu visible.

### Effet du changement chez le producteur

Même lecteur 1.4 et même binaire Orbit de test, trois blocs de 180 images par condition après au moins 1,5 s de chauffe. Les percentiles regroupent les observations individuelles.

| Producteur D3D11 | Médiane (ms) | P95 (ms) | Sous 20 ms | Codes manqués | GPU médian (ms) |
|---|---:|---:|---:|---:|---:|
| Ancienne présentation | 21,186 | 23,047 | 24/540 | 0 | 4,349 |
| Attente DXGI avant dessin | 5,991 | 8,069 | 540/540 | 0 | 4,335 |

L’écart de médiane atteint **15,195 ms** avec un travail GPU presque inchangé. Le changement agit sur la disponibilité de l’image dans Orbit. Un jeu tiers qui garde une longue file de présentation peut toujours être en retard.

### Effet du changement chez le lecteur

Trois blocs de 60 s chacun après 10 s de chauffe par bloc. La 1.3 est recompilée depuis `3730237` avec le scénario de test ajouté au panneau. Son moteur, sa capture, sa présentation et son adaptateur sont ceux du commit public. Les lecteurs utilisent exactement le même exécutable de source avec attente DXGI. Le mode asynchrone est activé uniquement sur la dernière ligne. Ces essais précèdent le regroupement du calcul optionnel de profondeur, désactivé sur les trois configurations.

| Lecteur | Médiane (ms) | P95 (ms) | Sous 20 ms | Codes manqués | Images distinctes/s |
|---|---:|---:|---:|---:|---:|
| 1.3 | 5,752 | 7,414 | 10 803/10 803 | 0 | 60,00 |
| 1.4 synchrone | 5,759 | 7,472 | 10 803/10 803 | 0 | 60,00 |
| 1.4 asynchrone | 5,743 | 7,434 | 10 803/10 803 | 0 | 60,00 |

Les deux versions profitent de la nouvelle source. La suppression de la synchronisation retour lorsque la lecture de la texture est déjà terminée ne démontre aucun gain de délai à elle seule. Le mode synchrone reste la référence. Des tâches de compilation CPU ont pu coïncider avec les essais. Aucun autre banc GPU n’a tourné en parallèle pendant les blocs longs.

### Contrôles après regroupement de la profondeur

Chaque ligne regroupe trois blocs de 180 images. Les contrôles reprennent le même protocole court à 1080p. Aucun code n’a été manqué dans les blocs.

| Lecteur et entrée | Médiane (ms) | P95 (ms) | Sous 20 ms | GPU médian (ms) |
|---|---:|---:|---:|---:|
| 1.4 · GPU direct, ancienne présentation | 21,229 | 23,057 | 21/540 | 4,353 |
| 1.4 · GPU direct, attente DXGI | 5,843 | 7,544 | 540/540 | 4,333 |
| 1.4 · GPU direct, attente DXGI et profondeur estimée | 6,053 | 7,971 | 540/540 | 4,379 |
| 1.3 · Capture Windows, attente DXGI | 24,989 | 29,780 | 2/540 | 3,687 |
| 1.4 · Capture Windows, attente DXGI, premier essai | 25,946 | 30,927 | 0/540 | 3,673 |
| 1.4 · Capture Windows, attente DXGI, second essai | 24,950 | 29,702 | 0/540 | 3,681 |

Sur les 540 images avec estimation, le banc vérifie une seule soumission pour la profondeur et la première passe neuronale. La [comparaison des cartes et du rendu](PROFONDEUR.md) contrôle séparément les pixels. En capture Windows, aucune des 1 080 images de ces deux essais 1.4 ne passe sous 20 ms, malgré un temps GPU inférieur à celui de la voie directe.

### Où se situe l’attente en capture Windows ?

Le banc 1.4 enregistre également la durée du cycle de lecture qui livre l’image et le temps qui sépare la fin de cette lecture du dernier appel à `Present`. Pour chaque image, le rapport soustrait ce dernier temps du délai total mesuré par les marqueurs. Le reste inclut tout le trajet depuis le `Present` de la source jusqu’à la fin de l’acquisition, y compris le cycle de lecture. Les médianes de ces intervalles sont calculées séparément et ne s’additionnent pas nécessairement.

Les traces antérieures et le lecteur 1.3 permettent d’estimer le temps après acquisition en soustrayant les deux âges signés d’une même image. La date de capture fournie par Windows disparaît dans cette soustraction. Pour ces traces, la durée de lecture reste vide. La publication GPU précède légèrement le `Present` de la source, donc un délai résiduel négatif est possible en entrée directe.

Dans les essais suivants, chaque ligne regroupe 540 images à profondeur constante, en mode synchrone et avec attente DXGI avant dessin. Sur ce bureau, doubler l’intervalle demandé à DXGI laisse le débit distinct proche de 60 images/s. Le banc permet donc aussi de limiter le dessin côté source à 30 images/s, sans changer les réglages d’affichage de Windows.

| Entrée et réglage source | Images/s reçues | Jusqu’à acquisition (ms) | Dont lecture (ms) | Après acquisition (ms) | Total médian (ms) | P95 (ms) | Sous 20 ms |
|---|---:|---:|---:|---:|---:|---:|---:|
| Windows · intervalle 1 | 59,96 | 19,894 | 0,140 | 4,425 | 24,502 | 29,610 | 0/540 |
| GPU direct · intervalle 1 | 60,01 | 0,228 | 0,219 | 5,300 | 5,543 | 7,224 | 540/540 |
| Windows · intervalle 2 | 60,00 | 19,812 | 0,142 | 4,436 | 24,527 | 29,328 | 0/540 |
| GPU direct · intervalle 2 | 59,96 | 0,220 | 0,207 | 5,261 | 5,511 | 7,052 | 540/540 |
| Windows · intervalle 1, plafond 30 | 29,97 | 8,672 | 0,166 | 4,554 | 13,772 | 27,706 | 277/540 |
| GPU direct · intervalle 1, plafond 30 | 30,00 | 0,200 | 0,192 | 4,655 | 4,895 | 6,566 | 540/540 |

À 60 images/s, près de 20 ms s’écoulent avant la fin de l’acquisition Windows. Le cycle de lecture lui-même ne dure qu’environ 0,14 ms. Les mesures ne distinguent pas encore le délai du compositeur, la livraison de l’image et le réveil du lecteur. À 30 images/s, les trois blocs Windows donnent des médianes de 24,487, 11,860 et 9,551 ms. Seules 26, puis 101, puis 150 images sur 180 passent sous 20 ms. La forte dispersion écarte une recommandation de limiter le jeu à 30 images/s sur la base de cet essai. Aucun marqueur n’a été perdu dans les six séries.

<a id="orbit-decouple"></a>

### Comparer l’affichage synchrone et découplé

Essai du 28 décembre 2026 sur RTX 4090, Orbit à 1 920 × 1 080 et 60 Hz. Une passe à pleine résolution, sans génération, profondeur estimée, stabilisation ni Optical Flow matériel. Chaque ligne regroupe trois blocs de 180 marqueurs distincts après chauffe. Le premier marqueur chronométré en découplé arrive après le premier résultat du modèle. Aucun saut de marqueur dans les quatre séries.

| Capture et mode | Entre les deux appels à `Present`, médiane / p95 | Sous 20 ms | Après acquisition, médiane | Âge médian de la correction |
|---|---:|---:|---:|---:|
| GPU direct, synchrone | 5,899 / 7,617 ms | 540/540 | 5,595 ms | Même capture |
| GPU direct, découplé | 1,577 / 2,849 ms | 540/540 | 1,303 ms | 16,637 ms |
| Windows, synchrone | 25,115 / 30,329 ms | 0/540 | 4,594 ms | Même capture |
| Windows, découplé | 21,324 / 26,804 ms | 151/540 | 0,985 ms | 16,667 ms |

Le marqueur suit la **capture courante** jusqu’à l’appel de présentation de DLSS5IT. Chacune des 540 images de chaque série découplée a utilisé une correction issue d’une capture antérieure. Le délai jusqu’à l’acquisition Windows atteint déjà 20,23 ms en médiane sur la série découplée. Le seuil de 20 ms entre présentations reste hors d’atteinte au p95 sur ce chemin. Le banc ne mesure ni le délai de la souris à l’écran, ni la qualité visuelle d’une correction en mouvement, ni le balayage physique. Pour les essais à cinq passes et le coût de l’interpolation, voir le [banc de cadence](CADENCE.md#validation-14).

Traces locales sous `local/cache/`, dans l’ordre du tableau, `orbit-67076-603725593.csv`, `orbit-59360-603744312.csv`, `orbit-37196-603763218.csv` et `orbit-48204-603781187.csv`. Les fichiers mesurés contiennent le nombre de calculs récupérés, la disponibilité de la correction et son âge par marqueur.

### Reproduire les mesures marquées

Utiliser PowerShell 7.4 ou plus récent et une compilation de test avec la source autonome. La commande de référence extrait depuis le Git local le code nécessaire de la 1.3 sous `build/Ref-1.3/` et ajoute uniquement le scénario de test au panneau. Elle utilise les dépendances locales et la source autonome de test 1.4. Le modèle privé reste dans le dossier du projet. Les essais se déroulent séparément.

```powershell
$app = 'build/1.4-Tests/Release/DLSS5IT.exe'
$test = @{Source='gpu'; Argument='--orbit-latency-test'}
.\tools\sources.ps1 @test -App $app -LegacyGpuSource
.\tools\sources.ps1 @test -App $app
.\tools\orbit-reference.ps1
.\tools\sources.ps1 @test -App build/Ref-1.3/Release/DLSS5IT.exe -LongOrbit
.\tools\sources.ps1 @test -App $app -LongOrbit
.\tools\sources.ps1 @test -App $app -OrbitInput Async -LongOrbit
.\tools\sources.ps1 @test -App $app -OrbitInput Windows
.\tools\sources.ps1 @test -App $app -OrbitInput Decoupled
.\tools\sources.ps1 @test -App $app -OrbitInput DecoupledWindows
.\tools\sources.ps1 @test -App $app -OrbitInput Depth
.\tools\sources.ps1 @test -App $app -OrbitInput Windows -OrbitSync 2
.\tools\sources.ps1 @test -App $app -OrbitInput Direct -OrbitSync 2
.\tools\sources.ps1 @test -App $app -OrbitInput Windows -OrbitFps 30
.\tools\sources.ps1 @test -App $app -OrbitInput Direct -OrbitFps 30
```

Chaque `ui-test.log` sous `runs/` identifie un CSV dans `local/cache/`. N’utiliser que les scénarios terminés par `OK`. Les traces de banc contiennent les compteurs QPC et restent locales. Elles sont distinctes des exports anonymisés du panneau. [Le lecteur de traces](../tools/orbit-report.ps1) vérifie la progression des marqueurs, la durée des blocs, la fréquence et la cohérence des modes avant de regrouper les images. Les sauts entre les blocs sont exclus.

```powershell
.\tools\orbit-report.ps1 -Path 'local/cache/orbit-EXEMPLE.csv' | Format-List
```
