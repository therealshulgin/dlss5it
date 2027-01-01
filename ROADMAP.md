# DLSS5IT · De la 1.8 à la 2.0

[Accueil](README.md) · [Dossier technique](docs/TECHNIQUE.md) · [Télécharger la version 1.8 pour Windows x64](https://github.com/therealshulgin/dlss5it/releases/download/v1.8/DLSS5IT-1.8-windows-x64.zip) · [Version 1.7](https://github.com/therealshulgin/dlss5it/releases/tag/v1.7) · [Version 1.6](https://github.com/therealshulgin/dlss5it/releases/tag/v1.6) · [Version 1.4.1](https://github.com/therealshulgin/dlss5it/releases/tag/v1.4.1) · [Version 1.4](https://github.com/therealshulgin/dlss5it/releases/tag/v1.4) · [Version 1.3](https://github.com/therealshulgin/dlss5it/releases/tag/v1.3) · [Version 1.2](https://github.com/therealshulgin/dlss5it/releases/tag/v1.2) · [Version 1.1](https://github.com/therealshulgin/dlss5it/releases/tag/v1.1) · [Version 1.0](https://github.com/therealshulgin/dlss5it/releases/tag/v1.0)

<a id="version-1-8"></a>
## 1.8 · Netteté, mouvement rapide et réseau rapide

La [version 1.8](https://github.com/therealshulgin/dlss5it/releases/tag/v1.8) corrige les défauts relevés dans la 1.7 et ajoute le choix du réseau. Voir la [validation du ZIP](docs/VALIDATION.md#version-1-8) et les [mesures](docs/VALIDATION.md#mesures-1-8).

- [x] Garder le détail de la capture sous 100 % et n’y ajouter que le changement du modèle. Couvrir la passe de référence, les écarts, l’export, la demi-cadence et le rendu découplé.
- [x] Donner à FSR des vecteurs de longue portée et protéger les viseurs fixes de ses intermédiaires.
- [x] Rouvrir Direct après une erreur du moteur ou de la capture avec DLSS Super Resolution, sans quitter l’application.
- [x] Proposer le réseau rapide quand le fichier de modèle en contient un. Profils au format 14.
- [x] Avertir dans les guides que certains jeux en ligne interdisent les fenêtres superposées. Ajouter des images avant et après au README.
- [x] [Valider l’archive extraite](docs/VALIDATION.md#version-1-8) dans un dossier vierge.
- [ ] Mesurer ces correctifs dans un jeu en mouvement, sur un écran de plus de 60 Hz et sur une autre carte.
- [ ] Séparer en étapes la fonction de capture de Direct, qui compte environ 1 000 lignes, avant d’ajouter des options.
- [ ] Réduire les contours sombres qui restent sous 100 % à partir de trois passes.
- [ ] Réduire les erreurs de FSR sur les petits objets rapides, les éléments semi-transparents et les menus dont la sélection saute d’une entrée à l’autre.

<a id="version-1-7"></a>
## 1.7 · Génération AMD, capture et stabilité

La [version 1.7](https://github.com/therealshulgin/dlss5it/releases/tag/v1.7) propose FSR 3.1 par défaut, DLSS Super Resolution en option et la protection automatique du HUD. Elle inclut la capture DXGI, la cadence neuronale adaptative et la calibration matérielle. Voir la [validation du ZIP](docs/VALIDATION.md#version-1-7), les [mesures en jeu](docs/VALIDATION.md#finals-hud) et les [contrôles sur mire](docs/VALIDATION.md#hud-auto).

- [x] Protéger automatiquement les traits fixes et contrastés du HUD sur fond mobile. Commande FR/EN indépendante des zones manuelles, désactivée par défaut, profils au format 13.
- [x] Restaurer le masque sur les images réelles et sur les intermédiaires FSR et NVIDIA à 2×, y compris avec la seconde file NVIDIA. Vérifier la libération, le recadrage et les transitions sur mire.
- [ ] Mesurer les faux positifs sur des scènes de jeu annotées. Examiner les pixels semi-transparents, les sous-titres, les changements de viseur, les objets masqués puis découverts, les panoramiques et les interfaces mobiles. Tester les facteurs NVIDIA supérieurs à 2× sur matériel compatible.
- [x] [Comparer dans THE FINALS](docs/VALIDATION.md#finals-hud) la génération coupée, FSR et NVIDIA à 2×, avec et sans DLSS SR, en conservant le focus du jeu. Distinguer les entrées libres des entrées ralenties par le banc. Décrire séparément les pertes, les envois et les rafraîchissements observés.
- [x] Détecter les traits bordés et les points compacts. Mesurer la couverture du réticule et les pixels de décor retenus sur des recadrages locaux, hors mesures de latence. Conserver les protections manuelles.
- [x] Réduire les traînées du rendu découplé sur les surfaces découvertes. Contrôler les bords de panoramique, les déplacements fractionnaires, les rampes de luminosité et les textures stables avec un témoin.
- [ ] Refaire les comparaisons sur un autre GPU et sur une source réellement lente avec un écran rapide. Vérifier la visibilité des intermédiaires et le délai des commandes par mesure externe. Chercher un p95 sous 20 ms sans réduire le débit utile.
- [ ] Pour la reconstruction, mesurer la perte de détails pendant les rotations et les occultations sur des séquences annotées. Distinguer les effets du champ de mouvement, du filtre temporel et de la profondeur. Réduire le marquage du décor et mieux suivre les bords du réticule en expansion.

<a id="version-1-6"></a>

## 1.6 · Génération NVIDIA

La [version 1.6](https://github.com/therealshulgin/dlss5it/releases/tag/v1.6) propose la [génération sur textures NGX D3D12](docs/DLSS-G.md) en option expérimentale dans Direct. Le jeu garde le clavier et la souris. L’interpolation locale D3D12 fonctionne sans DLL de génération. Les essais Streamline décrivent le chemin historique.

- [x] Distribuer le support NVIDIA avec l’application. L’utilisateur fournit son modèle et, pour DLSS-G, la [DLL de génération signée](docs/STUDIO.md#installer-dlss-g-en-option). Le ZIP exclut ces DLL et SM86.
- [x] [Valider la 1.6](docs/VALIDATION.md#version-1-6) sur RTX 4090 avec une seule DLL de génération, puis contrôler le contenu du ZIP et le démarrage sans cette DLL.

- [x] Vérifier DLSS-G, Reflex et PCL sur le GPU de rendu. Afficher les facteurs fixes annoncés par le pilote, jusqu’à 6×. Sur la 4090 sans mod, seul le **2×** est disponible.
- [x] Séparer l’interpolation locale du traitement NVIDIA. Relever les compteurs du runtime dans le banc Streamline.
- [x] Mesurer Orbit en capture Windows et en partage GPU avec le modèle réel. Tester le démarrage sans génération, la désactivation, la fermeture active, la réouverture et la perte du focus.
- [x] Préparer un [kit autonome pour RTX 30](docs/DLSS-G.md) avec diagnostic sur mire, contrôle du moteur demandé et repli en l’absence de DLSS-G. Tester le kit sur la 4090.
- [x] Comparer les premiers rapports sur la RTX 3080 Laptop. Le SDK seul et la copie configurée pour SM86 renvoient tous deux `eErrorNoSupportedAdapterFound (6)` avant la mire.
- [x] Rendre le résultat persistant et relever la planification GPU ainsi que les modules avant fermeture du SDK dans le [diagnostic R2](docs/DLSS-G.md). Contrôler succès et refus sur la 4090.
- [x] [Comparer les deux rapports R2 sur la 3080 Laptop](docs/VALIDATION.md#rtx-3080-laptop). Avec SM86, la mire donne 180 présentations pour 90 entrées sans erreur. Le témoin sans mod reste refusé.
- [x] Préparer le [kit R3](docs/DLSS-G.md) avec cinq images supplémentaires autorisées et mesure automatique des facteurs fixes 2× à 6× proposés. Distinguer le plafond du SDK, la limite de configuration et les résultats de chaque facteur. Vérifier les trois séries sur 4090 sans SM86.
- [x] [Mesurer la mire R3 sur la 3080 Laptop avec SM86](docs/VALIDATION.md#r3-3080). Tous les facteurs fixes de 2× à 6× atteignent 90 mesures exactes sur 90. Les deux derniers paliers donnent environ 121 présentations/s.
- [x] [Valider Live sur la 3080 Laptop avec une passe DLSS5](docs/VALIDATION.md#r3-3080). Les cinq facteurs fixes atteignent 600 mesures exactes sur 600 au total en partage GPU et capture Windows. Le journal confirme le moteur DLSS-G fourni avec SM86.
- [x] [Tester SM86 sur la 4090 de 2× à 6×](docs/VALIDATION.md#sm86-4090-focus). En plein écran sans bordure, la génération fonctionne avec le focus sur la sortie et revient à 1× dès que Gate Run reçoit le clavier. Résultat identique sur les deux captures Windows, y compris en maintenant les appels à Streamline.
- [x] [Reproduire le test de focus sur THE FINALS](docs/VALIDATION.md#finals-sm86). Avec Streamline en capture de fenêtre 4K sans bordure, les cinq facteurs sont confirmés uniquement avec la sortie active. Les 900 entrées soumises avec le focus dans le jeu donnent zéro présentation supplémentaire.
- [x] Générer les intermédiaires dans des textures NGX, les envoyer avec DXGI et retirer le bouton de transfert du focus. Vérifier les positions sur mire de 2× à 6× et la reprise sur Gate Run.
- [x] [Mesurer THE FINALS en mouvement](docs/VALIDATION.md#finals-ngx). Sur la 4090 avec SM86, les sauts et tirs conservent le focus dans le jeu. Vérifier les pixels des intermédiaires à 2× et 6× et distinguer les coupures de scène.
- [x] [Adapter le facteur NVIDIA dans Live](docs/DLSS-G.md) selon la cadence, les mouvements, le budget et la fréquence de l’écran. Vérifier 1× à 6× en tests de politique et 1× à 3× en adaptatif sur THE FINALS.
- [x] Découpler la génération NGX de la capture et du rendu sur une seconde file D3D12. Borner le travail à un groupe en cours et suivre les présentations acceptées, y compris les groupes écourtés.
- [x] [Comparer les deux modes sur THE FINALS en mouvement](docs/VALIDATION.md#finals-adaptive). À 2× fixe sur la 4090, le découplage donne 52,1 contre 42,5 envois/s et ajoute 3,3 ms de délai médian. L’adaptatif découplé conserve 37,4 images réelles/s à 50 %.
- [x] [Réduire le délai médian sous 20 ms en adaptatif](docs/VALIDATION.md#finals-motion) à 50 % sur la 4090. À une passe sur les sauts, 8,14 à 9,90 ms à 1× sur l’écran 60 Hz. Grouper l’analyse et le rendu spatial, puis la génération et la copie DXGI.
- [x] Suspendre l’interpolation adaptative sur les variations rapides. En 4K sur THE FINALS, 0 paire rapide interpolée sur 53, contre 44 sur 49 avant la protection. Vérifier la détection des textures à moyenne constante sur mire.
- [x] [Passer sous 20 ms en médiane avec le 2× effectif](docs/VALIDATION.md#finals-x2). Sur THE FINALS, 1080p interne et sortie 4K 60 Hz, cinq sauts donnent 16,85 ms contre 37,33 ms avant optimisation. Les 898 intermédiaires sont acceptés par DXGI. Les relevés confirment 836 paires sur deux rafraîchissements consécutifs.

### Correctifs de la [revue contradictoire de f55fa91](docs/reviews/f55fa91/README.md)

[Tests de régression et mesures sur la RTX 4090](docs/VALIDATION.md#correctifs-f55fa91). Ces correctifs sont inclus dans la 1.6.

- [x] **B1 et R2** · Réessayer l’interpolation après un pic de coût si la cadence et le mouvement le permettent. Préserver la réelle en cours lors d’un changement de budget, même si la source cesse d’émettre. Tester en série et en parallèle.
- [x] **I1** · Réconcilier le travail GPU par capture entre l’échelle auto, le panneau, le badge, le p95 et les relevés. Vérifier la répartition sur deux files et les groupes interrompus.
- [x] **R1 et A1** · Préserver la progression de la boucle en pause quand les options NVIDIA changent. Restaurer les pixels protégés du HUD sur les intermédiaires et mesurer le surcoût.
- [x] **B2 et B3** · Valider séparément mouvement et différences de pixels après calibration. Conserver les observations DXGI au réamorçage sans compter une paire supplémentaire.
- [x] **I2 et I3** · Aligner le choix SM86 sur l’adaptateur de rendu et préciser la portée de son INI hors extension. Vérifier le moteur standard et le cas d’un module déjà chargé.
- [x] **R3** · Conserver les envois acceptés avant une exception et vérifier qu’ils sont comptés une seule fois lors du repli.

## 1.7 · Capture et adaptation au matériel

[Guide des trois options](docs/ADAPTATION.md) · [Mesures et protocole](docs/VALIDATION.md#adaptation-locale)

- [x] **Capture du moniteur.** Ajouter DXGI Desktop Duplication en option, vérifier l’exclusion de la sortie et revenir à Windows Graphics Capture si nécessaire. Conserver la capture de fenêtre pour le suivi et la diffusion.
- [x] **Cadence neuronale.** Espacer les calculs de 1 à 4 entrées selon la charge. Réagir aux mouvements, traiter le dernier arrêt sur image et restaurer les choix manuels.
- [x] **Calibration matérielle.** Mesurer les temps GPU, tenir compte du budget mémoire DXGI et du rafraîchissement. Indiquer la cible, la cadence et les limitations dans Direct et les exports. Conserver les préférences du format 9 à la lecture par le format 10.
- [x] **Validation locale.** Vérifier les transitions et différents budgets simulés, le repli de capture, la génération NVIDIA 2× à entrée lente et les trois options sur mire 1080p. Les deux configurations de compilation passent leurs suites de tests.
- [x] **Coût de la capture.** Exploiter les régions modifiées et déplacées du moniteur DXGI. Sur le test de cadrage 4K, 85,61 millions de pixels copiés pour l’instantané contre 1 036,80 millions en copie systématique. Retour au plein écran, dernière image fixe, exclusion de la sortie et repli WGC vérifiés.
- [ ] **Fraîcheur des corrections en vidéo.** Comparer les panoramiques rapides et les changements de plan à définition interne constante. Mesurer le délai de la source, la couverture et l’âge du rendu neuronal séparément.
- [ ] **Autres écrans.** Valider le repli sur écran HDR, pivoté ou piloté par un autre GPU, la reprise après veille et la diffusion Moonlight ou Parsec. Tester de vrais changements de budget vidéo sur portable et plusieurs fréquences d’écran.

### Fraîcheur en mouvement · Essais locaux

[Réglages](docs/ADAPTATION.md) · [Banc de mesure et résultats en jeu](docs/VALIDATION.md#fraicheur-mouvement)

- [x] Instrumenter le mouvement adjacent même sans génération ou stabilisation, sans demander de vecteurs supplémentaires. Conserver un témoin du rendu précédent.
- [x] Mesurer les panoramiques continus et les reprises après une phase calme à 5 et 10 passes. Isoler l’âge des corrections, leur couverture et le délai de présentation.
- [x] Anticiper la prochaine correction en tenant compte du mouvement accumulé et du coût de calcul. Préserver les passes fixes par défaut.
- [x] Ajouter **Priorité au mouvement** en option. Afficher les passes réellement appliquées, préserver le maximum du profil et revenir au calcul complet sur image fixe. Préférences locales au format 10.
- [x] Comparer les deux versions en entraînement dans THE FINALS, avec le focus dans le jeu, en contrôlant la capture active, les dimensions, le mouvement détecté et les présentations acceptées.
- [x] Préserver la présentation réelle en cours lors du passage entre une image brute et une image corrigée avec génération NVIDIA en parallèle. Rejouer les deux scénarios à 2× sans interruption.
- [x] Signaler trois chaînes complètes consécutives déjà périmées sur une source continue. Suggérer moins de passes ou une définition plus basse sans modifier les réglages fixes ni la limite de 150 ms. Règle vérifiée en simulation.
- [x] En priorité au mouvement, limiter le coût d’une longue chaîne lancée juste avant le prochain mouvement sur une scène calme qui continue de varier. Vérifier en simulation le début du mouvement et sur le moteur de test la restitution de toutes les passes après arrêt.
- [ ] Réduire les pics au premier mouvement après une pause et vérifier les changements de contraste entre une et plusieurs passes. Comparer les sauts à des rotations continues de caméra, en conservant une référence à passes fixes.
- [ ] Rejouer ces essais sur un autre GPU, en suivi de fenêtre et sur des écrans à haute fréquence. Mesurer aussi la latence physique et la lisibilité du HUD.

### Direct · Génération et résolution

[Guide des commandes](docs/STUDIO.md#moteurs) · [Validation locale](docs/VALIDATION.md#panneau-direct)

- [x] Séparer le moteur, le facteur demandé et le dernier envoi. Montrer les facteurs NVIDIA détectés sur le poste, la raison d’une indisponibilité et le réglage local conservé dans le profil.
- [x] Afficher la taille de calcul DLSS NR et la taille de sortie. Distinguer une correspondance 1:1 du redimensionnement bilinéaire GPU.
- [x] Retirer l’aperçu et les copies périodiques associées. Garder la comparaison, le zoom, le réglage des zones du HUD sur grille et l’export PNG.
- [x] Proposer [DLSS Super Resolution](docs/SUPER-RESOLUTION.md) en option dans Direct, avec préréglages, échelle libre, vérification de la DLL et des dimensions, repli bilinéaire et préférence par profil. Depuis la [1.8](#version-1-8), le repli garde le détail de la capture.
- [x] Reconstruire après la dernière passe, avec les vecteurs et la profondeur estimés. Vérifier la sortie GPU avec une mire animée 540p et 720p vers 1080p. Distinguer demande, emploi effectif et coût GPU dans le CSV.
- [x] [Valider sur mire 1080p](docs/VALIDATION.md#dlss-sr) les captures WGC et DXGI, les deux générateurs 2×, la cadence adaptative, le changement de résolution interne à chaud, l’absence de DLL et une taille refusée.
- [x] Conserver la réelle en attente lors d’un rafraîchissement de la même capture avec DLSS-G découplé. Le test de changement de gain pendant l’intermédiaire vérifie les sept présentations attendues.
- [ ] Comparer à échelle égale la qualité temporelle sur jeux en mouvement, texte, particules, désocclusions et panoramiques. Relever les pics de reconfiguration et la consommation mémoire sur plusieurs RTX et portables.

### Génération d’images · FSR 3.1 et GPU local

**Version 1.7** · [AMD FSR 3.1 FG](docs/FSR-FG.md) par défaut à 2×, avec **Désactivée** et **NVIDIA DLSS-G** dans Direct. Le générateur local reste réservé au développement. [Mesures](docs/VALIDATION.md#fsr31) et [migration des profils](docs/VALIDATION.md#fsr-default).

- [x] Intégrer le moteur AMD FidelityFX FSR 3.1 sur les textures D3D12 de Direct et conserver la présentation de DLSS5IT. Vérifier la disponibilité du composant facultatif et la continuité du rendu sans cette DLL.
- [x] Ajouter le choix FSR 3.1 FG à 2×, indépendant de DLSS SR, et conserver les préférences locales. Afficher le moteur réellement utilisé et distinguer le coût GPU de l’interpolation des envois acceptés.
- [x] Activer FSR par défaut à la première ouverture et à la réinitialisation. Conserver Désactivée dans les profils qui le demandaient et utiliser les images réelles seules quand la DLL AMD est absente.
- [x] Désactiver la génération GPU locale dans la 1.7, y compris pour les anciens profils. Maintenir les essais indépendants avec `-LocalFG`. Conserver la demi-cadence et la reprojection.
- [x] [Valider l’archive extraite](docs/VALIDATION.md#version-1-7) dans un dossier vierge. Vérifier le chargement du composant AMD, la présence de sa licence et l’absence du modèle NR privé.
- [x] Améliorer le générateur local à 2–6×. Réutiliser l’analyse entre intermédiaires, limiter les déformations sur les bords en mouvement et préserver les zones protégées. [Trajectoires par tuiles de 4 × 4](docs/CADENCE.md#trajectoires) et [recherche élargie](docs/MOUVEMENT.md#recherche-large).
- [x] Vérifier les pixels et les transitions sur mires, puis les sélecteurs en français et anglais. Mesurer la capture à 1080p avec et sans reconstruction.
- [x] Conserver la cadence de la source quand le bureau répète des pixels identiques. Vérifier la dernière variation d’un niveau sur un seul pixel. Essai en 1080p avec DXGI, cadence adaptative, DLSS SR et FSR sur une mire à 30 Hz. Sur six secondes, 179 réelles et 174 intermédiaires acceptées.
- [x] Reproduire et corriger la perte de DLSS SR à la fermeture de la sortie découplée. Trois cycles de fermeture suivis d’une réouverture avec SR et bascules entre FSR et GPU local ont réussi. Sur la mire rapide 1080p avec DXGI adaptatif et DLSS SR, les deux moteurs ont envoyé plus de 59 images/s à DXGI. La réouverture après une erreur du moteur est corrigée dans la [1.8](#version-1-8).
- [x] Étendre le contrôle des répétitions RVB exactes à NVIDIA Optical Flow. Vérifier la variation d’un niveau au dernier pixel, même avec une définition réduite. Conserver le réaffichage à la demande.
- [x] Corriger la perte de créneaux due aux variations d’horodatage autour du demi-rafraîchissement à 2×. Préparer la copie finale pendant l’attente FSR. Tester le budget cumulé, les changements de cadence et la préemption.
- [ ] Réduire les créneaux perdus en mode synchrone. Les débits sur le bureau varient avec la charge. Isoler les publications répétées, les pertes DXGI, les annulations et les refus de présentation. Vérifier le p95 en charge et au repos avec la même scène.
- [ ] Comparer en jeu les rotations rapides, le HUD, les particules et les décors qui réapparaissent sur plusieurs GPU. Mesurer la latence physique et distinguer images calculées, présentées et visibles.

### Compatibilité et performances selon le matériel

- [ ] Distinguer pour chaque fonction la détection logicielle, la validation sur matériel et les [retours communautaires](.github/ISSUE_TEMPLATE/gpu-report.md). Couvrir plusieurs gammes de RTX 30, 40 et 50, les portables hybrides et les configurations à plusieurs GPU.
- [ ] Tester sur chaque PC compatible une série 1080p60 commune puis le mode habituel du joueur. Relever moteur actif, mémoire vidéo, cadence du jeu, âge de correction, p95 et images distinctes par rafraîchissement. Conserver les résultats par configuration.
- [ ] [Comparer les approches communautaires](docs/COMPARATIF-1.6.md) sur la capture du moniteur, la fréquence du modèle et la réduction du scintillement. Ajuster les réglages au budget observé sur la machine, avec contrôle manuel et explication des replis.

### Prochains essais du moteur NVIDIA

- [ ] Reprendre les essais en jeu avec les nouveaux contrôles après calibration. Vérifier la lisibilité des éléments animés du HUD et la reprise de l’adaptatif après une surcharge. Comparer les temps GPU corrigés à la nouvelle référence.
- [ ] Vérifier la sélection de l’adaptateur sur une machine physique avec deux GeForce de générations différentes.

- [ ] Tenir le p95 sous 20 ms sur plusieurs scènes exigeantes à 2×, y compris au retour de `Present`. Reproduire les rotations rapides et les tirs qui déclenchent une coupure, conserver le réamorçage sur les vrais changements de scène. Tester une source lente sur un écran à haute fréquence.
- [ ] Quantifier les déformations sur panoramiques continus, au changement de facteur et en 6× fixe. Comparer les contours et le HUD au jeu seul et au traitement sans génération dans la même session.
- [ ] Sur le portable, relever la fréquence de l’écran, varier la cadence d’entrée et passer à 1080p. Comparer la latence et le débit à 4×, 5× et 6×. Vérifier la perte et la reprise du focus et mesurer le coût du premier démarrage.
- [ ] Tester séparément le MFG dynamique annoncé par le runtime R3 et comparer son comportement au 4× fixe lorsque la cadence source fluctue.
- [ ] Évaluer les artefacts rapides, les transparences et le HUD sur une source qui continue en arrière-plan. Mesurer les images effectivement visibles et la latence avec et sans génération.
- [ ] Vérifier séparément la fenêtre flottante, le suivi et le plein écran en diffusion avec NGX, notamment sur RTX 30.
- [ ] Mesurer le coût au repos de NGX avec et sans DLL de génération installée.

<a id="version-1-4-1"></a>

## 1.4.1 · Modèles communautaires

Le [correctif 1.4.1](https://github.com/therealshulgin/dlss5it/releases/tag/v1.4.1) accepte les [DLL communautaires compatibles](README.md#add-your-own-dll) sans liste blanche ni confirmation. Fermer l’application, remplacer `local/model/nvngx_dlssnr.dll` puis rouvrir DLSS5IT suffit pour changer de modèle. L’adaptateur vérifie les cinq fonctions NGX D3D12 requises avant d’initialiser le modèle. Le modèle de la 1.4 et les profils existants restent utilisables. [Résultats des tests](docs/VALIDATION.md#version-1-4-1).

<a id="version-1-4"></a>

## 1.4 · Rendu découplé et génération d’images

La [version 1.4](https://github.com/therealshulgin/dlss5it/releases/tag/v1.4) ajoute le **rendu découplé**, un budget de **8 à 100 ms** pour la génération d’images, les profils par application et un graphique des durées par image. Les trois modes restent dans **Direct**, avec des commandes FR/EN et un arrêt d’urgence par Ctrl + Alt + X. [Changements depuis la 1.3](https://github.com/therealshulgin/dlss5it/compare/v1.3...v1.4) · [Mesures et protocole](docs/PIPELINE.md#orbit-decouple).

<a id="revue-1-4"></a>

### Revue adverse de la 1.4 · Correctifs intégrés

**28 décembre 2026.** Les deux équipes ont examiné `v1.3..67e8c6f` et reproduit les constats de l’autre. Les six points retenus dans l’[arbitrage](docs/reviews/67e8c6f/README.md) ont désormais un correctif et des [contrôles de régression](docs/VALIDATION.md#correctifs-14).

1. **Commandes et état affiché.** Le raccourci global survit au conflit de profil et à la relance (B4). Le témoin en découplé exige une correction et laisse le compteur indépendant (B2).
2. **Fidélité.** Le shader suit les petits mobiles diagonaux sur grille pleine et réduite (B1). Les tests permanents couvrent les facteurs 2× à 6×, le fond révélé et le HUD.
3. **Cadence et mesures.** La synthèse est précompilée et le pipeline préparé avant acquisition (A1). Le banc mesure l’âge uniquement sur les corrections, zéros exacts inclus (B3). Le [CSV](docs/PIPELINE.md) identifie les paires interrompues et conserve les compteurs des séries précédentes de la même source (R3 et B5).
4. **Changement de source et présentation.** L’état d’attente est publié immédiatement (R1). Les refus non fatals déclenchent au plus trois renvois sur une image fixe, avec protection de l’export PNG (R2). Le cas est couvert par simulation. Sa survenue dans DXGI réel reste indéterminée.

**À vérifier en situation réelle.** Vérifier les trois modes visibles, le bureau distant et les raccourcis en situation de conflit réel. Rejouer le suivi de THE FINALS, contrôler les mouvements concurrents dans une même tuile, les transparences et les très grands déplacements. Rapporter séparément les temps jusqu’à `Present`, l’âge des corrections, leur couverture et la charge.

| À éprouver en priorité | Comportement attendu |
|---|---|
| Transfert du modèle entre files D3D12, gel, comparaison, désactivation, fermeture ou perte du périphérique pendant 100 passes | Aucun accès avant clôture, aucune ancienne correction sur la nouvelle cible, retour possible au rendu synchrone. Tester la protection 64 × 64 avec un modèle de substitution. |
| Capture Windows et partage GPU, horodatages répétés, image fixe, changement de taille ou de source, coupe et reprise | Les pixels récents restent visibles. Le résultat exact rejoint une image immobile. Une correction périmée ou issue d’une autre source est écartée. |
| Auto et 2× à 6×, budget désactivé puis 8, 20 et 100 ms, mouvement rapide et HUD | Vérifier les pixels protégés et les zones révélées. Une capture en attente peut interrompre les intermédiaires en mode découplé ou sous budget. Distinguer annulations, envois et images visibles. |
| Trois modes, raccourcis, réglages FR/EN, rappel des profils, diagnostics et erreurs de DLL | Préserver le contrôle du panneau et la reprise. Vérifier la migration vers le format 8, les compteurs lors du démarrage à froid et la confidentialité des exports. |

### Résultats de référence sur RTX 4090

| Essai | Résultat et portée |
|---|---|
| [Orbit avant découplage](docs/PIPELINE.md#orbit) | Les essais longs à 1080p en GPU direct donnent un p95 de 7,47 ms en synchrone et 7,43 ms avec **GPU asynchrone**. La 1.3 avec le même producteur donne 7,41 ms. L’amélioration principale vient du producteur. |
| [Orbit avec découplage](docs/PIPELINE.md#orbit-decouple) | À 1080p et 60 Hz, trois blocs de 180 marqueurs par condition. En capture Windows, le p95 entre appels à `Present` passe de 30,329 à 26,804 ms et la part sous 20 ms de 0/540 à 151/540. En GPU direct, le p95 passe de 7,617 à 2,849 ms avec 540/540 sous 20 ms dans les deux cas. La correction utilisée a environ 16,7 ms d’âge médian. |
| [THE FINALS avant découplage](docs/LATENCE.md#jeux-reels) | Suivi Windows visible en 4K, trois minutes par réglage. Le débit passe de 59,45 i/s sans effet à 46,28 i/s avec une passe synchrone à 1080p interne. Le délai **après acquisition** atteint 18,96 ms en médiane et 26,56 ms au p95. L’effet du découplage en jeu reste inconnu. |

### Ce que contient la 1.4

| Lot | Travail et dépendances | Critères de passage sur banc | Avancement vérifié |
|---|---|---|---|
| A · Diagnostic | Horodater acquisition, préparation, GPU, attente et présentation. Distinguer capture Windows, texture partagée, cadence de la source, calcul neuronal et présentation. | Sur source marquée, tracer médiane, p95, part sous 20 ms, pertes et changements de mode. Tester les séries vides, les horodatages invalides, les bornes mémoire et l’export sans données personnelles. | [Courbe et export dans Direct](docs/PIPELINE.md). Deux essais courts, 2 400 images. [Nouveau banc marqué](docs/PIPELINE.md#orbit) avec trois séries de 60 s par condition. |
| B · GPU asynchrone | Préparer la capture suivante sur le CPU pendant la soumission GPU finale. | Comparer pixels et durées à 1080p. Interrompre, geler, redimensionner et reprendre sans affichage périmé ni réutilisation avant clôture. | [Soumission différée](docs/PIPELINE.md#essai) disponible. Pixels identiques sur les copies 1080p. Cette option seule n’a pas donné de gain de délai reproductible. |
| C · Profils par application | Associer volontairement des réglages à une application reconnue, indépendamment des trois profils existants. | Alterner deux cibles, relancer, délier et tester une cible inaccessible, les fichiers endommagés et un conflit de raccourcis. Le chargement ne lance aucune capture. | [Association locale](docs/PROFILS.md) disponible. Alternance simulée, raccourci occupé, fichier illisible et rappel dans le panneau testés. Alterner deux jeux réels reste à vérifier. |
| D · Profondeur expérimentale | En parallèle, comparer la profondeur constante de la 1.3 à une estimation sur la même texture. Garder le témoin sélectionnable. | Contrôler dimensions, plage, stabilité et coût sur mires. À historique égal, mesurer les écarts de sortie avec le modèle privé hors tests automatiques. Exiger une amélioration visuelle reproductible avant adoption. | [Estimation et témoin](docs/PROFONDEUR.md) testés. Erreur de la carte réduite de 60 % à demi-résolution sur mire. Aucun pixel de sortie modifié sur trois séquences avec la DLL locale. Garder la constante par défaut. |
| E · Rendu découplé | [Deux files D3D12](docs/CADENCE.md#rendu-decouple), un calcul en cours, affichage brut ou reprojection sur la capture récente. | Confirmer en jeu la couverture des corrections, leur âge, le p95 après acquisition et la stabilité visuelle. | [Orbit à cinq passes](docs/CADENCE.md#validation-14) passe de 42,20 à 60,15 captures/s. Les 100 images du dernier essai ont reçu une correction issue de 50 calculs. Âge médian de 34,34 ms. |
| F · Génération avancée | Interpolation D3D12 locale, traitement des bords et des zones révélées, HUD, Auto et 2× à 6× sous budget optionnel. | Mesurer les images effectivement visibles, qualifier 120 à 240 Hz et les mouvements rapides. | [À 30 entrées/s](docs/CADENCE.md#validation-14), 58,98 envois/s avec 20 ms de budget. Le délai médian après acquisition passe de 1,20 à 18,94 ms. |

Le rendu découplé et le budget de génération sont indépendants et désactivés par défaut. La hausse des envois à DXGI peut s’accompagner d’un délai supplémentaire pour les captures réelles.

### Après la 1.4

Les six correctifs ont passé leurs [tests de régression](docs/VALIDATION.md#version-1-4). Pour les comparaisons en jeu, conserver le même trajet et les mêmes réglages.

1. **Latence.** Comparaison 1.3 et 1.4 terminée sur Orbit en direct. À 60 images/s, environ 20 ms s’écoulent entre le début de la présentation de la source et la fin de l’acquisition Windows, dont environ 0,14 ms dans le cycle de lecture. Horodater ensuite la notification de Windows et le réveil du lecteur. Tester plusieurs décalages du dessin par rapport au rafraîchissement pour expliquer la dispersion à 30 images/s.
2. **Profondeur.** Quatre échelles et trois scènes contrôlées testées. La carte et la première passe partagent désormais un seul lot GPU. Exiger une réaction reproductible à une carte connue avant de complexifier l’estimation.
3. **Vérifier en jeu.** Le [comparatif sur THE FINALS](docs/LATENCE.md#finals-live-4090) couvre les phases `off,50,decoupled,budget,100` du [banc Windows](tools/real-game.ps1) sur la vue de départ en 4K. Répéter sur des rotations rapides et des scènes chargées, relever le p95, l’âge des corrections et la latence des commandes. Comparer les deux captures sur un titre hors ligne autorisant le partage GPU.
4. **Décider des réglages par défaut.** Garder le mode synchrone tant qu’un gain de délai reproductible manque. Conserver la profondeur constante tant qu’une scène à géométrie connue ne révèle aucun bénéfice. Les essais de reconstruction avancée se poursuivent après la 1.8.

<a id="v2"></a>

## Jalons vers la 2.0

La **1.6** apporte la génération NVIDIA et la restauration des régions protégées du HUD. La **1.7** ajoute la génération AMD, la détection des traits fixes et les premiers correctifs d’occultation. La **1.8** garde le détail de la capture sous 100 %, suit les mouvements rapides avec FSR et propose le réseau rapide. Le travail sur la profondeur vient après elle. Le lot 1.5 reste écarté. Les jalons 1.9 et 2.0 restent des pistes à plus long terme.

| Jalon | Périmètre | Condition pour la suite |
|---|---|---|
| **1.4 · Latence et profondeur** | Producteur Orbit cadencé, rendu découplé et correctifs de revue intégrés. Reste à isoler l’attente avant acquisition Windows et à vérifier le découplage en jeu. | Contrôler p95, débit distinct, fraîcheur des corrections et VRAM sur une sortie visible. Distinguer gain sur la carte de profondeur et gain sur l’image finale. |
| **Après 1.6 · HUD et stabilité** | Détecter éléments fixes, viseurs, cartes, sous-titres, menus et curseurs. Suggérer des masques mobiles, corrigeables au pinceau avec contour progressif. Ajuster le filtrage temporel par région. | Sur mires annotées, quantifier faux positifs, rémanence et délai de récupération après coupe. Préserver les pixels protégés et les masques manuels. Inclure les bandes noires et les textes intermittents. |
| **1.7 · Génération** | FSR 3.1 et [DLSS-G](docs/DLSS-G.md) disponibles dans Direct. Comparaisons sur mire et terrain d’entraînement. Les autres moteurs restent des pistes de recherche. | Répéter à cadence source identique avec et sans interpolation. Mesurer les images réellement affichées, la qualité du HUD et les artefacts rapides sur plusieurs GPU. |
| **1.8 · Netteté et mouvement** | Détail de la capture sous 100 %, recherche de mouvement propre à FSR, interface fixe protégée, réouverture après erreur et réseau rapide. [Mesures](docs/VALIDATION.md#mesures-1-8) sur images et séquences connues. | Confirmer en jeu, sur un écran rapide et sur une autre carte. Découper la fonction de capture avant d’ajouter des options. |
| **Après 1.8 · Reconstruction** | Vérifier la réponse du modèle aux cartes de profondeur de la 1.4 avant d’envisager un estimateur monoculaire léger. Améliorer les occultations et les vecteurs des traitements autres que FSR. Tester la stabilité de la profondeur sur une séquence. | Comparer au témoin à profondeur constante et aux scènes dont la géométrie est connue. Rejeter une solution qui dégrade les détails mobiles ou dépasse le budget fixé au début de l’essai. |
| **1.9 · Expérimentation dans Direct** | Figer et comparer quatre rendus. Naviguer entre passes, tracer une carte des écarts et la convergence, programmer intensité et réinjection par passe. Exporter une séquence vidéo et sa configuration. Sélection, exclusion, loupe, plans distincts et plusieurs fenêtres indépendantes. | Rejouer 1, 3, 10, 20 puis 100 passes dans les trois modes. Vérifier cadrage, HUD, PNG et séquence. Borner caches et VRAM, garantir l’arrêt d’un calcul long et empêcher toute recapture entre fenêtres. |
| **2.0 · Compatibilité et finition** | Panneau compact et avancé, commandes flottantes, classement personnalisable, graphiques et historique de latence, comparaison de profils. Multi-écrans, DPI mixtes, 120 à 240 Hz, SDR puis HDR10 et scRGB. Choix du GPU, diagnostic local, compatibilité modèle par version vérifiée et recherche de mise à jour facultative. | Déplacer entre écrans, tester niveaux de luminance sur mires, reprendre après perte du périphérique et vérifier les pilotes sur les RTX 30, 40 et 50 disponibles, portables compris. Ne publier que les configurations réellement qualifiées. |

### Protocole commun

1. **Référence.** Même machine, pilote, écran, résolution, passes, séquence et durée. Relever les réglages, la révision Git et le chemin de capture réellement utilisé. Isoler le coût de chaque option avant de les combiner.
2. **Banc.** Comparer le chemin 1.3 au prototype désactivé puis activé. Tester à 1080p, une passe, sans interpolation, puis 720p, 4K et plusieurs passes. Pour les résultats de performance, viser trois séries de 60 s après 10 s de chauffe par condition. Identifier tout essai plus court.
3. **Mesure.** Sur sources compatibles, viser moins de 10 ms en médiane et moins de 20 ms au p95 entre présentations à 1080p. Conserver la proportion sous 20 ms. Distinguer le temps après acquisition, l’âge de la texture et le délai mesuré avec un marqueur indépendant. Réserver la mesure physique à une caméra rapide.
4. **Jeux tiers ensuite.** [Procédure](docs/LATENCE.md#jeux-reels) pour THE FINALS en capture Windows seule, un titre hors ligne autorisant le partage GPU, un jeu ancien et un émulateur. Vérifier aussi les transitions sur un bureau distant, les redimensionnements et l’absence de source. Ne déduire aucun gain en jeu de Gate Run seul.
5. **Avant diffusion.** Tester les trois modes, la récupération après erreur, les raccourcis, le changement de langue, les profils et un essai d’endurance. Conserver l’exclusion 64 × 64 tant que la cause de l’incident reste inconnue. Vérifier que le diagnostic partagé exclut images, titres, chemins et DLL. Aucun modèle dans Git ou l’archive.

## Historique des versions publiques

**La version 1.3 ajoute l’échelle automatique, la demi-cadence et la génération d’images jusqu’à 6×.** Ces trois options expérimentales sont disponibles en fenêtre flottante, en suivi de fenêtre et en plein écran. [Guide d’utilisation](docs/STUDIO.md) · [Compatibilité GPU](docs/COMPATIBILITE.md#gpu) · [Régler les trois effets](docs/STUDIO.md#effets) · [Mesures de latence](docs/LATENCE.md).

<a id="version-1-3"></a>

## Version 1.3 · Cadence, commandes et stabilité

Le [panneau reste ouvert](docs/STUDIO.md#indicateurs) en plein écran. Le raccourci de l’effet, le témoin DLSS5 ON et le compteur FPS / ms GPU sont configurables. Les deux indicateurs sont facultatifs et indépendants.

Le [diagnostic des DLL au démarrage](docs/STUDIO.md#dll-au-démarrage) indique où remettre l’adaptateur et le modèle. Le panneau peut s’ouvrir sans modèle. Les versions publiques 1.3 et 1.4 exigent une empreinte précise avant le premier calcul.

**Stabilité après la [revue contradictoire](docs/reviews/2d2b5da/README.md).** Les huit défauts reproduits ont un correctif et des [tests de régression](docs/VALIDATION.md#stabilite). Depuis l’incident GPU, Direct affiche la source originale si le plafond de calcul donne exactement 64 × 64 pixels. La cause de la perte du périphérique reste à établir avant toute levée de cette protection.

**Essais restant à mener.** Vérifier les transitions sur un vrai bureau distant, observer les images de même horodatage pendant le suivi Windows et mesurer les présentations effectivement acceptées à 60 Hz. Conserver les tests avec le modèle privé hors de CTest.

**Priorité aux jeux réels.** Un utilisateur signale un débit très faible dans *THE FINALS* sur RTX 4090. Le [premier essai en 1.4](docs/LATENCE.md#jeux-reels) confirme qu’une passe à pleine définition peut fortement réduire le débit en 4K. Mesurer aussi un jeu hors ligne qui autorise le partage GPU et conserver les résultats de Gate Run comme témoin.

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
