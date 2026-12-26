# Après la V1 · NVIDIA Optical Flow sur RTX 4090

[Feuille de route](../ROADMAP.md) · [Estimation de la V1](MOUVEMENT.md) · [Performances en direct](PERFORMANCES.md)

**Le guidage matériel améliore surtout le défilement rapide.** Quand l’image avance de 13 pixels vers la droite et de 3 vers le haut, la variation entre sorties successives de DLSS-NR, après alignement, diminue de 56,7 % par rapport à la V1. Pour un panoramique de 4 pixels vers la droite et 1 vers le bas, elle augmente de 14,7 %. Sur le texte mobile, elle diminue de 18 %. Une seconde expérience avec stabilisation des déplacements entiers améliore ces trois cas sur les mires synthétiques. La V1 conserve son estimateur de mouvement sur Direct3D 12.

## Conditions du 26 décembre 2026

Le [banc hors écran](../tests/motion_tests.cpp) reprend les images synthétiques, l’alignement indépendant et les contrôles de [J5](MOUVEMENT.md). Il ajoute une translation au-delà du rayon de 7 pixels du shader. Chaque plan contient dix images de 512 × 384 px, une évaluation par capture. L’historique de DLSS-NR est actif sur les chemins comparés, avec réinitialisation à la première image et à la coupe. Le modèle local 310.8.0.0, les réglages et la détection de coupe restent les mêmes. Les neuf évaluations supplémentaires de feedback par exécution sont contrôlées séparément.

L’[adaptateur expérimental](../tests/nvof.cpp) relie le moteur matériel Optical Flow à DLSS-NR en passant par CUDA 13.2. Il compare le LUID de la carte CUDA à celui du périphérique D3D12. Il charge `nvofapi64.dll` depuis System32 et utilise les [en-têtes officiels NVIDIA](https://github.com/NVIDIA/NVIDIAOpticalFlowSDK/tree/edb50da3cf849840d680249aa6dbef248ebce2ca) de l’API 2.0. Le pilote 621.01 annonce la version maximale 0x50. Le [guide de programmation NVIDIA](https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvofa-programming-guide/index.html) décrit les tampons, la sélection de grille et les indications temporelles.

La grille est de 1 × 1 px en qualité `SLOW`. Les paires sont indépendantes, sans réutiliser les vecteurs Optical Flow précédents. L’image courante est l’entrée et la précédente la référence. Chaque composante signée est divisée par 32 puis convertie en FP16. Le banc annule les vecteurs qui pointent hors de l’image, puis transfère le champ RG16F à `DLSSNR.MVec` sans changement de signe ni d’échelle. À la coupe, il n’envoie aucun vecteur.

Sur le premier couple de chaque translation, le contrôle dédié vérifie l’erreur de distance entre le vecteur reçu par D3D12 et le déplacement attendu. La marge de 32 px exclut les bords. Sur 143 360 pixels par cas, l’erreur médiane vaut 0 px sans mouvement et 0,031 px sur les trois déplacements. Le p95 vaut 0,070 px à l’arrêt, 0,125 px à (+4, +1) et (−4, +1), puis 0,140 px à (+13, −3).

## Résultats sur le modèle local

Comparaison de `flow-20261226-151753-1` et `flow-20261226-151802-2`. 250 évaluations consignées par série. 45/45 PNG identiques octet pour octet.

Autres chemins · 0/210 lignes avec écart de sortie hors temps.

Optical Flow · 0/40 lignes avec écart de sortie hors temps.

À la coupe, la sortie Optical Flow après réinitialisation retrouve le témoin sans historique dans les deux séries. L’écart absolu moyen en RGB flottant du témoin sans réinitialisation vaut 0,0067221 puis 0,0067221.

Moyenne des neuf transitions alignées de la première série, en niveaux RGB sur 255. Un pourcentage négatif indique une variation plus faible avec Optical Flow.

| Zone | Vecteurs nuls | Estimation V1 | Optical Flow | Face aux nuls | Face à V1 |
|---|---:|---:|---:|---:|---:|
| Panoramique | 2,078 | 0,787 | 0,902 | -56,6 % | 14,7 % |
| Décor | 2,286 | 0,755 | 0,807 | -64,7 % | 6,9 % |
| Bandeau | 1,359 | 0,949 | 0,779 | -42,7 % | -18,0 % |
| Déplacement rapide | 2,718 | 2,415 | 1,045 | -61,6 % | -56,7 % |

Pixels du bandeau avec R > 220 à la trame 9, x de 170 à 430 et y de 12 à 49 inclus.

| Série | Original | Vecteurs nuls | Estimation V1 | Optical Flow |
|---|---:|---:|---:|---:|
| flow-20261226-151753-1 | 3276 | 3276 | 3261 | 3274 |
| flow-20261226-151802-2 | 3276 | 3276 | 3261 | 3274 |

Les deux dernières images du défilement rapide comparées à taille native montrent toujours les montants des fenêtres, les pignons et les reflets. La jointure dans le ciel vient du décalage cyclique de la mire. La dernière image du texte reste lisible sur les deux chemins. Le décompte des pixels clairs repère des altérations locales du bas des lettres. Il ne suffit pas à mesurer leur lisibilité. Une baisse de la variation peut également provenir de détails lissés.

**Coût du prototype.** Les moyennes par plan des deux exécutions vont de 3,36 à 3,84 ms par paire, avec copies depuis la RAM, attente CUDA, relecture CPU, conversion et envoi à D3D12. Les lignes `NVOF offline` des journaux `local/cache/flow-*.log` donnent ces temps muraux. Sur ce chemin, `motion_ms` du CSV chronomètre la détection de coupe de la V1, sans le travail Optical Flow. Le prototype évalue la qualité. Avant tout essai en direct, il faudra supprimer le trajet par la RAM et reprendre le protocole de débit et de latence.

## Stabilisation sur une grille de pixels

Sur des zones immobiles, les vecteurs bruts ont parfois un résidu inférieur au pixel. Le chemin `locked` arrondit les deux composantes uniquement si elles sont chacune à 0,25 px ou moins d’un entier et si le déplacement arrondi remet exactement en correspondance les neuf pixels RGBA du carré de 3 × 3. Le calcul conserve le vecteur fractionnaire dans les autres cas. Il utilise seulement les deux images et le champ estimé.

Les séries `grid-20261226-152034-1` et `grid-20261226-152044-2` ajoutent ce chemin aux témoins précédents. Les 290 lignes de résultats par série concordent hors temps. Les 51 PNG sont identiques entre les deux séries et les 45 témoins de la première expérience ont été reproduits. Les dix tests CTest ont réussi. Les valeurs sont des moyennes après alignement en niveaux RGB sur 255. Pour les deux plans fixes, les huit paires qui ne franchissent pas la coupe sont réunies.

| Zone | Estimation V1 | Optical Flow | Stabilisation | Variation face à la V1 |
|---|---:|---:|---:|---:|
| Panoramique | 0,787 | 0,902 | 0,741 | −5,8 % |
| Décor | 0,755 | 0,807 | 0,701 | −7,2 % |
| Bandeau | 0,949 | 0,779 | 0,673 | −29,1 % |
| Déplacement rapide | 2,415 | 1,045 | 0,909 | −62,4 % |
| Plans fixes hors coupe | 0,529 | 0,608 | 0,522 | −1,3 % |

La variation temporelle baisse sur les cinq zones. Les lettres restent lisibles sur la dernière image. Leur zone compte toutefois 3 272 pixels clairs, deux de moins qu’avec le champ brut et quatre de moins que dans l’original. Toutes les translations programmées sont entières. Ces résultats ne montrent pas l’effet sur une caméra à déplacement fractionnaire, un personnage qui traverse le cadre, du texte anticrénelé ou une vidéo compressée. La méthode peut s’activer rarement en présence de bruit.

## Reproduire les deux comparaisons

Le banc est facultatif. Il demande le [banc NGX local](BANC.md#compiler-et-tester), CMake, le pilote NVIDIA et le kit CUDA. La V1 et ses tests ordinaires se compilent sans CUDA. Le [script de préparation](../tools/get-nvof.ps1) vérifie les empreintes des deux en-têtes dans `local/nvof-2`. Les fichiers téléchargés restent hors Git.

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
