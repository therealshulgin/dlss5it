# Profondeur relative expérimentale · DLSS5IT 1.4

[Feuille de route](../ROADMAP.md#version-1-4) · [Calcul D3D12](../src/depth.cpp) · [Adaptateur neuronal](../src/nr.cpp) · [Moteur de Direct](../src/studio.cpp)

**Le réglage reste désactivé par défaut.** La référence de la version 1.3 fournit une profondeur constante de 0,5. Le prototype calcule une carte de profondeur relative à partir de la capture. Il n’accède à aucune donnée géométrique du jeu et n’utilise aucun poids neuronal supplémentaire. Sur les deux séquences avec le modèle privé, le rendu reste identique à la référence, même quand la carte décrit exactement la position de deux plans.

## Essayer dans Direct

1. Dans **Direct → Rendu**, choisir une passe et une échelle fixe, activer le rendu neuronal, puis commencer la capture. Désactiver la demi-cadence, la génération d’images et la boucle pour isoler l’effet.
2. Figer l’image avec **Ctrl + Alt + C**, puis enregistrer un premier PNG. Dans **Performances**, activer **Profondeur estimée** (*Estimated depth*). Attendre le nouveau calcul et enregistrer un second PNG.
3. Pour évaluer le coût en mouvement, reprendre la capture et ouvrir **Durées par image**. Comparer les relevés sur le même trajet avec puis sans l’option. Désactiver la profondeur estimée pour revenir au témoin.

## Ce que la carte représente

L’hypothèse est celle d’une scène extérieure vue à l’endroit. À texture comparable, le brouillard atténue le contraste des objets distants. Le bas de l’image est aussi plus susceptible de correspondre au premier plan sur un sol horizontal. Ces indices restent ambigus, surtout sur une interface, un dessin ou une vue plongeante.

Le shader échantillonne la luminance sur 25 positions autour de chaque point de la capture SDR. Le rayon dépend de la taille de la source pour que les paliers d’échelle automatique conservent le même voisinage. Une surface unie reste à 0,5. Sur une zone texturée, le contraste local contribue jusqu’à ±0,20 et la hauteur dans l’image jusqu’à ±0,08. La carte R32_FLOAT reste entre 0,22 et 0,78. Les valeurs élevées représentent les zones proches, conformément au réglage `DepthInverted` de l’adaptateur.

Direct estime cette carte sur l’entrée brute avant la première passe de chaque calcul neuronal. Toutes les passes du calcul partagent la même carte, y compris si le retour du modèle modifie la couleur. Les images intermédiaires et les captures réutilisées en demi-cadence ne lancent aucun calcul de profondeur. Le shader fonctionne à la résolution de travail et n’effectue aucune relecture CPU dans Direct. Il ajoute une soumission GPU et une attente de clôture. La durée GPU du shader et le surcoût mural de cette attente sont deux mesures distinctes.

Le moteur conserve une référence à la carte jusqu’au remplacement, au redimensionnement ou au retour à la profondeur constante. Un changement de mode réinitialise l’historique neuronal. Le blocage préventif de la taille exacte 64 × 64 reste actif. Utiliser l’exécutable et `lens-nvngx.dll` de la même compilation. Les deux points d’entrée de construction et de calcul par lots portent un marqueur d’interface V2 pour empêcher le mélange avec la 1.3.

Dans les diagnostics de Direct, comparer les captures ayant `estimated_depth=1` et `evaluations>0` à des captures témoins de même résolution et à nombre de passes égal. La colonne `depth_ms` mesure la soumission GPU de la carte. Garder la cadence et l’échelle fixes durant cette comparaison.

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

## Comparaison optionnelle avec le modèle privé

La cible [depth-model-tests](../tests/depth_model_tests.cpp) exige `LENS_NGX=ON` et le [modèle compatible](../README.md#add-your-own-dll). Elle reste exclue de CTest. Le dernier argument facultatif désigne un dossier neuf pour les PNG.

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

**Décision.** Conserver la carte constante pour l’usage courant. Ces deux séquences ne montrent aucune variation du rendu lorsque seule la profondeur change. Elles ne permettent pas de conclure que le modèle ignore toujours cette entrée. Avant d’ajouter un estimateur plus lourd, rechercher une configuration du modèle qui réagit à une géométrie connue. Si un écart existe, contrôler la stabilité des contours, la fidélité des textes et la durée totale, avec une seule variable modifiée par essai.
