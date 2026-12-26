# DLSS5IT

Une lentille Windows pour appliquer **DLSS 5 Neural Rendering** à une zone du bureau et observer comment l’image évolue quand le modèle retraite sa propre sortie.

**Version locale du 26 décembre 2026** · Le laboratoire interactif et la lentille Windows fonctionnent sur RTX 4090. Le direct permet de choisir **1 à 100 passes par image**. Le dépôt ne fournit ni modèle ni bibliothèque NVIDIA.

## Essayer la lentille

Sur la machine de test déjà configurée, ouvrir `build/Release-ON/Release/DLSS5IT.exe`. Dans **Lentille en jeu → Source**, choisir le jeu fenêtré ou sans bordure. Cliquer sur **Suivre la fenêtre** puis **Jouer**. La lentille suit la zone cliente pendant les déplacements et s’ajuste automatiquement après un redimensionnement. Les clics atteignent le jeu.

**Ctrl + Alt + L** rappelle le panneau et **Ctrl + Alt + X** arrête la capture. Pour traiter une simple zone du bureau, choisir **Cadre libre** dans la liste des sources.

Choisir **10×** dans **Passes par image** ou ajuster le curseur. Une fois le cadre verrouillé, **Ctrl + Alt + Page haut** ajoute une passe et **Ctrl + Alt + Page bas** en retire une. Chaque nouvelle capture amorce sa propre série.

**Ctrl + Alt + C** envoie l’image brute au laboratoire. Choisir **Lancer** pour atteindre dix passes, puis glisser le séparateur. **Boucle** continue jusqu’à la pause. [Installation, raccourcis et limites](docs/STUDIO.md).

| Pour… | Ouvrir |
|---|---|
| Comprendre les choix techniques, les trois modes d’affichage et les expériences | [Dossier technique](docs/TECHNIQUE.md) |
| Suivre le développement, ses dépendances et ses critères de validation | [Feuille de route](ROADMAP.md) |
| Examiner les effets sur une capture de jeu et une photo | [Corpus et mesures J2](docs/CORPUS.md) |
| Identifier la bonne DLL locale | [Inventaire et empreintes](docs/TECHNIQUE.md#inventaire) |
| Comparer dix passes dans des conditions reproductibles | [Protocole expérimental](docs/TECHNIQUE.md#protocole) |
| Consulter le détail du premier jalon | [Premier lot de travail](ROADMAP.md#premier-lot) |

## Lancer une série locale

Après la [configuration du banc](docs/BANC.md), lancer cette commande dans PowerShell 7, puis ouvrir le fichier `comparaison.html` indiqué à la fin.

```powershell
.\tools\lab.ps1 -Scene canal -Passes 10
```

[Explorer 100 passes, ajuster la force ou utiliser son propre PNG](docs/BANC.md#laboratoire).

## Deux usages

- **Direct** · Suivre une fenêtre de jeu ou traiter une zone du moniteur avec un cadre libre, déplaçable et extensible à tout l’écran.
- **Laboratoire** · Figer une image, pousser les réglages, avancer passe par passe, comparer avec l’original et exporter le PNG sélectionné. En boucle continue, régler la part de la sortie précédente réinjectée à chaque étape. Le banc en ligne de commande permet d’exporter toute la séquence.

## Première mesure

Une passe de DLSS-NR sur deux scènes de 512 × 512 pixels prend environ 2,26 ms GPU après chauffe, hors capture et transferts. Les cinq répétitions d’une même scène donnent un écart RGB nul. [Résultats et protocole](docs/BANC.md).

## Dépôt local

Le projet cible Windows x64, C++20, CMake, Direct3D 12, HLSL et Dear ImGui. Les fichiers privés restent hors du suivi Git. Les entrées de test personnelles vont dans `local/`, les résultats dans `runs/` et les compilations dans `build/`. Conserver les archives tierces à leur emplacement d’origine.
