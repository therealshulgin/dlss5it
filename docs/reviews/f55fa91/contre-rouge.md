# Contre-revue bleue du rapport rouge · f55fa91

Les trois constats [rouges](rouge.md) sont confirmés. Priorité à R2, puis R1, puis R3. Le premier peut priver une source devenue fixe de sa dernière image réelle, le deuxième altère une boucle suspendue et le dernier concerne les compteurs lors d’une erreur.

## Vérification indépendante

Depuis la racine de `f55fa91`, dans PowerShell 7 x64 avec MSVC 2022 et le SDK Windows, exécuter dans cet ordre les deux commandes.

```powershell
pwsh -NoProfile -File ./docs/reviews/f55fa91/probes/rouge/replay.ps1
pwsh -NoProfile -File ./docs/reviews/f55fa91/probes/contre-rouge/run.ps1
```

Le premier essai reproduit à l’identique les 15 lignes de la sonde rouge. Le [second](probes/contre-rouge/run.ps1) réutilise ses extraits de production, reprend [`updateWorker`](../../../src/app.cpp#L456) et modifie uniquement les doublures pour varier l’indice d’erreur et le moment de notification. Quinze [cas complémentaires](probes/contre-rouge/variants.cpp) passent. Les [résultats CPU](evidence/contre-rouge.txt) caractérisent le comportement actuel. Aucune fenêtre ouverte, acquisition réelle, opération GPU ou présentation DXGI pendant cette contre-épreuve. Les autres preuves ont été relues séparément.

## R2 · Confirmation en désactivant la limite

La commande [Budget MFG](../../../src/app.cpp#L1518) est disponible en adaptatif si le facteur natif est proposé et l’effet actif. Le passage de 100 ms au mode automatique transmet zéro. L’essai utilise le même groupe à 2×, avec et sans parallélisme. Il laisse ensuite la capture sans nouvelle image pendant 100 tours.

- Si le budget change pendant le premier envoi, une intermédiaire seule est acceptée. Aucun redessin ni délai de nouvel essai.
- Si le budget change pendant le second envoi, l’intermédiaire et la réelle sont acceptées. Même réglage final et même absence de redessin.

C’est donc le moment du changement qui importe. Le contrôle [`interrupted`](../../../src/studio.cpp#L565) compare les budgets par inégalité. [La collecte](../../../src/studio.cpp#L412) ne programme pas de reprise pour une annulation. Je privilégie la fin de la réelle pour le seul changement de budget. Il faut maintenir les autres causes d’arrêt, notamment le changement de cible.

La [sonde du travailleur complet](probes/arbitrage/worker.cpp) apporte une preuve complémentaire avec NGX, une capture de substitution, un effet identité et un récepteur en mémoire. Sur cinq entrées, les [relevés](evidence/worker.txt) donnent six envois sans modification et cinq quand la limite passe d’automatique à 20 ms. Après au moins 45 lectures vides, 3 506 pixels du masque diffèrent du dernier réel dans les deux modes. Une demande explicite de rafraîchissement rétablit l’image attendue. Ces nombres portent sur le tampon remis au récepteur.

## R1 · Confirmation dans les deux sens de sélection

[Le panneau](../../../src/app.cpp#L1827) autorise les commandes de cadence tant que l’effet est actif. Les [options natives](../../../src/app.cpp#L1678) sont désactivées en cas d’indisponibilité. Le gel et la boucle modifient la légende affichée. Ils laissent les réglages accessibles si `nativeMax` est suffisant. La méthode de transmission garde le choix natif et neutralise le facteur local.

Au départ, la boucle gelée à trois itérations totalise neuf appels. En passant du natif adaptatif 2× au natif 3× ou au local 4×, elle tombe à une itération, avec douze appels et l’indicateur de pause toujours actif. À facteur inchangé, la seule activation du budget conserve trois itérations et neuf appels. Le [test de changement](../../../src/studio.cpp#L55) doit ignorer les options natives inactives pendant la boucle. Conserver la détection du changement de `liveLoop` pour activer le choix à la sortie.

## R3 · Confirmation avec deux intermédiaires déjà acceptées

En adaptatif 4×, les deux modes d’exécution donnent les mêmes résultats. Le contrôle normal accepte les quatre envois. Au premier appel qui lève une exception, aucune image n’est acceptée et le compteur reste à zéro. L’exception au troisième appel perd **deux** envois déjà acceptés dans les compteurs. Le simple refus du troisième envoi laisse les mêmes deux intermédiaires acceptées, comptabilisées et consignées.

Le [futur](../../../src/native_output.hpp#L124) transmet l’exception sans le résultat partiel et [`take()`](../../../src/studio.cpp#L391) précède la mise à jour des compteurs. La proposition de transmettre le résultat partiel et l’exception ensemble est adaptée. Prévoir un test d’unicité lors de la vidange après l’erreur. L’échec est injecté. Sa fréquence et celle d’éventuels incidents de pilote restent inconnues.

## Lecture croisée de l’intégration et du HUD

Le [travailleur complet](evidence/worker.txt) corrobore également B1 de la [revue bleue](bleue.md). Sur les 40 entrées après amorçage, le témoin produit 40 intermédiaires, contre zéro après un unique délai injecté de 80 ms. La sonde contrôle l’absence de coupure et de perte de source. Le délai artificiel éprouve la reprise du contrôleur.

La [revue d’intégration](integration.md) et ses [résultats CPU](evidence/integration-cpu.txt) concordent avec les chemins lus dans le code. Je n’ai pas relancé son script.

- **I1 confirmé sur le calcul.** Le [contrôleur](../../../src/adaptive_scale.hpp#L6) prévoit l’interpolation. [Studio](../../../src/studio.cpp#L1511) l’alimente avant la soumission de la sortie et incrémente ensuite le seul échantillon détaillé à la collecte. La différence de décision à durée cumulée identique est cohérente. En parallèle, la somme des travaux GPU ne détermine pas à elle seule une durée murale.
- **I2 confirmé sous l’hypothèse d’une machine mixte.** Le premier modèle préféré de [Plug-and-Play](../../../src/native_fg.cpp#L22) conditionne l’extension. Le premier modèle préféré de [DXGI](../../../src/gpu.cpp#L25) conditionne le rendu. Le classement admet une 4090 comme une 5090. Aucun ordre réel sur une telle machine n’est établi.
- **I3 confirmé sur la configuration.** La [validation de l’INI](../../../src/native_fg.cpp#L173) précède le besoin de chargement, et le [plafond](../../../src/texture_fg.cpp#L61) reste applicable même sans extension chargée. Cela justifie un test de neutralité hors extension, tout en préservant les restrictions quand le mod est déjà résident.
- **HUD confirmé dans le périmètre de la mire.** Le [compositeur](../../../src/studio.cpp#L1266) protège la réelle. Les chemins [série](../../../src/studio.cpp#L613) et [avec file dédiée](../../../src/native_output.hpp#L241) copient ensuite l’intermédiaire NGX sans réappliquer le masque. Les [relevés GPU](evidence/hud.txt) montrent sur les deux mouvements des pixels s’écartant d’au moins huit niveaux de chacune des deux extrémités, dans chaque intermédiaire analysée. Sur la mire fixe, aucun pixel ne franchit ce seuil, malgré de petits écarts. La [recomposition témoin](probes/arbitrage/hud.cpp) restaure le masque courant avec zéro écart RVB hors masque par rapport à l’intermédiaire. [L’interface](../../../src/app.cpp#L1674) avertit déjà du risque. Cette preuve sur textures ne chiffre ni le coût de la recomposition dans Live ni la gêne perceptible en jeu.
