# DLSS5IT 1.8 · Compatibilité des trois modes

[Guide](STUDIO.md) · [Validation](VALIDATION.md) · [Performances](PERFORMANCES.md) · [Sources](SOURCES.md)

**Nouveautés de la 1.8.** Le détail de la capture reste net sous 100 %, FSR suit les mouvements rapides et le réseau rapide se choisit quand le fichier de modèle le contient. Ces changements valent pour les trois modes. Les [mesures](VALIDATION.md#mesures-1-8) viennent d’une seule RTX 4090, sur des images et des séquences connues.

**Depuis la 1.7.** La [capture DXGI](ADAPTATION.md) est une option pour un moniteur SDR local, non pivoté et relié au GPU de rendu. Le suivi et la diffusion conservent leurs chemins de fenêtre. La cadence neuronale et la calibration utilisent les mesures de la session sur tous les chemins. Les [résultats locaux](VALIDATION.md#adaptation-locale) couvrent un seul PC physique. Les budgets et fréquences simulés ne valident pas d’autres cartes.

**[DLSS Super Resolution](SUPER-RESOLUTION.md) en option.** DLSS5IT contrôle `nvngx_dlss.dll`, sa signature Authenticode, la capacité NGX de la carte choisie et les dimensions à reconstruire. Le test ne dépend ni du nom commercial de la carte ni du support de DLSS-G. **Détail d’origine**, nommé **Bilinéaire GPU** dans la 1.7, fonctionne sans cette DLL. La reconstruction utilise le même chemin après capture pour les trois modes. Les [essais sur mires](VALIDATION.md#dlss-sr) ne qualifient pas encore chaque jeu, chaque mode ni chaque famille de GPU.

<a id="gpu"></a>

## Cartes graphiques

Sous Windows 11 x64, le [sélecteur](../src/adapter_selection.hpp) privilégie les **GeForce RTX série 40 et suivantes** et accepte les **GeForce RTX série 30** à titre expérimental. Il reconnaît les variantes de bureau et portables. Les autres familles de GPU sont exclues par le sélecteur actuel, même avec la génération AMD.

| Niveau de vérification | Ce qu'on sait |
|---|---|
| Détection logicielle | Les [tests du sélecteur](../tests/bench_tests.cpp) couvrent notamment les noms RTX 3060 Ti, 3080 Laptop, 4070 Ti SUPER et 5070 Laptop. Ils vérifient la sélection à partir des noms fournis par Windows. |
| Matériel testé pour la 1.8 | [RTX 4090](VALIDATION.md#version-1-8) sur images et séquences connues. Les essais en jeu restent à faire. |
| Matériel testé pour la 1.7 | [RTX 4090](VALIDATION.md#finals-hud) en entraînement sur THE FINALS avec FSR, DLSS-G, DLSS SR, capture DXGI et protection du HUD. |
| Matériel testé avec la 1.6 | [RTX 4090](VALIDATION.md#version-1-6) pour la compilation de référence et les essais de génération sur textures. |
| Autre chemin testé | [RTX 3080 Laptop](VALIDATION.md#r3-3080) avec le kit R3 Streamline. Une validation de la voie NGX de Direct reste à faire sur ce matériel. |
| Retours recherchés | [Signaler une configuration](../.github/ISSUE_TEMPLATE/gpu-report.md), fonctionnelle ou non. Indiquer le GPU, la mémoire vidéo, le pilote, l'écran, la version du modèle si connue et la voie de capture effectivement affichée. |

**Pour choisir un réglage**, démarrer en capture Windows à une passe, sans génération, dans une scène reproductible. Réduire l'échelle si le jeu ralentit ou essayer l'échelle auto. Comparer ensuite la génération AMD et les options NVIDIA disponibles sur cette machine. Sur un portable hybride, noter le GPU qui pilote l'écran et celui qui effectue le rendu. Le partage direct suppose que DLSS5IT et la source utilisent le même adaptateur.

La compatibilité dépend aussi du pilote et de la [DLL communautaire choisie](STUDIO.md#changer-de-modèle-communautaire). DLSS5IT accepte les modèles x64 qui prennent en charge la fonctionnalité 18 de NGX sous D3D12. L’empreinte du fichier sert à identifier le modèle dans les journaux.

La [génération NVIDIA](DLSS-G.md) est expérimentale. Le choix du facteur dépend de la carte, du pilote et du moteur chargé. Sur le PC de test, la DLL officielle a proposé 2×. Les essais jusqu’à 6× sur cette même carte ont utilisé l’extension communautaire SM86, absente de l’archive.

<a id="jeux-en-ligne"></a>

## Jeux en ligne et anti-triche

DLSS5IT ne modifie pas le jeu en capture Windows ou DXGI. Il affiche pourtant son résultat dans une fenêtre placée au-dessus, et certains jeux interdisent toute surcouche tierce. Changer de méthode de capture n’y change rien. L’extension ReShade ajoute en plus un module dans le jeu.

- **THE FINALS.** Depuis la saison 11, en juillet 2026, Embark considère les surcouches tierces comme Crosshair X comme [contraires à ses règles d’usage](https://www.reachthefinals.com/patchnotes/11-00). Le jeu refuse alors de démarrer et affiche l’erreur TFAV8011. Embark recommande aussi de [fermer les outils et surcouches non essentiels](https://id.embark.games/the-finals/support/faq/200-ban-enforcement-policy) pendant une partie.
- **Nos essais.** Les [mesures dans THE FINALS](VALIDATION.md#finals-hud) ont été faites sur le terrain d’entraînement, en décembre 2026. Elles ne disent pas si le jeu autorise DLSS5IT, ni si un compte est à l’abri d’une sanction.
- **Autres jeux.** La réaction de chaque système anti-triche reste à vérifier. Lire les règles de l’éditeur avant une partie en ligne. En cas de doute, garder DLSS5IT pour les jeux hors ligne, les photos et les vidéos.

## Génération AMD

Depuis la 1.7, le ZIP inclut la bibliothèque FidelityFX D3D12 vérifiée et Direct sélectionne FSR par défaut. Le [générateur local](CADENCE.md#trajectoires) est désactivé et reste disponible sur les bancs de développement. Le mode [AMD FSR 3.1 FG](FSR-FG.md) nécessite `LENS_FSR` et la bibliothèque FidelityFX D3D12 vérifiée. FSR peut être combiné avec DLSS SR. Il ne nécessite ni DLSS-G ni Lossless Scaling. Le rendu neuronal de DLSS5IT conserve ses propres prérequis NVIDIA. En l’absence du composant AMD, la réelle reste disponible et le panneau indique la cause.

Les [essais sur mire WGC et DXGI](VALIDATION.md#fsr31) et les [mesures dans THE FINALS](VALIDATION.md#finals-hud) concernent la machine de test. Ils n’établissent ni une liste exclusive de cartes compatibles ni un résultat sur une autre famille de GPU.

## Capture Windows et GPU direct

La capture Windows fonctionne dans les trois modes sans extension. Pour essayer l’[entrée GPU directe](FLUX-GPU.md#essayer-la-source-autonome), lancer `DLSS5IT-Source.exe` depuis le dossier extrait. Pour les jeux x64 en SDR qui l’autorisent, le sous-dossier `ReShade` contient l’[extension facultative](FLUX-GPU.md#jeux) et sa licence.

Les essais de [comparaison dans Direct](VALIDATION.md#comparaison-live) couvrent les trois modes. Les essais [DirectX 11](VALIDATION.md#jeu-d3d11), [DirectX 12 et Vulkan](VALIDATION.md#jeux-explicites) utilisent le jeu de test Gate Run sur RTX 4090.

**Essai en développement, avant les correctifs de la 1.6.** Sur le [terrain d’entraînement de THE FINALS](VALIDATION.md#finals-x2), la 4090 avec SM86 a produit des intermédiaires à 2× fixe en capture Windows. Le jeu gardait le clavier et la souris. L’essai utilisait une sortie 4K à 60 Hz, une passe à 50 % et la génération découplée.

**Essai local 1.4 avant découplage.** Le [terrain d’entraînement de THE FINALS](LATENCE.md#jeux-reels) fonctionne en suivi de fenêtre via la capture Windows, en 4K sans bordure sur RTX 4090. Le traitement à 100 % descend à environ 21 images/s sur la scène testée. Commencer à 50 % sur une source 4K. L’essai exclut les extensions dans le jeu, les parties publiques et la capture GPU directe. Les [résultats du découplage sur Orbit](PIPELINE.md#orbit-decouple) restent à confirmer en jeu.

Les [réglages de cadence](CADENCE.md) ont été testés sur des sources contrôlées. La génération d’images locale utilise l’interpolation D3D12 de DLSS5IT, sans DLL supplémentaire. À une taille interne de 64 × 64 exactement, une [protection](VALIDATION.md#stabilite) suspend le traitement neuronal. Augmenter l’échelle ou agrandir la source pour le rétablir.

## Archives 1.0 · Essais des trois modes

La matrice du [jalon J6](../ROADMAP.md#j6) porte sur la capture locale. Le mode A s’appelait alors « cadre libre ». Les [essais de la fenêtre flottante et de la diffusion du bureau](VALIDATION.md) complètent ces résultats.

**168 essais réussis sur les huit sources de référence.** Le 26 décembre 2026, sur la RTX 4090, chacune a été contrôlée en fenêtre flottante (A), suivi de fenêtre (B) et plein écran (C), avec **1, 3, 5, 10, 20, 50 et 100 passes**. L’émulateur est une application réelle. La cartouche d’essai, la mire animée, la scène 3D et le contenu du clip sont synthétiques. Le résultat ne préjuge pas de la compatibilité avec un jeu commercial.

## Résultat par source

Quatorze essais supplémentaires ont également vérifié la fenêtre flottante dans Google Chrome et Blender 5.2. Les dimensions du premier tableau correspondent à la présentation physique. Les numéros entre parenthèses identifient le processus source puis le processus DLSS5IT. Un succès exige le nombre de passes demandé, un temps d’inférence positif, des pixels bruts non uniformes et un changement RGB mesurable dans la sortie. À la fin de chaque série, le banc de la version 1.0 vérifiait aussi le séparateur, la restitution exacte de l’original après désactivation, le passage à l’ancien laboratoire à la taille de la capture, la reprise et l’arrêt. Les images du bureau ne sont pas enregistrées.

| Source et processus de test | A · Fenêtre flottante | B · Suivi | C · Moniteur |
|---|---|---|---|
| Mire fixe (67816 → 8404) | 7/7 · 512 × 512 | 7/7 · 512 × 512 | 7/7 · 3840 × 2160 |
| Mire GDI animée (40024 → 45028) | 7/7 · 512 × 512 | 7/7 · 512 × 512 | 7/7 · 3840 × 2160 |
| Curiosity (48948 → 64020) | 7/7 · 512 × 930 | 7/7 · 1024 × 930 | 7/7 · 3840 × 2160 |
| Interface de Wesnoth (55320 → 9064) | 7/7 · 1024 × 768 | 7/7 · 1024 × 768 | 7/7 · 3840 × 2160 |
| Éditeur Win32 (62816 → 25336) | 7/7 · 1280 × 720 | 7/7 · 1280 × 720 | 7/7 · 3840 × 2160 |
| Lecteur Y4M (52056 → 33600) | 7/7 · 1280 × 720 | 7/7 · 1280 × 720 | 7/7 · 3840 × 2160 |
| Scène D3D11 (60664 → 45636) | 7/7 · 1280 × 720 | 7/7 · 1280 × 720 | 7/7 · 3840 × 2160 |
| Snes9x (28396 → 39780) | 7/7 · 936 × 696 | 7/7 · 936 × 696 | 7/7 · 3840 × 2160 |
| Navigateur (38476 → 57540) | 7/7 · 512 × 384 | Non testé | Non testé |
| Blender (40456 → 43424) | 7/7 · 512 × 384 | Non testé | Non testé |

### Réactivité et coût d’une image

Chaque ligne provient de sept commandes isolées, observées une fois par charge et par mode. Les colonnes ×1 à ×100 donnent la somme des temps NR en ms pour l’image contrôlée. La dernière colonne donne la médiane et le maximum des sept délais, en ms, entre le changement de commande et la lecture du résultat par le test. Ce délai inclut la reconfiguration éventuelle et la lecture GPU des témoins.

| Source | Calcul ×1 à ×10 | Calcul ×20 à ×100 | ×1 | ×3 | ×5 | ×10 | ×20 | ×50 | ×100 | Réaction méd. / max |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| A · Mire fixe | 512x512 | 256x256 | 2,27 | 6,76 | 11,21 | 23,96 | 45,64 | 106,29 | 207,51 | 62 / 265 |
| A · Mire GDI animée | 512x512 | 256x256 | 2,61 | 7,10 | 11,23 | 23,68 | 41,80 | 102,36 | 209,10 | 78 / 266 |
| A · Curiosity | 512x930 | 256x465 | 2,39 | 7,41 | 12,44 | 24,47 | 41,84 | 104,30 | 214,37 | 47 / 250 |
| A · Interface de Wesnoth | 1024x768 | 512x384 | 2,61 | 8,65 | 13,48 | 26,75 | 42,31 | 109,97 | 214,52 | 78 / 250 |
| A · Éditeur Win32 | 1280x720 | 640x360 | 2,73 | 8,97 | 14,03 | 27,97 | 42,93 | 107,60 | 227,60 | 78 / 281 |
| A · Lecteur Y4M | 1280x720 | 640x360 | 2,72 | 8,84 | 14,62 | 28,31 | 43,27 | 110,38 | 218,41 | 79 / 281 |
| A · Scène D3D11 | 1280x720 | 640x360 | 2,72 | 9,25 | 14,50 | 28,74 | 43,50 | 109,45 | 219,87 | 47 / 266 |
| A · Snes9x | 936x696 | 468x348 | 2,53 | 8,58 | 13,00 | 25,94 | 42,20 | 106,75 | 212,51 | 47 / 266 |
| A · Navigateur | 512x384 | 256x192 | 2,20 | 7,16 | 11,38 | 23,44 | 41,82 | 105,45 | 216,57 | 62 / 281 |
| A · Blender | 512x384 | 256x192 | 2,20 | 7,04 | 11,75 | 22,91 | 42,01 | 104,65 | 206,28 | 78 / 313 |
| B · Mire fixe | 512x512 | 256x256 | 2,13 | 6,36 | 10,81 | 22,05 | 41,38 | 109,96 | 209,03 | 62 / 281 |
| B · Mire GDI animée | 512x512 | 256x256 | 2,13 | 6,34 | 10,61 | 21,96 | 42,47 | 105,26 | 210,50 | 32 / 265 |
| B · Curiosity | 1024x930 | 512x465 | 3,09 | 8,30 | 14,05 | 27,72 | 43,88 | 109,40 | 216,72 | 47 / 281 |
| B · Interface de Wesnoth | 1024x768 | 512x384 | 2,49 | 7,41 | 12,70 | 25,43 | 42,44 | 104,77 | 207,17 | 47 / 266 |
| B · Éditeur Win32 | 1280x720 | 640x360 | 2,57 | 7,76 | 13,53 | 26,32 | 43,03 | 107,05 | 213,68 | 47 / 266 |
| B · Lecteur Y4M | 1280x720 | 640x360 | 3,16 | 8,05 | 14,58 | 27,69 | 47,24 | 116,15 | 223,73 | 94 / 297 |
| B · Scène D3D11 | 1280x720 | 640x360 | 2,58 | 8,54 | 13,60 | 27,15 | 43,85 | 108,01 | 228,42 | 63 / 281 |
| B · Snes9x | 936x696 | 468x348 | 2,94 | 7,17 | 12,64 | 25,23 | 42,63 | 105,96 | 210,14 | 47 / 266 |
| C · Mire fixe | 1280x720 | 480x270 | 3,40 | 7,72 | 13,25 | 27,02 | 41,76 | 103,55 | 207,69 | 47 / 266 |
| C · Mire GDI animée | 1280x720 | 480x270 | 2,94 | 8,06 | 14,42 | 28,35 | 43,73 | 106,57 | 210,42 | 62 / 265 |
| C · Curiosity | 1280x720 | 480x270 | 3,20 | 7,72 | 14,16 | 27,97 | 41,44 | 104,05 | 207,95 | 47 / 266 |
| C · Interface de Wesnoth | 1280x720 | 480x270 | 2,59 | 8,02 | 14,21 | 27,88 | 41,80 | 105,94 | 208,13 | 47 / 266 |
| C · Éditeur Win32 | 1280x720 | 480x270 | 3,10 | 8,60 | 13,94 | 27,34 | 43,56 | 108,64 | 207,18 | 47 / 266 |
| C · Lecteur Y4M | 1280x720 | 480x270 | 2,94 | 7,72 | 13,47 | 26,97 | 42,31 | 104,73 | 215,40 | 62 / 281 |
| C · Scène D3D11 | 1280x720 | 480x270 | 3,54 | 7,74 | 13,74 | 27,62 | 42,27 | 105,39 | 210,30 | 47 / 266 |
| C · Snes9x | 1280x720 | 480x270 | 2,93 | 8,73 | 14,44 | 28,53 | 42,48 | 106,43 | 211,76 | 63 / 266 |

## Ce qui a été vérifié

| Contenu ou application | Résultat et portée |
|---|---|
| Mire fixe | Les réglages sont recalculés sans déplacer la source. Une exception de capture simulée a fait disparaître la lentille, puis le moteur a reconstruit sa session sur la même cible en 344, 360 et 359 ms en A, B et C. |
| Mire animée en GDI | Sur les 40 960 pixels centraux, jusqu’à 39 744 différents entre deux observations en A et en B, 39 120 en C. Le test relève une variation effective dans la capture brute. |
| Photographie | Le cadre A couvre exactement la moitié gauche de la photo de Curiosity, soit 512 × 930. La zone échantillonnée est identique en RGB au fichier source dans les trois modes. La [validation de déplacement](VALIDATION.md) déplace successivement la photo et la lentille, puis une seconde application sous le même cadre. |
| Texte | Image de Wesnoth à sa taille native. RGB exact sur le témoin de la capture brute. Les caractères et les jauges se déforment à forte réinjection. Les exemples sont détaillés dans [Dérives](DERIVES.md). |
| Application classique | Vrai contrôle Windows EDIT. La molette fait passer la première ligne visible de 0 à 3, de 20 à 23 puis de 40 à 43. Touche Page suivante adressée au contrôle. En B, trois maximisations jusqu’à 3840 × 1984 suivies de restauration, réduction et reprise. |
| Lecteur D3D11 et fichier local | Pause aux indices 272, 377 et 377. Accès à l’indice 240 en pause et recalcul à trois passes. Reprise confirmée aux indices 260, 260 et 259. |
| Application 3D | Scène orbitale calculée par Direct3D 11 indépendamment de la vidéo. Jusqu’à 39 921, 39 909 et 39 836 pixels ont changé dans la zone contrôlée. Un [second programme sans bordure](VALIDATION.md) vérifie redimensionnement, déplacement et fermeture brutale. |
| Snes9x x64 1.63 | Exécutable local copié en environnement isolé. Programme original Diamond Grid sans mémoire de sauvegarde. Fenêtre de 936 × 696. Vérification du routage et envoi de messages de clic à la cible dans les trois modes. Les jeux et sauvegardes personnels restent intacts. |
| Google Chrome | Page HTML locale avec motif CSS animé, profil temporaire. Sur les 40 960 pixels du témoin, jusqu’à 40 960 différents au cours de l’essai. |
| Blender 5.2 | Scène d’usine, configuration temporaire, hors ligne, sans fichier personnel ouvert. Fenêtre flottante sur la scène de création. |

Les contrôles de couleur portent sur un rectangle de 256 × 160 pixels dans l’intersection avec la fenêtre, à l’intérieur des bords standard. Pour les sources fixes de référence, chaque pixel est comparé au PNG ou au motif généré. Pour les sources dynamiques, les deux extraits correspondent à la même présentation. Le séparateur est placé au milieu de l’extrait, y compris si la cible est décentrée dans le moniteur. Sa moitié gauche reste identique à l’original. Le reste de la surface est vérifié par la géométrie de sortie, le cycle de présentation et les [contrôles d’alignement](VALIDATION.md).

Le passage à 20, 50 et 100 dans cette matrice applique une échelle réduite **explicitement sélectionnée par le scénario**. La valeur de l’échelle ne suit jamais automatiquement le nombre de passes en utilisation normale. Les temps de réaction du tableau incluent le coût de ce changement. Le [rapport de performances](PERFORMANCES.md) mesure séparément la résolution native du moniteur, le débit distinct, les charges et les délais.

## Limites d’usage

- **Jeux.** Utiliser le mode fenêtré ou plein écran sans bordure. Les menus, le HUD et les textes peuvent être altérés. Certains moteurs recréent la fenêtre en changeant de mode. La sélectionner à nouveau si l’ancienne disparaît. Ces essais de capture Windows ont été réalisés sans module dans le processus du jeu.
- **Contenus protégés.** Un écran noir ou une surface absente peut provenir d’une interdiction de capture. Aucun contournement. L’essai vidéo concerne un fichier local non protégé.
- **Bureau.** En capture locale, les fenêtres visibles font partie de la scène en A et en C. Avec **Bureau à distance**, ces modes ciblent une seule fenêtre. Les overlays tiers, le plein écran exclusif, les bureaux sécurisés, le HDR, les configurations multi-écrans ou multi-GPU et les écrans distants sont hors de la validation de ce poste.
- **Qualité.** Une sortie RGB modifiée prouve le traitement de l’image dans ce scénario. La netteté, la fidélité et l’agrément des déformations dépendent du contenu. Éviter la réinjection sur du texte dont la lecture exacte est nécessaire.

## Reproduction

Le dossier local de référence est `runs/sources-20261226-143346-140-29076`. Ses huit sous-dossiers contiennent chacun le journal d’ouverture de la source et le résultat de l’interface. Le code de test figure dans [source_test.hpp](../tests/source_test.hpp).

```powershell
$app = (Resolve-Path .\build\Release-ON\Release\DLSS5IT.exe).Path
.\tools\sources.ps1 -App $app -Source chart,animated,photo,text,win32,video,d3d,emulator -VideoWidth 1280 -Argument '--source-test'
.\tools\extra-sources.ps1 -App $app
python -B tools/report-matrix.py runs/sources-20261226-143346-140-29076 runs/extra-sources-20261226-150641-562-47324 -o runs/table-j6.md
```

La commande Python régénère les tableaux de cette exécution depuis les journaux archivés. Pour un nouvel essai, remplacer le nom du dossier par celui affiché par le pilote. Voir aussi la [préparation des sources et les contrôles du premier plan](SOURCES.md).
