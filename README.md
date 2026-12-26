# DLSS5IT

Une lentille Windows pour appliquer **DLSS 5 Neural Rendering** à une zone du bureau et observer comment l’image évolue quand le modèle retraite sa propre sortie.

**État au 26 décembre 2026** · Conception documentée. Le dépôt est local. Il ne contient encore ni application exécutable ni bibliothèque NVIDIA. La première évaluation sur la RTX 4090 reste à faire.

| Pour… | Ouvrir |
|---|---|
| Comprendre les choix techniques, les trois modes d’affichage et les expériences | [Dossier technique](docs/TECHNIQUE.md) |
| Suivre le développement, ses dépendances et ses critères de validation | [Feuille de route](ROADMAP.md) |
| Identifier la bonne DLL locale | [Inventaire et empreintes](docs/TECHNIQUE.md#inventaire) |
| Comparer dix passes dans des conditions reproductibles | [Protocole expérimental](docs/TECHNIQUE.md#protocole) |
| Démarrer le premier essai | [Premier lot de travail](ROADMAP.md#premier-lot) |

## Deux usages

- **Direct** · Poser la lentille sur une photo, un film ou un jeu fenêtré. Déplacer le cadre, le verrouiller pour laisser passer les clics ou étendre l’effet à tout l’écran.
- **Laboratoire** · Figer une image, pousser les réglages, avancer passe par passe, comparer avec l’original et exporter la séquence. En boucle continue, régler la part de la sortie précédente réinjectée à chaque étape.

## Premier résultat attendu

Sur la RTX 4090, obtenir un original et une sortie DLSS-NR distincte sur une image texturée, avec le résultat de l’appel au modèle et le coût GPU. Une fois cette preuve acquise, lancer les séries témoin et récursive de dix passes. Le débit en direct sera mesuré séparément.

## Dépôt local

Le code visera Windows x64, C++20, CMake, Direct3D 12, HLSL et Dear ImGui. Les fichiers privés restent hors du suivi Git. Les futures entrées de test personnelles iront dans `local/`, les résultats dans `runs/` et les compilations dans `build/`. Conserver les archives tierces à leur emplacement d’origine.
