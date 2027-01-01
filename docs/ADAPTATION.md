# Capture DXGI et réglages automatiques

[Direct](STUDIO.md) · [Mesures sur mire](VALIDATION.md#adaptation-locale) · [Feuille de route](../ROADMAP.md)

Disponible depuis DLSS5IT 1.7. Les trois options sont indépendantes et désactivées au départ. Elles fonctionnent avec les profils locaux. Le dernier choix manuel de cible, de rendu découplé et de demi-cadence reste mémorisé.

## Premier essai

Pour un cadrage partiel stable en DXGI, le moteur conserve une copie du bureau sur le GPU afin de pouvoir déplacer la fenêtre sur une image fixe. Il met à jour les régions modifiées et les deux extrémités d’un déplacement depuis la dernière surface complète fournie par DXGI. Lorsque ces régions sont toutes hors du cadre, la copie mémorisée est actualisée sans relancer le modèle ni interrompre une interpolation. Un recadrage peut ainsi montrer la dernière image, même si le bureau vient de s’immobiliser.

Le moteur revient à une copie complète si les métadonnées manquent, sont incohérentes, regroupées ou masquées, si plusieurs images se sont accumulées ou si la surface à recopier dépasse le seuil retenu. Le chemin partiel accepte 64 rectangles au maximum et moins de la moitié des pixels du moniteur. Le plein écran conserve son chemin direct. Voir les [mesures de copie](VALIDATION.md#hud-auto).

1. Choisir une scène qui bouge et une passe. Dans **Direct → Génération d’images**, choisir **Désactivée**. Sous **Résolution de calcul**, commencer à **100 %**. Repérer la source et les statistiques.
2. Sur un **écran local**, fermer la sortie, désactiver **Bureau à distance**, choisir fenêtre flottante ou plein écran. Ouvrir la sortie puis comparer **Priorité à la capture DXGI** activée et désactivée. Vérifier la source effective dans la barre d’état. Reprendre la lecture pour changer de capture si l’image est figée.
3. Pour **Moonlight, Parsec ou un partage d’écran**, conserver **Bureau à distance**. En local, l’exclusion de la sortie du bureau capturé peut aussi la faire disparaître du flux distant. Les deux options de rendu restent utilisables en diffusion et en suivi de fenêtre.
4. Dans **Direct → Rendu**, activer **Calibration matérielle**. Laisser tourner la scène plusieurs secondes. La cible dépend de l’écran de sortie. Dans **Résolution de calcul**, comparer les deux tailles. La première peut baisser pendant que la sortie conserve ses dimensions. Une image immobile peut laisser le statut en attente.
5. Pour donner plus de temps GPU au jeu, essayer **Cadence neuronale adaptative**. Augmenter ensuite les passes à réglages constants. Surveiller la fréquence des calculs terminés et l’âge de correction pendant les mouvements rapides.
6. Pour essayer plusieurs passes dans un jeu rapide, activer aussi **Priorité au mouvement**. Vérifier le nombre de passes à l’écran. Revenir au même cadrage et comparer avec l’option coupée.

Les deux automatismes activent le rendu découplé et suspendent la demi-cadence. Ils s’interrompent pendant la comparaison, le gel, la boucle et la désactivation de l’effet. Décocher les deux pour retrouver la configuration manuelle. Seules les préférences sont enregistrées, les mesures sont reprises sur la machine qui ouvre le profil.

**Lire le résultat.** Pour une sortie de 3 840 × 2 160, un calcul à 50 % donne 1 920 × 1 080. La sortie garde ensuite le [détail d’origine](TECHNIQUE.md#detail) de la capture ou passe par [DLSS Super Resolution](SUPER-RESOLUTION.md) pour les tailles acceptées. Le modèle DLSS NR travaille à dimensions constantes. Pour tester la génération après la calibration, choisir un [moteur et son facteur](STUDIO.md#moteurs) tout en conservant la même scène et relever les dimensions réelles à chaque essai.

## Sélection de la capture

| Source | Chemin possible | Champ `input` du CSV |
| --- | --- | --- |
| Moniteur local avec priorité DXGI | Desktop Duplication si disponible, sinon Windows Graphics Capture (WGC) | `dxgi` ou `windows` |
| Moniteur local sans cette préférence | WGC | `windows` |
| Fenêtre suivie ou application sous la sortie en diffusion | Capture de fenêtre ou [texture partagée par une source compatible](FLUX-GPU.md) | `windows` ou `shared` |

[Capture](../src/capture.cpp) cherche le moniteur sur l’adaptateur de rendu. La voie DXGI cible un écran SDR non pivoté, au format BGRA8 et aux dimensions physiques attendues. Un écran câblé au GPU intégré d’un portable peut donc rester en WGC. La priorité DXGI ne nécessite aucune extension dans le jeu et lit le bureau composé.

Le moteur contrôle l’exclusion de sa propre sortie avant de lire le bureau. Il arrête la capture si cette protection change. Une indisponibilité, une première image DXGI absente après 1,5 s ou une perte de session font basculer la source vers WGC. Après une perte, le moteur abandonne la texture et l’historique précédents. Déplacer le cadre sur le même moniteur conserve la session et son éventuel repli. Désactiver puis réactiver la préférence pour réessayer.

Les mises à jour du pointeur seul sont ignorées. La dernière image est conservée pour recadrer une source immobile. En plein écran, la texture de sortie du recadrage suffit. En fenêtre flottante, le moteur conserve aussi une copie du moniteur entier. Une animation hors de la zone peut donc encore coûter une copie et un calcul. Voir les [horodatages DXGI](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/ns-dxgi1_2-dxgi_outdupl_frame_info) et la [libération des images](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/nf-dxgi1_2-idxgioutputduplication-releaseframe).

## Cadence du modèle

La [politique de rendu](../src/neural_policy.hpp) mesure séparément les coûts GPU de la sortie et d’une chaîne neuronale terminée, toutes passes comprises. Elle utilise une moyenne exponentielle de poids 0,18. Pour une période cible T, le temps disponible par entrée vaut 0,8 T moins le coût de sortie, borné entre 0,18 T et 0,48 T. Après trois chaînes, le rapport entre le coût neuronal et ce temps donne un intervalle de 1 à 4 entrées, arrondi vers le haut. Deux décisions concordantes suffisent pour espacer les calculs. Le retour demande huit décisions et une marge de 15 %.

**Modèle 1/3** indique une demande de calcul toutes les trois captures distinctes. Un seul calcul peut être en cours. Les présentations et les images générées ne font pas avancer ce compteur. La cadence réelle dépend du GPU, de l’arrivée des captures et du mouvement. Le moteur continue d’afficher les nouvelles entrées avec la dernière correction utilisable.

- Un mouvement rapide ramène la demande à 1/1 sur trois entrées. Une rupture de scène ou une correction absente déclenche aussi une demande prioritaire.
- Un mouvement modéré ou une dérive de la correction limitent l’intervalle à deux entrées. Quand les deux sont détectés ensemble, la demande passe à 1/1. La dérive se mesure en comparant l’image qui a servi au modèle à la capture courante. Une dérive importante peut rendre une correction inutilisable même en l’absence de coupure entre deux images consécutives.
- Le moteur anticipe l’âge à la prochaine entrée en ajoutant à l’âge actuel un intervalle de capture et le coût neuronal lissé, plafonné à 40 ms. Il redemande une correction si cette projection dépasse 65 ms en mouvement ou 100 ms au calme, ou si l’intervalle seul dépasse 75 ms. Les corrections de plus de 150 ms restent écartées.
- Si la source s’arrête sur une capture sautée, le moteur demande cette dernière image après 80 ms de calme, ou 150 ms avec génération pour conserver les paires lentes. Une fin de calcul entre deux entrées est comptabilisée au prochain échantillon utile.

## Priorité au mouvement

Cette option de **Cadence neuronale adaptative** est désactivée par défaut. La sélectionner uniquement si une variation temporaire de l’effet est acceptable. Le nombre de passes choisi devient un maximum. En optant pour cinq passes, on peut par exemple lire **Correction 1/5** pendant une rotation rapide. Le détail, les textures et le style de l’image peuvent changer temporairement. Pour comparer précisément deux nombres de passes, laisser l’option désactivée.

La réduction commence après au moins trois mesures neuronales. Le moteur compare deux signaux sur les mêmes pixels, le changement de couleur moyen par zone et l’activité locale. Les seuils de mouvement modéré sont 0,025 et 0,055, les seuils rapides 0,040 et 0,085. Un seul signal suffit. Sur un mouvement rapide, ou un mouvement modéré avec dérive importante ou coût supérieur à une période cible, le moteur conserve la priorité 600 ms après la dernière détection, avec trois entrées de transition. Cela évite de relancer une chaîne longue au sommet d’un saut.

Pour une période cible T, le temps réservé à la chaîne vaut 0,85 T moins le coût de la sortie, borné entre 0,35 T et 0,75 T. Le moteur divise ce temps par le coût estimé d’une passe, arrondit vers le bas et conserve toujours au moins une passe. Les mesures de chaque chaîne terminée sont ramenées à leur équivalent au maximum choisi pour ne pas faire osciller l’échelle et le nombre de passes. Le modèle garde un seul calcul en vol. Aucun résultat intermédiaire d’une chaîne en cours n’est présenté comme un calcul terminé.

**Quand la caméra s’arrête mais que le jeu continue de bouger**, lancer une chaîne longue peut retarder la première correction du mouvement suivant. Avant la modification, dans THE FINALS à dix passes, aucune des 298 captures de cette phase calme n’avait reçu de correction. La chaîne complète arrivait trop tard pour respecter la limite de 150 ms.

Avec **Priorité au mouvement**, après trois mesures et deux estimations consécutives d’au moins 50 ms pour la chaîne complète, le moteur peut réduire les passes sur une scène calme qui continue de varier. Il demande un calcul au moins toutes les deux entrées et vise 32,5 ms de travail neuronal par chaîne, soit la moitié du seuil de fraîcheur en mouvement. Une chaîne déjà lancée se termine avant la suivante. Le premier mouvement rapide retrouve le budget plus court décrit ci-dessus.

Cette précaution dépend des variations de couleur ou d’activité détectées sur les captures successives. Elle cesse après 100 ms sans variation détectée ou un intervalle supérieur à 75 ms entre captures. Un coût estimé inférieur à 40 ms pendant une à deux chaînes permet aussi de rétablir les passes au calme. Si les captures s’arrêtent sur une correction réduite, une dernière chaîne complète traite l’image fixe après au moins 120 ms sans nouvelle entrée, ou 150 ms avec génération. Le gel et la comparaison utilisent les passes sélectionnées. En cas de surcharge persistante, essayer un maximum plus bas.

Le [test de reprise](../tests/performance_tests.cpp) simule une source à 60 Hz, une période de délai supplémentaire par calcul et douze instants de reprise. Avec un coût imposé de 63 ms pour cinq passes, la première correction basée sur le mouvement passe de six à quatre périodes au pire. À 135 ms pour dix passes, elle passe de onze à quatre. Ces délais proviennent de la simulation CPU. Les [mesures en jeu](VALIDATION.md#fraicheur-mouvement) précèdent ce changement.

## Calibration et mémoire

La calibration lit la fréquence de l’écran de sortie et vise de 30 à 120 i/s, avec 60 i/s si elle est inconnue. La cadence seule conserve la cible manuelle. Le moteur attend au minimum 12 intervalles d’entrée exploitables, trois chaînes terminées et 500 ms cumulées. Les pauses de plus de 500 ms, les changements de scène et les présentations refusées sont exclus. Un changement de source, de taille ou de paramètres de calcul relance l’estimation.

Le coût retenu pour l’échelle additionne le coût de sortie et le coût neuronal réparti sur l’intervalle choisi, avec au moins la moitié du coût neuronal pour limiter les pointes. La première estimation vise 80 % de la période. Le [contrôleur d’échelle](../src/adaptive_scale.hpp) prend ensuite le relais par paliers de 12,5 points, plus vite à la baisse qu’à la hausse. Sans cadence adaptative, la demande reste à 1/1. La calibration conserve le maximum de passes, le multiplicateur de génération et les réglages du jeu.

La calibration consulte le [budget local DXGI du processus](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/ns-dxgi1_4-dxgi_query_video_memory_info) au démarrage puis toutes les deux secondes pendant le traitement. L’estimation réserve au maximum un quart du budget aux surfaces de travail, à raison de 96 octets par pixel interne. La réduction par paliers s’arrête à 25 % ou au plafond manuel s’il est plus bas. À partir de 90 % d’utilisation du budget, le plafond est limité à 50 %. La contrainte peut se resserrer pendant la session. Le gel et la comparaison la conservent. Rouvrir la source pour réévaluer le plafond après avoir libéré de la mémoire.

Sans budget connu, le plafond manuel s’applique. La consommation interne du modèle dépend de la DLL. L’estimation ne garantit donc pas qu’une allocation réussira. La protection de la taille exacte 64 × 64 reste prioritaire.

## Lire les résultats

Les colonnes `passes`, `evaluations` et `correction_passes` distinguent la consigne, les calculs terminés sur cette ligne et les passes de la correction affichée. Une correction réutilisée peut rester visible avec zéro nouvelle évaluation. `motion_priority` indique si cette option est active. L’export de diagnostic indique aussi `neural_stride` (intervalle demandé), `calibrated_fps` (cible automatique, zéro si inactive), `calibrating` et `memory_limited`. Comparer les temps du même parcours, à taille de calcul et nombre de passes connus. L’âge de la correction mesure l’écart entre l’entrée courante et celle qui a servi au modèle. Une nouvelle image du bureau peut être présentée très vite avec une correction plus ancienne. Le [protocole de validation](VALIDATION.md#adaptation-locale) sépare les deux mesures.
