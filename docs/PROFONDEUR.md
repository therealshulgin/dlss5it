# Profondeur relative expérimentale · DLSS5IT 1.4

[Feuille de route](../ROADMAP.md#version-1-4) · [Calcul D3D12](../src/depth.cpp) · [Adaptateur neuronal](../src/nr.cpp) · [Moteur de Direct](../src/studio.cpp)

**Le réglage reste désactivé par défaut.** La référence de la version 1.3 fournit une profondeur constante de 0,5. La 1.4 calcule une carte de profondeur relative à partir de la capture. Elle n’accède à aucune donnée géométrique du jeu et n’utilise aucun poids neuronal supplémentaire. La carte résiste mieux aux changements de résolution interne. Sur les trois séquences avec le modèle privé, faire varier la profondeur seule ne change aucun pixel du rendu, même quand la carte décrit les positions connues de trois plans en mouvement.

## Essayer dans Direct

1. Dans **Direct → Rendu**, choisir une passe et une échelle fixe, activer le rendu neuronal, puis commencer la capture. Désactiver la demi-cadence, la génération d’images et la boucle pour isoler l’effet.
2. Figer l’image avec **Ctrl + Alt + C**, puis enregistrer un premier PNG. Dans **Performances**, activer **Profondeur estimée** (*Estimated depth*). Attendre le nouveau calcul et enregistrer un second PNG.
3. Pour évaluer le coût en mouvement, reprendre la capture et ouvrir **Durées par image**. Comparer les relevés sur le même trajet avec puis sans l’option. Désactiver la profondeur estimée pour revenir au témoin.

## Ce que la carte représente

L’hypothèse est celle d’une scène extérieure vue à l’endroit. À texture comparable, le brouillard atténue le contraste des objets distants. Le bas de l’image est aussi plus susceptible de correspondre au premier plan sur un sol horizontal. Ces indices restent ambigus, surtout sur une interface, un dessin ou une vue plongeante.

Le shader échantillonne la luminance sur 25 positions autour de chaque point de la capture SDR. Il choisit le pixel source le plus proche du centre du pixel de travail et mesure le contraste dans la capture d’origine. Ce choix évite que l’interpolation bilinéaire des couleurs efface les textures fines avant l’estimation. Le rayon dépend de la taille de la source pour que les paliers d’échelle automatique conservent le même voisinage. Une surface unie reste à 0,5. Sur une zone texturée, le contraste local contribue jusqu’à ±0,20 et la hauteur dans l’image jusqu’à ±0,08. La carte R32_FLOAT reste entre 0,22 et 0,78. Les valeurs élevées représentent les zones proches, conformément au réglage `DepthInverted` de l’adaptateur.

Direct estime cette carte sur l’entrée brute avant la première passe de chaque calcul neuronal. Toutes les passes du calcul partagent la même carte, y compris si le retour du modèle modifie la couleur. Les images intermédiaires et les captures réutilisées en demi-cadence ne lancent aucun calcul de profondeur. Le shader fonctionne à la résolution de travail et n’effectue aucune relecture CPU dans Direct. Direct enregistre le calcul au début de la même liste D3D12 que la première passe neuronale. Les transitions ramènent la carte dans son état initial avant la lecture par le modèle. Un horodatage supplémentaire sépare le coût de la profondeur du temps neuronal, sans clôture intermédiaire. Les essais autonomes conservent le calcul séparé pour comparaison.

Le moteur conserve une référence à la carte jusqu’au remplacement, au redimensionnement ou au retour à la profondeur constante. Un changement de mode réinitialise l’historique neuronal. Le blocage préventif de la taille exacte 64 × 64 reste actif. Utiliser l’exécutable et `lens-nvngx.dll` de la même compilation. Les deux points d’entrée de construction et de calcul par lots portent un marqueur d’interface interne V4. Installer ensemble l’exécutable et l’adaptateur évite de mélanger les structures de chronométrage avec celles des compilations précédentes.

Dans les diagnostics de Direct, comparer les captures ayant `estimated_depth=1` et `evaluations>0` à des captures témoins de même résolution et à nombre de passes égal. La colonne `depth_ms` mesure le temps GPU du calcul de la carte au début de la liste de commandes. Garder la cadence et l’échelle fixes durant cette comparaison.

## Contrôle reproductible sans modèle

Depuis la racine du dépôt, après une compilation Release avec `BUILD_TESTING=ON`, exécuter la commande suivante. La cible [gpu-depth](../tests/depth_tests.cpp) utilise la carte graphique sans ouvrir de fenêtre.

```powershell
ctest --test-dir build/1.4-Tests -C Release -R '^gpu-depth$' -V
```

Le premier relevé local sous MSVC en Release sur RTX 4090 figure dans `build/Depth-2/test.log`. Trois bandes d’une mire de 321 × 181 pixels portent le même damier. Chaque bande reçoit une atténuation de contraste différente. L’erreur absolue moyenne est calculée sur les 51 381 pixels intérieurs, loin des transitions entre bandes.

| Mesure | Résultat |
|---|---|
| Profondeur relative fixée par la mire | 0,30 · 0,50 · 0,70 |
| Moyenne mesurée dans chaque bande | 0,3030 · 0,4464 · 0,7000 |
| Erreur moyenne avec la constante 0,5 | 0,1333 |
| Erreur moyenne avec la carte estimée | 0,0445 |
| Erreur moyenne si l’ordre réel des plans est inversé à couleurs identiques | 0,2847 |
| Écart maximal après translation horizontale de 3 pixels sur une seconde mire colorée, hors bords | 0 |
| Durée du seul shader GPU à 1 920 × 1 080 sur 40 calculs après chauffe | 0,0522 ms en médiane et au p95 |

Le contre-exemple à couleurs identiques illustre une limite de l’approche. Un objet proche et peu texturé peut donner la même couleur qu’un arrière-plan lointain très détaillé. L’estimateur est alors moins précis que la constante. Le test vérifie aussi la neutralité d’un aplat, la répétabilité, les formats RGBA et BGRA, les tailles impaires, les redimensionnements et l’intégrité de l’entrée.

### Changements de résolution interne en 1.4

La nouvelle mire de 768 × 360 combine un damier, des rayures et un bruit binaire reproductible. Chaque texture traverse les trois bandes de profondeur connue. À 50 %, l’ancien shader mesure le contraste après avoir moyenné quatre couleurs voisines. Un damier d’un pixel devient alors un aplat. Le test compare la carte à chaque échelle avec les profondeurs de référence, puis avec la carte à 100 % aux mêmes pixels source. Les deux erreurs sont des moyennes absolues, sans unité. Les contours des bandes sont exclus.

| Échelle interne | Erreur avant | Erreur après | Écart à la carte native avant | Écart après |
|---|---:|---:|---:|---:|
| 50 % | 0,1341 | 0,0536 | 0,1555 | 0 |
| 62,5 % | 0,1470 | 0,0538 | 0,1326 | 0 |
| 75 % | 0,1280 | 0,0537 | 0,1238 | 0 |
| 87,5 % | 0,1494 | 0,0537 | 0,1340 | 0 |

Sur la RTX 4090, deux séries de 40 calculs après chauffe à 1 920 × 1 080 donnent **0,0522 ms** de médiane et **0,0532 ms** au p95 avant la correction, puis **0,0389 ms** et **0,0399 ms** après. Les relevés locaux figurent dans `build/1.4-Depth/baseline.log` et `build/1.4-Depth/aligned.log`. Ces chiffres isolent le shader. Le temps total de capture reste à mesurer séparément. Un déplacement inférieur au pixel peut encore faire basculer le choix du pixel le plus proche. La stabilité spatiale de cette mire ne garantit donc pas la stabilité temporelle d’une scène réelle.

## Comparaison optionnelle avec le modèle privé

La cible [depth-model-tests](../tests/depth_model_tests.cpp) exige `BUILD_TESTING=ON`, `LENS_NGX=ON` et le [modèle compatible](../README.md#add-your-own-dll). Elle reste exclue de CTest. Le dernier argument facultatif désigne un dossier neuf pour les PNG. Utiliser l’adaptateur de la même compilation de test.

```powershell
Push-Location build/1.4-Tests
try {
    ./Release/depth-model-tests.exe ../../local/model/nvngx_dlssnr.dll depth-ab
} finally {
    Pop-Location
}
```

La mire Canal de 512 × 512 pixels est suivie d’un panoramique horizontal de 3 pixels avec vecteurs connus. Le même couple d’images est rejoué à profondeur constante, à profondeur estimée puis à nouveau à profondeur constante. Chaque paire démarre avec un historique vierge. Le programme contrôle le retour au témoin à une tolérance de 0,000001 en erreur moyenne absolue RVB avant écrêtage. Il mesure aussi le nombre de pixels visibles modifiés en RVB 8 bits et enregistre une carte des différences amplifiées huit fois.

La seconde séquence fait avancer une mire de 192 × 192 pixels devant le canal sur six images. Le déplacement horizontal de 32 pixels découvre 6 144 pixels du fond à chaque transition. Le fond est immobile. Le modèle reçoit des vecteurs connus pour la mire mobile. Ce test ajoute à la comparaison une carte construite directement à partir de la géométrie des deux plans, avec le fond à 0,25 et la mire à 0,75. La séquence complète est rejouée avec chacune des trois cartes, puis avec la constante d’origine.

### Résultat sur Canal à 512 × 512

Les mesures sur RTX 4090 proviennent du prototype de la 1.4 avant correction de son numéro de version (commit `fea1a23`). Les deux cartes varient de 0,225781 à 0,777649 et leurs PNG diffèrent entre les deux instants. Pour chaque instant, les deux rendus neuronaux diffèrent de l’image source et donnent des PNG identiques entre eux.

| Image | Erreur moyenne RVB FP16 | Écart maximal | Pixels RVB8 modifiés sur 262 144 | Erreur au retour à 0,5 |
|---|---:|---:|---:|---:|
| Initialisation | 0 | 0 | 0 | 0 |
| Panoramique | 0 | 0 | 0 | 0 |

### Résultat sur les occultations à 512 × 512

Le second essai confirme les résultats sur Canal puis compare les six images de la seconde séquence. Les trois comparaisons portent chacune sur 1 572 864 pixels. La dernière image de chaque série et les cartes sont disponibles localement dans le dossier de sortie du test d’occultation.

| Carte comparée à la constante | Erreur moyenne RVB FP16 | Écart maximal | Pixels RVB8 modifiés sur 1 572 864 |
|---|---:|---:|---:|
| Estimation par contraste et hauteur | 0 | 0 | 0 |
| Deux plans connus à 0,25 et 0,75 | 0 | 0 | 0 |
| Retour à la constante | 0 | 0 | 0 |

### Parallaxe sur trois plans à 512 × 512

La troisième séquence simule une caméra en translation devant trois plans. Entre deux images, le fond se déplace de 3 pixels horizontalement et de 1 pixel verticalement, le rectangle de 12 et 4 pixels, le disque de 24 et 8 pixels. Les valeurs de profondeur inversée sont respectivement 1/9, 4/9 et 8/9. Les vecteurs de déplacement ramènent chaque point visible vers l’image précédente. La géométrie des occultations est connue.

Le banc rejoue huit images avec chacun des trois styles et les deux états du masque automatique, soit 48 images par variante. Il vérifie par relecture D3D12 le contenu des cartes connues et inversées. Chaque série repart avec un historique vierge. À réglages identiques, le test varie seulement la carte. Une série distincte sert de témoin positif en désactivant l’historique temporel à profondeur constante.

| Variante face à la constante avec historique | Pixels RVB8 modifiés sur 12 582 912 | Écart maximal RVB FP16 |
|---|---:|---:|
| Profondeur connue | 0 | 0 |
| Profondeur connue inversée (1 − profondeur) | 0 | 0 |
| Estimation à partir de la capture | 0 | 0 |
| Retour à la constante | 0 | 0 |
| Constante sans historique | 10 734 544 | 0,382324 |

Le relevé `build/1.4-Depth/binding.log` contient les résultats par style et par masque ainsi que la répétition des deux premiers essais. Les PNG du dernier instant, pour le style 0 avec masque actif, figurent dans `build/1.4-Depth/binding/`. Le témoin confirme que le banc détecte une modification du traitement temporel.

Le test contrôle la liaison des cartes sur les 318 évaluations des trois séquences, puis sur deux évaluations supplémentaires pour vérifier la fusion des commandes. Avant chaque évaluation, [l’adaptateur](../src/nr.cpp) relit avec `NVSDK_NGX_Parameter::Get` la ressource liée à `DLSSNR.Depth` et la valeur de `DLSSNR.DepthInverted`. Le test échoue si la ressource diffère de celle attendue ou si le drapeau ne vaut pas 1. Cette instrumentation est absente de la compilation de diffusion. La vérification établit que le bloc de paramètres contient la bonne carte. Elle ne prouve pas que le modèle l’exploite.

### Profondeur et rendu dans la même liste D3D12

Le contrôle à 512 × 512 rejoue la scène fixe et le panoramique avec la carte préparée dans la liste du rendu. Il couvre une soumission immédiate et une soumission différée. Pour chaque image, le compteur avance exactement d’une soumission et la carte R32 ainsi que la sortie FP16 sont identiques au chemin séparé. Le test du moteur vérifie aussi que l’activation de l’estimateur conserve le nombre de lots sur trois passes.

Dans le [banc Orbit](PIPELINE.md#orbit), 540 images en 1080p avec estimation ont utilisé une seule soumission de traitement chacune. Le temps GPU médian passe de 4,333 à 4,379 ms sur ces essais courts. Les opérations du producteur, le recadrage D3D11 et la présentation ne sont pas inclus dans ce compteur.

**Décision.** Conserver la carte constante pour l’usage courant. Les trois séquences ne montrent aucune variation du rendu lorsque seule la profondeur change. Elles ne permettent pas de conclure que le modèle ignore toujours cette entrée. Avant d’ajouter un estimateur plus lourd, rechercher une configuration du modèle qui réagit à une géométrie connue. Si un écart existe, contrôler la stabilité des contours, la fidélité des textes et la durée totale, avec une seule variable modifiée par essai.
