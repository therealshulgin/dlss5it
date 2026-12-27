# Équipe bleue · Vérification du rapport rouge, révision 2d2b5da

Les cinq comportements annoncés sont reproductibles à l’échelle de leur sonde. J’ai recompilé dans un dossier distinct les trois programmes de l’équipe rouge, modifié leurs entrées, puis lu les branches correspondantes du produit. Leurs conditions de déclenchement dans une application réelle restent plus étroites. Aucun jeu, bureau ou modèle privé n’a été utilisé. [Résultats des variantes](evidence/contre-rouge.txt).

### R1 · Confirmé pour la séquence synthétique, déclenchement WGC à vérifier

J’ai remplacé les niveaux 64 et 192 par 48 et 207. Avec deux publications, la sortie finale reste à 48 si les temps sont égaux, avec une seule inférence. Le témoin à deux horaires donne 207 et deux inférences. En suivi WGC, `src/capture.cpp:614–653` publie également une surface quand son temps est identique. Un simple déplacement sans changement d’image peut aussi retourner vrai. La seule valeur de retour de `poll` ne suffit donc pas pour départager les cas. La voie recadrée prévoit des mises à jour WGC de même temps. Leur présence effective en suivi entier n’a pas été mesurée ici. Le flux GPU direct exige des temps croissants dans `src/gpu_feed.hpp:334` pour une même session.

**Avis.** Défaut du choix de recalcul sur entrée valide. Un numéro de publication distinct du temps convient. Le faire avancer après copie réelle ou recadrage modifié. Ne pas l’avancer pour une translation seule. Tester la fraîcheur de l’image finale sans augmenter le compteur de temps distincts.

### R2 · Confirmé sur GPU avec un second niveau FP16

À 1,125 de rouge traité et un gain de 0,5, le trajet 96 → 97 → 96 du bleu produit 220 → 197 → 220 en rouge sur les 12 288 pixels. L’écart 1/255 reste sous 0,012. La confiance vaut donc 1 dans `src/synthesis.cpp:56–67`. Le gain est accessible via `src/app.cpp:1710`. La sonde réutilise le même antécédent pour les trois cas. Elle démontre une discontinuité de la réutilisation, sans établir la fréquence temporelle d’un scintillement en partie. À gain 1 et sans étape suivante, la saturation d’affichage peut masquer ce défaut.

**Avis.** Préserver la correction flottante à pleine confiance. Contrôler aussi les valeurs négatives, les contours et le raccord progressif à la zone de faible confiance.

### R3 · Confirmé dans le contrôleur

Après 120 échantillons de 475 puis de 495 ms par série à 516 ms d’intervalle, l’échelle reste à 100 % et le drapeau de saturation est faux. Le témoin 480/500 descend à 50 %. L’appel est atteignable dans le moteur. `src/studio.cpp:639–640,801–804` mémorise le drapeau de préparation avant la remise à zéro temporelle, donc un grand intervalle seul ne retire pas ce cas du calcul automatique. La durée réelle d’un jeu n’est pas mesurée. La discontinuité du seuil est démontrée.

**Avis.** Accepter les longs intervalles répétés quand le rapport entre temps GPU et intervalle indique une occupation soutenue. Préserver le témoin photo 15/2000 et le démarrage.

### R4 · Confirmé dans le planificateur

En ajoutant 12 ms de travail déclaré et zéro entrée perdue, à 60 Hz en Auto ou 6×, le plan demande 66,64 sorties/s pour une période de 30,01 ms et 64 pour 31,25 ms. La sonde comptabilise des créneaux calculés. Le moteur peut attendre, ignorer des créneaux ou subir un blocage de présentation. Le débit effectivement affiché, les pertes et leur coût ne se déduisent pas de cette sonde.

**Avis.** Conserver la proposition de cumul fractionnaire plafonné. Appliquer le plafond à la génération supplémentaire, en veillant à ne pas ralentir la source brute. Mesurer séparément le nombre de demandes et les présentations réussies sur un moniteur.

### R5 · Confirmé sur l’API du moteur, scénario utilisateur conditionnel

Avec 11 demandes, la reprise réussit. Avec 12 puis 13, trois tentatives échouent pour chaque série. La treizième demande ordinaire est écartée. La mutation de file et la condition d’attente dans `src/studio.cpp:1005–1026,1073–1085` suffisent à exclure une reprise tant qu’elle reste pleine. L’autre fil ne peut pas la libérer. Le panneau ne demande `Refresh` qu’à l’apparition d’une image valide dans `src/app.cpp:598–600`. Envoyer douze `Refresh` à l’initialisation constitue donc une charge artificielle. En session, accumuler d’autres commandes pendant un blocage demeure possible. Aucune panne par interaction utilisateur n’a été reproduite.

**Avis.** Garantir qu’une seule réinitialisation remplace les anciennes demandes au passage en erreur. Tester la concurrence des commandes ordinaires, de la reprise et de l’arrêt. Urgence élevée pour la reprise du moteur, fréquence inconnue.

### Trace d’arbitrage · Incident D3D12 confirmé, origine à isoler

Lecture seule du [protocole](incident.md) et de la [trace](evidence/dxgi.txt). Les comparaisons terminées jusqu’à 65 × 64 sont identiques. L’étape suivante est la taille exacte 64 × 64. La création réussit, puis la vérification du périphérique renvoie `0x887A0006`, soit `DXGI_ERROR_DEVICE_HUNG` dans le SDK local, avant le message de fin de cette étape. Les copies de mouvement et profondeur dans `src/nr.cpp:250–258` comme l’évaluation dans `src/nr.cpp:194–210` peuvent passer par la même vérification de `src/gpu.cpp:162`. La trace ne tranche pas entre elles. Elle ne contient pas d’étape 64 × 64 à capacité conservée.

Le banc force cette taille sur une source de 1920 × 1080. L’échelle minimale de Direct ne permet pas cette paire sur la même source. En revanche, 384 × 288 à 12,5 % donne deux axes ramenés à 64 par `src/studio.cpp:663–669`. Cette géométrie est donc accessible depuis l’interface dans d’autres conditions. La taille, l’ordre des redimensionnements et l’état accumulé du pilote ou du modèle restent des hypothèses distinctes.

**Avis.** Priorité haute de précaution. Éviter temporairement la paire exacte 64 × 64, avant création et avant évaluation, puis couvrir la règle par un test de dimensions sans lancer le modèle. Conserver un message explicite ou un passage à la source brute. Journaliser et vider les messages avant chaque opération GPU à risque. Le succès de 65 × 64 une fois ne garantit pas un seuil universel. Je n’ai pas relancé l’essai limite.
