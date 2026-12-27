# Dérives du modèle entre 10 et 200 passes

[Corpus et premières altérations](CORPUS.md) · [Comparer dans Direct](STUDIO.md#comparer) · [Protocole T2 et T4](TECHNIQUE.md#protocole)

## Canal · planche de référence du prototype

La planche ci-dessous provient de l’ancien écran d’exploration, retiré de l’application. Le modèle recevait le résultat précédent à 100 % avec une remise à zéro de l’historique temporel à chaque passe.

Pour observer cette scène dans **Direct**, déposer [le PNG source](images/canal.png.input.png) dans [DLSS5IT-Source.exe](FLUX-GPU.md). Ajuster la fenêtre flottante sur les maisons, puis figer l’image. Choisir **Réinjection** à 1 et le gain à 1. Désactiver l’historique temporel, la boucle, les effets de mouvement et la protection du HUD. Activer **Comparer** et garder le même cadrage. Le redimensionnement de l’image dans la fenêtre source peut modifier le résultat.

[![Planche Canal avec l’original, puis les passes 1, 3, 10, 20 et 100](images/canal.png)](images/canal.png)

Observer les toits et les reflets. À 3 passes, les couleurs des façades s’atténuent. À 10 et 20 passes, les fenêtres restent distinctes et les reflets s’étalent. À 100 passes, de longues lignes horizontales traversent plusieurs maisons et les pointes des toits se déforment. La carte des écarts localise les changements de pixels. Pour chercher quand ces lignes apparaissent, régler **Passes** sur 100 et **Référence** sur 20. Si les lignes apparaissent entre ces étapes, essayer ensuite 30, 40, 50, 60 et 80 passes.

## Séries longues hors ligne

**Les deux images perdent des informations avant de devenir abstraites.** Sur Wesnoth, le compteur de vie reste lisible à 20 passes malgré la perte du vert. Entre 30 et 40, les caractères se rejoignent. Sur Curiosity, les points brillants du sol se colorent en bleu puis forment de grandes plages cyan. À 200 passes avec historique, un arc sombre et strié occupe la place du terrain martien. Ce motif est absent de la photo initiale. Aucun nouvel objet précis ou personnage ne peut être identifié avec certitude.

Pour voir la progression sur cette machine, ouvrir `runs/derive-20261226-122412/Derives.html`. Sélectionner la source puis **Points de vie** ou **Sol** dans le choix du cadre. La comparaison montre côte à côte l’original, la série T2 avec remise à zéro temporelle à chaque passe et la série T4 avec historique conservé. Les vues utilisent les fichiers locaux des deux dossiers d’essai, de 0 à 100 puis aux étapes 120, 150 et 200.

## Wesnoth · Quand le compteur cesse-t-il de se lire ?

Le compteur « 33/39 » se trouve sous « PV », en haut à droite du panneau du personnage. Mesures sur le rectangle de 41 × 13 pixels à partir de (965, 249), origine en haut à gauche. Les deux colonnes donnent les valeurs en T2 puis en T4.

| Passe | Pixels nettement verts | Groupes de colonnes lumineuses | Lecture du détail |
|---:|---:|---:|---|
| 0 | 137 / 137 | 5 / 5 | Le vert distingue facilement les cinq caractères. |
| 7 | 45 / 49 | 5 / 5 | Plus de la moitié du vert a disparu. |
| 10 | 6 / 11 | 5 / 5 | Le nombre se lit encore. |
| 20 | 0 / 1 | 5 / 5 | Les traits s’épaississent et le nombre paraît blanc. |
| 40 | 0 / 0 | 1 / 1 | En T2, il devient difficile de distinguer les derniers chiffres. |
| 50 | 0 / 0 | 1 / 1 | Le compteur est illisible. Le nom du personnage blanchit aussi. |
| 100 | 0 / 0 | 1 / 1 | Les lignes du panneau deviennent des barres lumineuses. |
| 200 | 0 / 0 | 1 / 1 | Une forme blanche remplace le compteur et presque toute la carte est méconnaissable. |

Un pixel est compté comme vert lorsque `G > max(R, B) + 40`, comme dans le corpus J2. Le premier passage à zéro survient à la **passe 17 en T2** et à la **passe 21 en T4**. Pour mesurer la séparation des caractères, une colonne est lumineuse si elle contient au moins un pixel dont `G ≥ 180`. On compte les groupes contigus de ces colonnes. Leur nombre descend sous cinq à la passe 31 en T2 et à la passe 30 en T4. Il atteint un seul groupe aux passes 40 et 39. Ce seuil suit le comblement des espaces. La lisibilité dépend aussi du contraste, du zoom et de la connaissance du texte initial.

Au centre de la carte, les figurines et les arbres perdent leurs contours au profit de points brillants. À 200 passes en T2, des formes sombres verticales bordées de brun apparaissent autour de (650, 310). En T4, la même zone est presque blanche. Les reflets bleus persistent dans la moitié inférieure.

## Protéger le compteur de vie

L’[outil expérimental de masque manuel](../tools/hud.cpp) prend deux PNG de mêmes dimensions et crée un troisième PNG. Il copie sur GPU la zone choisie depuis l’original vers une copie de la sortie traitée. Les coordonnées sont exprimées en pixels de l’image, à partir du bord supérieur gauche. La réinjection et l’historique conservent les résultats intégraux du modèle. Dans DLSS5IT 1.0, [l’éditeur du direct](STUDIO.md#effets) propose jusqu’à quatre zones proportionnelles à la source. L’outil sur PNG conserve ses coordonnées en pixels.

Le dossier `runs/hud-20261226-152311` contient les résultats et le journal `test.log`. Sur Wesnoth à 10, 20, 50, 100 et 200 passes en T2 puis en T4, les 533 pixels de la zone du compteur sont reproduits à l’identique depuis l’original. Les 785 899 autres pixels restent strictement identiques au PNG traité, canal alpha compris. Le fichier sauvegardé est relu et comparé en entier. À 200 passes en T4, « 33/39 » est lisible en vert sur un rectangle sombre. Le raccord est visible sur le panneau devenu blanc. Si l’interface se déplace, le rectangle fixe peut révéler le décor à la place du texte.

L’essai sur le [bandeau défilant](OPTICAL-FLOW.md) utilise les 64 premières lignes de la trame 9 avec stabilisation. Sur 32 768 pixels protégés, 32 081 sont rétablis et 687 concordaient déjà. Les 163 840 autres pixels sont inchangés. Le banc a aussi vérifié le premier et le dernier pixel, une zone intérieure, l’image entière, le refus des coordonnées invalides, des tailles incompatibles et de l’écrasement d’un fichier existant.

Pour refaire l’essai sur ce poste avec CMake et les PNG locaux, choisir un nom de sortie neuf.

```powershell
cmake -S . -B build/Flow -G "Visual Studio 17 2022" -A x64 -DLENS_HUD_TEST=ON -DBUILD_TESTING=ON
cmake --build build/Flow --config Release --target lens-hud --parallel 1
ctest --test-dir build/Flow -C Release -R gpu-hud --output-on-failure
$original = '.\runs\derive-20261226-122412\wesnoth-T4\source.png'
$traite = '.\runs\loop-20261226-122451\wesnoth-T4-200.png'
.\build\Flow\Release\lens-hud.exe $original $traite .\runs\compteur.png 965 249 41 13
```

## Curiosity · Du monochrome au cyan

Sur la photo originale, les trois composantes RGB sont égales. Les moyennes du ciel reprennent la zone de 40 × 20 pixels à (380, 70). La part de bleu mesure une zone du sol de 100 × 100 pixels à (160, 690). On compte les pixels tels que `B ≥ 180` et `B − R ≥ 90`. Les valeurs sont calculées sur les PNG 8 bits.

| Passe | Ciel T2, RGB | Ciel T4, RGB | Sol bleu T2 | Sol bleu T4 |
|---:|---|---|---:|---:|
| 0 | 235, 235, 235 | 235, 235, 235 | 0 % | 0 % |
| 10 | 142, 143, 145 | 141, 142, 143 | 0 % | 0 % |
| 20 | 120, 128, 132 | 124, 130, 134 | 0 % | 0 % |
| 50 | 130, 146, 149 | 121, 132, 135 | 3,99 % | 0,69 % |
| 100 | 106, 132, 138 | 69, 77, 67 | 78,88 % | 86,93 % |
| 150 | 140, 168, 180 | 58, 75, 61 | 100 % | 99,49 % |
| 200 | 222, 225, 227 | 19, 36, 32 | 100 % | 100 % |

- **Roue** · Dans les 95 × 85 pixels à (650, 490), l’écart maximal absolu entre rouge et bleu en T2 passe de 17 niveaux à la passe 10 à 52 à la passe 20, puis 103 à la passe 50. À 50, une texture ponctuée masque déjà les croisillons bien visibles à 10. À 100 en T4, des bandes cyan recouvrent le haut de la roue.
- **Sol** · Le premier passage à 1 % de pixels bleus arrive à la **passe 34 en T2** et à la **passe 52 en T4**. À 10 %, l’écart entre les séries se réduit à deux passes, 65 contre 67. À 100, les taches de couleur se rejoignent davantage avec historique.
- **Terrain et horizon** · En T4, une traînée noire apparaît au milieu du terrain à 100 passes, approximativement entre x = 340 et 675 et y = 305 et 365. À 150, une structure courbe sombre s’étend jusqu’au bord droit. À 200, les stries brunes au-dessus de l’arc sont particulièrement visibles. Le relief de la photo initiale est remplacé par une organisation nouvelle des formes. Le moment exact de formation de l’arc reste indéterminé entre les images enregistrées après la passe 100.

## Écart global et interprétation

Écart absolu moyen des composantes RGB entre chaque sortie FP16 et l’original, avant export en PNG, sur une échelle de référence 0–1.

| Image et historique | 10 | 20 | 50 | 100 |
|---|---:|---:|---:|---:|
| Wesnoth T2 | 0,1021 | 0,1286 | 0,1707 | 0,3064 |
| Wesnoth T4 | 0,1002 | 0,1270 | 0,1598 | 0,2592 |
| Curiosity T2 | 0,1123 | 0,1366 | 0,1885 | 0,3603 |
| Curiosity T4 | 0,1130 | 0,1334 | 0,1865 | 0,3286 |

L’écart global à 100 est plus faible en T4 sur les deux images. Cela n’empêche ni la disparition du compteur ni la coloration du sol. Pour étudier les premières altérations, comparer les passes 1, 7, 10 et 20. Pour les pertes de formes et les textures inédites, avancer dans la plage 30–50 puis passer à 100. Les essais hors écran permettent de suivre les changements de composition au-delà de 100 passes. Ces seuils dépendent de la scène et des réglages.

## Protocole et preuves locales

Le 26 décembre 2026, sur RTX 4090, pilote 621.01, Windows x64, Release MSVC 19.44, [DLL communautaire 310.8.0.0](TECHNIQUE.md#inventaire) avec signature `HashMismatch`. Les sources sont les deux PNG du [corpus J2](CORPUS.md), aux résolutions natives 1 024 × 768 et 1 024 × 930. Il s’agit d’une capture de jeu fixe et d’une photographie. Les essais ont été exécutés hors écran. Forces et masque à 1, style 0, gain 1, β = 1, profondeur 0,5 et mouvement nul. Les passes réutilisent directement les sorties FP16.

1. Le [banc](../src/main.cpp) a lancé T2 puis T4 pour chaque image, jusqu’à 100. Les quatre journaux `run.log` sous `runs/derive-20261226-122412/` finissent par `Completed`. Chaque sous-dossier contient 101 images numérotées, 100 lignes de mesures et un manifeste. Les **44 PNG des étapes 0 à 10** concordent à l’octet près avec les mêmes séries de J2. Les données des zones sont dans `wesnoth-zones.csv` et `curiosity-zones.csv`.
2. Un programme local a rappelé [Engine::step](../src/nr.cpp) 200 fois depuis chaque original pour chaque historique. Le dossier `runs/loop-20261226-122451/` conserve ce programme source sous `loop.cpp`, le journal, les 800 mesures et les sorties 10, 100, 120, 150 et 200. Les huit PNG communs aux deux essais aux passes 10 et 100 concordent à l’octet près. Cette expérience vérifie le moteur au-delà du curseur de 100. Elle ne mesure pas la réactivité du panneau.

Les deux campagnes totalisent **1 200 évaluations NR**. Les manifestes reflètent les révisions Git présentes pendant les travaux en parallèle. Le banc et son hôte sont restés identiques pour les quatre séries. Leurs SHA-256 sont respectivement `AC4171D5D0FF574C756B9EBF6C55B52BAF6CA49D596456C5FBF34FFFD4AEE6BD` et `99E2AA1DD8863069E61827DBE816C3C6D76F09B963B05057C8C5DDFE09BCE8EF`.

Pour rejouer les quatre séries avec le build Release du projet et le corpus préparé, depuis PowerShell 7 à la racine du dépôt, exécuter ce bloc.

```powershell
foreach ($nom in 'wesnoth', 'curiosity') {
    foreach ($serie in 'T2', 'T4') {
        .\tools\lab.ps1 -Png ".\local\corpus\$nom.png" -Passes 100 -Series $serie -NoHtml
    }
}
```

Ces commandes reproduisent le protocole jusqu’à 100 passes. Les points 120, 150 et 200 proviennent du programme local décrit à l’étape 2. La **Boucle en direct** réinjecte la sortie entre deux images et suit un protocole différent.
