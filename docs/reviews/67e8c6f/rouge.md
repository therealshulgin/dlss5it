# Revue rouge indépendante · Direct 1.4

Examen de `v1.3..67e8c6f` le 28 décembre 2026. L’arbre source et les tests de la copie de travail correspondent à `67e8c6f`. [Résultats expurgés](evidence/rouge-worker.txt) · [Sonde C++](probes/rouge/probe.cpp) · [Compilation et exécution](probes/rouge/replay.ps1).

**Résultat principal.** En modifiant le budget pendant une interpolation, le relevé perd un envoi accepté, quatre créneaux annulés et une passe terminée dans la série testée. L’ancien aperçu trouvé en mémoire après changement de cible reste masqué dans le panneau. Le refus non fatal de présentation n’est reproduit que par injection.

## Rejouer

Sous Windows x64, MSVC 2022, avec `render.lib` et `images.lib` Release du build 1.4-Tests correspondant à la révision, lancer à la racine du dépôt

```powershell
& .\docs\reviews\67e8c6f\probes\rouge\replay.ps1
```

Le paramètre facultatif `-Scenario R3` isole un cas. Le script adapte uniquement les doubles de [live_worker_tests.cpp](../../../tests/live_worker_tests.cpp) dans `build/review-rouge14`. Il compile le vrai [Studio](../../../src/studio.cpp), y compris le [rendu découplé](../../../src/neural_stream.hpp). Les nombres de la sonde décrivent l’observation. Un code de sortie nul atteste la fin du scénario et les contrôles du banc.

R1 à R3 et C1 utilisent des textures RGBA8 de 128 × 96, le modèle de substitution à numéro de passe, les files D3D12 réelles et un récepteur en mémoire. `sharedFlag` choisit seulement la branche du worker. Aucune capture WGC, fenêtre de jeu, DLL privée, inférence réelle ni présentation DXGI. Les envois acceptés correspondent aux retours vrais du récepteur. Aucune mesure de visibilité ou de latence physique. C2 utilise le vrai transport D3D11 dans un processus.

## R3 · Comptabilité incomplète lors d’une interruption MFG

**Reproduit, priorité moyenne.** La mesure est fausse au moment de la transition. Le résultat ne mesure aucune baisse de débit.

1. Une passe synchrone, MFG 6×, budget 100 ms, horodatages espacés de 100 ms. Avancer de quatre captures une à une pour chauffer les shaders.
2. Sur la cinquième, retenir le retour du premier envoi intermédiaire accepté. Changer le budget à 20 ms, libérer le retour puis attendre la reprise sur la même texture. Comparer les compteurs du récepteur et du worker avec l’ensemble de `takeMeasurements()`, toutes séries confondues.
3. Le nombre d’envois et de créneaux explicitement annulés doit rester vérifiable, même si la présentation de l’image réelle est abandonnée.

| Événement | Récepteur ou worker | Lignes collectées |
|---|---:|---:|
| Envois acceptés | 16 | 15 |
| Dont intermédiaires | 11 | 10 |
| Intermédiaires annulés | 9 | 5 |
| Passes du substitut | 6 | 5 |

Sans interruption, les deux comptages concordent sur 20 envois, dont 15 intermédiaires, 5 annulations et 5 passes. Les totaux peuvent changer avec les créneaux disponibles. Comparer les écarts dans chaque essai.

Dans [studio.cpp](../../../src/studio.cpp#L380), la boucle comptabilise chaque envoi réussi avant de vérifier l’interruption. Le [retour anticipé](../../../src/studio.cpp#L934) comptabilise les annulations puis saute la création du `FrameSample`. La reprise recalcule la cinquième capture. Le [rapport](../../../src/diagnostics.hpp#L65) ne peut récupérer ces événements. La séparation par série du panneau réduit encore le périmètre de l’export. La perte existe déjà sur l’ensemble des lignes du worker. La 1.3 avait aussi un retour anticipé, la commande de budget et le compteur d’annulations sont nouveaux en 1.4.

**Correction proposée.** Enregistrer les événements accomplis avant la sortie, avec la série de la paire interrompue et un état explicite d’abandon. Exclure les extrémités non envoyées des percentiles et éviter de compter la capture deux fois à la reprise. En régression, interrompre après le premier puis le deuxième intermédiaire, comparer les sommes à celles du récepteur et vérifier que la reprise ne fabrique aucune présentation.

## R1 · Ancien état public pendant l’attente d’une source

**Reproduit sur l’API, priorité faible.** Après une première correction avec aperçu, changer de cible et de génération, sans fournir de texture. Attendre la disparition de l’ancienne série puis au moins 140 lectures à vide. On attend un état public sans première image, correction ni aperçu.

La série est vide mais `state()` conserve génération 0, première image vraie, correction vraie et l’ancien objet d’aperçu. Même observation dans les deux branches de capture simulées. En synchrone, l’ancien aperçu persiste aussi sans indicateur de correction. La commande `Refresh` suffit à publier l’état d’attente. La première correction de la génération 1 donne le pixel 92 attendu.

Le [changement de cible](../../../src/studio.cpp#L601) efface l’état interne, puis la [boucle](../../../src/studio.cpp#L1190) saute la publication sans nouvelle image ni commande. Le [panneau](../../../src/app.cpp#L1283) conditionne le dessin de l’aperçu au [contrôle de génération](../../../src/overlay.hpp#L441). L’ancien aperçu ne s’affiche donc pas dans ce scénario. Aucun transfert de correction entre cibles n’a été observé.

**Correction proposée.** Publier immédiatement l’attente après invalidation de la source. Vérifier en test l’absence d’aperçu et d’indicateur de correction avant toute commande supplémentaire, puis la bonne génération et les pixels de reprise.

## R2 · Hypothèse de refus temporaire sur une source fixe

**Indéterminé sur le produit.** Accepter le premier envoi brut, faire retourner faux une seule fois au récepteur lors du calcul exact, puis autoriser tous les envois. Après 140 lectures à vide, deux tentatives et une acceptation, le dernier pixel accepté vaut 64. La correction est calculée et le relevé indique `presented=false`. Un rafraîchissement explicite obtient 91 sans nouvelle passe. Même résultat en asynchrone avec MFG 6×. Le [worker](../../../src/studio.cpp#L986) a consommé le résultat et effacé la demande de rafraîchissement.

Le [présentateur](../../../src/presenter.hpp#L77) lève une exception sur échec. Il faudrait donc un succès différent de `S_OK` pour atteindre la branche simulée. [Microsoft exclut DXGI_STATUS_OCCLUDED pour les chaînes de présentation de type flip](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/dxgi-status), dont `FLIP_DISCARD` utilisé ici. Aucune occurrence réelle établie. Si un statut temporaire pertinent est identifié, conserver une demande de présentation à fréquence bornée, puis vérifier par injection que le résultat est envoyé sans recalcul et que la fermeture reste immédiate.

## Témoins de cycle de vie

- **C1.** Retenir la première passe sur 100 en découplé avec profondeur et soumission asynchrone. Ramener le plafond à 12,5 % pour 64 × 64 internes. La source brute 64 ressort avant le déblocage, aucune dimension interdite n’atteint le substitut. Revenir à une passe, pixel 92, puis fermer directement ou geler et fermer. Le gel produit 93 avec le contrôle de clôture des deux files.
- **C2.** [Producer et Consumer](../../../src/gpu_feed.hpp) sur deux périphériques D3D11, même processus et fenêtre de messages seule. Vérifier les notifications avant et après lecture. Un horodatage volontairement répété est rejeté, la publication suivante est reçue avec une perte. Le changement de largeur de 128 à 160 invalide l’ancien lecteur et permet la reconnexion. Ce test contrôle les métadonnées et le cycle de vie du transport. Il ne valide ni le repli WGC ni les pixels du jeu.
