# J5 · Mouvement, stabilité temporelle et coupes

[Feuille de route](../ROADMAP.md#j5) · [Guidage du modèle](TECHNIQUE.md#modele) · [Guide du direct](STUDIO.md)

**Sur le panoramique synthétique, les vecteurs estimés diminuent de 62 % la variation temporelle mesurée après compensation du déplacement.** Sur le texte défilant, la baisse est de 30 %. Quelques pixels des lettres changent encore de luminosité. Pour une première comparaison, choisir une seule passe avec historique temporel, puis alterner entre vecteurs nuls et mouvement estimé.

Ces résultats concernent des séquences déterministes de dix images et le véritable DLSS-NR exécuté hors écran. Les déplacements de la scène et du texte sont connus. Les essais en jeu et le débit du direct nécessitent des mesures distinctes.

L’estimation décrite ici sert à l’historique du modèle, à la stabilisation, à la demi-cadence, à DLSS SR et à DLSS-G. AMD FSR 3.1 dispose de sa propre [recherche longue portée](FSR-FG.md#mouvement-rapide) depuis la 1.8.

<a id="recherche-large"></a>

## GPU local en développement · Recherche élargie

Dans les compilations de test `-LocalFG`, quand **Direct → Génération d’images → GPU local** utilise les vecteurs par blocs, la recherche couvre désormais **±15 pixels internes par axe** entre deux captures successives. À 50 % sur une sortie 1080p, cela représente jusqu’à 30 pixels de sortie par axe. Avec **NVIDIA Optical Flow**, le [moteur matériel](OPTICAL-FLOW.md) fournit le champ à la place de cette recherche.

Le [shader](../src/motion.cpp) conserve les 64 mesures de luminance de la recherche habituelle sur ±7 pixels. Pour les déplacements plus grands, il examine 16 échantillons par candidat, puis vérifie la meilleure proposition sur l’ensemble des 256 pixels du bloc. Il ne retient cette proposition que si son coût est inférieur à 0,065 et qu’elle améliore de plus de 10 % le coût de la meilleure correspondance proche. Les contrôles de confiance et de bord continuent de s’appliquer. La comparaison élargie ajoute du travail GPU dans la même soumission.

Le [test de mouvement](../tests/motion_tests.cpp) compare les deux recherches sur une mire texturée de 322 × 194, puis sur sa grille interne de 161 × 97. Il compte les vecteurs exacts en retirant 32 pixels internes sur chaque bord pour exclure les raccords du défilement cyclique. Les décalages testés en pixels internes sont (0, 0), (+3, −1), (−7, +7), (+12, 0), (−15, +13) et (+14, −15). Le test vérifie aussi la conservation de la capture précédente lors d’un changement de recherche, la remise à zéro sur une coupe et le retour à ±7 lors d’une analyse groupée.

Sur les trois petits décalages, les deux recherches donnent le vecteur exact sur toute la zone intérieure. Pour chacun des trois décalages rapides, la recherche élargie retrouve **33 540 vecteurs exacts sur 33 540** à pleine échelle et **3 201 sur 3 201** à demi-échelle. La recherche standard en retrouve zéro, les déplacements imposés dépassant sa portée. Ces résultats sur texture synthétique sont consignés dans `build/Validation/Fsr31/wide-motion.log`.

La [mire de traversée à 60 pixels](CADENCE.md#trajectoires) vérifie séparément l’interpolation à partir de vecteurs déjà connus. Sur une grille à demi-échelle, un déplacement horizontal de 60 pixels demande un vecteur de 30 pixels internes, hors de portée de la recherche élargie. La [reprojection en rendu découplé](CADENCE.md#rendu-decouple) garde sa propre comparaison entre la capture courante et celle qui a servi au dernier calcul neuronal.

## Mesures du 26 décembre 2026

RTX 4090, pilote 621.01, Windows x64, build Release. Le test utilise la [DLL locale 310.8.0.0](TECHNIQUE.md#inventaire) identifiée par l’empreinte `8270b350…cc206`, avec état de signature `HashMismatch`. Entrée BGRA8 SDR, travail en RGBA16F à 512 × 384, profondeur 0,5, forces et masque à 1, style 0, une évaluation par capture. L’historique est conservé sauf pour le témoin sans historique, la première image et les coupes détectées.

Le tableau donne l’écart absolu moyen entre deux sorties successives en **niveaux RGB sur 255**. L’analyse aligne les images à partir du mouvement réel programmé dans la mire, indépendamment du champ transmis au modèle. Chaque moyenne porte sur les neuf paires consécutives du plan. Une valeur basse indique moins de variation temporelle dans la zone suivie. Un flou pourrait aussi faire baisser cet indicateur, d’où le contrôle visuel des PNG.

| Guidage | Panoramique | Décor derrière le bandeau | Bandeau de texte |
|---|---:|---:|---:|
| Sans historique | 2,283 | 2,637 | 1,580 |
| Vecteurs nuls | 2,078 | 2,286 | 1,359 |
| **Mouvement estimé** | **0,787** | **0,755** | **0,949** |
| Signe inversé | 2,100 | 2,397 | 1,382 |
| Amplitude doublée | 2,012 | 2,266 | 1,395 |

- **Panoramique** · Canal se décale de 4 px vers la droite et de 1 px vers le bas à chaque capture. Mesure sur les colonnes 16–495 et les lignes 16–367. Sur la dernière image, les fenêtres des maisons restent distinctes et les reflets de l’eau perdent du contraste avec et sans guidage. La fine bande d’eau au bord supérieur provient du défilement cyclique de la source.
- **Bandeau** · La scène se déplace de 4 px vers la gauche et de 1 px vers le bas. Le texte en haut défile de 5 px vers la droite. Même intervalle horizontal, lignes 80–367 pour le décor et 8–55 pour le bandeau. Les lettres restent lisibles. Un léger défaut apparaît au pied des lettres sur `hud-estimated-9.png`. Dans le rectangle x = 170–430, y = 12–49, le nombre de pixels dont la composante rouge dépasse 220 passe de 3 276 dans l’entrée et le témoin à vecteurs nuls à 3 261 avec estimation. Il s’agit d’un repère de luminosité sur les lettres blanches.
- **Coupe franche** · Cinq images fixes du Canal puis cinq de la mire colorée. Le score vaut 0,3659 au changement contre au plus 0,0705 sur les deux défilements. La première sortie après réinitialisation est identique bit à bit en FP16 à une évaluation sans historique. En neutralisant délibérément la réinitialisation, l’écart absolu moyen RGB à cette référence vaut 0,0067221 sur l’échelle flottante 0–1. La différence se voit surtout sur les aplats. Aucun contour de maison identifiable sur la mire à taille native.

Les deux exécutions locales `runs/motion-20261226-122051/` et `runs/motion-20261226-122158/` ont produit **33 PNG identiques sur 33**. La seconde inclut les contrôles de régression sur les écarts temporels. Chaque dossier contient `motion.log`, `metrics.csv` et les images de contrôle. Les temps GPU des 27 transitions de la seconde exécution, hors première image de chaque séquence, donnent les ordres de grandeur suivants.

| Analyse seule à 512 × 384 | Médiane | p95 |
|---|---:|---:|
| Détection de coupe, vecteurs nuls | 0,0246 ms | 0,0266 ms |
| Détection et estimation | 0,0338 ms | 0,0338 ms |

Ces mesures courtes incluent la copie GPU de la source précédente et le transfert du score. Elles excluent la compilation des shaders, l’attente côté CPU, le modèle, la capture Windows et la présentation. Le p95 est le 26ᵉ échantillon de la liste de 27 valeurs triées.

## Contrat et limites

Le [shader HLSL](../src/motion.cpp) compare deux captures brutes. En recherche standard, il échantillonne les images aux centres des pixels de calcul et cherche, par bloc de 16 × 16, un déplacement entier de −7 à +7 sur chaque axe. Le coût repose sur 64 échantillons de luminance décalés en quinconce, avec une légère pénalité de distance. Le shader conserve un vecteur nul si le coût dépasse 0,08 ou si le gain face à l’hypothèse immobile ne dépasse pas 20 %. Les pixels qui sortiraient de la capture précédente reçoivent aussi zéro.

Le champ RG16F donne le décalage **du pixel courant vers son emplacement précédent**, en pixels de calcul. Le [moteur](../src/nr.cpp) le fournit dans `DLSSNR.MVec` avec `MVecScaleX` et `MVecScaleY` à 1. L’essai GPU a vérifié la direction et l’unité sur des translations (0, 0), (+1, −2), (+7, −7) et (−10, +6) à demi-échelle pour ce dernier cas, avec bandeau immobile. À demi-échelle, le dernier mouvement produit (+5, −3). Les zones intérieures testées concordent au pixel près. Le champ est ignoré lors des remises à zéro. Les passes suivantes d’une même capture restent à mouvement nul.

La détection de coupe compare 256 zones avec 16 lectures bilinéaires par zone. Elle moyenne les différences RGB signées dans chaque zone, retient la plus grande différence absolue entre canaux, puis moyenne sur les zones. Un score d’au moins 0,16 déclenche la remise à zéro avant l’évaluation. Le CPU reçoit les indicateurs calculés, dont le score et l’activité de la scène. Les vecteurs restent sur le GPU. Un flash peut déclencher une fausse coupe et deux plans aux couleurs proches peuvent se confondre. Les mouvements au-delà du rayon de recherche, les occultations, les répétitions de motifs et les mouvements différents dans un même bloc restent difficiles. La profondeur était constante dans les mesures du 26 décembre. L’estimation du mouvement ne dépend d’aucune donnée interne au jeu.

Le [test](../tests/motion_tests.cpp) vérifie également la réinjection depuis deux captures BGRA8 différentes à résolution de calcul divisée par deux. Pour β = 0, 0,5 et 1, le résultat FP16 correspond bit à bit à celui obtenu en préparant explicitement le mélange à l’entrée du modèle.

## Reproduire les essais

Après une [compilation avec les tests activés](STUDIO.md), lancer les deux commandes depuis la racine du dépôt. La première vérifie le champ de mouvement et les coupes sur le GPU. La seconde charge aussi la DLL locale pour les 160 évaluations des trois séquences et les neuf évaluations de contrôle du feedback. Choisir à chaque lancement un dossier de sortie neuf.

```powershell
$test = '.\build\Release-ON\Release\motion-tests.exe'
& $test
& $test .\local\model\nvngx_dlssnr.dll ".\runs\motion-$(Get-Date -Format yyyyMMdd-HHmmss)"
```

Dans `metrics.csv`, les indices d’image vont de 0 à 9. Les valeurs d’alignement à l’indice 0 et à la coupe sont des zéros de remplissage à exclure des moyennes. `mae_clean` et `mae_zero` sont mesurés avant quantification sur les sorties flottantes. Les colonnes `aligned_rgb` et `hud_rgb` correspondent aux mesures en niveaux 8 bits du premier tableau.
