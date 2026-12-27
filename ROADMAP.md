# DLSS5IT 1.3 · Feuille de route

[Accueil](README.md) · [Dossier technique](docs/TECHNIQUE.md) · [Télécharger la version 1.3 pour Windows x64](https://github.com/therealshulgin/dlss5it/releases/download/v1.3/DLSS5IT-1.3-windows-x64.zip) · [Version 1.2](https://github.com/therealshulgin/dlss5it/releases/tag/v1.2) · [Version 1.1](https://github.com/therealshulgin/dlss5it/releases/tag/v1.1) · [Version 1.0](https://github.com/therealshulgin/dlss5it/releases/tag/v1.0)

**La version 1.3 ajoute l’échelle automatique, la demi-cadence et la génération d’images jusqu’à 6×.** Ces trois options expérimentales sont disponibles en fenêtre flottante, en suivi de fenêtre et en plein écran. [Guide d’utilisation](docs/STUDIO.md) · [Compatibilité GPU](docs/COMPATIBILITE.md#gpu) · [Régler les trois effets](docs/STUDIO.md#effets) · [Mesures de latence](docs/LATENCE.md).

<a id="version-1-3"></a>

## Version 1.3 · Cadence, commandes et stabilité

Le [panneau reste ouvert](docs/STUDIO.md#indicateurs) en plein écran. Le raccourci de l’effet, le témoin DLSS5 ON et le compteur FPS / ms GPU sont configurables. Les deux indicateurs sont facultatifs et indépendants.

Le [diagnostic des DLL au démarrage](docs/STUDIO.md#dll-au-démarrage) indique où remettre l’adaptateur et le modèle. Le panneau peut s’ouvrir sans modèle et la vérification d’empreinte reste obligatoire avant le premier calcul.

**Stabilité après la [revue contradictoire](docs/reviews/2d2b5da/README.md).** Les huit défauts reproduits ont un correctif et des [tests de régression](docs/VALIDATION.md#stabilite). Depuis l’incident GPU, Direct affiche la source originale si le plafond de calcul donne exactement 64 × 64 pixels. La cause de la perte du périphérique reste à établir avant toute levée de cette protection.

**Essais restant à mener.** Vérifier les transitions sur un vrai bureau distant, observer les images de même horodatage pendant le suivi Windows et mesurer les présentations effectivement acceptées à 60 Hz. Conserver les tests avec le modèle privé hors de CTest.

**Priorité aux jeux réels.** Un utilisateur signale un débit très faible dans *THE FINALS* sur RTX 4090. Le [protocole de test](docs/LATENCE.md#jeux-reels) commence par la capture Windows sans extension. Mesurer aussi un jeu hors ligne qui autorise le partage GPU et conserver les résultats de Gate Run comme témoin. La lenteur signalée reste à reproduire.

### Budget GPU et génération d’images

Les trois sorties de Direct utilisent les [réglages de cadence](docs/CADENCE.md). Chaque option démarre désactivée. L’utilisateur garde le choix du nombre de passes et des dimensions de sortie. Les nouvelles fonctions s’exécutent dans DLSS5IT, sans installation dans le jeu ni redistribution de modèles.

| Étape | Travail | Critères de passage | État |
|---|---|---|---|
| A | Piloter l’échelle interne suivant un budget de 30, 60 ou 120 i/s. | Tester la montée, la descente, la saturation et le retour manuel. Comparer les pixels avec et sans recréation du modèle. | Validé sur mire et source animée. Quatre tailles identiques en FP16. |
| B | Half Rate indépendant, avec réutilisation du traitement neuronal sur une capture sur deux. | Garder les détails récents et le HUD. Recalculer sur coupe, reprise et redimensionnement. Compter les appels au modèle. | Testé sur GPU. 50 appels pour 100 captures à une passe. |
| C | Interpoler sur GPU après le dernier traitement. Utiliser le [contrôleur de MFG-Unlocker](third_party/MFG-Unlocker) en mode Auto. | Vérifier les 15 positions de 2× à 6×, les masques du HUD et le nombre d’envois. Éviter la saturation quand la source atteint la fréquence de l’écran. | Interpolation D3D12 locale testée jusqu’à 6×. DLSS-G et XeFG restent séparés. |
| D | Intégrer les options au panneau Direct en français et anglais et aux profils locaux. | Tester chaque option seule et combinée, les formats 1 à 6, la remise à zéro, le gel, la comparaison et la désactivation de l’effet. | 16 tests automatisés réussis. Panneau compact et profils vérifiés lors du jalon initial. |
| E | Qualifier le rendu et le délai sur RTX 4090, d’abord sur source contrôlée puis en jeu autorisé. | Mesurer séparément captures, inférences, intermédiaires et présentations, médiane et p95. Contrôler le HUD, la régularité et les occultations. | [Banc 1080p réalisé](docs/CADENCE.md#banc-anime). Jeu tiers, essais visuels en 4K et haute fréquence à faire. |
| F | Étudier un moteur neuronal de génération optionnel. | Qualifier une interface de textures externe et ses dépendances. Confirmer le moteur exécuté, la prise en charge de la 4090 et les temps d’affichage avant d’annoncer un support. | Recherche ouverte. Le mod complet suppose une intégration dans le jeu. |

Une soumission à DXGI ne garantit pas une image visible. Garder les essais de latence sans interpolation comme référence. Une qualification du générateur NVIDIA exige une preuve d’exécution sur la sortie externe. NvFRUC reste un candidat de comparaison à ×2.

<a id="version-1-2"></a>

## Version 1.2 · Capture et comparaison dans Direct

L’archive Windows de la [version 1.2](https://github.com/therealshulgin/dlss5it/releases/tag/v1.2) contient `DLSS5IT.exe`, son adaptateur `lens-nvngx.dll` et la [source autonome](docs/FLUX-GPU.md#essayer-la-source-autonome) `DLSS5IT-Source.exe`. Le dossier `ReShade` contient l’extension facultative `DLSS5IT-Game.addon64` et sa licence `LICENSE-ReShade.txt`. Le [modèle à fournir](README.md#add-your-own-dll) et ReShade lui-même restent séparés.

- **[Entrée GPU directe](docs/FLUX-GPU.md#jeux)**. L’extension pour ReShade 6.8.0 partage les images des jeux DirectX 11, DirectX 12 et Vulkan x64 en SDR qui autorisent son utilisation. Sur [Gate Run](docs/VALIDATION.md#jeux-explicites), les 129 600 pixels RVB du recadrage sont identiques à la capture Windows pour les trois API. Le partage à la demande, le retour vers Windows, la reprise et le plein écran sans bordure ont été contrôlés. Il reste à qualifier des jeux tiers autorisant les extensions et des configurations Vulkan supplémentaires.
- **[Comparaison des passes dans Direct](docs/STUDIO.md#comparer)**. Le zoom, le rideau, les vues côte à côte, les écarts amplifiés et l’enregistrement PNG restent dans la même fenêtre. Le [gel et la reprise](docs/VALIDATION.md#comparaison-live) sont revalidés dans les trois modes, avec contrôle du retour à la cible suivie après le plein écran 4K. Les [observations sur Canal](docs/DERIVES.md) servent de référence visuelle.

**Mesures sur RTX 4090.** Sur [Gate Run à 1080p et une passe](docs/LATENCE.md#jeux-explicites), le délai entre les appels à `Present` du jeu et de DLSS5IT atteint 6,34 ms en médiane et 8,12 ms au p95 en DirectX 12, avec une file limitée à une image à 60 images/s. Vulkan Mailbox à 58 images/s donne 6,44 et 8,48 ms. Dans ces deux configurations, 540 images sur 540 passent sous 20 ms. Vulkan FIFO reste à 22,55 ms de médiane et Mailbox à 60 images/s est irrégulier. Ces mesures sur le jeu de test excluent le délai physique de l’écran. Les essais du [lecteur vidéo](docs/LATENCE.md#gpu-direct) et de [DirectX 11](docs/LATENCE.md#gate-run) constituent des séries distinctes.

<a id="v2"></a>

## V2 · Travaux à venir

Après le partage GPU et la comparaison introduits en 1.2, la 1.3 apporte les réglages de cadence. Les étapes ci-dessous précisent ce qui reste à développer ou à vérifier pour la V2.

| Ordre | Travail prévu | Comment le vérifier |
|---|---|---|
| 1 | **Étendre les mesures de latence.** Étudier les variations de Vulkan Mailbox à 60 images/s. Compléter le [rapport Gate Run](tools/game-report.ps1) par un graphique intégré qui distingue capture, calcul et attente de présentation. | Mesurer à 1080p et une passe sur une source marquée, un ancien jeu et un émulateur. Viser une médiane sous 20 ms entre présentations sur les sources compatibles. Publier aussi le p95, la proportion sous 20 ms et le débit réel. Mesurer séparément le délai à l’écran avec une caméra rapide. |
| 2 | **Élargir les intégrations GPU.** Tester d’autres jeux autorisant les extensions et d’autres configurations Vulkan. Intégrer le [producteur de texture](docs/FLUX-GPU.md) à un émulateur ou à un lecteur vidéo volontaire. | Faire tourner les deux chemins sur la même séquence. Comparer les pixels, le décalage et la charge GPU. Vérifier la déconnexion et la reprise sans injection dans le jeu. |
| 3 | **Qualifier les réglages de cadence en jeu.** La [version 1.3](docs/CADENCE.md) ajuste déjà l’échelle, réutilise la correction et interpole jusqu’à 6×. | Alterner scènes simples et chargées, mesurer les oscillations et comparer les profils sur le même parcours. Contrôler les détails fins et les textes en mouvement. |
| 4 | **Profils par application.** Mémoriser l’échelle, les effets, les zones du HUD et les raccourcis par jeu. Permettre l’import et l’export locaux. | Alterner deux jeux, redimensionner leurs fenêtres et relancer DLSS5IT. Retrouver les bons réglages sans démarrer de capture à l’insu de l’utilisateur. |
| 5 | **HUD et sous-titres adaptatifs.** Suggérer des masques à partir des éléments fixes et du texte, avec validation et retouche manuelles. | Tester un HUD animé, des barres noires et des sous-titres intermittents. Contrôler que les pixels protégés restent intacts et que les masques disparaissent lors d’un changement de scène. |
| 6 | **Étendre les essais de dérive.** Rejouer les cinq réglages de passes sur une même scène dans chaque mode. | Sur les trois modes, comparer 1, 3, 10, 20 puis 100 passes, figer une image et reprendre la capture. Vérifier le cadrage commun, les zones protégées sur les deux vues et le contenu du PNG. |
| 7 | **Plusieurs écrans et HDR.** Gérer le passage entre moniteurs de DPI et de fréquence différents, puis qualifier une chaîne HDR séparée. | Déplacer la fenêtre en cours de traitement entre deux écrans. Contrôler le cadrage, les noirs et les hautes lumières sur des mires SDR et HDR. |
| 8 | **Compatibilité et diagnostic local.** Étendre la matrice aux RTX 30, 40 et 50, portables compris. Expliquer les erreurs du pilote ou du modèle dès le démarrage. | Vérifier les trois modes et la reprise après perte de périphérique sur chaque configuration annoncée. Exporter un bilan sans image, chemin personnel ni DLL. |

Les deux premières priorités vont de pair. Le [banc de capture Windows](docs/LATENCE.md#capture-windows) montre pourquoi la cadence du jeu et la file de présentation doivent être isolées avant de choisir le prochain chemin de capture.

<a id="version-1-1"></a>

## Archives 1.1 · Fenêtre flottante et inspection d’images

- **Fenêtre flottante.** En mode **Bureau à distance**, la lentille reste au-dessus du panneau et conserve sa source quand le panneau glisse dessous. Une vidéo peut se déplacer sous une zone de taille constante sans interruption du rendu. Placer la lentille sur le panneau sans source active suspend le rendu pour éviter l’autocapture. Le verrouillage et les clics traversants restent inchangés. [Fonctionnement](docs/TECHNIQUE.md#capture).
- **Inspection.** La version 1.1 s’ouvrait sur **Direct** et nommait le profil 2 **Image fixe**. **Figer l’image** (**Ctrl + Alt + C**) ouvrait une vue distincte. **Retour au direct** reprenait la capture. La [version 1.2](docs/STUDIO.md#comparer) conserve le panneau et la fenêtre de sortie pendant le gel.
- **Vérification.** [Tests de superposition et de restauration des profils](docs/VALIDATION.md#version-1-1) sur Windows 11 et RTX 4090.

## Archives 1.0 · Vue d’ensemble

Les jalons J0 à J6 et le journal ci-dessous décrivent la version 1.0 au moment de ses essais. Les commandes d’analyse d’image ont depuis été regroupées dans [Direct](docs/STUDIO.md#comparer).

| Jalon | Livrable observable | Dépend de | État |
|---|---|---|---|
| J0 | Conception, inventaire et protocole | — | Documenté |
| [J1](#j1) | Une image traitée par le modèle, avec preuve d’exécution | J0 | Validé |
| [J2](#j2) | Dix passes comparables, réglages isolés et exports | J1 | Validé |
| [J3](#j3) | Laboratoire interactif, feedback et séries longues | J2 | Validé |
| [J4](#j4) | Lentille alignée et traversante, sans traitement neuronal | J0 | Validé en SDR sur un écran |
| [J5](#j5) | Lentille en direct, une passe puis plusieurs | J2 + J4 | Validé, 1 à 100 passes et 48 essais longs |
| [J6](#j6) | Modes réunis, suivi de fenêtre et version locale utilisable | J3 + J5 | Validé, 168 combinaisons et 30 min de traitement actif |

Les jalons J1 à J6 couvrent la mise au point du moteur et des trois modes. La [dernière étape de la version 1.0](#effets-direct) ajoute le guidage matériel, la stabilisation, les zones du HUD et le nouveau panneau de contrôle.

Les [48 essais du protocole long](docs/PERFORMANCES.md) comparent le suivi en 720p et 1080p avec le plein écran à quatre échelles. Les tests de compatibilité et d’endurance utilisent la version instrumentée avec des [sources contrôlées](docs/SOURCES.md). La compilation de livraison sans sondes a été démarrée séparément.

**Règle de validation** — Cocher une tâche après exécution du test associé. À la fin d’un jalon, consigner dans ce fichier la date, la révision Git, la configuration, le résultat et l’identifiant du dossier de mesures local. Garder hors de Git les captures et bibliothèques. Un essai partiel ou interrompu reste signalé comme tel.

<a id="j1"></a>

## J1 · Preuve sur RTX 4090

**Livrable** — Un banc en ligne de commande qui traite une image fixe sans jeu ouvert, avec diagnostic exploitable en cas d’échec. [Inventaire et précautions](docs/TECHNIQUE.md#inventaire) · [Contrat du modèle](docs/TECHNIQUE.md#modele)

<a id="premier-lot"></a>

### Premier lot de travail, dans l’ordre

1. [x] Créer le projet CMake C++20 x64, un exécutable de test et une cible de tests automatisés. Vérifier la compilation depuis un dossier de build vide en Debug et Release. Documenter les commandes réellement validées.
2. [x] Énumérer les adaptateurs, sélectionner la RTX 4090 du banc et produire un journal GPU, pilote, LUID, versions SDK, budget mémoire et mode de diagnostic D3D12.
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
- [x] Lancer les quatre séries de dix évaluations sur une photo, une scène de jeu et une mire. Exporter le manifeste, les images numérotées et les mesures.
- [x] Tester une force à la fois sur 0–1, puis hors plage par paliers. Relever les erreurs, plateaux et saturations. Comparer les styles et les masques.
- [x] Vérifier les identités du [gain externe](docs/BANC.md#gain) à 0 et à 1. Réserver l’amplification au-delà de 1 à une série étiquetée.
- [x] Annoter les premières altérations visibles ou leur absence, avec une zone et une passe précises. [Observations sur les trois entrées](docs/CORPUS.md) · [Série longue sur le canal](docs/BANC.md#laboratoire).

**Pour passer à J3 et J5**, chaque série T1 à T4 contient 11 images par source, original inclus, et 10 évaluations tracées. Les premières passes concordent à la tolérance établie sur les témoins. Une répétition à configuration identique doit pouvoir être comparée et toute divergence significative expliquée. Une absence de dérive est un résultat valide.

**J2 validé le 26 décembre 2026** sur RTX 4090, pilote 621.01, build Release, révision de référence `9f95c39`. Les deux exécutions du [corpus J2](docs/CORPUS.md) totalisent 240 évaluations. La passe 1 est identique dans les quatre séries pour chaque image. Les 132 PNG numérotés ont tous été reproduits à l’octet près. Les identifiants des six dossiers sous `runs/`, dont `lab-20261226-105724-476-60288` pour Wesnoth, et les empreintes des binaires figurent dans le rapport. Le contrôle GPU du gain a réussi avec le code de `2988e7d`. Le [test d’export](docs/BANC.md#gain) aux gains 0, 1 et 2 a également réussi.

<a id="j3"></a>

## J3 · Laboratoire et boucle continue

**Livrable** — Un panneau Dear ImGui pour explorer les étapes et piloter une série sans modifier le code. [Définition des quatre mécanismes](docs/TECHNIQUE.md#experiences)

- [x] Charger un PNG, choisir les paramètres, afficher l’original et une passe au même zoom, déplacer un séparateur et naviguer dans l’historique des images.
- [x] Distinguer visuellement forces internes, nombre de passes, gain shader et taux de feedback. Ajouter des réglages de référence et un retour aux valeurs de départ.
- [x] Essayer β à 0, 0,5, 0,9 et 1 avec une horloge autonome, pause, pas suivant, remise à zéro et annulation.
- [x] Exécuter 20, 50 puis 100 étapes. Borner les ressources GPU et la file d’écriture. Simuler une erreur d’export et vérifier la reprise depuis l’original.

**Pour valider**, à β = 1 et à historique identique, les dix premières étapes reproduisent la série récursive de J2 dans sa tolérance. À β = 0, retrouver la série sans réinjection. Une série de 100 étapes peut se terminer ou être interrompue sans figer le panneau. Le journal distingue fin normale, arrêt demandé et erreur. Aucun nouveau calcul ne part après prise en compte de l’arrêt.

**J3 validé le 26 décembre 2026** sur RTX 4090. Le [journal des essais](docs/STUDIO.md) détaille les 40 comparaisons exactes avec J2, les essais de pause et de reprise et les 100 passes pendant lesquelles le panneau est resté actif. L’historique des passes est borné à 384 Mio en RAM. La commande d’export passe par la file bornée du fil de travail.

<a id="j4"></a>

## J4 · Lentille sans traitement neuronal

**Livrable** — Un cadre déplaçable qui restitue une zone du bureau SDR à sa taille exacte. [Capture et synchronisation](docs/TECHNIQUE.md#capture)

- [x] Capturer un moniteur, découper la zone cliente et transférer l’image entre D3D11 et D3D12 sur le même GPU. Vérifier la copie avec deux grilles de périodes différentes et un motif coloré de coordonnées connues.
- [x] Afficher en mode réglage puis en mode verrouillé traversant. Tester un raccourci de sortie global et le cas où ce raccourci est déjà utilisé.
- [x] Exclure lentille et panneau de la capture. Afficher un motif témoin uniquement sur la surcouche et chercher ce motif dans l’image brute.
- [x] Tester déplacement, redimensionnement, changement d’échelle, bord d’écran, interruption de capture et reprise. Ajouter l’affichage plein écran sans bordure.

**Pour valider**, mesurer au plus un pixel physique d’erreur sur une mire statique à 100 % et 150 % de mise à l’échelle. Le témoin doit rester absent pendant 60 s de capture animée. Une exclusion refusée masque la surcouche. Dix cycles verrouillage, clic sur une cible sous-jacente et déverrouillage doivent préserver la commande de sortie.

**Vérifié aux trois échelles.** Mire et recadrage avec décalage d’un pixel à 100 %, 150 % et 250 %. À 250 %, 3 071 trames sur 60 s sans témoin visible. Quatre coins et plein écran traités, dix cycles de verrouillage avec routage synthétique des clics. Interruption et reprise sur la même cible. [Preuves et limites](docs/VALIDATION.md).

<a id="j5"></a>

## J5 · Traitement en direct

**Livrable** — La lentille traite une source animée et affiche son coût. [Protocole de mesure](docs/TECHNIQUE.md#mesures)

- [x] Brancher le même adaptateur NR que le laboratoire. Comparer une capture figée et le résultat hors ligne avec le même état initial.
- [x] Régler de 1 à 100 passes par image en direct, changer le nombre au clavier dans le cadre verrouillé et interrompre une série longue. [Essais 720p et comparaison avec T2](docs/STUDIO.md#multipasse).
- [x] Traiter d’abord une passe à mouvement nul. Ajouter l’estimation du mouvement sur les captures brutes et comparer les deux chemins sur translation, coupe et défilement d’un HUD. [Mesures, mouvement et contrôle visuel](docs/MOUVEMENT.md).
- [x] Réinitialiser les historiques lors des discontinuités. Vérifier le retour à l’image propre après déplacement et changement de source.
- [x] Mesurer la capture seule, une passe puis deux et trois si le budget le permet. Pour chaque configuration, réaliser trois essais de 60 s après 10 s de chauffe, en 720p puis 1080p.
- [x] Afficher temps GPU, débit utile, images abandonnées, âge de la capture et consommation mémoire. Permettre de réduire la résolution interne sans modifier la taille de la lentille.

**Pour valider la fonction**, le direct doit rester réactif, sans accumulation d’images en retard. Le rapport donne pour chaque scénario les médianes et p95 des temps, les débits, les pertes et les pics de mémoire. Vérifier visuellement textes, bords mobiles et rémanence après une coupe.

**Cible de confort proposée** — Tenir 30 images distinctes par seconde en moyenne sur chacun des trois essais à 720p, une passe, sur une source stable à 60 i/s. Si elle est manquée, publier le meilleur profil mesuré et ouvrir une tâche d’optimisation. Garder la distinction entre un effet fonctionnel et un profil recommandé pour jouer.

**Résultats en suivi.** Sur mire 400 × 400 à échelle native, le recadrage brut figé est identique à la source. Le direct et le labo coïncident en RGB pour les passes 1 et 10 dans la zone utile. Sur le lecteur Direct3D, les trois essais officiels de 60 s à une passe en 720p, après 10 s de chauffe chacun, ont présenté 3 599, 3 600 et 3 600 codes vidéo distincts. La cible de 30 i/s est atteinte sur ce clip. En 1080p, les trois essais à une passe ont chacun atteint 3 600 codes. Les temps GPU médians à une passe sont de 2,76 et 3,68 ms. Le délai entre les appels de présentation du lecteur et de la lentille est proche de 65 ms.

<a id="j6"></a>

## J6 · Version locale utilisable

**Livrable** — Une application Windows x64 réunissant les deux usages, avec guide de lancement local et limitations connues.

- [x] Ajouter le [suivi d’une fenêtre](docs/STUDIO.md#suivi), gérer changement de premier plan, réduction et fermeture. Rétablir la dernière taille de lentille valide.
- [x] Passer du direct au laboratoire sur une image figée puis reprendre avec un historique propre. Permettre la boucle réglable sur capture vivante.
- [x] Enregistrer localement les profils Direct, Laboratoire et Expérimental, avec retour rapide à l’original. Confirmer visuellement tout réglage hors plage.
- [x] Tester une photo, une vidéo locale non protégée, un jeu ancien ou émulateur en mode fenêtré et une application avec texte. Documenter les incompatibilités.
- [x] Repartir d’une compilation propre. Vérifier le démarrage sans DLL, la détection de la mauvaise variante, la gestion d’une perte de source et les instructions de récupération.

**Pour valider**, effectuer une session de 30 min avec au moins dix changements de source ou de mode. Vérifier le raccourci d’arrêt, l’absence de fenêtre orpheline et l’absence de croissance continue de la mémoire après retour au même état. Joindre un bilan local des réglages testés et de leurs limites. Aucun binaire tiers ne rejoint l’historique Git.

**J6 validé le 26 décembre 2026.** Les trois modes ont traité les huit sources à sept réglages chacun. La fenêtre flottante, alors nommée « cadre libre », a aussi traité Chrome et Blender. L’essai sur émulateur a utilisé un programme de test original. Les 24 séquences d’[endurance](docs/VALIDATION.md) ont alterné les trois modes dans le même processus, avec 20 arrêts et quatre gels au laboratoire. Aucune fenêtre orpheline ni hausse continue de mémoire observée aux points de repos.

<a id="effets-direct"></a>

## DLSS5IT 1.0 · Mouvement, HUD et latence

- [x] Proposer [NVIDIA Optical Flow](docs/OPTICAL-FLOW.md) dans les trois modes avec profils équilibré et détaillé. Garder les images et les vecteurs en mémoire vidéo.
- [x] Stabiliser la dernière passe par reprojection, y compris sans Optical Flow. Vérifier les occultations sur des mires, les changements de dimensions et la baisse de variation sur translation.
- [x] Restituer les pixels du HUD après traitement et permettre de tracer jusqu’à quatre zones sur le plan ou l’aperçu en direct. Vérifier le redimensionnement de la fenêtre.
- [x] Rendre les trois options indépendantes. [Contrôler](docs/VALIDATION.md#effets-direct) les huit combinaisons par mode, la boucle, les profils et le retour à l’original.
- [x] Refaire le panneau, séparer rendu et modèle, vérifier le tracé et préserver les profils enregistrés au format initial.
- [x] Réduire la [latence médiane](docs/LATENCE.md) de 64,53 à 56,96 ms en suivi 1080p à une passe. Maintenir environ 60 images distinctes par seconde sur trois essais de 60 s.

## Pistes pour la suite

| Piste | Condition pour l’ouvrir |
|---|---|
| Profondeur estimée et optimisation du mouvement sur scènes réelles | Artefacts de mouvement ou d’occlusion reproductibles malgré le guidage de base |
| Détection automatique du HUD et profils par application | Déformation répétée de zones connues, visible dans le corpus |
| HDR, plusieurs écrans et configurations multi-GPU | Parcours SDR stable et matériel de comparaison disponible |
| Export vidéo original et traité, balayage automatique des réglages | Séries d’images reproductibles, débit d’écriture et espace disque mesurés |
| Comparaison de versions de DLSS-NR | Nouvelle variante identifiée et validée séparément par J1, sur les mêmes témoins |

Le [masque manuel hors écran](docs/DERIVES.md) conserve le compteur de vie original jusqu’à 200 passes. En direct, les zones suivent les proportions du rectangle affiché. Il reste à comparer des caméras à mouvement fractionnaire sur des jeux réels et à mesurer la latence physique à l’écran.

## Journal de validation

| Date | Jalon | Révision ou repère | Résultat et preuve |
|---|---|---|---|
| 2026-12-26 | J0 | `d820f88` | Inventaire statique, architecture et protocole consignés. [Empreintes et limites](docs/TECHNIQUE.md#inventaire). Aucun essai d’inférence. |
| 2026-12-26 | J1 | `9c58736` | [Essais J1](docs/BANC.md) sur RTX 4090, pilote 621.01. Debug et Release testés, modèle 310.8.0.0. Rejeu du lac identique dans un processus neuf. |
| 2026-12-26 | J2 partiel | Laboratoire hors ligne | `j2-canal`, `j2-lake`, `j2-chart`, `j2-canal-long` et `j2-canal-max`. Séries T1 à T4, comparaison HTML et mesures contrôlées. Essais synthétiques initiaux. |
| 2026-12-26 | J2 | `9f95c39` et `2988e7d` | [Six exécutions](docs/CORPUS.md) et `studio-gain-66512-432112703`. Corpus et gain validés. |
| 2026-12-26 | J3 | `2988e7d` | RTX 4090, pilote 621.01. Références `j2-canal`, journaux `local/cache/studio-64092-*.log`, série 100 et inspection à 200 %. |
| 2026-12-26 | J4 et J5 partiels | `2988e7d` | [Tests de capture et d’interface](docs/STUDIO.md), journaux `local/cache/studio-62172-*.log`. 250 %, 720p animé, gain 1 et mouvement nul. |
| 2026-12-26 | J5 partiel | `1750b7b` | [Direct multipasse](docs/STUDIO.md#multipasse) sur RTX 4090, pilote 621.01. Journal `local/cache/studio-52708-*.log`, essai animé à 1, 3, 10 et 20 passes, image fixe à 100 passes et arrêt en cours de calcul. |
| 2026-12-26 | J6 partiel | `cd47a60` | [Suivi de fenêtre](docs/STUDIO.md#suivi) sur RTX 4090, pilote 621.01, Windows à 250 %. Journaux `local/cache/studio-53920-*.log` et `local/cache/studio-57328-*.log`. Fenêtre Win32 avec bordures et fenêtre D3D11 sans bordure dans un second processus. |
| 2026-12-26 | J5 partiel | `e7507f3` | Défilement, HUD et coupe avec le vrai modèle. [Protocole](docs/MOUVEMENT.md) et 33 PNG répétés à l’identique, `motion-20261226-122158`. |
| 2026-12-26 | J3 prolongé | Moteur de test | [Dérive jusqu’à 200 passes](docs/DERIVES.md) sur deux sources, 1 200 évaluations hors écran, `derive-20261226-122412` et `loop-20261226-122451`. |
| 2026-12-26 | J4 à J6 partiels | `406c46a`, `f6777e0` | Panneau, profils, compteurs, exports JSON et essais de non-régression. Journaux `studio-61180-*`, `studio-54240-*`, `studio-62416-*` et `studio-gain-19448-436450750`. |
| 2026-12-26 | J5 partiel | `fefb02c` | L’essai initial `bench-54804-436919937` a été interrompu pendant le deuxième relevé. Après séparation du chronométrage du lecteur, la série `bench-48852-437173781` atteint la cible à une passe en 720p. Elle a ensuite été interrompue au quatorzième relevé achevé, sur perte du premier plan. Elle est exclue du bilan final. |
| 2026-12-26 | J4 | `06fcb80` | [Géométrie et exclusion](docs/VALIDATION.md) sur RTX 4090, pilote 621.01. `dpi-verification.log`, `capture-long-130725.log`, `capture-lifecycle-130358.log`, `smoke-44084.log`, `window-test-47648.log`. Échelle initiale de 250 % restaurée. |
| 2026-12-26 | J5 et J6 partiels | Série de développement de `06fcb80` | `sources-20261226-125425-110-48616`, 126 combinaisons dont Snes9x et vidéo D3D11. `sources-20261226-125707-044-52508`, cadre libre et boucle. `studio-suite-130709.log`, références J2 et reprise. `soak-12988-439093796`, répétition de 48 s actives après correction des ressources. |
| 2026-12-26 | J5 mesures B | `06fcb80` et reprise instrumentée | 36 fenêtres de 60 s vérifiées en 720p puis 1080p. `bench-65712-439291656`, `bench-69396-440556546`, `bench-45784-441643375`. Interruption au 12ᵉ essai 1080p, reprise au début de la chauffe du 12ᵉ. Aucun relevé partiel retenu. |
| 2026-12-26 | J5 mesures C | `3683569` | `bench-16600-442138453`. Moniteur 4K à quatre échelles internes, 12 essais de 60 s. Une passe native à 59,98 codes vidéo distincts/s, 10,48 ms GPU en médiane et 64,50 ms entre les appels de présentation. |
| 2026-12-26 | J5 | Essai de réinitialisation | `sources-20261226-141740-244-6976`, première passe RGB exacte après déplacement puis changement de scène pendant la pause d’une boucle vivante. [Mesures](docs/PERFORMANCES.md) et [limitations](docs/VALIDATION.md). |
| 2026-12-26 | J6 profils | Panneau Release | `runs/profiles-63240-444399234`. Écriture et relecture des trois profils et des trois modes, contrôle visuel de l’avertissement « Forces > 1 » dans `extended.png`. Aucune activation automatique. |
| 2026-12-26 | J6 compatibilité | `0e79b0b` et sources de test | `sources-20261226-143346-140-29076`, [168 combinaisons vérifiées](docs/COMPATIBILITE.md). Huit sources, trois modes, sept réglages de 1 à 100 passes. Snes9x x64 et programme de test sans sauvegarde. |
| 2026-12-26 | J6 endurance | `0e79b0b` | `soak-15972-444500015`, 1 802,625 s actives, deux interruptions récupérées, 24 restaurations. De 1 264 à 1 264 handles au repos. |
| 2026-12-26 | J6 · Compilation sans sondes | `b2b735c` et banc complémentaire | RTX 4090, pilote 621.01. `extra-sources-20261226-150641-562-47324`, 14 essais en cadre libre. 9/9 en Debug et Release. Démarrages sans sondes, processus 19780 et 46920. [Compte rendu](docs/VALIDATION.md). |
| 2026-12-26 | Essais hors écran · Optical Flow | Banc CUDA hors écran | `flow-20261226-151753-1` et `flow-20261226-151802-2`. 250 lignes par série, 45 PNG identiques entre les séries. 10 tests sur 10 avec CUDA. Les 33 PNG de J5 sont reproduits dans `motion-20261226-151912`. |
| 2026-12-26 | Essais hors écran · Stabilité | Extension de `3d2dff9` | `grid-20261226-152034-1` et `grid-20261226-152044-2`, 51 PNG identiques entre les séries, témoins reproduits et baisse de la variation sur cinq zones synthétiques. |
| 2026-12-26 | Essais hors écran · HUD | Extension de `346f556` | `hud-20261226-152311`, dix images de Wesnoth et un bandeau de test. Vérification RGBA exacte à l’intérieur et à l’extérieur du rectangle. 11 tests sur 11 en Release avec les deux bancs facultatifs. |
| 2026-12-26 | 1.0 · Moteur et panneau | `6edcf5a`, `18fc9bb` | `sources-20261226-195211-664-62328`, 42 contrôles en direct. Tracé, stockage et suivi vérifiés. [Rapport](docs/VALIDATION.md#effets-direct). |
| 2026-12-26 | 1.0 · Délai | `6590c9e`, `18fc9bb` | `bench-42992-463538250`, 10 801 changements, 5,01 ms de médiane après capture. [Comparaison](docs/LATENCE.md). |
