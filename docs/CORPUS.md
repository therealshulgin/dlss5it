# J2 · Dix passes sur un jeu, une photo et une mire

[Banc d’essai](BANC.md#laboratoire) · [Protocole T0 à T4](TECHNIQUE.md#protocole) · [Feuille de route](../ROADMAP.md#j2)

Le 26 décembre 2026, sur RTX 4090, **la réinjection a délavé le code couleur des points de vie de Wesnoth**. Le nombre reste lisible à la dixième passe. La photo monochrome se colore légèrement et le jaune de la mire vire au crème. Sur ces trois images fixes, aucun objet inventé ni changement de texte n’a pu être identifié avec certitude jusqu’à la passe 10.

## Premières altérations

Comparaison visuelle des PNG à taille native en T2, avec remise à zéro de l’historique à chaque passe. Les mesures locales portent sur les valeurs RGB 8 bits des PNG exportés. Les coordonnées désignent le coin supérieur gauche de chaque zone, depuis (0, 0) en haut à gauche de l’image.

| Zone observée | Première différence | Évolution et degré de certitude |
|---|---|---|
| Wesnoth, « 33/39 » sous « PV » à (965, 249), 41 × 13 px | Dès la passe 1, le vert perd en saturation. | **Passe 7**, première perte de plus de la moitié des pixels nettement verts. On passe de 137 à l’origine à 128 à la passe 1, 75 à la passe 6, 45 à la passe 7 et 6 à la passe 10. Perte du repère coloré certaine. |
| Curiosity, ciel à (380, 70), 40 × 20 px | **Passe 1**, assombrissement visible. La moyenne RGB passe de (235, 235, 235) à (225, 225, 225), arrondie à l’unité. | À la passe 10, elle atteint (142, 143, 145). Assombrissement certain. Aucun changement de contenu observé dans le ciel jusqu’à 10. |
| Curiosity, roue à (650, 490), 95 × 85 px | Dès la passe 1, l’écart maximal entre rouge et bleu passe de 0 à 2 niveaux. Il atteint 10 pour la première fois à la **passe 4**. | À la passe 10, cet écart atteint 17 niveaux. Apparition de couleur certaine. La teinte brune reste discrète et sa première apparition perceptible est incertaine. |
| Mire, bande jaune à (81, 110), 30 × 30 px | **Passe 1**, la bande pâlit. La moyenne RGB passe de (255, 255, 0) à (244, 243, 34). | À la passe 10, elle atteint (202, 214, 144). Désaturation certaine. Les deux inscriptions « DLSS5IT » restent lisibles. |

Un pixel compte comme nettement vert si `G > max(R, B) + 40`. Avec historique conservé et réinjection (T4), le premier passage sous la moitié se produit aussi à la passe 7, avec 49 pixels verts. Ce seuil choisi pour comparer la lisibilité de l’interface dépend de la zone et de la couleur du texte.

## Reproductibilité

Le banc a exécuté six processus indépendants, deux par entrée. Chaque manifeste indique une fin normale, 40 évaluations et un code de sortie nul, soit **240 évaluations** au total. Chacune des quatre séries contient 11 images numérotées de 0 à 10 et 10 lignes de mesures. Les indicateurs de remise à zéro du CSV concordent avec le protocole.

Les empreintes SHA-256 de `source.png`, du témoin `control.png` et de toutes les passes 0 coïncident pour chaque entrée. Les premières sorties de T1 à T4 sont identiques. Les dix sorties de T1 sont identiques et leur écart flottant à la passe précédente est nul dès la passe 2. Le second lancement reproduit **132 PNG numérotés sur 132** à l’octet près.

Écart absolu moyen des composantes RGB à l’original, mesuré avant export en PNG, à la passe 10. La colonne T1 donne aussi la valeur commune de la première passe.

| Image | T1 · original | T2 · réinjection | T3 · original avec historique | T4 · réinjection avec historique |
|---|---:|---:|---:|---:|
| Wesnoth | 0,01754 | 0,10209 | 0,01754 | 0,10021 |
| Curiosity | 0,01340 | 0,11227 | 0,01499 | 0,11298 |
| Mire | 0,02077 | 0,10991 | 0,02085 | 0,10528 |

Pilote 621.01, build Release, RGBA16F SDR, profondeur constante 0,5 et mouvement nul. Intensité, tonalité, structure et masque à 1, style 0. Aucun gain supplémentaire. Ces essais utilisent la [DLL communautaire locale](TECHNIQUE.md#inventaire) dont le contrôle Authenticode indique `HashMismatch`.

| Dossiers sous `runs/` | Première exécution | Répétition |
|---|---|---|
| Wesnoth | `lab-20261226-105724-476-60288` | `lab-20261226-105818-981-45632` |
| Curiosity | `lab-20261226-105733-777-60288` | `lab-20261226-105828-239-45632` |
| Mire | `lab-20261226-105742-973-60288` | `lab-20261226-105837-467-45632` |

Révision de travail `9f95c39ab9e0b7c46d46390f6f0471e1cacb15f6`. Les deux premières exécutions, Wesnoth et Curiosity, précèdent les modifications signalées par le suffixe `-dirty` des quatre autres manifestes. Les six lancements ont utilisé les mêmes binaires, avec les empreintes SHA-256 suivantes.

| Fichier | SHA-256 |
|---|---|
| `lens-bench.exe` | `DA371D468957545043E62BABEAEF90EC68DE4ABE00A99C20F9EF0548784CAF81` |
| `lens-nvngx.dll` | `88F88055AFA44B471A34E0A813DF0995138A84F24613D25F3AC1CFA26116FA9E` |
| `nvngx_dlssnr.dll` | `8270B350CD82DE5CE89806872CDD6B6A9249B80836B91BBEB3573470744CC206` |

## Rejouer les trois entrées

Utiliser les PNG originaux à leur taille native. Les images et les résultats restent hors Git. Les empreintes ci-dessous portent sur les téléchargements intacts. Dans chaque manifeste, `source_sha256` porte sur le fichier `source.png` réencodé par le banc.

- [The Battle for Wesnoth 0.9.1](https://commons.wikimedia.org/wiki/File:Wesnoth_full_combat.png), capture de Neofutur, graphismes des auteurs du jeu, GPL v2 ou ultérieure. [PNG de 1 024 × 768](https://upload.wikimedia.org/wikipedia/commons/1/14/Wesnoth_full_combat.png) à conserver sous `local/corpus/wesnoth.png`. SHA-256 `A9FCD9224A33D1B1BD24597F3AE082F55EC453629E8355310BFFAA546CC0D09D`.
- [Paysage martien depuis Curiosity, PIA15987](https://commons.wikimedia.org/wiki/File:Landscape-MarsCuriosity.png), NASA/JPL-Caltech, domaine public aux États-Unis selon Wikimedia Commons. [PNG de 1 024 × 930](https://upload.wikimedia.org/wikipedia/commons/4/4d/Landscape-MarsCuriosity.png) à conserver sous `local/corpus/curiosity.png`. SHA-256 `0E659E474FCB324D1FFB189711BD273C4D66AC53F24D5003B4B7949CC110155D`.
- Mire interne `chart`, 512 × 512. SHA-256 du PNG généré `6D0364EA944CF9B963826226F54FA89344C444F576DED8DCD2B3BF3AEA3AAA4D`.

Avec le [banc Release et le modèle local](BANC.md), lancer deux fois ce bloc depuis la racine du dépôt sous PowerShell 7.

```powershell
.\tools\lab.ps1 -Png .\local\corpus\wesnoth.png -Passes 10 -NoHtml
.\tools\lab.ps1 -Png .\local\corpus\curiosity.png -Passes 10 -NoHtml
.\tools\lab.ps1 -Scene chart -Passes 10 -NoHtml
```
