# NVIDIA Optical Flow sur RTX 4090

[Feuille de route](../ROADMAP.md) · [Estimation logicielle](MOUVEMENT.md) · [Performances en direct](PERFORMANCES.md)

**Pour le direct, commencer avec le profil équilibré.** Le calcul du mouvement en 1080p a pris 1,475 ms en médiane avec ce profil, contre 11,581 ms avec le profil détaillé. Ces durées isolent l’estimation du mouvement sur des textures déjà présentes sur la carte. Pour le délai entre la source et la lentille, consulter les [mesures entre présentations](LATENCE.md).

## Utilisation dans les trois modes

La zone libre, le suivi de fenêtre et le plein écran passent par le [même moteur](../src/studio.cpp). Les images d’entrée sont deux captures brutes consécutives, avant tout traitement. La première image initialise la référence. Une coupe, un changement de dimensions ou de profil et une remise à zéro écartent l’ancien mouvement. La carte ne reçoit aucune donnée interne du jeu. Depuis la 1.8, AMD FSR 3.1 utilise sa propre [recherche de mouvement](FSR-FG.md#mouvement-rapide), même quand Optical Flow est actif.

| Réglage | Effet attendu | Limite |
|---|---|---|
| Optical Flow seul | Le moteur NVIDIA estime le déplacement de chaque point de l’image courante vers l’image précédente. La première passe DLSS-NR reçoit ce champ et utilise son historique. | Les occultations, le flou et les motifs répétitifs peuvent induire des erreurs. |
| Profil équilibré | `MEDIUM`, un vecteur par bloc de 4 × 4 pixels, reproduit sur les pixels du bloc. | Deux objets distincts qui traversent la même cellule peuvent hériter du même mouvement. |
| Profil détaillé | `SLOW`, un vecteur par pixel. Essayer sur un détail mobile ou une petite zone. | Le coût est élevé, surtout en 4K. Sur les translations rigides du banc, le profil équilibré est plus précis. |
| Stabilisation seule | L’[estimateur logiciel](MOUVEMENT.md) fournit le mouvement au [stabilisateur de sortie](../src/stabilizer.cpp). | Son rayon de recherche est limité à sept pixels de calcul sur chaque axe. |
| Optical Flow et stabilisation | À force positive, correction des déplacements entiers confirmés sur 3 × 3 pixels, puis stabilisation du résultat final avec le champ obtenu. | Les correspondances exactes sont rares en présence de bruit. Une zone unie peut donner plusieurs correspondances. |

Les autres passes d’une même capture reçoivent un mouvement nul. En multipasse hors boucle, l’historique des premières passes est isolé de la réinjection. Le masque de protection du HUD s’applique à la présentation. Il ne modifie pas les deux captures comparées.

## Chemin GPU du direct

L’[interface avec le pilote](../src/optical_driver.hpp) résout à la demande les symboles de `nvcuda.dll` et `nvofapi64.dll` depuis le répertoire système de Windows. Elle vérifie le LUID de l’adaptateur D3D12, la version de l’API du pilote et les dimensions acceptées. Deux files CUDA gèrent les entrées et les sorties. Le contexte primaire est retenu le temps de la session et le contexte courant du fil est restauré après chaque appel. Une erreur de chargement, d’initialisation ou de calcul remonte au panneau.

1. Le [shader de préparation](../src/optical_shader.hpp) lit une texture BGRA8 ou RGBA8 à la résolution de calcul du modèle. En cas de redimensionnement, l’échantillonnage bilinéaire vise les centres des pixels. Il recopie la dernière ligne et la dernière colonne pour respecter les dimensions minimales du pilote et l’alignement de la grille. La sortie conserve les dimensions demandées.
2. Le [moteur](../src/optical.cpp) alterne deux tampons d’entrée et conserve le précédent sur la carte. La détection de coupe compare 256 zones avec 16 lectures par zone au seuil de 0,16, sur les entrées redimensionnées. Seul le score de quatre octets revient au CPU pour cette décision.
3. Les trois tampons D3D12 partagés, deux pour les images et un pour les vecteurs, sont importés dans CUDA. L’API NVIDIA possède ses propres allocations. Une copie de carte à carte transfère la nouvelle image, puis une seconde récupère le champ. Les images et les vecteurs restent en mémoire vidéo. La préparation D3D12 doit être terminée avant la lecture CUDA. La conversion finale attend la fin de la file de sortie CUDA. Voir les [règles d’interopérabilité CUDA et Direct3D 12](https://docs.nvidia.com/cuda/cuda-programming-guide/04-special-topics/graphics-interop.html) et le [guide NVIDIA Optical Flow](https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvofa-programming-guide/index.html).
4. Les deux composantes signées S10.5 sont divisées par 32 puis converties en RG16F. L’unité reste le pixel du modèle, même avec une cellule de 4 × 4. Les vecteurs qui pointent hors de l’image sont annulés. Le moteur désactive les indications temporelles internes à Optical Flow afin que chaque paire reste indépendante. L’historique de DLSS-NR est géré séparément.

## Mesures du chemin GPU le 26 décembre 2026

RTX 4090, pilote 621.01, Windows x64, compilation Release. Le [test de déplacement](../tests/optical_tests.cpp) alterne deux textures BGRA8 de la scène Canal décalées de quatre pixels horizontalement et d’un verticalement. La correction des correspondances exactes est active. Après l’initialisation puis cinq paires de chauffe, chaque ligne couvre 60 paires. Le temps mural inclut les soumissions D3D12, les copies sur la carte, le moteur Optical Flow, les attentes et la conversion. Il exclut WGC, DLSS-NR, la stabilisation de sortie et la présentation. La mémoire vidéo est celle du processus de test au dernier relevé. Journal local `local/cache/optical-live.log`.

| Profil | Taille interne | Initialisation (ms) | Médiane (ms) | p95 (ms) | VRAM (Mio) |
|---|---:|---:|---:|---:|---:|
| Équilibré | 1280 × 720 | 146,495 | 0,992 | 1,282 | 396,9 |
| Équilibré | 1920 × 1080 | 35,457 | 1,475 | 2,238 | 446,0 |
| Équilibré | 3840 × 2160 | 49,652 | 4,135 | 5,187 | 712,4 |
| Détaillé | 1280 × 720 | 158,781 | 5,550 | 6,575 | 444,2 |
| Détaillé | 1920 × 1080 | 43,400 | 11,581 | 12,841 | 546,4 |
| Détaillé | 3840 × 2160 | 61,507 | 42,921 | 44,212 | 1122,0 |

Les deux lignes 720p comprennent une réouverture complète. Les autres initialisations changent de résolution en conservant le pilote et les shaders chargés. Le temps D3D12 seul n’inclut pas le calcul du moteur NVIDIA. En 1080p équilibré, le chronométrage D3D12 donne 0,039 ms pour 1,475 ms de temps mural. L’application utilise le temps mural pour l’analyse Optical Flow.

La sélection des profils repose sur un essai préalable des neuf couples de grilles 1, 2 et 4 avec les niveaux `SLOW`, `MEDIUM` et `FAST` dans `local/cache/optical-profiles.log`. Sur la grille de 4, passer de `MEDIUM` à `FAST` réduit la médiane 1080p de 1,640 à 1,412 ms, mais l’erreur p95 des vecteurs bruts sur le déplacement (+13, −3) passe de 0,062 à 0,190 px. La grille de 1 en `SLOW` reprend la configuration des expériences hors écran ci-dessous.

### Contrôles de précision et de reprise

L’erreur mesure la distance entre le vecteur reçu par D3D12 et le déplacement attendu du pixel. Les tests à 512 × 384 excluent une marge de 24 px sur les quatre côtés, soit 155 904 pixels mesurés. Pour le déplacement de 3,5 px, l’entrée est la moyenne de deux images décalées de trois et quatre pixels.

| Déplacement | Profil | Vecteurs exacts avant et après correction | Erreur p95 avant et après (px) |
|---|---|---:|---:|
| (+13, −3) | Équilibré | 104 512 → 155 904 | 0,062 → 0,000 |
| (+13, −3) | Détaillé | 71 956 → 149 480 | 0,188 → 0,000 |
| (+3,5, −1) | Équilibré | 5 264 → 5 264 | 0,219 → 0,219 |
| (+3,5, −1) | Détaillé | 1 788 → 1 788 | 0,406 → 0,500 |

La correction aide sur la translation entière. Sur la translation fractionnaire en profil détaillé, le p95 se dégrade légèrement, avec une médiane inchangée à 0,156 px. Réduire la tolérance à 0,125 px ou élargir le contrôle de voisinage n’a pas supprimé ce défaut. Les essais figurent dans `optical-tight.log`, `optical-variant.log`, `optical-votes.log` et `optical-votes2.log` sous `local/cache/`.

Dans les deux profils, la coupe a donné un score de 0,36592 et aucun vecteur. La répétition du plan suivant a donné un score nul. Les tests couvrent aussi le changement de grille, la demi-échelle, les textures de 513 × 333 et le calcul en 64 × 64. Sur douze ouvertures et fermetures à 513 × 333 avec alternance de profil, chaque retour au repos a donné 513 handles et 17,00 Mio de mémoire vidéo dans `local/cache/optical-cycles.log`.

### Compilation et vérification

Le [script de préparation](../tools/get-nvof.ps1) vérifie les empreintes des deux en-têtes dans `local/nvof-2`. CMake doit trouver le kit CUDA à la compilation. Les bibliothèques nécessaires à l’exécution du direct sont celles du pilote. Pour inclure le moteur dans le studio, ajouter `-DLENS_OPTICAL=ON` à la [configuration de l’application](STUDIO.md). Pour tester le mouvement seul sans charger NGX, utiliser les commandes suivantes.

```powershell
.\tools\get-nvof.ps1
cmake -S . -B build/Optical -G "Visual Studio 17 2022" -A x64 -DLENS_NGX=OFF -DLENS_OPTICAL=ON -DBUILD_TESTING=ON
cmake --build build/Optical --config Release --target optical-tests --parallel 1
ctest --test-dir build/Optical -C Release -R gpu-optical --output-on-failure
.\build\Optical\Release\optical-tests.exe --bench
.\build\Optical\Release\optical-tests.exe --cycles
```

Le test `gpu-optical` a réussi en Release et en Debug. L’option facultative `--debug` demande en plus la couche de diagnostic D3D12 de Windows. Le poste ne la fournit pas, avec le code `0x887A002D` au démarrage de cet essai.

## Expériences initiales hors écran

Ces essais antérieurs utilisent le vrai modèle et le profil `SLOW` avec une grille de 1 × 1. Ils mesurent la variation de l’image traitée. Les chronométrages et erreurs de vecteurs du direct figurent séparément ci-dessus.

**Le guidage matériel améliore surtout le défilement rapide.** Quand l’image avance de 13 pixels vers la droite et de 3 vers le haut, la variation entre sorties successives de DLSS-NR, après alignement, diminue de 56,7 % par rapport à l’estimation logicielle. Pour un panoramique de 4 pixels vers la droite et 1 vers le bas, elle augmente de 14,7 %. Sur le texte mobile, elle diminue de 18 %. Une seconde expérience avec stabilisation des déplacements entiers améliore ces trois cas sur les mires synthétiques.

### Conditions du 26 décembre 2026

Le [banc hors écran](../tests/motion_tests.cpp) reprend les images synthétiques, l’alignement indépendant et les contrôles de [J5](MOUVEMENT.md). Il ajoute une translation au-delà du rayon de 7 pixels du shader. Chaque plan contient dix images de 512 × 384 px, une évaluation par capture. L’historique de DLSS-NR est actif sur les chemins comparés, avec réinitialisation à la première image et à la coupe. Le modèle local 310.8.0.0, les réglages et la détection de coupe restent les mêmes. Les neuf évaluations supplémentaires de feedback par exécution sont contrôlées séparément.

L’[adaptateur expérimental](../tests/nvof.cpp) relie le moteur matériel Optical Flow à DLSS-NR en passant par CUDA 13.2. Il compare le LUID de la carte CUDA à celui du périphérique D3D12. Il charge `nvofapi64.dll` depuis System32 et utilise les [en-têtes officiels NVIDIA](https://github.com/NVIDIA/NVIDIAOpticalFlowSDK/tree/edb50da3cf849840d680249aa6dbef248ebce2ca) de l’API 2.0. Le pilote 621.01 annonce la version maximale 0x50. Le [guide de programmation NVIDIA](https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvofa-programming-guide/index.html) décrit les tampons, la sélection de grille et les indications temporelles.

La grille est de 1 × 1 px en qualité `SLOW`. Les paires sont indépendantes, sans réutiliser les vecteurs Optical Flow précédents. L’image courante est l’entrée et la précédente la référence. Chaque composante signée est divisée par 32 puis convertie en FP16. Le banc annule les vecteurs qui pointent hors de l’image, puis transfère le champ RG16F à `DLSSNR.MVec` sans changement de signe ni d’échelle. À la coupe, il n’envoie aucun vecteur.

Sur le premier couple de chaque translation, le contrôle dédié vérifie l’erreur de distance entre le vecteur reçu par D3D12 et le déplacement attendu. La marge de 32 px exclut les bords. Sur 143 360 pixels par cas, l’erreur médiane vaut 0 px sans mouvement et 0,031 px sur les trois déplacements. Le p95 vaut 0,070 px à l’arrêt, 0,125 px à (+4, +1) et (−4, +1), puis 0,140 px à (+13, −3).

### Résultats sur le modèle local

Comparaison de `flow-20261226-151753-1` et `flow-20261226-151802-2`. 250 évaluations consignées par série. 45/45 PNG identiques octet pour octet.

Autres chemins · 0/210 lignes avec écart de sortie hors temps.

Optical Flow · 0/40 lignes avec écart de sortie hors temps.

À la coupe, la sortie Optical Flow après réinitialisation retrouve le témoin sans historique dans les deux séries. L’écart absolu moyen en RGB flottant du témoin sans réinitialisation vaut 0,0067221 puis 0,0067221.

Moyenne des neuf transitions alignées de la première série, en niveaux RGB sur 255. Un pourcentage négatif indique une variation plus faible avec Optical Flow.

| Zone | Vecteurs nuls | Estimation logicielle | Optical Flow | Face aux nuls | Face au logiciel |
|---|---:|---:|---:|---:|---:|
| Panoramique | 2,078 | 0,787 | 0,902 | -56,6 % | 14,7 % |
| Décor | 2,286 | 0,755 | 0,807 | -64,7 % | 6,9 % |
| Bandeau | 1,359 | 0,949 | 0,779 | -42,7 % | -18,0 % |
| Déplacement rapide | 2,718 | 2,415 | 1,045 | -61,6 % | -56,7 % |

Pixels du bandeau avec R > 220 à la trame 9, x de 170 à 430 et y de 12 à 49 inclus.

| Série | Original | Vecteurs nuls | Estimation logicielle | Optical Flow |
|---|---:|---:|---:|---:|
| flow-20261226-151753-1 | 3276 | 3276 | 3261 | 3274 |
| flow-20261226-151802-2 | 3276 | 3276 | 3261 | 3274 |

Les deux dernières images du défilement rapide comparées à taille native montrent toujours les montants des fenêtres, les pignons et les reflets. La jointure dans le ciel vient du décalage cyclique de la mire. La dernière image du texte reste lisible sur les deux chemins. Le décompte des pixels clairs repère des altérations locales du bas des lettres. Il ne suffit pas à mesurer leur lisibilité. Une baisse de la variation peut également provenir de détails lissés.

**Coût du prototype.** Les moyennes par plan des deux exécutions vont de 3,36 à 3,84 ms par paire, avec copies depuis la RAM, attente CUDA, relecture CPU, conversion et envoi à D3D12. Les lignes `NVOF offline` des journaux `local/cache/flow-*.log` donnent ces temps muraux. Sur ce chemin, `motion_ms` du CSV chronomètre la détection de coupe du moteur, sans le travail Optical Flow.

### Stabilisation sur une grille de pixels

Sur des zones immobiles, les vecteurs bruts ont parfois un résidu inférieur au pixel. Le chemin `locked` arrondit les deux composantes uniquement si elles sont chacune à 0,25 px ou moins d’un entier et si le déplacement arrondi remet exactement en correspondance les neuf pixels RGBA du carré de 3 × 3. Le calcul conserve le vecteur fractionnaire dans les autres cas. Il utilise seulement les deux images et le champ estimé.

Les séries `grid-20261226-152034-1` et `grid-20261226-152044-2` ajoutent ce chemin aux témoins précédents. Les 290 lignes de résultats par série concordent hors temps. Les 51 PNG sont identiques entre les deux séries et les 45 témoins de la première expérience ont été reproduits. Les dix tests CTest ont réussi. Les valeurs sont des moyennes après alignement en niveaux RGB sur 255. Pour les deux plans fixes, les huit paires qui ne franchissent pas la coupe sont réunies.

| Zone | Estimation logicielle | Optical Flow | Stabilisation | Variation face à l’estimation logicielle |
|---|---:|---:|---:|---:|
| Panoramique | 0,787 | 0,902 | 0,741 | −5,8 % |
| Décor | 0,755 | 0,807 | 0,701 | −7,2 % |
| Bandeau | 0,949 | 0,779 | 0,673 | −29,1 % |
| Déplacement rapide | 2,415 | 1,045 | 0,909 | −62,4 % |
| Plans fixes hors coupe | 0,529 | 0,608 | 0,522 | −1,3 % |

La variation temporelle baisse sur les cinq zones. Les lettres restent lisibles sur la dernière image. Leur zone compte toutefois 3 272 pixels clairs, deux de moins qu’avec le champ brut et quatre de moins que dans l’original. Toutes les translations programmées sont entières. Ces résultats ne montrent pas l’effet sur une caméra à déplacement fractionnaire, un personnage qui traverse le cadre, du texte anticrénelé ou une vidéo compressée. La méthode peut s’activer rarement en présence de bruit.

### Reproduire les deux comparaisons

Le banc est facultatif. Il demande le [banc NGX local](BANC.md#compiler-et-tester), CMake, le pilote NVIDIA et le kit CUDA. Avec Optical Flow désactivé, DLSS5IT 1.0 et ses tests ordinaires se compilent sans CUDA. Le [script de préparation](../tools/get-nvof.ps1) vérifie les empreintes des deux en-têtes dans `local/nvof-2`. Les fichiers téléchargés restent hors Git.

```powershell
.\tools\get-nvof.ps1
cmake -S . -B build/Flow -G "Visual Studio 17 2022" -A x64 -DLENS_NGX=ON -DBUILD_TESTING=ON -DLENS_FLOW_TEST=ON
cmake --build build/Flow --config Release --parallel 1
ctest --test-dir build/Flow -C Release --output-on-failure
$prefix = ".\runs\flow-$(Get-Date -Format yyyyMMdd-HHmmss)"
foreach ($index in 1,2) {
    .\build\Flow\Release\nvof-tests.exe .\local\model\nvngx_dlssnr.dll "$prefix-$index"
    if ($LASTEXITCODE) { throw "Échec de la série $index" }
}
python -B tools/report-flow.py "$prefix-1" "$prefix-2"
```

Le [rapport](../tools/report-flow.py) contrôle la présence de chaque relevé et de chaque image attendue, les indicateurs de coupe et de réinitialisation, les témoins et la reproductibilité. Les dossiers de référence sont sous `runs/`. Ces expériences ne modifient aucun réglage de l’application.
