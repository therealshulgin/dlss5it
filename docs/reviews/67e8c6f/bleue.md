# Revue indépendante bleue · 1.4

Périmètre `v1.3` (`3730237`) à `67e8c6f`, moteur et bancs compris. Quatre défauts reproduits et une limite de mesure. Le shader, le travailleur et le codec sont ceux de la révision examinée. Les résultats décrivent leur comportement sur les entrées indiquées. Aucune mesure de performances en jeu.

## Rejouer

Dans PowerShell 7.4+ x64 avec MSVC 2022 initialisé, depuis la racine du dépôt et avec `build/1.4-Tests/Release` compilé pour la révision examinée (`LENS_OPTICAL=1`).

```powershell
./docs/reviews/67e8c6f/probes/bleue/run.ps1
foreach ($test in 'preferences','app-profiles','diagnostics','synthesis') {
    & "./build/1.4-Tests/Release/$test-tests.exe"
    if ($LASTEXITCODE) { throw $test }
}
```

Le [script](probes/bleue/run.ps1) extrait dans `build/review-bleue14` les fragments C++ cités et compile la [sonde](probes/bleue/blue.cpp) avec `render.lib` et `images.lib`. Le code du travailleur provient de `src/studio.cpp` via la fixture de `tests/live_worker_tests.cpp`. Seul le présentateur factice reçoit un compteur et un déclencheur de gel. Les [résultats expurgés](evidence/bleue.txt) des deux exécutions de la sonde sont identiques. Les lignes B1 à B5 et C1 identifient les essais. Les quatre témoins existants passent.

Windows x64, D3D12 hors écran, Release. Aucune capture WGC, texture partagée entre processus, fenêtre de jeu, DLL privée, inférence réelle ou présentation DXGI. B2 et B5 utilisent une entrée synthétique 128 × 96, un modèle de substitution avec contrôle de la fin des passes et un présentateur en mémoire. Les autres essais emploient des textures locales ou des données en mémoire. Aucune conclusion sur les pixels effectivement visibles à l’écran.

## B1 · Un mobile en diagonale perd plus de la moitié de sa surface

**Reproduction GPU.** Interpoler deux textures RGBA8 de 128 × 128 avec `Synthesis::interpolate`. Sur fond rouge 14, un carré de 8 × 8 de rouge 236 part de (48,48) et se déplace de (+12,+12) ou (+12,−12). Donner le champ arrière exact sur la grille 64 × 64, nul sur le fond et valant (−6,∓6) sur le carré final. Il s’agit d’un champ de mouvement, aucun modèle ne reçoit cette taille. Masquer les quatre premières lignes où le vert change de 40 à 180.

**Résultat.** À mi-parcours, on attend 64 pixels rouges à 236, décalés de six pixels par axe. Dans chaque sens, 36 prennent la couleur du fond aux facteurs 2×, 4× et 6×. Les positions entières à 3× sont aussi touchées. Sur un carré de 26 × 26 ou une barre verticale de largeur 8 en mouvement horizontal, aucune erreur aux positions entières. Les quinze fractions conservent le HUD antérieur, y compris à 5× où seule la zone protégée est comparée. Le champ est fourni, la précision des estimateurs en jeu n’est pas évaluée.

**Cause et suite.** Dans `src/synthesis.cpp:98-132`, sur le fond identique aux deux extrémités, `fixedError` est nul. La recherche diagonale reste bloquée et ne couvre qu’un rayon de huit cellules. Rechercher aussi des candidats diagonaux proches quand les deux fonds coïncident, puis valider le support projeté, les couleurs des deux extrémités et les empreintes des masques. Dans `movingForeground` de `tests/synthesis_tests.cpp`, lever l’exclusion du carré de largeur 8 en diagonale et conserver le témoin de détail fixe.

## B2 · Le témoin DLSS5 ON peut s’allumer sur la source brute

**Reproduction du prédicat.** Activer le découplage à une passe et retenir la première passe. Sur les états réellement publiés par le travailleur, exécuter la ligne `const bool on` de `Panel::tick` (`src/app.cpp:630`) avec le témoin activé, puis `showIndicators`. L’essai suppose une sortie active, courante, visible et stable. Il évalue les trois valeurs de `ViewMode` sans créer de fenêtre. La lecture GPU vérifie le premier pixel.

**Résultat.** Le [guide](../../STUDIO.md#indicateurs) attend la première image traitée. À froid, une capture distincte, zéro calcul récupéré, `corrected=0`, pixel brut 64, mais décision ON en suivi et plein écran. Libérer la passe sur l’image fixe donne le pixel corrigé 91 et la décision ON attendue. Retenir la suivante jusqu’à la douzième capture reproduit ON sur le pixel brut 75, après plus de 150 ms entre les horodatages des captures. La fenêtre flottante reste à OFF. À 50 %, la taille interne exacte 64 × 64 impose le repli sans nouvelle passe et OFF. La reprise à 100 % rétablit la correction, puis la désactivation éteint le témoin.

**Correctif et test.** `livePasses` décrit la longueur de chaîne demandée. Ajouter à la décision du témoin `(!state.decoupled || state.corrected)`, indépendamment du compteur de performances. Extraire cette décision et tester les six états B2 dans les trois modes. Vérifier ensuite séparément le dessin Win32 et la diffusion du bureau.

## B3 · Le banc de cadence attribue un âge nul aux captures brutes

**Reproduction CPU.** Exécuter le corps de `RateSmoke::report` de `tests/rate_smoke.hpp:165-250` sur cinq lignes synthétiques distinctes et acceptées, en phase `fast`. L’âge est la différence entre les horodatages de la capture courante et de celle fournie au calcul. Injecter trois corrections de 20, 40 et 60 ms, suivies de deux lignes brutes.

**Résultat.** Le journal retourne `correctionAgeP50=20` au lieu de 40 ms. Avec deux corrections à 20 et 40 ms sur cinq captures, il retourne zéro. La sonde conserve pour ce dernier témoin le rang inférieur du banc, soit 20 ms sur deux valeurs, alors que la médiane usuelle serait 30 ms. Avec cinq corrections à 20, 40, 60, 80 et 100 ms, le résultat de 60 ms est exact. Cette preuve concerne le rapport de cadence. Le CSV du panneau laisse l’âge vide sur le brut et la série historique entièrement corrigée ne subit pas ce biais.

**Correctif et test.** Filtrer `f.corrected` avant le percentile d’âge, garder les zéros exacts sur source fixe, afficher la couverture et une valeur absente sans correction. Ajouter un cas mixte impair, un cas pair avec convention explicite, un résultat exact et un bloc tout brut.

## B4 · Un conflit au retour peut remplacer le raccourci global

**Reproduction avec refus injecté.** Charger une association synthétique dont le raccourci est F8 avec Ctrl + Alt + E comme préférence globale. En capture supposée active, délier le profil ou quitter sa cible. Le double de `bindEffect` refuse uniquement la reprise de Ctrl + Alt + E. Exécuter `applyAppProfile` et `savePreferences` extraits de `src/profile_controls.hpp:11-25` et `src/app.cpp:357-381`. Relire réellement le fichier v8 isolé. Aucune réservation de touche Windows.

**Résultat.** Garder F8 pendant le conflit respecte la reprise annoncée. Au redémarrage, la préférence globale devrait rester Ctrl + Alt + E. Or le fichier contient F8 dans les deux scénarios. Sans conflit, les deux retrouvent Ctrl + Alt + E. `AppProfiles::select` ou `unlink` a déjà retiré `baseline_` quand `tryShortcut` substitue la touche précédente. `forDisk` n’isole donc plus ce repli. La reproduction concerne le chemin de sauvegarde après un refus, sans mesurer la fréquence réelle des conflits.

**Correctif et test.** Distinguer la touche provisoirement réservée de la préférence globale à rétablir. Préserver la préférence au prochain enregistrement automatique jusqu’à un choix explicite. Rejouer les quatre combinaisons B4, y compris une modification indépendante des indicateurs, une fermeture et une réouverture.

## B5 · Limite de rapprochement entre les compteurs et les lignes du CSV

**Essai borné.** Source synthétique à intervalles de 100 ms, 6×, budget désactivé. Après une paire de chauffe, envoyer `Task::Freeze` lors de l’acceptation du premier intermédiaire par le présentateur factice. Sans gel, cinq intermédiaires acceptés sont comptés dans l’état et dans les lignes. Avec gel, l’état en compte un et quatre créneaux annulés. Les lignes récupérées par `takeMeasurements` en comptent zéro dans les deux colonnes.

**Portée.** `src/studio.cpp:934-939` quitte l’itération avant l’appel final. Le [contrat des lignes](../../PIPELINE.md) restreint explicitement le CSV aux itérations atteignant cet appel. Ce résultat explique un écart possible et ne prouve aucune perte à l’écran. Si une comptabilité exhaustive est requise, ajouter un relevé distinct des itérations interrompues, sans inventer d’appel final ni inclure ces lignes dans les percentiles. Le témoin et le gel B5 doivent alors réconcilier acceptations et annulations séparément.

## Témoins et limites restantes

- C1 contrôle 200 décisions par combinaison de Auto et 2× à 6× avec budgets désactivé, 8, 20 et 100 ms. Entrées synthétiques de 100 ms, écran simulé à 60 Hz, coût fourni de 1,5 ms. À 6×, le dernier plan laisse respectivement 5, 0, 1 et 5 intermédiaires. Aucun dépassement calculé. Cela ne mesure aucune latence réelle.
- Les témoins existants couvrent notamment les migrations v1 à v7, la validation v8, les raccourcis et libellés, les profils illisibles, les écritures refusées, les horloges exclues du CSV et les bords de HUD. Aucun défaut supplémentaire constaté sur ces scénarios.
- Restent à qualifier la fréquence des artefacts avec mouvement estimé, le dessin réel du témoin et du panneau FR/EN, le conflit Windows pendant la reprise, la diffusion à distance et les erreurs des DLL réelles. Aucun de ces points n’est déclaré reproduit.
