# Contre-revue bleue du rapport rouge

Révision `67e8c6f` du moteur et des tests, référence `v1.3`. Les trois scénarios du [rapport rouge](rouge.md) se rejouent. R1 affecte l’état public. R2 reste indéterminé sur le produit. R3 et [B5](bleue.md) ont la même cause. Ils montrent une limite du relevé par itération lors d’une interruption.

## Reproduction

Lancer depuis la racine du dépôt sous Windows x64, MSVC 2022 et bibliothèques Release `render.lib` et `images.lib` de `build/1.4-Tests` correspondant à la révision.

```powershell
& ./docs/reviews/67e8c6f/probes/bleue/contre-rouge.ps1
```

Le [script](probes/bleue/contre-rouge.ps1) rejoue le banc initial dans `build/review-contre-rouge14`, puis compile les [variantes](probes/bleue/contre-rouge.cpp) avec les mêmes doubles. Il déplace le point de suspension du récepteur factice pour XR3. Le travailleur de production est inclus sans changement. Le commutateur `-VariantsOnly` isole le second passage. Les [sorties expurgées](evidence/contre-rouge.txt) distinguent les deux exécutions.

R1 à R3 utilisent des textures RGBA8 de 128 × 96 en mémoire, D3D12, un modèle numérotant ses passes et un présentateur de substitution. Une acceptation est un retour vrai de ce présentateur. La sonde ne mesure ni réception WGC, ni partage GPU entre applications, ni envois DXGI réels, ni images visibles. Les témoins C1 et C2 du banc initial passent également. C2 emploie le transport D3D11 réel dans le même processus, sans fenêtre de jeu.

## R1 · État ancien pendant une attente silencieuse

**Confirmé dans `Studio::state()`.** À la place d’une passe, XR1 en exécute trois en découplé, active la soumission asynchrone et passe de la génération 0 à 7 sans aucune commande `Refresh`. Après 180 lectures sans texture, la série courante est vide. Lorsque la préférence de capture reste inchangée, l’état expose encore `firstFrame=1`, `corrected=1` et le même aperçu. L’arrivée de la première texture de la nouvelle cible donne le pixel 96 attendu après trois nouvelles passes.

**Contre-exemple.** Basculer aussi `preferDirect` tout en gardant la branche de capture simulée identique efface l’aperçu et publie `firstFrame=0`, `corrected=0`. La génération dans l’état reste à 0 tant qu’aucune nouvelle sortie n’a été composée. Il faut donc vérifier les indicateurs de validité en plus du numéro de génération.

Le [changement de cible](../../../src/studio.cpp#L600) nettoie l’état interne. Une préférence modifiée ouvre la [branche de publication](../../../src/studio.cpp#L679) qui manque dans le cas initial. L’[aperçu central](../../../src/app.cpp#L1283) reste protégé par `lens.current(state)`. Le [bandeau inférieur](../../../src/app.cpp#L1893) lit aussi `firstFrame`, le nombre de passes, le chemin de capture et les dimensions sans ce contrôle. Un libellé ancien est donc possible d’après le code. Aucun affichage de l’ancien aperçu ni réemploi de sa correction sur la nouvelle cible n’a été observé.

**Suite.** Publier l’attente dès l’invalidation, avec un message explicite et les indicateurs de validité remis à zéro. Maintenir le contrôle de génération sur tous les libellés de sortie. Tester les deux branches XR1 sans rafraîchissement forcé, puis la reprise avec le pixel du nouveau calcul.

## R2 · Refus temporaire du résultat exact sur une image fixe

**Reproduit uniquement par injection.** XR2 active l’aperçu et demande trois passes. Sans refus, après 180 lectures à vide, deux envois acceptés donnent le pixel 93 dans l’aperçu et le récepteur. Si seul le second envoi retourne faux, le récepteur conserve 64 malgré le pixel 93 dans l’aperçu et `corrected=1`. La ligne indique bien `presented=0`. Désactiver l’aperçu déclenche un nouveau dessin, qui livre 93 sans dépasser trois passes. Cette variante retrouve la correction sans commande `Refresh`.

Le [travailleur](../../../src/studio.cpp#L986) consomme le résultat exact et actualise l’aperçu même après le retour faux. Le [présentateur de production](../../../src/presenter.hpp#L77) lève une exception sur échec. La branche reproduite demanderait donc un statut de réussite différent de `S_OK`. La sonde n’établit aucun statut de ce type sur la chaîne du produit. Le cas demeure **indéterminé en DXGI**. Garder la distinction entre correction calculée et présentation acceptée. Conditionner une éventuelle nouvelle tentative à un statut temporaire réellement rencontré et en borner la fréquence. Vérifier la fermeture et la reprise sans nouvelle évaluation.

## R3 · Comptabilité des intermédiaires lors d’une interruption

**Écart confirmé, à fusionner avec B5.** Dans le rejeu standard, la modification du budget au premier intermédiaire donne 17 acceptations dans le récepteur contre 16 dans le rapport. Quatre annulations et une passe manquent également dans les lignes. Les totaux bruts varient selon les créneaux disponibles, les écarts concordent avec ceux du rapport initial.

XR3 utilise une source synthétique avec 100 ms entre horodatages, 4×, trois passes synchrones et l’option GPU asynchrone activée. La soumission réelle des paires interpolées reste synchrone. Suspendre cette fois le retour du **deuxième** intermédiaire de la cinquième capture, puis actualiser le budget et libérer le récepteur. Les écarts comparent les événements du récepteur ou du travailleur à la somme de toutes les lignes de `takeMeasurements()`, avant filtrage par série.

| Budget | Captures distinctes / lignes | Acceptations manquantes, toutes intermédiaires | Annulations manquantes | Passes exécutées / relevées |
|---|---:|---:|---:|---:|
| 100 → 100 ms | 5 / 5 | 0 | 0 | 15 / 15 |
| 100 → 8 ms | 5 / 5 | 2 | 1 | 18 / 15 |

Le changement interrompt [la paire](../../../src/studio.cpp#L934) avant le dernier appel du présentateur. Le travailleur comptabilise deux envois et l’annulation du troisième créneau, reprend la cinquième capture et exécute trois passes de plus. Le dernier pixel passe de 105 à 108 dans le double qui numérote les passes. Aucune capture supplémentaire ne doit être comptée à cette reprise.

**Limite du constat.** Le [contrat des lignes](../../PIPELINE.md) exige que l’itération ait atteint l’appel final à `Present`. L’absence de ligne pour la paire interrompue est conforme à cette définition. L’export seul ne permet donc pas de reconstituer tous les événements de la session. Rien ici ne prouve une erreur de débit sur une série stable ni une perte à l’écran.

**Suite.** Conserver à part les événements des itérations interrompues, rattachés à la série de la paire. Une extension du format devra identifier explicitement l’absence d’appel final et l’exclure des percentiles entre fin d’acquisition et début du dernier `Present`. Tester le changement de budget et le gel au premier puis au deuxième intermédiaire, en vérifiant les sommes et l’unicité de la capture après reprise.
