# DLSS5IT · Feuille de route

[Accueil](README.md) · [Dossier technique](docs/TECHNIQUE.md) · État initial du 26 décembre 2026

**J1 validé sur RTX 4090** — [Mesures et commandes](docs/BANC.md). Les quatre séries de dix passes et une série récursive de cent passes ont été exécutées sur images synthétiques. [Résultats et limites](docs/BANC.md#laboratoire). La fluidité en jeu constitue une seconde validation indépendante.

## Vue d’ensemble

| Jalon | Livrable observable | Dépend de | État |
|---|---|---|---|
| J0 | Conception, inventaire et protocole | — | Documenté |
| [J1](#j1) | Une image traitée par le modèle, avec preuve d’exécution | J0 | Validé |
| [J2](#j2) | Dix passes comparables, réglages isolés et exports | J1 | En cours |
| [J3](#j3) | Laboratoire interactif, feedback et séries longues | J2 | À faire |
| [J4](#j4) | Lentille alignée et traversante, sans traitement neuronal | J0 | Indépendant de J1 |
| [J5](#j5) | Lentille en direct, une passe puis plusieurs | J2 + J4 | À faire |
| [J6](#j6) | Modes réunis, suivi de fenêtre et version locale utilisable | J3 + J5 | À faire |

L’ordre conseillé pour une personne est J1 → J2 → J3 → J4 → J5 → J6. J4 peut avancer pendant l’analyse d’un blocage du modèle. La preuve J1 reste obligatoire pour qualifier une sortie de DLSS 5. Les dates de livraison seront estimées après la mesure de compatibilité et de coût du modèle.

**Règle de validation** — Cocher une tâche après exécution du test associé. À la fin d’un jalon, consigner dans ce fichier la date, la révision Git, la configuration, le résultat et l’identifiant du dossier de mesures local. Garder hors de Git les captures et bibliothèques. Un essai partiel ou interrompu reste signalé comme tel.

<a id="j1"></a>

## J1 · Preuve sur RTX 4090

**Livrable** — Un banc en ligne de commande qui traite une image fixe sans jeu ouvert, avec diagnostic exploitable en cas d’échec. [Inventaire et précautions](docs/TECHNIQUE.md#inventaire) · [Contrat du modèle](docs/TECHNIQUE.md#modele)

<a id="premier-lot"></a>

### Premier lot de travail, dans l’ordre

1. [x] Créer le projet CMake C++20 x64, un exécutable de test et une cible de tests automatisés. Vérifier la compilation depuis un dossier de build vide en Debug et Release. Documenter les commandes réellement validées.
2. [x] Énumérer les adaptateurs, sélectionner explicitement la 4090 et produire un journal GPU, pilote, LUID, versions SDK, budget mémoire et mode de diagnostic D3D12.
3. [x] Générer une mire SDR avec repères dans les coins, aplats et dégradés. Valider le trajet PNG → texture → copie → PNG puis les conversions seules. Comparer les pixels décodés, sans comparer les octets compressés.
4. [x] Vérifier séparément le chemin, l’architecture x64, l’empreinte, la signature et les dépendances du modèle choisi. Tester les cas chemin absent et empreinte inattendue avant tout chargement. Vérifier l’interface NGX et la gestion de durée de vie.
5. [x] Initialiser le modèle dans le banc, créer la fonctionnalité, évaluer une image texturée puis attendre la fin du travail GPU avant lecture. Journaliser les codes de retour de chaque étape. Libérer les ressources et recommencer dans un processus neuf.
6. [x] Produire l’original, la conversion témoin, la sortie NR et une carte des différences. Mesurer temps de création, coût GPU d’une passe après chauffe, variation de mémoire et répétabilité.

**Pour passer à J2**, la copie brute doit être fidèle au pixel près. La sortie NR doit être écrite, de taille correcte, finie, non uniforme sur la scène texturée, et distincte de la conversion seule au-delà du bruit de répétition. Vérifier sur au moins deux scènes et exclure une simple erreur de gamma ou de canaux. Le chemin en échec doit produire un code de sortie non nul et nommer l’étape fautive.

**Si J1 échoue**, archiver le premier code natif et la configuration, identifier si le problème tient au chargement, à l’interface, aux formats ou au matériel. Reprendre J1 après correction. J4 peut continuer avec la copie témoin.

<a id="j2"></a>

## J2 · Dix passes et forces extrêmes

**Livrable** — Une série rejouable, lisible sans interface graphique. [Protocole T0 à T4](docs/TECHNIQUE.md#protocole)

- [x] Conserver l’original intact, alterner deux textures de travail et prendre en charge les historiques réinitialisé et conservé.
- [ ] Lancer les quatre séries de dix évaluations sur une photo, une scène de jeu et une mire. Exporter le manifeste, les images numérotées et les mesures.
- [x] Tester une force à la fois sur 0–1, puis hors plage par paliers. Relever les erreurs, plateaux et saturations. Comparer les styles et les masques.
- [ ] Vérifier les identités du gain externe à 0 et à 1. Réserver l’amplification au-delà de 1 à une série étiquetée.
- [ ] Annoter les premières altérations visibles ou leur absence, avec une zone et une passe précises. [Repères sur le canal](docs/BANC.md#laboratoire), seuil fin à préciser sur le corpus élargi.

**Pour passer à J3 et J5**, chaque série T1 à T4 contient 11 images par source, original inclus, et 10 évaluations tracées. Les premières passes concordent à la tolérance établie sur les témoins. Une répétition à configuration identique doit pouvoir être comparée et toute divergence significative expliquée. Une absence de dérive est un résultat valide.

<a id="j3"></a>

## J3 · Laboratoire et boucle continue

**Livrable** — Un panneau Dear ImGui pour explorer les étapes et piloter une série sans modifier le code. [Définition des quatre mécanismes](docs/TECHNIQUE.md#experiences)

- [ ] Charger un PNG, choisir les paramètres, afficher l’original et une passe au même zoom, déplacer un séparateur et naviguer dans l’historique des images.
- [ ] Distinguer visuellement forces internes, nombre de passes, gain shader et taux de feedback. Ajouter des réglages de référence et un retour aux valeurs de départ.
- [ ] Essayer β à 0, 0,5, 0,9 et 1 avec une horloge autonome, pause, pas suivant, remise à zéro et annulation.
- [ ] Exécuter 20, 50 puis 100 étapes. Borner les ressources GPU et la file d’écriture. Simuler une erreur d’export et vérifier la reprise depuis l’original.

**Pour valider**, à β = 1 et à historique identique, les dix premières étapes reproduisent la série récursive de J2 dans sa tolérance. À β = 0, retrouver la série sans réinjection. Une série de 100 étapes peut se terminer ou être interrompue sans figer le panneau. Le journal distingue fin normale, arrêt demandé et erreur. Aucun nouveau calcul ne part après prise en compte de l’arrêt.

<a id="j4"></a>

## J4 · Lentille sans traitement neuronal

**Livrable** — Un cadre déplaçable qui restitue une zone du bureau SDR à sa taille exacte. [Capture et synchronisation](docs/TECHNIQUE.md#capture)

- [ ] Capturer un moniteur, découper la zone cliente et transférer l’image entre D3D11 et D3D12 sur le même GPU. Vérifier la copie avec une grille numérotée.
- [ ] Afficher en mode réglage puis en mode verrouillé traversant. Tester un raccourci de sortie global et le cas où ce raccourci est déjà utilisé.
- [ ] Exclure lentille et panneau de la capture. Afficher un motif témoin uniquement sur la surcouche et chercher ce motif dans l’image brute.
- [ ] Tester déplacement, redimensionnement, changement d’échelle, bord d’écran, interruption de capture et reprise. Ajouter l’affichage plein écran sans bordure.

**Pour valider**, mesurer au plus un pixel physique d’erreur sur une mire statique à 100 % et 150 % de mise à l’échelle. Le témoin doit rester absent pendant 60 s de capture animée. Une exclusion refusée masque la surcouche. Dix cycles verrouillage, clic sur une cible sous-jacente et déverrouillage doivent préserver la commande de sortie.

<a id="j5"></a>

## J5 · Traitement en direct

**Livrable** — La lentille traite une source animée et affiche son coût. [Protocole de mesure](docs/TECHNIQUE.md#mesures)

- [ ] Brancher le même adaptateur NR que le laboratoire. Comparer une capture figée et le résultat hors ligne avec le même état initial.
- [ ] Traiter d’abord une passe à mouvement nul. Ajouter l’estimation du mouvement sur les captures brutes et comparer les deux chemins sur translation, coupe et défilement d’un HUD.
- [ ] Réinitialiser les historiques lors des discontinuités. Vérifier le retour à l’image propre après déplacement et changement de source.
- [ ] Mesurer la capture seule, une passe puis deux et trois si le budget le permet. Pour chaque configuration, réaliser trois essais de 60 s après 10 s de chauffe, en 720p puis 1080p.
- [ ] Afficher temps GPU, débit utile, images abandonnées, âge de la capture et consommation mémoire. Permettre de réduire la résolution interne sans modifier la taille de la lentille.

**Pour valider la fonction**, le direct doit rester réactif, sans accumulation d’images en retard. Le rapport donne pour chaque scénario les médianes et p95 des temps, les débits, les pertes et les pics de mémoire. Vérifier visuellement textes, bords mobiles et rémanence après une coupe.

**Cible de confort proposée** — Tenir 30 images distinctes par seconde en moyenne sur chacun des trois essais à 720p, une passe, sur une source stable à 60 i/s. Si elle est manquée, publier le meilleur profil mesuré et ouvrir une tâche d’optimisation. Garder la distinction entre un effet fonctionnel et un profil recommandé pour jouer.

<a id="j6"></a>

## J6 · Version locale utilisable

**Livrable** — Une application Windows x64 réunissant les deux usages, avec guide de lancement local et limitations connues.

- [ ] Ajouter le suivi d’une fenêtre, gérer changement de premier plan, réduction et fermeture. Rétablir la dernière taille de lentille valide.
- [ ] Passer du direct au laboratoire sur une image figée puis reprendre avec un historique propre. Permettre la boucle réglable sur capture vivante.
- [ ] Enregistrer localement les profils Direct, Laboratoire et Expérimental, avec retour rapide à l’original. Confirmer visuellement tout réglage hors plage.
- [ ] Tester une photo, une vidéo locale non protégée, un jeu ancien ou émulateur en mode fenêtré et une application avec texte. Documenter les incompatibilités.
- [ ] Repartir d’une compilation propre. Vérifier le démarrage sans DLL, la détection de la mauvaise variante, la gestion d’une perte de source et les instructions de récupération.

**Pour valider**, effectuer une session de 30 min avec au moins dix changements de source ou de mode. Vérifier le raccourci d’arrêt, l’absence de fenêtre orpheline et l’absence de croissance continue de la mémoire après retour au même état. Joindre un bilan local des réglages testés et de leurs limites. Aucun binaire tiers ne rejoint l’historique Git.

## Après la première version

Prioriser ces pistes à partir des mesures, sans retarder la première preuve.

| Piste | Condition pour l’ouvrir |
|---|---|
| NVIDIA Optical Flow et profondeur estimée | Artefacts de mouvement ou d’occlusion reproductibles malgré le guidage de base |
| Masques manuels, protection du HUD et profils par application | Déformation répétée de zones connues, visible dans le corpus |
| HDR, plusieurs écrans et configurations multi-GPU | Parcours SDR stable et matériel de comparaison disponible |
| Export vidéo original et traité, balayage automatique des réglages | Séries d’images reproductibles, débit d’écriture et espace disque mesurés |
| Comparaison de versions de DLSS-NR | Nouvelle variante identifiée et validée séparément par J1, sur les mêmes témoins |

## Journal de validation

| Date | Jalon | Révision ou repère | Résultat et preuve |
|---|---|---|---|
| 2026-12-26 | J0 | `d820f88` | Inventaire statique, architecture et protocole consignés. [Empreintes et limites](docs/TECHNIQUE.md#inventaire). Aucun essai d’inférence. |
| 2026-12-26 | J1 | `9c58736` | [Essais J1](docs/BANC.md) sur RTX 4090, pilote 621.01. Debug et Release testés, modèle 310.8.0.0. Rejeu du lac identique dans un processus neuf. |
| 2026-12-26 | J2 partiel | Laboratoire hors ligne | `j2-canal`, `j2-lake`, `j2-chart`, `j2-canal-long` et `j2-canal-max`. Séries T1 à T4, comparaison HTML et mesures contrôlées. Restent les images réelles, les annotations et le gain externe. |
