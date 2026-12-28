# Protocole d’arbitrage · 67e8c6f

[Décision de la revue](README.md) · [Rapport rouge](rouge.md) · [Rapport bleu](bleue.md)

Les essais modifiés compilent leurs variantes dans `build/`. Les sondes lisent le code de la révision indiquée. Rejouer sur cette révision avec les fichiers de revue disponibles et le tag `v1.3`. Une autre révision peut invalider les substitutions. Aucune variante n’est intégrée aux binaires destinés à l’utilisateur.

## Six essais avant et après

| Essai | Témoin | Variante de travail | Limite de la démonstration |
|---|---|---|---|
| B1 · translations de 12 pixels sur les deux axes | Sur la grille réduite, 36 pixels manquants sur 64 à mi-parcours. 58 manquants avec le seul fichier `synthesis.cpp` de 1.3. | Chercher les diagonales aux rayons 3, 1, 5 et 8 sans le seuil de couleur ramène le nombre à zéro au milieu. À 4× il reste 22 erreurs cumulées sur les trois positions par direction. Aux huit rayons de 1 à 8, il en reste deux. | Les tests de synthèse existants passent sur la première variante. Retirer seulement le seuil échoue à demi-échelle dans la [contre-épreuve](evidence/contre-bleu.txt). La recherche exhaustive a un coût à mesurer. Aucune de ces variantes ne suffit. |
| B2 · démarrage et expiration | En suivi et plein écran, décision ON sur les valeurs brutes 64 puis 75. | Exiger une correction lorsque le rendu est découplé donne OFF sur les deux valeurs et ON sur les résultats exacts 91 puis 93. | Même état de sortie supposé visible et stable. Le dessin Win32 reste à contrôler. |
| B3 · percentile d’âge | 20 ms sur trois corrections et deux brutes, 0 ms sur deux corrections et trois brutes. | En excluant les brutes, 40 et 20 ms respectivement. L’essai utilise le rang inférieur du banc sur deux valeurs. | Conserver les corrections exactes d’âge zéro. Prévoir un affichage explicite en l’absence de correction. |
| B4 · conflit au retour | F8 reste en service et se retrouve dans les préférences lorsque la touche globale est refusée. | Mémoriser la touche demandée avant substitution rétablit Ctrl + Alt + E sur disque pour le départ et la dissociation, F8 restant actif. | Le refus est simulé. La variante ne gère pas encore la décision ultérieure de l’utilisateur ou une succession de conflits. |
| R1 · attente d’une cible | Au bout de 140 lectures à vide, génération 0 et ancien aperçu. | Publier juste après `forgetInput()` donne génération 1, aucune première image ni correction et aucun ancien aperçu, puis pixel 92 à la reprise. | Isoler également les compteurs qui doivent être remis à zéro. L’essai porte sur l’API du travailleur. |
| A1 · première interpolation | 84,27 / 82,80 / 85,23 ms, zéro intermédiaire envoyé sur la paire observée. | Construire `Synthesis::Impl` à la création de `Synthesis` donne 18,97 / 18,07 / 18,22 ms avec un intermédiaire dans chaque essai. | Ce déplacement de coût ralentirait aussi le démarrage sans interpolation. Aucun gain global mesuré. |

[Résultats B1–B4 et R1](evidence/variants.txt) · [Script de comparaison](probes/arbitrage/variants.ps1) · [Résultats A1](evidence/cold.txt) · [Sonde A1](probes/arbitrage/cold.cpp) · [Construction A1](probes/arbitrage/replay.ps1).

### A1 · Ce que l’on chronomètre

Le [banc existant](../../../tests/live_worker_tests.cpp#L401) accepte déjà la perte du premier créneau et vérifie la paire chaude. La sonde réutilise le travailleur réel, deux textures de 128 × 96, un modèle de substitution et un récepteur en mémoire. Chaque essai démarre un processus. Les horodatages synthétiques sont espacés de 33,33 ms, avec un plafond 2× et un écran de référence à 60 Hz. Le budget de 20 ms autorise un créneau une fois l’acquisition terminée. Les captures déjà disponibles interrompent la génération aux images 2 et 3. La quatrième est la première sans concurrence.

`after_ms` va de [la fin de l’acquisition](../../../src/studio.cpp#L718) au [début de l’appel de présentation de l’extrémité](../../../src/studio.cpp#L1033). Il inclut la préparation de l’intermédiaire, son envoi simulé éventuel et l’attente du créneau. Le coût du dernier envoi est exclu. La [création différée](../../../src/synthesis.cpp#L216) regroupe descripteurs, signature racine, compilation HLSL et création du pipeline. Les mesures ne séparent pas ces coûts.

À 8 ms, aucun créneau n’est planifié. À 100 ms, la création différée tient dans le budget mais manque le créneau de 16,67 ms. Sans budget, le premier essai intervient dès l’image 2. À chaud, une mesure de la variante atteint 20,10 ms sous budget de 20 ms. Le budget guide la planification et ne borne pas les appels déjà engagés. Les deux équipes ont validé cette interprétation à la lecture des relevés.

### Perte simulée et reprise

La [sonde](probes/arbitrage/loss.cpp) retient la première passe sur 100 dans le substitut. Son [script](probes/arbitrage/loss.ps1) expose uniquement la branche de perte simulée déjà présente dans `studio.cpp` et la déclenche depuis le banc. Après prise en compte du signal, libérer la passe, constater l’arrêt de la capture et vérifier soit la fermeture directe, soit une réinitialisation puis une capture synchrone à une passe. Les [quatre essais](evidence/loss.txt) s’arrêtent après la première passe et les deux reprises donnent le pixel 92. L’appareil D3D12 reste fonctionnel pendant l’essai. Cela ne couvre ni une clôture bloquée par le pilote ni une panne matérielle.

## Reproduction locale

Depuis la racine dans Developer PowerShell x64 avec MSVC 2022 et PowerShell 7.4 ou ultérieur. Les deux équipes utilisent les bibliothèques de `build/1.4-Tests`. L’arbitrage utilise également une compilation distincte. Préparer les [dépendances de construction](../../../README.md) et les en-têtes Vulkan locaux.

```powershell
git diff --exit-code 67e8c6f -- src tests tools CMakeLists.txt
foreach ($build in 'build/1.4-Tests','build/review-67e8c6f') {
    cmake -S . -B $build -G 'Visual Studio 17 2022' -A x64 -DLENS_NGX=ON -DLENS_STUDIO=ON -DLENS_OPTICAL=ON -DLENS_RESHADE=ON -DLENS_VULKAN=ON "-DLENS_VK_ROOT=$PWD/local/vulkan" -DBUILD_TESTING=ON
    if ($LASTEXITCODE) { throw 'Configuration' }
    cmake --build $build --config Release --parallel 1
    if ($LASTEXITCODE) { throw 'Compilation' }
}
ctest --test-dir build/review-67e8c6f -C Release --output-on-failure
$probes='docs/reviews/67e8c6f/probes'
& "$probes/rouge/replay.ps1"
& "$probes/bleue/run.ps1"
& "$probes/bleue/contre-rouge.ps1"
& "$probes/rouge/contre-bleu.ps1"
& "$probes/arbitrage/replay.ps1"
& "$probes/arbitrage/variants.ps1"
& "$probes/arbitrage/loss.ps1"
```

Les essais suivants utilisent l’interface de test et la fenêtre de démonstration Orbit. Les deux dernières commandes nécessitent le modèle privé installé localement. L’option `-IncompatibleBin` attend l’adaptateur 1.3 extrait à part pour le septième cas.

```powershell
$bin='build/review-67e8c6f/Release'
foreach ($arg in '--design-test','--profile-test') {
    $app=Start-Process "$bin/DLSS5IT.exe" -ArgumentList $arg -PassThru -WindowStyle Hidden
    if (!$app.WaitForExit(60000) -or $app.ExitCode) { throw $arg }
    Get-Content local/ui-test.log
}
./tests/startup_dlls.ps1 -Bin $bin -IncompatibleBin build/dist-1.3/windows-x64
& "$bin/depth-model-tests.exe" "$PWD/local/model/nvngx_dlssnr.dll"
./tools/sources.ps1 -Source gpu -Argument '--rate-test' -App "$bin/DLSS5IT.exe"
```

**Lecture des mesures.** Le [journal de cadence](evidence/cadence.txt) distingue le partage GPU et Windows. Les différences signées `ageP50` et `ageP95` peuvent être négatives en capture Windows. Ces nombres ne donnent pas une latence physique. Le [panneau](../../../src/diagnostics.hpp#L32) écarte ces âges. Les résultats d’[Orbit marqué](../../PIPELINE.md#orbit-decouple) utilisent des événements différents. Les fréquences de cette revue servent de témoins fonctionnels sur une machine sollicitée, sans comparaison de performance contrôlée avec les séries précédentes.

Pour contrôler uniquement les pièces conservées, lancer `python docs/reviews/67e8c6f/probes/check.py`. Le [vérificateur](probes/check.py) compare les extraits, recherche des chemins locaux et contrôle les liens de fichiers. Il ne relance ni l’application ni les essais GPU.
