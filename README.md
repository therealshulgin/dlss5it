# DLSS5IT

Une lentille Windows pour appliquer **DLSS 5 Neural Rendering** à une zone du bureau et observer comment l’image évolue quand le modèle retraite sa propre sortie.

**État au 26 décembre 2026** · Le banc d’images fixes fonctionne sur RTX 4090. La lentille Windows reste à développer. Le dépôt ne fournit ni modèle ni bibliothèque NVIDIA. [Compiler et lancer le banc](docs/BANC.md).

| Pour… | Ouvrir |
|---|---|
| Comprendre les choix techniques, les trois modes d’affichage et les expériences | [Dossier technique](docs/TECHNIQUE.md) |
| Suivre le développement, ses dépendances et ses critères de validation | [Feuille de route](ROADMAP.md) |
| Identifier la bonne DLL locale | [Inventaire et empreintes](docs/TECHNIQUE.md#inventaire) |
| Comparer dix passes dans des conditions reproductibles | [Protocole expérimental](docs/TECHNIQUE.md#protocole) |
| Consulter le détail du premier jalon | [Premier lot de travail](ROADMAP.md#premier-lot) |

## Lancer une série locale

Après la [configuration du banc](docs/BANC.md), lancer cette commande dans PowerShell 7, puis ouvrir le fichier `comparaison.html` indiqué à la fin.

```powershell
.\tools\lab.ps1 -Scene canal -Passes 10
```

[Explorer 100 passes, ajuster la force ou utiliser son propre PNG](docs/BANC.md#laboratoire).

## Deux usages visés

- **Direct** · Poser la lentille sur une photo, un film ou un jeu fenêtré. Déplacer le cadre, le verrouiller pour laisser passer les clics ou étendre l’effet à tout l’écran.
- **Laboratoire** · Figer une image, pousser les réglages, avancer passe par passe, comparer avec l’original et exporter la séquence. En boucle continue, régler la part de la sortie précédente réinjectée à chaque étape.

## Première mesure

Une passe de DLSS-NR sur deux scènes de 512 × 512 pixels prend environ 2,26 ms GPU après chauffe, hors capture et transferts. Les cinq répétitions d’une même scène donnent un écart RGB nul. [Résultats et protocole](docs/BANC.md).

## Dépôt local

Le projet cible Windows x64, C++20, CMake, Direct3D 12, HLSL et Dear ImGui. Les fichiers privés restent hors du suivi Git. Les entrées de test personnelles vont dans `local/`, les résultats dans `runs/` et les compilations dans `build/`. Conserver les archives tierces à leur emplacement d’origine.
