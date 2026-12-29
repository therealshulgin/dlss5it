# Revue rouge indépendante · Direct et génération NVIDIA

Périmètre `v1.4.1..f55fa91`. [Résultats](evidence/rouge.txt) · [Sonde C++](probes/rouge/probe.cpp) · [Lanceur](probes/rouge/replay.ps1).

**Priorité proposée** — R2 peut priver une source devenue fixe de sa dernière image réelle. R1 efface une itération que l’utilisateur voulait conserver. R3 rend les relevés incomplets en cas d’erreur d’évaluation.

## Rejouer

Depuis la racine à `f55fa91`, avec MSVC x64 et le SDK Windows, exécuter

```powershell
& .\docs\reviews\f55fa91\probes\rouge\replay.ps1
```

Le lanceur reprend la classe [NativeOutput](../../../src/native_output.hpp) entière, [NativeCadence](../../../src/native_cadence.hpp) et des extraits de [Worker](../../../src/studio.cpp) copiés par numéros de ligne dans `build/review-f55-rouge`. Il conserve les conditions de réveil, la boucle des passes, la soumission et la collecte. La sonde fixe le contexte entre ces extraits, dont la taille constante, les options désactivées et l’absence de nouvelle capture. Elle remplace le modèle, la génération des textures, la file GPU et le récepteur. Les cinq exécutions ont vérifié les mêmes assertions sur la version défectueuse. Après correction, inverser les assertions concernées.

Le code utilise `LENS_DLSSG`. Les cas R2 et R3 passent en adaptatif sur le fil producteur puis sur le consommateur parallèle, après cinq groupes d’amorçage. `I` désigne une intermédiaire acceptée par la doublure de `flip`, `R` une réelle acceptée. `counted` relève `nativePresented`, `log` les appels à `submitted` et `samples` ceux à `record`. Aucun GPU, modèle privé, jeu, appel DXGI ou affichage physique n’intervient. Aucun de ces nombres ne mesure la latence ni la fréquence d’occurrence en jeu.

## R1 · Une option DLSS-G inactive relance la boucle en pause

**Impact moyen.** Sur une image gelée, la boucle est en pause après trois itérations de trois passes. Sans demander de pas, choisir DLSS-G ×2 ou, avec ×2 déjà choisi, basculer séparément le mode adaptatif ou la génération découplée. Le panneau peut toujours indiquer la pause alors que la boucle est repartie de son premier résultat.

**Preuve.** Dans les trois variantes, `loopPaused` reste vrai. La sonde observe une remise à zéro du modèle, trois appels supplémentaires au modèle de substitution (9 → 12) et une chute de 3 à 1 itération. Sans changement ou avec le seul MFG local ×2, elle reste à 3 itérations et 9 appels.

**Cause.** [app.cpp, L456–464, L1568–1570, L1626–1656 et L1678–1704](../../../src/app.cpp#L1568) transmet les options natives même pendant la suspension de DLSS-G. [studio.cpp, L55–70](../../../src/studio.cpp#L55) exclut la cadence locale pendant la boucle mais compare les trois options natives. Le changement déclenche `resetLive` (L927), suffit à franchir le retour sans capture (L947–993), puis à appeler `evaluateFrame` (L1187–1206) et à remettre le compteur à un (L1216–1221). La condition `moving` exclut la génération dans ce mode (L1033–1043).

**Correction et test.** Soumettre les trois comparaisons natives à `!a.liveLoop` comme la cadence locale. Garder la comparaison de `liveLoop` hors de cette condition pour appliquer les options à la sortie. Vérifier les cinq scénarios R1 avec 3 itérations, 9 appels et zéro redémarrage, puis un pas volontaire et la prise en compte du facteur en revenant au direct.

## R2 · Changer le budget peut laisser une intermédiaire comme dernier envoi

**Impact moyen, à traiter en premier.** En adaptatif ×2, la source finit son mouvement et cesse d’émettre. Le budget passe de 100 à 20 ms pendant le premier `flip` du dernier groupe. La dernière réelle déjà calculée n’est jamais soumise tant qu’aucun événement ne provoque la reprise. La conséquence visuelle dépend de l’affichage des envois acceptés.

**Preuve.** Le récepteur change le budget sous le verrou du producteur après avoir accepté `I`. En série et en parallèle, on obtient `I` seule, correctement comptée. Les 100 tours suivants sans nouvelle capture s’arrêtent avant le chemin de composition (`idle_resume=0/100`), sans échéance de nouvel essai. Un changement de gain suffit à le reprendre. À budget constant, le même groupe produit `IR`.

**Cause.** Le curseur [app.cpp, L1518–1535 et L1698](../../../src/app.cpp#L1518) modifie un réglage vérifié par [interrupted, L565–578](../../../src/studio.cpp#L565) via le rappel de L1597–1600. [NativeOutput, L258–272](../../../src/native_output.hpp#L258) enregistre l’intermédiaire puis annule avant la réelle. [collectOutput, L412–421](../../../src/studio.cpp#L412) réserve la relance au rejet, hors annulation. Le budget ne figure ni dans `liveChanged` ni dans les motifs de redessin (L1692–1700). Son contrôle de série L1020 arrive après le retour sans capture L991–1009.

**Correction et test.** Pour un changement du seul budget, terminer la réelle du groupe courant et appliquer le nouveau budget au suivant, ou redessiner explicitement la dernière réelle de la même source si le groupe est annulé. Conserver les annulations de fermeture, de changement de cible et de gel. Tester le changement après le premier envoi avec et sans parallélisme, sans nouvelle capture. Exiger une réelle finale, aucune passe NR supplémentaire et aucune image de l’ancienne cible après bascule.

## R3 · Une erreur NGX en cours de groupe efface les envois déjà acceptés

**Impact limité aux relevés démontrés, par injection.** En adaptatif ×3, la première intermédiaire est acceptée. La seconde évaluation lève `NativeFg::Error`, type prévu par [texture_fg.cpp, L14 et L126–127](../../../src/texture_fg.cpp#L126). L’essai déclenche cette exception dans la doublure. Il ne démontre aucune défaillance du pilote.

**Preuve.** Pour le même préfixe accepté `I`, le refus simple du second `flip` donne un envoi compté, un appel à `submitted` et un à `record`. L’exception donne zéro aux trois, en série comme en parallèle. Sans incident, `IIR` donne trois envois comptés et un relevé.

**Cause.** [NativeOutput, L234–266](../../../src/native_output.hpp#L234) garde les succès dans le résultat local de `run`. Le bloc L124–126 relance l’exception sans transmettre le résultat partiel. [studio.cpp, L387–399](../../../src/studio.cpp#L387) reçoit l’erreur à `take()` avant les compteurs. Le futur est consommé et la vidange L462–467 ne peut plus récupérer le groupe lors du repli L1736–1752.

**Correction et test.** Conserver le résultat partiel avec un `std::exception_ptr`, invalider l’historique et abandonner les commandes inachevées. Enregistrer une seule fois les envois et l’interruption avant de transmettre l’erreur au repli existant. Tester un échec au premier puis au deuxième indice, le refus simple et le succès. Vérifier les horodatages des envois réellement acceptés, l’absence de réelle fictive et la propagation de l’erreur.
