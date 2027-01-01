# DLSS5IT · Cadence de rendu

[Guide de Direct](STUDIO.md) · [Roadmap](../ROADMAP.md) · [Mesures de latence](LATENCE.md)

**Depuis la 1.7.** Les [réglages de Direct](STUDIO.md#moteurs) séparent le moteur de génération, son facteur et la résolution de calcul du modèle. La sortie affiche le résultat. Le panneau se limite aux commandes et aux mesures.

La 1.6 ajoute la [génération NVIDIA sur textures](DLSS-G.md). La génération découplée et le MFG adaptatif se règlent indépendamment pour la session en cours.

La 1.4 ajoute le rendu découplé et un budget pour la génération d’images. Ces deux options sont désactivées par défaut. Les réglages de la 1.3 restent disponibles.

<a id="rendu-decouple"></a>

## Rendu découplé

Dans **Direct → Rendu**, activer **Rendu découplé** sur une source animée. Commencer sans génération et sans stabilisation. Surveiller ensemble le débit de la source, le débit du modèle, l’âge de la correction et le délai après acquisition. Une présentation rapide de pixels bruts seule ne valide pas le rendu.

1. Une [seconde file D3D12](../src/neural_stream.hpp) exécute le modèle sur le même GPU que l’affichage. Une seule image est en calcul. La capture garde la plus récente pour le prochain départ. Il n’y a aucune file d’attente d’images à traiter. Les échanges utilisent des copies GPU privées des textures source et résultat, en état `COMMON`, après la clôture du producteur.
2. Pendant le calcul, l’affichage présente la capture courante. Quand le modèle termine, l’application conserve le couple formé par son entrée brute et sa sortie FP16. Sur une image fixe, le résultat exact peut apparaître sans nouvelle capture. Un délai de 40 ms sans nouvelle image, ou de 150 ms avec génération, évite de doubler inutilement les présentations sur source animée.
3. La [reprojection](../src/anchor_motion.hpp) compare directement la dernière capture à l’entrée du calcul terminé. La recherche par blocs couvre ±15 pixels par axe dans la grille du modèle. L’option **NVIDIA Optical Flow** emploie le chemin matériel sur la même paire, sans historique de mouvement. La correction locale perd du poids sur les pixels qui ne correspondent plus. Son âge est l’écart entre les horodatages des deux captures. Une zone révélée peut perdre le détail neuronal.
4. Au démarrage, après une coupe, en cas de correspondance invalide ou au-delà de 150 ms entre les deux captures, l’application affiche la source brute. Une image réécrite à horodatage égal ne peut pas recevoir le résultat exact de l’ancienne copie. Changer de source, de taille ou de modèle invalide le calcul. Une chaîne de passes peut s’arrêter entre deux passes. Une commande GPU déjà soumise doit se terminer.

La demi-cadence et l’historique neuronal entre captures sont suspendus. Réinjection et historique entre passes restent utilisables. La profondeur est calculée une fois sur la capture du modèle. La stabilisation et la génération utilisent des vecteurs séparés entre captures consécutives. L’échelle automatique s’appuie sur les coûts observés lorsqu’un calcul revient. La somme des coûts des deux files sert d’estimation prudente de charge. Les deux files se partagent les mêmes unités matérielles.

Figer, comparer ou lancer une boucle rend la main au calcul synchrone. La session neuronale change de file après clôture, avec remise à zéro de l’historique. Le premier démarrage à froid peut prendre plusieurs secondes. À charge très élevée, une longue chaîne peut dépasser systématiquement la durée de validité sur une source animée. Réduire les passes ou l’échelle si **Source brute** persiste.

## Chaîne de traitement

1. Recevoir une texture SDR par capture Windows ou partage GPU. Conserver l’horodatage de la source.
2. Choisir la taille interne à partir des mesures précédentes et analyser le mouvement sur les captures brutes consécutives.
3. Calculer les passes prévues ou reporter la correction neuronale sur la nouvelle capture. La [priorité au mouvement](ADAPTATION.md) peut limiter temporairement le nombre de passes. Appliquer la stabilisation si elle est active.
4. Composer le gain et les zones protégées à la taille de sortie. Interpoler entre les deux dernières compositions admissibles, puis présenter la plus récente.
5. Garder la composition de la capture comme référence pour l’export PNG à la demande. Les images intermédiaires ne retournent jamais dans le réseau.

Le [moteur de Direct](../src/studio.cpp) reste commun aux trois modes. L’arrêt de l’effet restitue la source brute. Le gel conserve la dernière composition et suspend l’adaptation. La boucle garde sa propre horloge et l’échelle manuelle. Comparer deux passes impose un calcul complet, sans génération, pour préserver les références.

Une copie de pixels reçoit un nouveau numéro de contenu, même à horodatage égal. Hors boucle, le moteur recalcule ce contenu et repart sans historique de mouvement. Le compteur de captures distinctes et la fenêtre de coût GPU restent indépendants de cette nouvelle copie. Un déplacement du suivi à cadrage local identique réutilise la texture.

## Échelle auto

Dans **Direct → Résolution de calcul**, choisir le plafond. Dans **Rendu**, activer **Échelle auto** ou **Calibration matérielle**. La première taille affichée pendant la capture est celle du calcul DLSS NR. La seconde est celle de la sortie. À dimensions différentes, le [shader de composition](../src/blend.hlsl) garde le [détail d’origine](TECHNIQUE.md#detail) de la capture et n’agrandit que les changements du modèle, sauf en boucle en direct ou si [DLSS Super Resolution](SUPER-RESOLUTION.md) a déjà reconstruit la sortie. Cette étape est indépendante de la génération d’images.

Au-delà de 500 ms entre deux captures, le régulateur conserve les échantillons où le travail GPU occupe au moins 80 % de l’intervalle. Il plafonne alors la durée prise en compte à 500 ms. Cela distingue une longue chaîne de passes d’un écran au repos. Une [protection de taille](../src/nr_size.hpp) arrête la descente avant 64 × 64 si le plafond le permet. Sinon, Direct restitue la source.

Le [contrôleur](../src/adaptive_scale.hpp) affecte 80 % de l’intervalle cible au travail D3D12 de DLSS5IT, soit 26,67, 13,33 ou 6,67 ms à 30, 60 ou 120 i/s. Il mesure les commandes GPU depuis l’acquisition, y compris les passes, la composition et l’interpolation. La [comptabilisation](../src/frame_costs.hpp) attend le résultat de la présentation réelle et inclut le travail du générateur NGX sur sa file dédiée. Les groupes refusés ou interrompus restent hors du calcul. Quand le rendu neuronal est découplé, le contrôleur ajoute séparément le coût de la dernière mise à jour terminée sur les entrées admissibles. Les files peuvent travailler simultanément. Les attentes CPU, la charge du jeu et la fréquence du moniteur influencent aussi le débit obtenu.

Une fenêtre de mesure dure au moins 750 ms et contient normalement au moins douze captures, en nombre pair pour équilibrer les deux phases de demi-cadence. Quand le GPU consomme au moins 500 ms par image en moyenne, une paire suffit pour réagir. Une photo immobile ne suffit pas à provoquer une baisse. Une surcharge supérieure à 5 % réduit l’échelle de 12,5 points. Le plancher est de 50 % ou la valeur manuelle si elle est plus basse. La remontée exige au moins 2,5 s et un coût prédit sous 85 % du budget au palier supérieur. Si une remontée échoue dans les douze secondes, le délai avant le prochain essai passe de 10 à 80 s par doublements.

Le [moteur neuronal](../src/nr.cpp) conserve la capacité du modèle au plafond manuel, selon le principe des [sous-rectangles de MFG-Unlocker](https://github.com/dashdogy/MFG-Unlocker/blob/v1.8.2/source/native/dlss5_auto.h). Un palier change les textures de travail et réinitialise l’historique. Une modification du plafond ou des dimensions de sortie peut recréer le modèle. Le régulateur ignore le coût de la transition.

## Demi-cadence

Le calcul conserve les valeurs FP16 signées jusqu’au mélange avec le gain. Quand la correspondance est fiable, une petite variation d’un seul canal conserve les autres composantes, y compris au-delà de 1. La limite appliquée à la correction se resserre progressivement quand la confiance diminue.

Sur une paire stable, la première capture reçoit toutes les passes et la seconde ne lance aucune inférence. Le [shader de réutilisation](../src/synthesis.cpp) estime la correction apportée par le modèle, la déplace vers les pixels courants et la réduit si la correspondance est mauvaise. Les mouvements proviennent de l’estimateur par blocs ou de NVIDIA Optical Flow. La stabilisation reçoit chaque nouvelle image. Après une réutilisation, l’historique neuronal redémarre pour éviter de combiner des vecteurs sur une capture avec un état datant de deux captures.

Une coupe détectée, un changement de résolution ou de source, une reprise et l’absence de vecteurs imposent un calcul complet. Une zone révélée pendant un mouvement peut brièvement perdre une partie de l’effet. Le gain de temps dépend du poids du réseau dans le coût total.

## Génération d’images

Depuis la 1.7, DLSS5IT utilise [AMD FSR 3.1 FG](FSR-FG.md) par défaut. Le générateur local reste disponible dans la version 1.6 et sur les bancs de test. Pour obtenir son sélecteur dans une compilation de développement, ajouter `-LocalFG` à `.\tools\build.ps1 -Studio`. Dans cette compilation uniquement, choisir **Direct → Génération d’images → GPU local**, puis **Auto** ou un facteur de **2× à 6×**. À chaque groupe terminé, vérifier le moteur et le facteur effectivement envoyés. **1×** signifie qu’aucune intermédiaire n’a accompagné l’image réelle. Le choix du moteur reste inchangé si la cadence du moniteur ne laisse aucun créneau libre.

Cette section décrit le moteur local D3D12. Les autres moteurs ont leurs propres guides, [NVIDIA DLSS-G](DLSS-G.md) et [AMD FSR 3.1 FG](FSR-FG.md).

**Budget MFG** réserve une durée maximale pour planifier les intermédiaires entre la fin de l’acquisition et l’envoi de l’image réelle. Le choix initial est de 20 ms, réglable de 8 à 100 ms. Le calcul déduit le travail déjà engagé et une marge de 0,5 ms. Si un créneau ne tient plus, le moteur l’abandonne. Avec budget ou découplage, il vérifie aussi la disponibilité d’une nouvelle capture Windows ou GPU pendant l’attente, par tranches de 2 ms au maximum. Le compteur d’annulations ne compte que les créneaux déjà planifiés. Les appels GPU et DXGI et le temps de composition de Windows peuvent encore dépasser la limite.

Un objet rapide peut traverser un pixel où les deux captures montrent le même fond. Dans une compilation de test, le [shader D3D12](../src/synthesis.hlsl) suit les bords mobiles depuis la capture courante vers la précédente. Il inscrit une trajectoire candidate par tuile de 4 × 4 pixels de sortie. Cette recherche complète la projection directe là où le vecteur du pixel est nul. Elle accepte des déplacements fournis allant jusqu’à 128 pixels de sortie par axe. La portée de l’[estimation par blocs](MOUVEMENT.md#recherche-large) dépend de la résolution interne.

La première intermédiaire prépare la carte et les suivantes la réutilisent pour la même paire. Le [générateur](../src/synthesis.cpp) effectue la préparation dans la même soumission GPU que la première interpolation. La carte occupe quatre octets par tuile, soit environ 0,49 Mio à 1080p et 1,98 Mio à 4K hors alignement. La désactivation du moteur local libère cette texture. Si la mémoire disponible ne permet pas de réserver la carte avec une marge de 16 Mio, le générateur reprend la recherche de proximité sur les axes et par tuiles de 8 × 8 de la version précédente.

Pour chaque intermédiaire, le shader vérifie le mouvement projeté et la concordance des couleurs. Il peut ainsi restituer le fond découvert et préserver un trait fixe contrasté d’un pixel. Les zones protégées conservent leurs pixels précédents. Une lecture bilinéaire dont l’empreinte touche ces zones est écartée. Plusieurs mouvements concurrents dans une même tuile, les transparences ou des vecteurs erronés peuvent encore laisser des traînées.

Le shader d’interpolation est intégré au binaire. Le [moteur](../src/studio.cpp) prépare son pipeline D3D12 au premier besoin. Le pilote et la compilation à la demande du shader d’estimation du mouvement peuvent allonger le démarrage.

La comparaison avec d’autres moteurs demeure ouverte. L’environnement local dispose des interfaces Optical Flow et CUDA. L’inspection des dépendances du projet et des emplacements de runtime accessibles n’a trouvé ni NvFRUC, ni modèle RIFE, ni TensorRT utilisable. Le premier inventaire portait sur la 1.4. Aucun moteur supplémentaire n’est requis pour utiliser les deux nouvelles commandes.

Le [contrôleur de nombre d’images](../third_party/MFG-Unlocker/xefg_dynamic_count.h) et les [statistiques de cadence](../third_party/MFG-Unlocker/cadence_stats.h) proviennent de [MFG-Unlocker v1.8.2](https://github.com/dashdogy/MFG-Unlocker/tree/v1.8.2/source/native/xess) sous [licence MIT](../third_party/MFG-Unlocker/LICENSE). Le choix de travailler sur des images sans profondeur s’appuie sur leur [mode 2D](https://github.com/dashdogy/MFG-Unlocker/blob/v1.8.2/docs/scene-feed.md). L’intégration au jeu décrite dans ce projet ne fournit pas d’API autonome acceptant deux textures de bureau. Les modes locaux de DLSS5IT utilisent son propre interpolateur D3D12 sans dépendre de DLSS-G ou de XeFG.

En choisissant [NVIDIA DLSS-G](DLSS-G.md), DLSS5IT confie les intermédiaires à NGX sur ses propres textures D3D12. La [DLL de génération](../README.md#nvidia-frame-generation) est à installer séparément. Le mode **Auto**, les compteurs d’interpolation et les créneaux décrits ci-dessous concernent le moteur local.

**Auto** ajuste le nombre d’intermédiaires de zéro à cinq selon la cadence estimée et la fréquence du moniteur. Les valeurs 2× à 6× fixent un maximum. Le [planificateur](../src/cadence.hpp) conserve les créneaux disponibles à l’écran et corrige son estimation des intervalles avec les captures perdues. Sur une sortie 60 Hz, une source à 60 i/s laisse normalement zéro créneau libre, une source à 30 i/s en laisse un et une source à 10 i/s en laisse cinq. Si Windows ne fournit pas la fréquence du moniteur, la valeur de repli est 60 Hz.

Les fractions de créneau sont reportées entre les paires. Le planificateur réinitialise ce crédit après une interruption ou un changement de fréquence. À 32 entrées/s et 60 Hz en régime stable, 1 000 intervalles donnent 1 875 présentations planifiées, dont 875 intermédiaires. Le temps GPU disponible peut réduire ce nombre. Le planificateur donne la priorité aux images source.

Les fractions intermédiaires suivent le mouvement entre deux compositions. Le shader vérifie les limites, les désaccords de couleur et les masques du HUD. Les pixels protégés restent sur la composition précédente jusqu’à la prochaine image source. Les coupes, les paires incomplètes et les longues interruptions suspendent la génération. Une minuterie haute résolution espace les présentations. Les créneaux périmés sont abandonnés. La présentation de l’image courante peut donc être retardée de plusieurs intervalles d’affichage. La limite appliquée aux attentes planifiées ne borne pas les attentes du pilote.

<a id="trajectoires"></a>

## Génération locale en développement · Essais sur mire

Le [test de traversée](../tests/synthesis_tests.cpp) déplace un carré de 4 × 4 pixels de 60 pixels à l’horizontale ou en diagonale derrière une ligne fixe. Il fournit au shader les vecteurs exacts sur une grille à demi-échelle. Les 45 intermédiaires couvrent les facteurs 2× à 6× et trois trajectoires. Sur les 684 pixels de premier plan attendus, l’ancien shader en perdait 664 et ajoutait 288 pixels de premier plan sur le fond. Le nouveau conserve les 684 pixels, sans ajout sur le fond ni erreur sur le trait fixe ou le HUD protégé. La capacité à retrouver le déplacement depuis des captures brutes fait l’objet d’un [test distinct](MOUVEMENT.md#recherche-large).

Sur une seconde mire de barres mobiles, `synthesis-tests.exe --timing` chronomètre uniquement l’interpolation GPU, barrières et préparation de la carte comprises. Le test utilise une RTX 4090, pilote 621.01, une grille à demi-échelle et 24 groupes de cinq intermédiaires à 6× après 20 intermédiaires de chauffe. Les colonnes donnent les durées en millisecondes par image générée.

| Sortie | Avant, médiane / p95 | Après, médiane / p95 | Première de la paire, médiane | Suivantes, médiane |
|---|---:|---:|---:|---:|
| 1 920 × 1 080 | 0,0297 / 0,0307 | 0,0246 / 0,0338 | 0,0338 | 0,0246 |
| 3 840 × 2 160 | 0,1075 / 0,1147 | 0,0860 / 0,1116 | 0,1116 | 0,0860 |

La médiane baisse aux deux résolutions. À 1080p, le p95 monte légèrement car la première intermédiaire construit la carte. À 2×, seule cette première phase intervient. Les durées excluent la capture, l’estimation des vecteurs, les passes neuronales, la copie et la présentation. Elles ne prédisent donc ni la cadence visible ni la latence en jeu. Les journaux de comparaison restent en local dans `build/Local-Synth/`.

<a id="validation-14"></a>

## Comparaison locale en 1.4

RTX 4090, pilote 621.01, sortie à 60 Hz. Orbit animé, 1 920 × 1 080 par partage GPU. Les essais utilisent le modèle privé et les flux de capture du moteur de production. Le délai va de la fin de l’acquisition au début du dernier appel à `Present`. Les débits sont ceux d’un court échantillon après chauffe.

| Essai | Images source | Captures/s | Envois/s | Délai médian / p95 | Âge médian de la correction |
|---|---:|---:|---:|---:|---:|
| 5 passes synchrones | 100 | 42,20 | 42,20 | 23,16 / 25,86 ms | Même capture |
| 5 passes découplées | 100 | 60,15 | 60,15 | 1,85 / 5,79 ms | 34,34 ms |
| 1 passe découplée, source 30 i/s | 60 | 29,99 | 29,99 | 1,20 / 2,21 ms | 33,38 ms |
| Même source, maximum 6× et budget 20 ms | 60 | 30,00 | 58,98 | 18,94 / 19,50 ms | 33,36 ms |

Le calcul synchrone à cinq passes a enregistré 42 pertes. En découplé, le lecteur n’en a enregistré aucune. Les 250 passes terminées correspondent à 50 calculs complets. Les 100 captures ont toutes utilisé une correction. Le résultat varie avec la charge. L’essai précédent comptait 96 captures corrigées sur 100. Le délai après acquisition mesure la réactivité de la couche présentée, tandis que l’âge de la correction décrit la fraîcheur des détails neuronaux.

À 30 entrées/s, la génération a ajouté 58 intermédiaires aux 60 captures. La même comparaison montre le coût en délai pour les images réelles. En mode synchrone à environ 10 entrées/s sans budget, le test 6× a envoyé 77 intermédiaires sur 16 captures. Ces envois ne garantissent pas autant d’images visibles. Le test du recadrage flottant et du client complet utilise une fenêtre de test, sans recouvrir tout le bureau. Les 16 captures de chaque cadrage ont utilisé une correction avec Optical Flow, profondeur, stabilisation et HUD. Le budget de 20 ms a laissé zéro créneau intermédiaire sur ces deux séries. Journal local sous `runs/sources-20261228-104545-652-63868/`.

Lors des essais de la **1.4**, `synthesis-tests.exe --timing` mesurait uniquement la commande d’interpolation D3D12, barrières comprises. Sur 120 intermédiaires après 20 de chauffe, la médiane et le p95 atteignaient 0,027 et 0,028 ms à 1080p, 0,093 et 0,095 ms à 4K. Ces valeurs historiques précèdent la carte de trajectoires.

## Reproduire les essais

Depuis la racine du dépôt, avec les dépendances locales et le modèle déjà configurés, utiliser PowerShell 7.4 ou ultérieur.

```powershell
./tools/build.ps1 -Studio -Optical -GpuTests -ReShade -Vulkan
$app = (Resolve-Path ./build/Release-ON/Release/DLSS5IT.exe).Path
& ./build/Release-ON/Release/scale-model-tests.exe ./local/model/nvngx_dlssnr.dll
./tools/sources.ps1 -Source gpu -Argument '--rate-test' -App $app -Timeout 65
# Vérification séparée avec fenêtre de démonstration visible au premier plan
./tools/sources.ps1 -Source gpu -Argument '--gpu-source-test' -App $app -Timeout 65
```

Le [test de cadence](../tests/rate_smoke.hpp) utilise uniquement la fenêtre de démonstration identifiée par son PID et son HWND. Il exécute le moteur avec une sortie DXGI cachée. Il ne valide ni le premier plan ni le balayage physique. Le journal de chaque essai est copié dans `runs/sources-*/1-gpu/ui-test.log`. Les [tests du shader](../tests/synthesis_tests.cpp) lisent les pixels d’une mire GPU en mouvement et vérifient les quinze fractions des cinq multiplicateurs, la protection des zones et la correction des pixels nouvellement visibles.

### Coût du changement de taille

Sur RTX 4090, pilote 621.01, Windows 11, le [test du modèle](../tests/scale_model_tests.cpp) compare les sorties FP16 de la même scène synthétique à une passe. Chaque ligne représente un changement de taille mesuré côté CPU, hors inférence. La colonne de droite compare les octets du résultat. Les temps d’initialisation peuvent varier entre les exécutions.

| Taille de calcul | Recréation du modèle | Capacité 1 920 × 1 080 conservée | Résultat FP16 |
|---|---:|---:|---|
| 1 680 × 945 | 265,23 ms | 9,93 ms | Identique |
| 1 440 × 810 | 180,43 ms | 8,84 ms | Identique |
| 1 200 × 675 | 163,11 ms | 6,96 ms | Identique |
| 960 × 540 | 163,03 ms | 4,73 ms | Identique |

<a id="banc-anime"></a>

### Banc animé à 1 920 × 1 080

Essai du 27 décembre 2026 sur la source Orbit en partage GPU, RTX 4090, écran 60 Hz. Journal local `runs/sources-20261227-230014-156-67156/1-gpu/ui-test.log`. Chaque ligne utilise une seule passe. La source publie volontairement une image toutes les deux à six périodes de l’écran pour les tests à multiplicateur fixe. Les intervalles sont courts et les lignes correspondent à des moments différents de l’animation.

| Mode | Captures | Calculs NR | Intermédiaires | Source / envoi (i/s) | GPU moyen par capture | Âge médian / p95 (ms) |
|---|---:|---:|---:|---:|---:|---:|
| Manuel | 100 | 100 | 0 | 58,19 / 58,19 | 4,54 ms | 21,31 / 23,13 |
| Demi-cadence | 100 | 50 | 0 | 59,83 / 59,83 | 2,23 ms | 19,05 / 23,31 |
| 2× | 36 | 36 | 36 | 30,06 / 60,11 | 4,62 ms | 39,15 / 40,97 |
| 3× | 16 | 16 | 32 | 19,99 / 59,96 | 4,50 ms | 56,12 / 58,40 |
| 4× | 16 | 16 | 48 | 14,99 / 59,95 | 4,49 ms | 72,56 / 73,61 |
| 5× | 16 | 16 | 64 | 12,01 / 60,05 | 4,56 ms | 89,15 / 91,10 |
| 6× | 16 | 16 | 80 | 10,00 / 60,00 | 4,49 ms | 105,48 / 107,24 |
| Auto | 70 | 70 | 66 | 29,78 / 58,26 | 4,52 ms | 39,28 / 40,96 |

L’âge va de l’horodatage de publication GPU à l’instant précédant le `Present` de la composition source. Il inclut l’attente liée à l’interpolation. Cette mesure exclut le temps de rendu du jeu avant publication, le délai de l’écran et les entrées utilisateur. Les compteurs d’envoi ne mesurent pas la fréquence de balayage. En demi-cadence, la moyenne GPU diminue de 51 % sur cet essai, tandis que le p95 de l’âge reste au-dessus de 20 ms. Avec la capture Windows, les horodatages du compositeur peuvent être en avance sur l’horloge du lecteur. Cette voie exige un marqueur indépendant pour mesurer le délai.

**Contrôles supplémentaires**

- Avec quatre passes et la cible 120, l’échelle descend de 1 920 à 960 pixels de largeur. La sortie reste à 1 920 × 1 080. Le débit moyen de capture est de 53,89 i/s sur cette source limitée à 60 Hz, avec 22 images écartées.
- Avec la génération réglée sur 6× et une source déjà à 59,74 i/s, aucun intermédiaire n’est envoyé dans la fenêtre de mesure de 16 captures. La première implémentation laissait les présentations en attente diminuer le débit de capture. Le planificateur tient maintenant compte de la fréquence et des pertes d’entrées.
- Avec demi-cadence, échelle auto plafonnée à 87,5 %, stabilisation, HUD et 3×, 36 captures demandent 18 calculs neuronaux et produisent 72 intermédiaires. Le gel, la comparaison, la désactivation de l’effet puis la reprise sont contrôlés séparément.
- Avec la capture Windows de la fenêtre de test et Optical Flow, 16 captures demandent huit calculs. Le recadrage flottant et le flux complet sont simulés par les paramètres de sortie du moteur. Sur chacun de ces deux chemins à deux passes, 16 captures donnent 16 calculs et 16 intermédiaires.
- L’[essai de suivi visible](../tests/gpu_source_test.hpp) vérifie séparément le passage entre capture Windows et partage GPU, le redimensionnement de la source à 800 × 450, le gel, la comparaison et la reprise. En fin d’essai, la fenêtre reste suivie avec les trois réglages activés et 13 images intermédiaires envoyées en mode 2×. Journal local `runs/sources-20261227-230203-962-59156/1-gpu/ui-test.log`.

**Essais restant à mener.** Mesurer le défilement, les contours en mouvement et la stabilité du HUD dans un jeu hors ligne, sur écran rapide puis sur le bureau distant. Refaire le test plein écran visible en 4K. Conserver un essai à cadence de source identique pour quantifier le seul surcoût de chaque multiplicateur.
