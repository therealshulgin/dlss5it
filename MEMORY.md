# DLSS5IT · Mémoire de travail

**29 décembre 2026 · [Revue contradictoire du prototype NVIDIA](docs/reviews/f55fa91/README.md).** Sur `dev/native-dlssg` à `f55fa91`, neuf défauts reproduits et une décision à préciser pour l’INI SM86. Corriger d’abord la reprise après un pic de coût, la conservation de la réelle lors d’un changement de budget et le temps GPU incomplet dans Live. Les 21 tests existants passent. Les sondes complémentaires emploient des sources synthétiques, un modèle de substitution et, sur la 4090, la vraie génération NGX. Les journaux du ×2 fixe dans la cour et en déplacement confirment une activité après calibration. Aucun nouvel essai en jeu. Revue uniquement, aucun correctif de production ni publication.

**29 décembre 2026 · [2× fixe en 1080p interne](docs/VALIDATION.md#finals-x2).** THE FINALS en entraînement, RTX 4090, SM86 dans le banc, WGC et sortie 4K 60 Hz, une passe à 50 %. Choisir 2× fixe avec génération découplée seule. Cinq sauts face à la cour donnent 16,85 ms en médiane et 24,62 ms au p95 de l’acquisition au début du `Present` réel, contre 37,33 et 40,40 ms sur `2cedbb7`. Les 898 paires ont produit deux envois chacune. 836 ont les deux identifiants DXGI sur des rafraîchissements consécutifs. Le test clavier en regardant le sol est plus léger. Une coupure sur l’essai avec tir a imposé un réamorçage à 1×. Les essais de priorité haute ne montrent aucun gain reproductible et le code conserve la priorité normale. Prochains contrôles sur des rotations soutenues, avec mesure du délai clavier-écran. Aucune publication.

**29 décembre 2026 · [Délai et mouvements rapides](docs/VALIDATION.md#finals-motion).** RTX 4090, SM86 dans le banc, THE FINALS en entraînement, capture Windows et sortie 4K 60 Hz. Une passe à 50 % avec MFG adaptatif et génération découplée, budget automatique. Sur les sauts, 8,14 puis 9,90 ms de l’acquisition au début du Present réel, 17,51 ms sur le témoin `06a1d04` de la même session. À cette charge la sortie a conservé 1×. En 4K interne, 474 intermédiaires et aucun sur les 53 paires rapides contre 44 sur 49 auparavant. Reste à réduire le délai quand NGX interpole réellement, à tenir le p95 sous 20 ms et à mesurer la qualité en panoramique. Aucune publication.

**29 décembre 2026 · [MFG adaptatif et génération découplée](docs/VALIDATION.md#finals-adaptive).** Sur `dev/native-dlssg`, activer chaque option indépendamment dans Direct après avoir choisi NVIDIA ou SM86. Le budget désactivé reste automatique en adaptatif. En entraînement sur THE FINALS, 4090 avec SM86 et une passe à 50 % sur un écran 4K 60 Hz, les deux options donnent 37,4 images réelles/s et 40,7 envois DXGI/s. Délai médian de 26,8 ms de l’acquisition au début du Present réel. Le 2× fixe découplé augmente le débit à 52,1 envois/s avec 47,8 ms de délai. Prochaine mesure sur panoramiques continus avec témoin sans génération et mesure de l’affichage effectif. Aucun changement de version publique.

**29 décembre 2026 · [DLSS-G avec le focus dans le jeu](docs/VALIDATION.md#finals-ngx).** Sur `dev/native-dlssg`, Live utilise désormais [NGX D3D12 sur textures](docs/DLSS-G.md). La sortie laisse le clavier et la souris au jeu. THE FINALS en entraînement, RTX 4090 + SM86, capture Windows 4K à 60 Hz, une passe à 50 %. À 6×, 266 entrées avec 1 330 intermédiaires, 53,2 envois/s, médiane de 110,4 ms entre acquisition et appel de présentation de l’image réelle. À 2×, 45,0 ms sur les sauts. Déformations visibles à 6×. Garder la génération coupée pour la réactivité sur cet écran.

**Ancien chemin Streamline · THE FINALS.** [SM86 sur la 4090](docs/VALIDATION.md#finals-sm86) confirme les facteurs 2× à 6× avec le focus sur la sortie. Avec le clavier dans le jeu, 900 entrées donnent 900 présentations malgré les appels maintenus. À 6× avec la sortie active sur l’écran 60 Hz, environ 10 inférences/s et 99 ms de délai médian après acquisition. Le [comparatif Live](docs/LATENCE.md#finals-live-4090) recommande une passe à 50 % sans génération pour cette scène. Les deux séries donnent près de 60 images traitées/s en 1080p interne contre 26 en 4K. Garder le focus dans le jeu. Les DLL communautaires sont restées dans le dossier du banc.

**Témoin Streamline · RTX 4090 · [SM86 et focus en plein écran](docs/VALIDATION.md#sm86-4090-focus).** Avec le kit R3 dans le banc de test, la mire et Gate Run D3D12 confirment 2× à 6× quand la sortie reçoit le clavier. En 4K sans bordure à 60 Hz, chaque facteur retombe à 1× quand le jeu reçoit le clavier, puis revient au facteur choisi au retour du focus. Même constat sur capture du moniteur et capture de la fenêtre. Streamline indique `DLSS-G disabled: window not focused` même si le banc continue les soumissions.

**RTX 3080 Laptop · [Résultats R3](docs/VALIDATION.md#r3-3080).** La deuxième session confirme les facteurs fixes 2× à 6× sur mire et en Live avec une passe DLSS5, par partage GPU et capture Windows. Le journal confirme le moteur DLSS-G fourni avec SM86. Sur Orbit en 960 × 540, les 600 entrées Live mesurées atteignent le facteur demandé, pour 2 400 présentations signalées. Commencer à 4× sur cette scène. La cadence source passe de 30 à 24 puis 20 images/s entre 4× et 6× pour un débit de sortie stable autour de 120 présentations/s. Prochains essais sur le portable avec fréquence de l’écran relevée, cadence d’entrée variable, 1080p et mesure de latence. Le mode dynamique annoncé par le runtime reste à tester. Sur 4090 sans mod, R3 confirme 2× dans les trois séries.

**En local sur `dev/native-dlssg`.** [Prototype NVIDIA DLSS-G](docs/DLSS-G.md) dans Direct, activé à la compilation par `LENS_DLSSG`. L’exécutable de test manuel est `build/FG-Local/Release/DLSS5IT.exe`. Le modèle privé et Streamline restent dans deux dossiers distincts sous `local/`. Aucune publication. Sur la RTX 4090 sans SM86, une image supplémentaire autorisée, MFG dynamique indisponible. Garder les compteurs NVIDIA séparés des soumissions DXGI et des images visibles. Le lancement avec SM86 sur Ada est explicite et limité au processus via `DLSS5IT_SM86_ADA=1`. Les exécutables de diagnostic Streamline restent disponibles pour comparaison.

**Régression à surveiller.** Lorsque Streamline crée la file de présentation, utiliser aussi son proxy DXGI dès la création de la sortie, même quand la génération est désactivée. Le mélange avec une chaîne native a provoqué une violation d’accès au premier `Present`. Le banc `native-fg-live` démarre désormais désactivé et teste l’activation, la fermeture active, la réouverture et le retour à la source.

**Point de reprise du 28 décembre 2026.** La [version publique 1.4.1](https://github.com/therealshulgin/dlss5it/releases/tag/v1.4.1) intègre le changement de chargeur de `d2a46c4`. Elle accepte les variantes compatibles de `nvngx_dlssnr.dll` sans confirmation et sans catalogue de mods. Conserver le nom de fichier, le format x64 et les cinq fonctions NGX D3D12. L’empreinte et la signature servent au diagnostic. La [procédure](README.md#add-your-own-dll) s’applique aux sources et au ZIP. Le scénario `--variant-test` utilise une DLL incomplète générée par CMake dans le répertoire de test.

**Version précédente.** La [1.4](https://github.com/therealshulgin/dlss5it/releases/tag/v1.4) reste au commit `e470f08`. Les mesures du tableau du README comparent les modes et les pipelines de la 1.4.

**[Revue adverse terminée](docs/reviews/67e8c6f/README.md) sur `v1.3..67e8c6f`.** Les [correctifs et validations](docs/VALIDATION.md#correctifs-14) couvrent les six constats. Le shader est précompilé par FXC et prépare son pipeline avant acquisition. Le témoin tient compte de la correction et de l’acceptation de l’image. Une touche temporaire ne remplace plus la préférence. Le calcul du p50 exclut les brutes et l’attente d’une nouvelle source retire l’ancien aperçu. La protection de l’export PNG et les essais de reprise après refus restent fondés sur un refus simulé. Le journal des paires interrompues complète le CSV quand la série change.

**Prochaine étape — [validation sur sortie visible](ROADMAP.md#revue-1-4).** Vérifier les trois modes, les conflits réels de raccourcis, le bureau distant et les mouvements superposés. Les [mesures de régression](docs/reviews/67e8c6f/evidence/fixes-bade0d8.txt) utilisent Orbit, des mires et des doubles. Les mesures sur THE FINALS restent antérieures au découplage.

## Où reprendre

| Besoin | Point d’entrée |
|---|---|
| Essai manuel | `build/FG-Local/Release/DLSS5IT.exe` avec son adaptateur, `BUILD_TESTING=OFF`. Sur cette machine, le lanceur privé `runs/ngx-x2-1229/DLSS5IT-SM86/Start-SM86.cmd` active le mod dans la copie isolée. Voir les [commandes de validation](docs/DLSS-G.md). |
| Bancs instrumentés | `build/FG-Tests/Release/native-fg-focus.exe` pour les [essais NGX](docs/DLSS-G.md), `build/1.4-Tests/Release/DLSS5IT.exe` pour la 1.4, `BUILD_TESTING=ON`. Voir les [commandes de validation](docs/VALIDATION.md#version-1-4). |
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

Après la validation en jeu, reprendre les [jalons](ROADMAP.md#v2) 1.6 à 1.8. Le lot 1.5 reste écarté. La partie D3D12 de la 1.7 est déjà en essai dans la 1.4.
