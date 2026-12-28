# DLSS5IT · Mémoire de travail

**Point de reprise du 28 décembre 2026.** La branche locale `dev/1.4` contient la préversion **1.4**. Le dernier changement du moteur est `67e8c6f`. La version publique de référence reste `v1.3` (`3730237`). La 1.4 reste locale, sans publication GitHub.

**[Revue adverse terminée](docs/reviews/67e8c6f/README.md) sur `v1.3..67e8c6f`.** Deux examens indépendants et deux contre-revues. Les [essais avant/après](docs/reviews/67e8c6f/essais.md) modifient seulement des copies sous `build/`. Le moteur et les tests existants restent inchangés. Le [rapport du 27 décembre](docs/reviews/2d2b5da/README.md) et ses [correctifs](docs/VALIDATION.md#stabilite) concernent la révision précédente.

**Prochaine étape — [correctifs de la 1.4](ROADMAP.md#revue-1-4).** Commencer par le raccourci global écrasé en cas de conflit (B4), le témoin ON sur la source brute (B2) et les petits mobiles en diagonale (B1). Les deux variantes du shader laissent des erreurs. Puis traiter le premier usage de l’interpolation (A1), le p50 d’âge incluant les captures brutes (B3) et l’état périmé pendant l’attente d’une nouvelle cible (R1). R3 et B5 décrivent une même limite du CSV. Le refus temporaire R2 reste à établir sur DXGI réel.

## Où reprendre

| Besoin | Point d’entrée |
|---|---|
| Essai manuel | `build/1.4-Local/Release/DLSS5IT.exe` avec son adaptateur, `BUILD_TESTING=OFF` |
| Bancs instrumentés | `build/1.4-Tests/Release/DLSS5IT.exe`, `BUILD_TESTING=ON`. Voir les [commandes de validation](docs/VALIDATION.md#version-1-4). |
| Configuration | Windows 11 x64, MSVC 2022, Release, RTX 4090, pilote 621.01, écran 60 Hz. NGX, Studio, Optical Flow, ReShade et Vulkan activés à la compilation. |
| Réglages | [Préférences v8](docs/STUDIO.md) et [profils facultatifs](docs/PROFILS.md). La migration lit les formats 1 à 7 et préserve les anciens fichiers. |

Dans un terminal développeur avec CMake disponible, recompiler séparément les deux répertoires déjà configurés. Le script général [build.ps1](tools/build.ps1) utilise un autre répertoire de sortie.

```powershell
cmake --build build/1.4-Tests --config Release --parallel 1
ctest --test-dir build/1.4-Tests -C Release --output-on-failure
cmake --build build/1.4-Local --config Release --parallel 1
```

## État du moteur

- [Rendu découplé](src/neural_stream.hpp) — une session de modèle, deux files D3D12 sur le même périphérique et un calcul en cours. La bascule réutilise la session après clôture. Le réglage **GPU asynchrone** concerne le recouvrement CPU pendant la soumission finale et reste indépendant.
- [Reprojection](src/anchor_motion.hpp) — associer la capture d’origine du calcul terminé à la capture courante. Sur une source animée, une correction de plus de 150 ms est écartée. Une source fixe peut recevoir son résultat exact sans nouvelle capture. La demi-cadence et l’historique neuronal entre captures sont suspendus en découplé. Gel, boucle et comparaison utilisent la voie synchrone.
- [Génération](docs/CADENCE.md#rendu-decouple) — interpolation D3D12 locale, Auto ou plafond 2× à 6×. Le budget facultatif de 8 à 100 ms démarre à 20 ms quand on l’active. La génération peut céder la place à une capture récente. DLSS-G, NvFRUC et RIFE/TensorRT restent à évaluer.
- [Profondeur](docs/PROFONDEUR.md) — la carte estimée atteint le modèle. Aucun changement de sortie FP16 observé sur les trois scènes contrôlées. Conserver le témoin constant. Rendu découplé, budget MFG et profondeur estimée restent désactivés par défaut.

## Ce que les mesures permettent de conclure

- [Orbit marqué](docs/PIPELINE.md#orbit-decouple) — à une passe, le découplage réduit le délai entre les deux appels à `Present`. Le p95 Windows reste supérieur à 20 ms. La correction utilisée date généralement d’une capture. Comparer également sa couverture et son âge.
- [Orbit à cinq passes](docs/CADENCE.md#validation-14) — le modèle a terminé 50 calculs pour 100 captures corrigées. Les 60,15 captures/s mesurées décrivent le débit du lecteur.
- [THE FINALS](docs/LATENCE.md#jeux-reels) — les essais visibles en suivi Windows précèdent le découplage. La prochaine comparaison en jeu se fera à 50 % sur la même sortie 4K, sans changer les réglages du jeu, avec les phases `off,50,decoupled,budget`. La qualité en mouvement, le bureau distant et les écrans rapides restent à qualifier.

Après correction et revalidation de la 1.4, reprendre les [jalons](ROADMAP.md#v2) 1.6 à 1.8. Le lot 1.5 reste écarté. La partie D3D12 de la 1.7 est déjà en essai dans la 1.4.
