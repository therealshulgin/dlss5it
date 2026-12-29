# Arbitrage sur RTX 4090 et vérification des anciens essais

[Décision de revue](README.md) · [Témoins](evidence/controls.txt) · [Moteur Live](evidence/worker.txt) · [Textures HUD](evidence/hud.txt) · [Archives](evidence/archives.txt)

Windows x64, RTX 4090, pilote 621.01, MSVC 19.44, SDK Windows 10.0.26100.0, D3D12 Release. Le banc de la revue n’ouvre aucune fenêtre de jeu. Aucun essai avec le modèle DLSS-NR privé. Les exécutions NGX emploient le runtime DLSS-G local. Les sondes lisent des textures sur GPU ou en mémoire. Seuls les relevés historiques comportent des présentations Windows en jeu.

## Contrôles de base

- CTest sur `build/FG-Tests` recompilé à `f55fa91` donne 21/21, dont 11 tests étiquetés GPU, en 32,22 s.
- Sur la mire de position du projet avec SM86 R3, les [tests de textures](../../../tests/texture_fg_tests.cpp) donnent 12/12 séries ordonnées à **chacun** des facteurs ×2 à ×6. Le test vérifie l’ordre spatial de la mire. La protection des zones HUD requiert une autre mesure.

## Moteur Live

Le [lanceur](probes/arbitrage/worker.ps1) réemploie le début de [live_worker_tests.cpp](../../../tests/live_worker_tests.cpp). La [sonde](probes/arbitrage/worker.cpp) exécute `Studio` avec son ordonnanceur et la véritable génération NGX standard. La capture fournit une mire de 960 × 540 avec des dates espacées de 33,33 ms, sans imposer cette cadence à l’horloge murale. Le modèle de substitution recopie la source. Le récepteur attend la fin du calcul, lit chaque texture et accepte les envois en mémoire. Il remplace la chaîne DXGI. Ces lectures ajoutent du travail. Les résultats décrivent des décisions et des contenus de trames, sans valeur de benchmark de jeu.

### B1 · Reprise après un retard

À ×2 adaptatif en série et budget automatique, laisser passer dix entrées, puis en fournir quarante autres. Une seule invocation de la copie après quatre envois acceptés subit un délai artificiel de 80 ms. Cette attente entre dans le coût que [NativeOutput](../../../src/native_output.hpp#L236) vient de commencer à mesurer. La source continue, sans perte ni coupure détectée.

| Entrées 11 à 50 | Témoin | Avec le retard |
|---|---:|---:|
| Intermédiaires acceptées | 40 | 0 |
| Réelles acceptées | 40 | 40 |

Le témoin [à horloge simulée](bleue.md) montre l’absence de nouvel appel pendant 600 groupes et la [variante de seuil](contre-bleu.md) rétablit l’interpolation en augmentant la marge. Cette convergence établit un défaut de reprise dans des conditions stables. Elle ne permet pas d’attribuer tous les retours à ×1 à ce défaut. Un mouvement rapide ou un écran déjà alimenté à sa cadence justifient aussi ×1.

### R2 · Fin de source pendant une modification du budget

Cinq entrées, sans coupure, avec l’adaptatif à ×2. Bloquer le cinquième envoi simulé, qui contient la première intermédiaire. Transmettre les mêmes réglages ou passer d’automatique à 20 ms, puis libérer cet envoi. Le récepteur continue de répondre et la capture ne fournit plus de nouvelle image.

| Dernier tampon après au moins 45 lectures vides et 100 ms supplémentaires | Réglages inchangés | Budget modifié |
|---|---:|---:|
| Envois acceptés, réelles et intermédiaires confondues | 6 | 5 |
| Pixels de la zone différents de la dernière réelle | 0 | 3 506 |
| Pixels à au moins 8 niveaux des deux réelles | 0 | 1 311 |
| Après `Task::Refresh`, tampon entier égal à la dernière source | oui | oui |

Mêmes résultats en série et en parallèle. Le défaut porte sur le dernier contenu soumis au récepteur. L’application continue à répondre. La [sonde rouge](rouge.md) et la [contre-épreuve](contre-rouge.md) précisent les conditions d’annulation. Le changement de budget doit préserver la réelle en cours si la cible reste valide.

### R1 · Boucle en pause

À partir d’une seule capture, activer la boucle à trois passes, la mettre en pause, figer la source et avancer volontairement jusqu’à trois itérations. Activer ensuite le facteur NVIDIA ×2, sans autre commande de pas. Le moteur reste figé et en pause, les appels au substitut passent de 9 à 12, le compteur revient de 3 à 1 et aucune intermédiaire n’est produite. Les [variantes CPU](contre-rouge.md) isolent les autres réglages concernés. Ce test prouve la perte de progression, le substitut identité ne mesure pas la différence visuelle entre itérations.

### I1 · Deux comptes de travail GPU pour la même image

Dans chacun des témoins à budget inchangé de R2, lire le statut et le dernier échantillon via `recentMeasurements` après la fin des envois. La sonde exige un numéro d’image identique, la réelle acceptée et une intermédiaire. Elle compare les durées avant arrondi.

| Cadence adaptative | Statut GPU (ms) | Échantillon GPU (ms) | Travail de sortie (ms) |
|---|---:|---:|---:|
| Série, image 5 | 0,074 | 0,893 | 0,820 |
| Parallèle, image 5 | 0,071 | 1,062 | 0,991 |

L’écart égale le champ `synthesisMs` à moins de 0,0001 ms. Les lectures du récepteur et le modèle identité excluent toute extrapolation des durées absolues. La [sonde CPU](integration.md) établit séparément l’effet sur le p95 et la décision d’échelle pour des coûts imposés. Aucun de ces chiffres ne permet de soustraire la durée manquante aux mesures d’acquisition à présentation du jeu.

## A1 · Protection du HUD après interpolation

Le [réglage](../../../src/app.cpp#L910) annonce la restitution des pixels d’origine. L’[avertissement DLSS-G](../../../src/app.cpp#L1674) signale déjà un risque de déformation. Le [compositeur](../../../src/studio.cpp#L1266) protège les images réelles. [TextureFg](../../../src/texture_fg.cpp) reçoit une image avec le HUD incorporé. Les voies [directe](../../../src/studio.cpp#L613) et [avec file dédiée](../../../src/native_output.hpp#L241) remettent ensuite l’intermédiaire à la [copie finale](../../../src/presenter.hpp#L77) sans rétablir les rectangles.

La [sonde GPU](probes/arbitrage/hud.cpp) appelle `Motion`, `DepthEstimator`, `Blend::show` et `TextureFg::interpolate`. La source contient une barre texturée. Une transformation de couleur déterministe simule l’effet avant composition. La zone protégée couvre 480 × 135 pixels, de (120, 135) inclus à (600, 270) exclu. Douze intervalles par scénario après amorçage. Chaque réelle est comparée à sa source. Pour chaque intermédiaire, on compare chaque pixel aux deux réelles voisines. Un pixel est compté si le maximum des trois écarts absolus RVB atteint 8 niveaux sur 255 pour **chacune** des deux comparaisons. Ce seuil est descriptif.

| Déplacement par entrée | NGX ×2 standard | SM86 ×2 | SM86 ×6 | Maximum de pixels concernés dans une intermédiaire |
|---|---:|---:|---:|---:|
| Fixe | 0/12 | 0/12 | 0/60 | 0 |
| +16 pixels | 12/12 | 12/12 | 60/60 | 1 336 |
| −12 pixels | 12/12 | 12/12 | 60/60 | 4 968 |

Aucune erreur RVB sur les réelles dans le rectangle. À l’arrêt, toutes les intermédiaires ont au moins un écart strict avec la réelle courante, sous le seuil retenu. Le test établit la modification de la zone protégée lors de la génération. Il ne chiffre ni la lisibilité d’un texte ni la fréquence des défauts perceptibles en jeu.

**Contre-épreuve.** Réappliquer le masque depuis la réelle courante avec `Blend::show` sur une texture séparée donne zéro écart RVB dans le rectangle par rapport à cette réelle et zéro écart ailleurs par rapport à l’intermédiaire. Cette recomposition existe uniquement dans la sonde.

**Correction proposée.** Conserver avec chaque groupe les rectangles correspondant à sa capture. Restaurer les pixels protégés de la réelle courante lors de la copie vers la sortie, avec le même [arrondi](../../../src/blend.cpp#L26). Une copie des rectangles sur la même liste de commandes éviterait une passe plein écran. Vérifier les états D3D12, les deux voies, la durée de vie des textures et la mesure des pixels après restauration. Tester de zéro à quatre zones, les bords, le redimensionnement et les changements en vol. Mesurer le surcoût et vérifier en mouvement le choix de la réelle courante pour les compteurs animés.

## Les essais antérieurs de THE FINALS restent-ils exploitables ?

Le [script de relecture](probes/arbitrage/archives.ps1) extrait les tranches 2 à 6 des journaux conservés localement. Il contrôle les totaux avec la tranche de repos. Les [résultats agrégés](evidence/archives.txt) permettent de distinguer la portée de B2 et B3 sur les trois essais [déjà documentés](../../VALIDATION.md#finals-x2).

| Série | Paires ×2 sur toute la série | Après calibration, lignes distinctes / paires ×2 | Différence minimale ≥ 1 | Variations au-dessus du p95 de repos | Coupures |
|---|---:|---:|---:|---:|---:|
| Sauts dans la cour | 898/898 | 748/748 | 140 | 159 | 0 |
| Déplacements, visée basse | 900/900 | 750/750 | 114 | 166 | 0 |
| Sauts et tir | 897/898 | 747/747 | 119 | 174 | 1 |

La différence est le minimum des écarts absolus moyens entre les [lignes centrales](../../../tests/fg_pixels.hpp#L39) échantillonnées sur les trois images de chaque paire. Les deux colonnes de seuil comptent des événements séparés. Les agrégats ne donnent pas leur intersection. Les deux séries sans coupure ont des différences et de l’activité après calibration, donc ne reposent pas sur le faux positif B2. Le dernier intervalle des déplacements a zéro dépassement du p95 de repos. Aucune preuve de mouvement continu sur 25 secondes.

Le résultat du tir reste **non concluant en ×2 continu**. B3 peut affecter les correspondances DXGI lors de la coupure. Sans les observations brutes omises, il est impossible de rectifier rétrospectivement le compte de 885 paires adjacentes. Les deux autres séries ne comportent pas ce réamorçage. Leur délai du retour de l’acquisition au début du `Present` réel reste une mesure interne. La lecture des journaux ne mesure pas la latence clavier-écran.
