# DLSS5IT · Rapport de validation locale

[Accueil](../README.md) · [Guide](STUDIO.md) · [Compatibilité](COMPATIBILITE.md) · [Performances](PERFORMANCES.md) · [Feuille de route](../ROADMAP.md) · [Protocole des sources](SOURCES.md)

<a id="version-1-8"></a>
## Version 1.8 pour Windows x64 · 1er janvier 2027

La [distribution 1.8](https://github.com/therealshulgin/dlss5it/releases/tag/v1.8) associe l’application, son adaptateur, l’exemple de partage de textures et l’extension ReShade issus de la même compilation Release x64. Leurs ressources Windows indiquent 1.8. FSR, DLSS-G, Optical Flow et la prise en charge Vulkan de l’extension sont compilés. `BUILD_TESTING` et `LENS_LOCAL_FG` sont désactivés dans les binaires livrés.

- Les 19 fichiers extraits correspondent aux originaux octet par octet. La liste est celle de la 1.7, avec le runtime AMD vérifié et sa licence. Elle exclut le modèle NR, les DLL NVIDIA optionnelles, les profils et les journaux.
- Le [test FSR](../tests/fsr_fg_tests.cpp) a chargé la bibliothèque du ZIP dans un dossier vierge. Les mires ont produit 15 intermédiaires sur 15 en 720p et 15 sur 15 en 1080p. L’écart de position maximal est de 0,1 pixel et les 222 pixels témoins du viseur ont été restaurés. Le [test de la chaîne FSR](../tests/fsr_worker_tests.cpp) a livré ses 138 intermédiaires avec cette bibliothèque, sans pixel de viseur perdu.
- Les [sept scénarios de démarrage](../tests/startup_dlls.ps1) sur l’exécutable extrait ont réussi. L’adaptateur de la 1.7 y sert d’adaptateur incompatible et la 1.8 le refuse. Le test utilise un modèle inerte. Le modèle privé ne fait jamais partie de l’archive.
- La compilation séparée de test de la 1.8 passe les 36 tests CTest, dont 20 sur la carte graphique.
- Les fichiers extraits ont aussi tourné avec le vrai modèle au-dessus de la scène de démonstration, dans une fenêtre flottante de 640 × 640 pixels, sur un écran à 60 Hz. Trois réglages se sont suivis : 100 %, 50 %, puis 50 % avec le réseau rapide. Le panneau indiquait 60 calculs neuronaux terminés et 60 envois acceptés par seconde, sans image générée à cette cadence. Les deux arrêts ont rendu le code 0.
- Quatre réglages changés dans l’exécutable 1.7 publié, la langue, l’échelle, les passes et la génération, sont repris par la 1.8 au démarrage suivant.
- Aucun jeu n’a encore été mesuré en mouvement avec la 1.8. Les [essais en jeu](#finals-hud) datent de la 1.7.

<a id="mesures-1-8"></a>
## Mesures des correctifs de la 1.8 · 1er janvier 2027

Essais sur RTX 4090, pilote 621.01, avec le fichier de modèle 310.8.0.0 sauf mention contraire. Les mesures ont été prises sur le code de la 1.8, juste avant le changement de numéro de version. Elles portent sur des images et des séquences connues. Aucun jeu n’a encore été mesuré en mouvement avec ces correctifs.

### Détail sous 100 %

Cinq images de 512 × 512 à 1 024 × 930 pixels passent dans le vrai modèle à 100 %, puis à 33,3, 50 et 66,7 %. Ce sont deux captures locales, WESNOTH et CURIOSITY, et trois scènes du banc. Le [shader de composition](../src/blend.hlsl) produit ensuite l’image affichée, avec l’agrandissement de la 1.7 puis avec le détail d’origine. Le résultat à 100 % sert de référence.

L’écart est l’erreur quadratique moyenne sur 255. La netteté compare la force des contours fins à celle de la référence. Un halo est un pixel qui sort de plus de 8 niveaux de la plage de ses voisins, dans la capture comme dans l’image de la 1.7.

| Échelle | Passes | Écart, 1.7 | Écart, 1.8 | Netteté, 1.7 | Netteté, 1.8 | Halos ajoutés |
|---:|---:|---:|---:|---:|---:|---:|
| 33,3 % | 1 | 25,0 | 7,1 | 17 % | 93 % | 0,04 % |
| 33,3 % | 3 | 29,1 | 19,1 | 15 % | 83 % | 0,36 % |
| 33,3 % | 5 | 33,5 | 26,8 | 14 % | 77 % | 0,53 % |
| 33,3 % | 10 | 40,5 | 37,2 | 12 % | 68 % | 0,68 % |
| 50 % | 1 | 20,6 | 4,8 | 22 % | 96 % | 0,04 % |
| 50 % | 3 | 22,3 | 12,9 | 22 % | 90 % | 0,19 % |
| 50 % | 5 | 24,6 | 18,2 | 21 % | 87 % | 0,31 % |
| 50 % | 10 | 29,2 | 26,2 | 20 % | 81 % | 0,58 % |
| 66,7 % | 1 | 18,7 | 3,3 | 33 % | 96 % | 0,06 % |
| 66,7 % | 3 | 19,4 | 9,0 | 34 % | 90 % | 0,32 % |
| 66,7 % | 5 | 21,0 | 13,4 | 34 % | 86 % | 0,41 % |
| 66,7 % | 10 | 26,4 | 22,4 | 31 % | 77 % | 0,49 % |

Le gain est net jusqu’à 5 passes et se réduit ensuite, car le modèle s’éloigne davantage du rendu à 100 % à chaque passe. Un essai antérieur n’en trouve plus vers 20 passes. Les halos sont surtout des contours sombres autour du texte. Le [test de composition](../tests/blend_tests.cpp) vérifie aussi qu’un modèle qui ne change rien rend la capture exacte et que rien ne change à 100 %.

### Intermédiaires FSR en mouvement rapide

Le banc compare chaque intermédiaire à l’image exacte du milieu, sur 26 séquences de 1 920 × 1 080. Il y a 12 rotations de caméra de 0,5 à 3° par capture, 3 marches dans une rue, 8 panoramiques de 4 à 110 pixels par capture et 3 scènes d’objets mobiles. Un viseur, des points et du texte fixes sont posés sur chaque scène. Un pixel est compté faux quand un de ses canaux s’écarte de plus de 24 niveaux sur 255. Le modèle, la capture Windows et l’écran n’interviennent pas. Chaque case donne les moyennes aux échelles 100, 50 et 33 %.

| Vecteurs donnés à FSR | Pixels faux | PSNR moyen | Viseur d’un pixel conservé |
|---|---:|---:|---:|
| 1.7, recherche standard | 22,2 / 19,0 / 17,8 % | 23,5 / 26,1 / 25,2 dB | 95 / 64 / 46 % |
| 1.7, NVIDIA Optical Flow | 1,2 / 1,2 / 2,2 % | 33,6 / 32,9 / 30,4 dB | 12 / 14 / 11 % |
| 1.8 | 1,0 / 1,0 / 1,4 % | 39,7 / 39,1 / 35,7 dB | 100 / 100 / 100 % |
| Vecteurs exacts sans protection, témoin | 1,0 / 1,1 / 1,1 % | 34,2 / 33,5 / 33,3 dB | 56 / 13 / 12 % |

Même avec des vecteurs exacts, FSR doit inventer les surfaces découvertes. Le témoin n’est donc pas parfait. De petites balles rapides perdent 0,5 à 0,7 dB par rapport à la 1.7 à 50 et 33 %, avec un peu moins de pixels faux. Un panoramique de 16 pixels perd 1,2 dB à 33 %, alors que ses pixels faux passent de 4,9 à 1,4 %.

Un second banc pose une interface de jeu, des poteaux unis et des objets mobiles devant un décor qui accélère d’un coup. Part de pixels faux en 1 920 × 1 080, cette fois à plus de 32 niveaux de l’image exacte :

| Partie de l’image | 1.7, 100 % | 1.8, 100 % | 1.7, 50 % | 1.8, 50 % |
|---|---:|---:|---:|---:|
| Viseur fin | 4,1 % | 0,1 % | 27,1 % | 0,0 % |
| Poteaux unis | 94,7 % | 2,3 % | 94,7 % | 1,8 % |
| Objets de 60 à 110 px | 49,8 % | 8,9 % | 43,5 % | 7,7 % |
| Objets de 44 px | 67,5 % | 36,1 % | 64,7 % | 40,1 % |
| Objets de 26 px | 59,0 % | 48,7 % | 55,3 % | 38,6 % |
| Panneau translucide | 12,5 % | 2,7 % | 11,7 % | 2,9 % |
| Texte de 24 px | 1,5 % | 2,6 % | 7,3 % | 2,6 % |
| Texte de 24 px avec contour | 1,2 % | 3,6 % | 6,1 % | 3,9 % |
| Chiffres de 64 px | 0,3 % | 0,6 % | 0,8 % | 0,5 % |
| Décor | 17,1 % | 0,6 % | 13,5 % | 0,6 % |

Des scènes reconstituées couvrent des mouvements plus proches d’un jeu. Écart à l’image exacte du milieu, sans le modèle, en 1 280 × 720 :

| Scène, échelle 100 % | 1.7 | 1.8 |
|---|---:|---:|
| Marche avant | 29,8 dB, 1,1 % | 35,8 dB, 0,3 % |
| Pas de côté | 29,3 dB, 1,4 % | 38,0 dB, 0,3 % |
| Rotation qui change de sens | 19,7 dB, 21,0 % | 30,8 dB, 1,2 % |
| Voiture arrêtée qui démarre, caméra en rotation | 15,8 dB, 35,8 % | 39,6 dB, 0,3 % |
| Arme qui oscille pendant une rotation | 15,0 dB, 38,5 % | 35,7 dB, 0,3 % |
| Lointain lent, premier plan rapide | 19,0 dB, 19,5 % | 45,8 dB, 0,1 % |
| Passants devant l’eau, passants seuls | 20,8 dB, 19,9 % | 32,5 dB, 1,2 % |
| Foule de 120 personnes | 30,3 dB, 2,1 % | 32,0 dB, 1,3 % |
| Pluie, caméra fixe | 30,9 dB, 1,8 % | 31,4 dB, 1,7 % |
| Feuillage qui bouge | 23,6 dB, 11,0 % | 23,7 dB, 9,9 % |

Un menu, un panneau ou un éclair qui apparaît ne doit pas emprunter de mouvement. Sur 22 apparitions et remplacements en 1 920 × 1 080, la part de pixels étrangers passe de 10,0 à 0,6 % de l’image en moyenne. Un pixel étranger sort de plus de 24 niveaux de la plage des images acceptables. Ce sont les deux captures, ou la scène exacte avec et sans l’élément nouveau.

**Ce qui reste moins bon qu’en 1.7.** Ces écarts durent en général une image générée.

- **Texte fixe de 24 pixels, échelle 100 %.** Il passe de 1,5 à 2,6 % de pixels faux dans le banc d’interface, et de 1,2 à 3,6 % avec un contour. À 50 %, il est meilleur qu’en 1.7.
- **Page de texte remplacée par une autre.** La part de pixels étrangers passe de 1,6 à 2,9 % de l’image en 1 920 × 1 080, de 1,1 à 4,6 % en 2 560 × 1 440 et de 2,8 à 9,3 % en 1 280 × 720.
- **Barre de sélection d’un menu qui saute d’une entrée à l’autre.** Les pixels étrangers aux deux captures occupent 1,9 à 3,0 % de la zone en moyenne, contre 0,0 à 0,3 % en 1.7.
- **Barres dont la hauteur change à chaque capture.** L’image passe de 0,3 à 1,4 % de pixels à plus de 32 niveaux du mélange des deux captures.
- **Sous-titre remplacé directement par un autre.** L’image du changement montre 3,2 à 4,3 % de pixels étrangers dans sa zone, à plus de 32 niveaux, contre 0,4 à 1,9 % en 1.7.
- **Menu qui s’ouvre devant un feuillage en mouvement.** Il montre 3,4 % de pixels étrangers sur une image, contre 0,0 % en 1.7.
- **Éclair d’un tir.** Caméra immobile, l’image qui suit l’éclair montre 3,1 à 5,5 % de pixels étrangers dans un carré de 300 pixels, contre 0,0 à 1,7 % en 1.7. Pendant un panoramique lent, le premier éclair en montre 1,4 %, contre 0,0 % en 1.7.

**Coût.** Temps GPU médian de 400 passages, sur un panoramique avec un viseur et un bloc de texte fixes. Ces étapes ne tournent que lorsqu’une intermédiaire est prévue.

| Sortie et échelle | Recherche | Protection |
|---|---:|---:|
| 1 280 × 720 | 0,42 ms | 0,09 ms |
| 1 920 × 1 080 | 0,60 ms | 0,12 ms |
| 1 920 × 1 080 à 50 % | 0,47 ms | 0,12 ms |
| 2 560 × 1 440 | 0,60 ms | 0,17 ms |
| 3 840 × 2 160 à 50 % | 0,61 ms | 0,33 ms |
| 3 840 × 2 160 | 0,98 ms | 0,38 ms |

Le [test de la recherche](../tests/far_motion_tests.cpp) retrouve au moins 98,5 % des vecteurs, jusqu’à 120 pixels par capture en 1080p et 208 en 4K. Le [test du moteur Direct](../tests/fsr_worker_tests.cpp) contrôle 23 intermédiaires sur 23 à 6, 16 et 40 pixels par capture, à 100 et 50 %. Le pire PSNR est de 50,4 dB et aucun pixel du viseur n’est perdu. Une entrée à 60 i/s sur un écran à 60 Hz ne laisse aucun créneau à une intermédiaire, avant comme après ces correctifs.

**Chaîne Direct complète.** Le [banc du bureau](../tests/adaptive_live_tests.cpp) anime une fenêtre, la capture avec WGC puis avec DXGI et la traite avec le vrai modèle, en 1 920 × 1 080 à 100 %, une passe, rendu synchrone et FSR 2×. Cinq essais de chaque version ont alterné, alors que d’autres programmes occupaient tout le processeur. Ces chiffres servent donc seulement à comparer les deux versions.

| Mesure, WGC / DXGI | 1.7 | 1.8 |
|---|---:|---:|
| Captures fraîches traitées | 15,8 / 15,9 par seconde | 16,2 / 15,6 par seconde |
| De l’acquisition de la capture au début de Present, médiane | 38,6 / 30,2 ms | 39,6 / 30,3 ms |
| Temps GPU de FSR, recherche et protection comprises | 0,60 ms | 1,32 ms |

Chaque mesure contient des intermédiaires. Sous cette charge, l’ouverture dépasse parfois les 30 secondes prévues par le banc. C’est le cas d’un essai de la 1.8 sur cinq ici. Avec DLSS Super Resolution et la calibration, c’est le cas de 4 essais sur 5 en 1.7 et de 2 sur 5 en 1.8.

Les relevés, les sources des bancs et les images de contrôle restent dans `build/Validation/Correctifs-1.7/`, hors de Git.

### Réouverture avec DLSS Super Resolution

Avec la 1.7, DLSS Super Resolution et le moteur du modèle partagent le noyau NGX sans le savoir. Une erreur fermait ce noyau pour tout le périphérique, et l’application s’arrêtait à la réouverture de Direct avec `0xC0000005`. Le moteur rejoint maintenant la [session commune](TECHNIQUE.md) et la laisse ouverte.

Le banc fait tourner le moteur de production sans fenêtre, avec le vrai modèle 310.8.0.0, une entrée de 960 × 540, une échelle de 50 ou 60 %, DLSS SR et DLSS-G à 2×. Il provoque une panne, puis rouvre Direct, trois fois de suite dans chaque mode de rendu. Chaque réouverture doit retrouver SR actif et des images générées.

| Panne provoquée | 1.7 | 1.8, synchrone et découplé |
|---|---|---:|
| Calcul refusé par le modèle | arrêt de l’application, 2 essais sur 2 | 6 réouvertures sur 6 |
| Création du modèle refusée | arrêt, 1 essai sur 1 | 6 sur 6 |
| DLL du modèle incomplète | arrêt, 1 essai sur 1 | 6 sur 6 |
| Écran capturé débranché | arrêt, 2 essais sur 2 | 6 sur 6 |
| Périphérique graphique perdu | aucun arrêt, 1 essai | 6 sur 6 |
| Aucune, fermeture normale | aucun arrêt, 1 essai | 6 sur 6 |

Un premier passage de la perte du périphérique en rendu découplé n’a pas démarré. La mémoire du PC était pleine et Windows refusait de créer le périphérique. Relancé deux fois avec assez de mémoire, il a réussi. Un essai de plus refuse exprès le premier périphérique, puis demande la réinitialisation. Direct s’ouvre ensuite normalement dans les deux modes.

Le [test du noyau partagé](../tests/shared_core_tests.cpp) couvre les mêmes fermetures avec un modèle de substitution et tourne avec les autres tests.

### Réseau rapide

Le fichier 310.9.16.0 contient deux réseaux, le fichier 310.8.0.0 un seul. [Fonctionnement du choix](TECHNIQUE.md#reseau). Temps GPU médian du modèle seul sur RTX 4090, avec le fichier 310.9.16.0 et sans autre charge.

| Taille de calcul | Passes | Complet | Rapide | Gain |
|---|---:|---:|---:|---:|
| 960 × 540 | 1 | 2,37 ms | 1,28 ms | 46 % |
| 960 × 540 | 5 | 11,9 ms | 6,4 ms | 46 % |
| 960 × 540 | 10 | 23,9 ms | 12,8 ms | 46 % |
| 1 920 × 1 080 | 1 | 3,66 ms | 2,15 ms | 41 % |
| 1 920 × 1 080 | 5 | 18,5 ms | 10,7 ms | 42 % |
| 1 920 × 1 080 | 10 | 37,0 ms | 21,7 ms | 41 % |
| 3 840 × 2 160 | 1 | 10,2 ms | 5,8 ms | 43 % |
| 3 840 × 2 160 | 5 | 51,8 ms | 29,6 ms | 43 % |
| 3 840 × 2 160 | 10 | 104 ms | 59,5 ms | 43 % |

Le réseau complet donne les mêmes pixels que la 1.7 avec les deux fichiers. Vingt bascules en 1 920 × 1 080 prennent chacune 110 à 227 ms et rendent à chaque fois les mêmes pixels pour un même réseau. La mémoire vidéo passe de 544 à 512 Mio et revient, sans dérive.

Le réseau rapide change un peu moins l’image. À une passe, son écart à l’original vaut 0,85 fois celui du réseau complet en médiane, et de 0,44 à 1,03 fois selon l’image et le style. Le rapport monte à 0,88 à 5 passes et 0,93 à 10. Le scintillement dépend de l’image, 0,6 à 0,9 fois celui du réseau complet sur l’une et 1,1 à 2,9 fois sur une autre.

<a id="version-1-7"></a>
## Version 1.7 pour Windows x64 · 30 décembre 2026

La [distribution 1.7](https://github.com/therealshulgin/dlss5it/releases/tag/v1.7) associe l’application, son adaptateur, l’exemple de partage de textures et l’extension ReShade issus de la même compilation Release x64. Leurs ressources Windows indiquent 1.7. FSR, DLSS-G, Optical Flow et la prise en charge Vulkan de l’extension sont compilés. `BUILD_TESTING` et `LENS_LOCAL_FG` sont désactivés dans les binaires livrés.

- Les 19 fichiers extraits correspondent aux originaux octet par octet. La liste autorisée comprend le runtime AMD vérifié et sa licence. Elle exclut le modèle NR, les DLL NVIDIA optionnelles, les profils et les journaux.
- Le [test FSR](../tests/fsr_fg_tests.cpp) a chargé la bibliothèque du ZIP dans un dossier vierge. Les mires ont produit 15 intermédiaires sur 15 en 720p et 15 sur 15 en 1080p. L’écart de position maximal est nul et les 222 pixels témoins du viseur ont été restaurés.
- Les [sept scénarios de démarrage](../tests/startup_dlls.ps1) sur l’exécutable extrait ont réussi, y compris l’absence des deux DLL requises, la nouvelle tentative, l’adaptateur invalide et l’adaptateur incompatible. Le test utilise un modèle inerte. Le modèle privé ne fait jamais partie de l’archive.
- La compilation séparée de test de la 1.7 passe les 29 tests CTest. Les [essais en jeu](#finals-hud) sont réalisés avec l’instrumentation de développement et les composants NVIDIA fournis séparément sur la machine de test.

<a id="finals-hud"></a>
## 30 décembre 2026 · THE FINALS, viseur et reconstruction

Essais locaux sur le terrain d’entraînement individuel, au même point de départ. RTX 4090, pilote 621.01, bureau et sortie 3 840 × 2 160 à 60 Hz. Le jeu garde le clavier et la souris. Capture du moniteur par duplication DXGI, sans partage de texture avec le jeu. Une passe NR découplée à 1 920 × 1 080, calibration et cadence adaptative, HUD automatique seul, stabilisation à 0,60 et vecteurs standards. Les réglages du jeu restent inchangés. Le banc vérifie le focus, les dimensions, le chemin de capture et la présence de mouvement. Une perte de focus avant la mesure a invalidé la tentative `live-fsr`.

Après la chauffe et cinq secondes immobiles, la phase mesurée dure 15 s, avec des sauts répétés sur place. L’activité des pixels doit dépasser celle de la phase immobile. Le mouvement est reproductible dans son principe, mais le jeu, les intervalles entre captures et la position des sauts dans la fenêtre de mesure varient. Il reste à couvrir les rotations brusques, les tirs et les combats.

Les délais commencent à la fin de l’acquisition dans Direct et se terminent juste avant l’appel à `Present` de l’image réelle. Ils incluent l’attente de son intermédiaire éventuel. L’âge de la correction mesure l’écart entre l’horodatage de la capture courante et celui de la source du calcul réutilisé. Aucun de ces délais ne mesure le temps entre la souris et les photons.

Le [banc plein écran](../tests/native_fg_focus.cpp) accepte `--external PID HWND game --corrections --dxgi --cadence --calibrate --half-scale --passes 1 --seconds 15 --auto-hud --stabilize --csv essai.csv`. Ajouter `--fsr-2x` ou `--2x --parallel`, éventuellement `--dlss-sr`. Les fichiers de mesure restent dans `build/Validation/FinalsHUD/`. Le verdict de génération exige des intermédiaires distincts. Un passage entièrement à 1× échoue à ce contrôle et reste exploitable pour mesurer les images réelles.

L’option de test `--sample-30` espace les lectures DXGI sur le bureau 60 Hz. Elle ignore la mise à jour intermédiaire pour la préemption et soustrait au plus une perte attendue de l’estimation de cadence FSR. Les horodatages et les pertes du CSV restent ceux de la capture. Ce mode peut recevoir moins de 30 entrées/s et ne reproduit pas toutes les caractéristiques d’un jeu natif à 30 i/s. Il n’existe pas dans le panneau.

### Cadence et latence en mouvement

Les lignes suivantes utilisent le même exécutable de test (`v3` dans le dossier des traces). Chaque ligne couvre une seule séquence, sans lecture du masque HUD. « Fraîches » compte les captures à horodatage distinct présentées en réel, « NR » les chaînes terminées, « FG » les intermédiaires acceptées, « Envois » tous les Present acceptés et « Pertes » le compteur de duplication, y compris les mises à jour volontairement sautées. Les quantiles en ms portent sur toutes les réelles fraîches, y compris les retours à 1×. Une représentation de la même capture explique l’envoi supplémentaire du témoin avec SR.

| Entrée et traitement | Fraîches | NR | FG | Envois | Pertes | Paires consécutives | Délai p50 / p95 | Âge p95 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Libre, sans génération | 881 | 553 | 0 | 881 | 19 | s.o. | 4,45 / 9,02 | 35,60 |
| Libre, FSR demandé, 1× effectif | 888 | 533 | 0 | 888 | 12 | s.o. | 4,28 / 7,96 | 35,05 |
| Libre, NVIDIA 2× parallèle | 450 | 301 | 450 | 900 | 450 | 448 | 22,29 / 25,45 | 67,91 |
| Entrée ralentie, sans génération | 388 | 388 | 0 | 388 | 125 | s.o. | 3,61 / 5,50 | 50,58 |
| Entrée ralentie, FSR 2× | 449 | 305 | 441 | 890 | 447 | 431 | 20,55 / 22,58 | 68,40 |
| Entrée ralentie, NVIDIA 2× parallèle | 391 | 281 | 391 | 782 | 122 | 273 | 14,17 / 17,27 | 83,48 |
| Libre, SR seul en plus de NR | 667 | 360 | 0 | 668 | 233 | s.o. | 10,60 / 25,17 | 66,63 |
| Entrée ralentie, SR et FSR 2× | 449 | 301 | 436 | 885 | 449 | 425 | 24,44 / 31,63 | 68,10 |
| Libre, SR et NVIDIA 2× parallèle | 443 | 278 | 443 | 886 | 458 | 383 | 29,59 / 38,13 | 96,37 |

Sur les phases avec génération, chaque intermédiaire acceptée diffère de ses deux voisines réelles sur un échantillon de 512 pixels au centre. Les paires consécutives exigent deux identifiants distincts associés sans conflit à deux rafraîchissements successifs par `GetFrameStatistics`. Les sondages peuvent manquer une présentation. La mesure ne prouve ni l’affichage physique ni la qualité du mouvement entre les échantillons.

- **FSR** ne trouve aucun créneau quand l’entrée approche déjà 60 Hz. Avec l’entrée ralentie sans SR, 445 calculs FSR donnent 441 envois. Sur les seules paires interpolées, la médiane et le p95 du délai jusqu’à la réelle valent 20,55 et 22,51 ms. La médiane jusqu’à l’appel de présentation de l’intermédiaire vaut 11,32 ms. 148 des 431 paires consécutives atteignent la réelle en moins de 20 ms.
- **NVIDIA** en 2× fixe sans SR prend de lui-même 30 entrées/s. La médiane jusqu’à l’intermédiaire est de 16,88 ms. Seules 13 des 448 paires consécutives atteignent la réelle en moins de 20 ms. Superposer la limitation du banc abaisse le p95, mais 117 intervalles entre entrées dépassent 40 ms et le débit des réelles tombe à 26,1/s. Ce résultat ne valide pas 60 i/s sous 20 ms.
- **DLSS Super Resolution** est actif sur toutes les images des trois dernières lignes. Dans ces essais, le p95 est plus élevé pour les deux générateurs. Le mode de capture, le rythme d’entrée imposé à FSR et la concurrence entre le jeu et les files GPU empêchent de classer universellement les moteurs.

Traces dans l’ordre du tableau, préfixe `final-` suivi de `off`, `full`, `nv`, `off30b`, `fsr`, `nv30`, `sr-off`, `sr-fsr`, `sr-nv-b`. Les tentatives interrompues à la perte de focus sont exclues. Les comparaisons portent sur une seule carte et une seule scène.

### Protection du réticule

La première version du détecteur préservait le RGB des pixels marqués mais ignorait presque tout le viseur épais. La nouvelle logique vérifie aussi la présence de traits clairs avec un double liseré et de points compacts. Aucun nom de jeu, emplacement de viseur ou réglage par jeu n’entre dans le shader.

Quatre essais dédiés de 20 secondes en mouvement utilisent `--hud-probe`, avec des sauts espacés d’environ 1,28 s pour échantillonner plusieurs phases du mouvement. La [sonde](../src/hud_probe.hpp) relit au plus une fois par seconde la capture, la sortie réelle et le masque. Elle écrit trois carrés centraux de 192 × 192 dans un seul PNG du cache de test. Ces lectures synchrones perturbent la cadence. Aucune de leurs durées ne figure dans le tableau de latence.

| Série | Images sondées | Pixels clairs protégés | Point central | Bord du viseur | Hors viseur marqué | Erreur RGB sur le cœur clair |
|---|---:|---:|---:|---:|---:|---:|
| Ancien filtre, sans FG | 19 | 27/5 599 (0,48 %) | 0,33 % | 2,03 % | 0,00015 % | 13,95 |
| Nouveau filtre, sans FG | 20 | 4 118/5 638 (73,04 %) | 76,56 % | 34,42 % | 0,05844 % | 4,79 |
| Nouveau filtre, FSR 2×, entrée ralentie | 19 | 4 277/6 530 (65,50 %) | 71,88 % | 30,87 % | 0,03574 % | 6,03 |
| Nouveau filtre, NVIDIA 2× parallèle | 19 | 4 883/5 168 (94,49 %) | 73,19 % | 44,59 % | 0,05235 % | 0,85 |

Le [rapport du viseur](../tools/report-reticle.py) utilise uniquement la capture source pour localiser les bras et le point. Lancer `python tools/report-reticle.py PID --dir DOSSIER/local/cache --csv ESSAI.csv --motion` sur les traces `hud-match`, `hud-final`, `hud-amd-b` et `hud-ngx`. Cette géométrie de mesure est propre au viseur blanc filmé en 4K. Dans chaque bras complet, elle teste un rectangle de 19 × 6 pixels. Le point est mesuré dans un disque de rayon 3 pixels. Seuls les pixels avec les trois canaux à 200 ou plus comptent dans le cœur clair. L’erreur est la moyenne des écarts absolus par canal sur 255. Les bras sortis du cadre ou tronqués sont exclus, avec leur couloir, du calcul du fond. Les deux séries sans FG contiennent chacune 44 bras complets.

Les prises couvrent des instants différents. Les chiffres par générateur ne mesurent pas la supériorité d’un moteur pour le HUD. Les pixels marqués sur les réelles des trois nouvelles séries totalisent 2 061 334 observations, toutes identiques à leur source. La précision sur l’ensemble de la scène et la couverture des bords restent ouvertes. Les tests de mouvement ont confirmé l’envoi de 515 intermédiaires FSR et de 523 NVIDIA pendant les lectures. La vérification exacte du RGB du HUD des intermédiaires reste celle des [mires dédiées](#hud-auto).

### Reconstruction et stabilité temporelle

Les [tests de reconstruction](../tests/synthesis_tests.cpp) comparent la politique historique de Half Rate à celle du rendu découplé. Sur les pixels découverts par le panneau mobile (1 640 échantillons), l’erreur absolue moyenne RGB par canal sur 255 passe de 9,61 à 0,009. Sur les 1 296 pixels en bord de panoramique, elle passe de 48,00 à 0,009. À 1 920 × 1 080 de calcul pour une source 4K, les médianes de reprojection seule sont de 0,0215 et 0,0297 ms GPU.

Les [tests du filtre temporel](../tests/stabilizer_tests.cpp) utilisent une ancienne compilation conservée avant modification (`--baseline`) et la nouvelle (`--timing`). Aux échelles 1 et 2, les résidus d’un bord découvert passent de 960/960 à 0/960. Les erreurs lors d’un déplacement fractionnaire passent de 7 424/7 424 à 0/7 424. Sur une variation lente de luminosité, l’écart moyen tombe de 3,75 à 0. La variation RGB après alignement reste proche de 2,26 niveaux contre 6 avant filtrage. À 1080p, la médiane du filtre seul passe de 0,045 à 0,052 ms GPU. Ces tests isolent des défauts de reconstruction sur des images connues. Ils ne mesurent pas le nombre de déformations visibles en combat.

La compilation complète passe 29/29 tests et la variante sans FSR, DLSS-G ni Optical Flow 26/26. Le contrôle `gpu-adaptive-live` vérifie le blocage de la taille interne exacte 64 × 64 avec un modèle de substitution. Les mires du HUD couvrent la suppression immédiate, le changement de fond du point, les traits bordés et les témoins négatifs. Les tests de métriques écartent les associations contradictoires entre identifiants DXGI et rafraîchissements.

<a id="hud-auto"></a>
## Après la 1.6 · HUD, capture et cadence

Essais du 29 décembre 2026 sur la RTX 4090, pilote 621.01. Les journaux sont conservés hors Git dans `build/Validation/NextLive/`. Ces tests utilisent des scènes contrôlées. Voir aussi les [essais ultérieurs en jeu](#finals-hud).

CTest passe en compilation complète (29/29) et sans FSR, DLSS-G ni Optical Flow (26/26). Les scénarios `--profile-test` et `--design-test` confirment les commandes séparées du HUD en français et en anglais, la réinitialisation, la lecture des profils et la conservation des choix. Le test `interface-text` contrôle les README et les textes de l’interface. Les tests de migration du format 13 conservent les zones manuelles et laissent la détection automatique désactivée sur les profils plus anciens.

### Détection et restauration

Dans [Direct](STUDIO.md), la protection automatique est indépendante des quatre zones manuelles. Elle suit les pixels RVB8 immobiles sur des traits fins avec contraste local, entourés d’un fond dont la luminance varie. Trois observations favorables après la première capture sont nécessaires. La confiance repart de zéro quand la couleur change. L’historique R32_UINT coûte 4 octets par pixel, soit 7,91 Mio à 1080p. L’envoi NVIDIA parallèle conserve jusqu’à deux instantanés supplémentaires pour que chaque file lise le bon masque.

| Vérification | Résultat |
|---|---|
| [Composition GPU](../tests/blend_tests.cpp) sur deux tailles | 780 observations protégées, aucune erreur sur les 701 988 observations de fond de cette mire. Gel de l’historique, changement de taille, coupe, arrêt et reprise vérifiés. |
| [FSR 3.1 à 2×](../tests/fsr_fg_tests.cpp) | 222 vérifications de pixels du viseur réussies, aucune soumission GPU ajoutée. Sur le panneau mobile, 15/15 centres corrects en 720p et 15/15 en 1080p. |
| [NVIDIA NGX à 2×](../tests/native_hud_tests.cpp) avec DLL signée | Le témoin à mouvement volontairement trompeur altère 183 pixels sur 185. Après restauration, zéro écart sur 185, aussi bien en direct que sur la seconde file. |
| [Worker NVIDIA](../tests/native_worker_tests.cpp) | Activation, désactivation et réactivation sur chaque file. Les cinq images de chaque phase reçoivent le masque prévu ou aucune protection selon le réglage. |
| Temps du dernier passage de composition, 1080p, 60 mesures par condition | Médiane GPU de 0,0195 ms sans détection et 0,0205 ms avec détection. La restauration après génération coûte séparément 0,0184 ms en médiane. Ces chiffres excluent les moteurs neuronal et d’interpolation. |

Le nombre d’observations cumule les images de test. Une interface translucide ou mobile et un objet de décor fixe sur fond animé peuvent tromper ce détecteur. Les facteurs NVIDIA supérieurs à 2× sont à contrôler avec le même protocole.

### Capture et surcharge

- Sur un moniteur 4K, `capture-tests --duplication` a enregistré 5 instantanés complets et 120 mises à jour partielles. Les copies de l’instantané ont porté sur 85 609 465 pixels contre 1 036 800 000 avec une copie systématique, soit 91,7 % de moins pour ce poste. Les 55 changements attendus du cadrage sont exacts. La sortie exclue reste absente. La mire couvre également le dernier arrêt sur image, le retour au plein écran, la perte de la duplication et le repli WGC. Le test `--regions` couvre les déplacements, les chevauchements, le pixel isolé et les métadonnées inutilisables.
- [Optical Flow](../tests/optical_tests.cpp) reconnaît deux répétitions successives et ignore le seul canal alpha. Les modes 4 × 4 et 1 × 1 conservent une variation d’un niveau au dernier pixel, en taille native et à un quart de la taille par axe. Le test du worker reçoit cinq publications dont trois distinctes, avec et sans mouvement matériel.
- En [simulation de reprise](ADAPTATION.md), le délai maximal jusqu’à la première correction issue du mouvement passe de 6 à 4 périodes à cinq passes, et de 11 à 4 à dix passes. Le diagnostic de surcharge attend trois chaînes complètes consécutives refusées dès leur arrivée, avec un coût GPU d’au moins la moitié de leur âge. Un résultat utilisable, une coupe ou une discontinuité interrompt la série. La suggestion est indicative.

### FSR sur le bureau en 1080p

Mire GDI à 30 Hz, sortie 1 920 × 1 080, une passe à 960 × 540, FSR demandé à 2×. Chaque phase dure huit secondes après chauffe. Le délai va de la fin de l’acquisition au début du Present de la réelle. Les envois correspondent aux soumissions acceptées par DXGI. Le marqueur GDI démarre avant le dessin de la mire et inclut le délai en amont de la capture. Les tests ne mesurent ni la réponse des commandes ni le balayage de l’écran.

| Scène et chemin | Version | Réelles + intermédiaires | Envois/s | Délai médian / p95 en ms | Marqueur GDI à Present, médiane en ms |
|---|---|---:|---:|---:|---:|
| WGC synchrone, motif, en charge | Avant | 205 + 164 | 46,13 | 23,45 / 28,75 | 45,16 |
| WGC synchrone, motif, en charge | Locale | 229 + 144 | 46,63 | 22,40 / 26,19 | 42,59 |
| DXGI synchrone, motif, en charge | Avant | 196 + 122 | 39,75 | 23,35 / 26,49 | 51,08 |
| DXGI synchrone, motif, en charge | Locale | 200 + 110 | 38,75 | 21,92 / 25,14 | 48,52 |
| DXGI adaptatif, rapide, en charge | Avant | 200 + 152 | 44,00 | 21,00 / 26,33 | 51,94 |
| DXGI adaptatif, rapide, en charge | Locale | 201 + 162 | 45,38 | 20,50 / 26,10 | 54,89 |
| DXGI adaptatif, rapide, charge réduite | Locale A | 239 + 231 | 58,75 | 18,25 / 18,86 | 50,25 |
| DXGI adaptatif, rapide, charge réduite | Avant | 240 + 232 | 59,00 | 18,19 / 18,89 | 48,18 |
| DXGI adaptatif, rapide, charge réduite | Locale B | 240 + 233 | 59,13 | 18,28 / 19,23 | 48,11 |

Les fichiers `ab-before-*.log` et `ab-final-*.log` utilisent le binaire de référence conservé avant modification et la compilation locale avec copie anticipée de la réelle. Environ 3 200 Mio de VRAM étaient libres au lancement des essais chargés, contre environ 19 950 Mio lors des trois répétitions `free-*.log`. La charge externe variait. La médiane après acquisition ne suffit pas à conclure à un gain global. Le débit DXGI synchrone baisse d’un envoi par seconde dans cette comparaison et le délai médian depuis le marqueur augmente en adaptatif chargé.

Avec DLSS SR, Optical Flow, protection automatique et FSR simultanés sur la mire rapide DXGI adaptative, `ab-final-full.log` donne 240 réelles et 235 intermédiaires pour 236 évaluations FSR. Délai de 20,90 / 22,27 ms après acquisition et âge médian de correction de 33,29 ms. La charge a changé pendant la campagne. Cette combinaison sert à vérifier la compatibilité des commandes.

Pour rejouer, utiliser le [banc de bureau](../tests/adaptive_live_tests.cpp) avec les commandes FSR ci-dessous. Ajouter `--only-dxgi-auto --rapid --dlss-sr --optical --auto-hud` pour la combinaison complète et choisir `--seconds 8`. Les autres journaux sont `duplication.log`, `blend-timing-final.log`, `native-auto.log`, `native-worker-auto.log`, `fsr-auto.log`, `profile.log` et `design.log`.

<a id="fsr-default"></a>
## FSR par défaut pour la 1.7 · 29 décembre 2026

Dans la compilation standard, [Direct](STUDIO.md#moteurs) offre Désactivée, AMD FSR 3.1 et NVIDIA DLSS-G. Le moteur local est réservé aux compilations de développement avec `-LocalFG`. Les résultats d’interpolation locale plus bas décrivent les bancs de test et la précédente interface.

- Le [test du panneau](../tests/design_test.hpp) vérifie le premier démarrage, le retour aux réglages par défaut, le sélecteur français et anglais, l’absence du bouton GPU local, la sauvegarde de FSR puis de Désactivée et l’indépendance de DLSS SR. Trois configurations ont réussi. Bibliothèque AMD présente, bibliothèque absente, puis moteur désactivé à la compilation même si le fichier est présent.
- Le [test des préférences](../tests/preferences_tests.cpp) vérifie le format 12 et les migrations 1 à 11. Le choix FSR survit à une indisponibilité temporaire et à une session NVIDIA. Les facteurs locaux hérités, Auto inclus, ne déclenchent plus l’interpolateur dans la compilation standard. Le test `--profile-test` rétablit les trois emplacements et les profils d’application sans ouvrir de sortie.
- La compilation de diffusion locale `build/FG-Local` active FSR et désactive à la fois `BUILD_TESTING` et `LENS_LOCAL_FG`. La file d’affichage ignore alors les demandes locales résiduelles. Les tests de mouvement, de demi-cadence et de génération locale restent dans les compilations de test. L’archive publique 1.6 reste inchangée.

<a id="fsr31"></a>
## FSR 3.1 FG et interpolation GPU locale · 29 décembre 2026

[Activer le moteur AMD](FSR-FG.md) · [Trajectoires locales](CADENCE.md#trajectoires) · [Estimation du mouvement](MOUVEMENT.md#recherche-large). Développement local après la 1.6. Une seule machine de mesure, GeForce RTX 4090, Windows 11, pilote 32.0.16.2101. Les chiffres ci-dessous portent sur des mires. Aucun jeu ni autre GPU n’a été mesuré pour ce changement. Les journaux, les DLL et le modèle privé restent hors Git.

### Vérifications pixel par pixel

- Le [test AMD](../tests/fsr_fg_tests.cpp) utilise la bibliothèque x64 signée de FidelityFX SDK 1.1.4 et fournit le mouvement et la profondeur. Sur les quinze intermédiaires mesurées à chaque taille, le centre du panneau mobile tombe au milieu avec une erreur maximale de 0 pixel et la zone HUD correspond à la réelle courante pixel par pixel. Temps GPU moyen à chaud de 0,302 ms à 1 280 × 720 et 0,347 ms à 1 920 × 1 080 avec mouvement et profondeur à 960 × 540. La capture, l’estimation des entrées et la présentation ne sont pas incluses.
- Le [test local](../tests/synthesis_tests.cpp) déplace un objet de 4 × 4 pixels de 60 pixels derrière un trait fixe. Les vecteurs sont fournis. Sur 45 intermédiaires entre 2× et 6×, 664 des 684 pixels de premier plan attendus manquaient avant modification. Le nouveau shader conserve les 684. Les faux positifs passent de 288 à 0. Le HUD et le trait fixe sont intacts. Voir les [durées par phase](CADENCE.md#trajectoires), y compris le léger surcoût au p95 en 1080p.
- Le [test de mouvement](../tests/motion_tests.cpp) part uniquement des images. Pour chaque translation de (12, 0), (−15, 13) et (14, −15) en pixels internes, la recherche élargie retrouve les 33 540 vecteurs intérieurs à pleine taille et les 3 201 à demi-échelle, contre zéro hors de l’ancienne plage. Les trois autres translations, la détection de coupure et le retour au calcul groupé passent aussi. Ces textures régulières dans le temps n’évaluent ni les particules ni la rotation d’une caméra de jeu.
- La comparaison exacte détecte une variation d’un seul niveau sur le dernier pixel, invisible pour les 4 096 sondes d’activité. Elle n’ajoute aucune soumission GPU. Le [test du moteur Direct](../tests/live_worker_tests.cpp) conserve trois images réelles parmi cinq publications, puis applique la commande de désactivation. L’absence de FidelityFX conserve les réelles sans déclarer d’intermédiaire AMD.

### Capture réelle du bureau en 1080p

Mire GDI à 30 Hz, sortie SDR, une passe NR à 960 × 540, facteur demandé 2×. Chaque ligne couvre six secondes. Les colonnes de temps donnent la médiane et le p95 en ms. La première durée part du retour de la capture. La seconde débute au marquage de l’image, juste avant le dessin GDI. Toutes les deux s’arrêtent au début du `Present` de la réelle. Les intermédiaires indiquées ont été acceptées avec leur réelle. Le balayage de l’écran et les délais des commandes ne sont pas mesurés.

| Capture et scène | Rendu | Générateur | Réelles | Intermédiaires | Capture → Present | Marqueur → Present |
|---|---|---|---:|---:|---:|---:|
| WGC, mouvement localisé | Synchrone | FSR | 180 | 154 | 20,82 / 21,80 | 29,76 / 46,83 |
| DXGI, mouvement localisé | Synchrone | FSR | 181 | 84 | 4,00 / 21,14 | 28,10 / 45,26 |
| DXGI, déplacement rapide | Synchrone | FSR | 179 | 96 | 20,64 / 21,45 | 34,33 / 49,68 |
| DXGI, déplacement rapide | Synchrone | GPU local | 180 | 92 | 20,46 / 21,34 | 36,81 / 53,26 |
| DXGI, mouvement localisé | Adaptatif + DLSS SR | FSR | 179 | 174 | 18,27 / 19,36 | 52,47 / 54,72 |
| DXGI, déplacement rapide A | Adaptatif + DLSS SR | FSR | 179 | 177 | 18,67 / 19,52 | 43,43 / 45,45 |
| DXGI, déplacement rapide | Adaptatif + DLSS SR | GPU local | 180 | 175 | 18,48 / 19,43 | 41,56 / 43,41 |
| DXGI, déplacement rapide B | Adaptatif + DLSS SR | FSR | 180 | 178 | 18,53 / 19,29 | 43,14 / 44,69 |
| DXGI, déplacement rapide | Adaptatif + bilinéaire | FSR | 179 | 167 | 18,32 / 18,80 | 50,71 / 52,91 |

La dernière ligne utilise un répertoire isolé sans `nvngx_dlss.dll` ni `nvngx_dlssg.dll`, avec le modèle NR fourni séparément et la bibliothèque FidelityFX. Le journal `fsr-alone.log` compte 167 calculs AMD et 167 intermédiaires acceptées. L’application termine normalement. Les essais avec SR et les deux générateurs sont trop courts pour classer les moteurs.

Dans le premier essai rapide, Windows publiait 300 dates pour 150 changements de la mire en cinq secondes. FSR n’avait aucun créneau. Après comparaison des pixels, le moteur a traité 179 réelles et ajouté 96 intermédiaires sur six secondes en synchrone. Les publications perdues à la capture continuent de réduire le nombre de créneaux par précaution. La médiane basse de 4 ms en DXGI synchrone sur mouvement localisé correspond à une majorité de réelles envoyées seules.

En adaptatif, sur la mire à mouvement localisé, les 353 envois acceptés représentent 58,8 par seconde. L’évaluation FSR prend 1,108 / 1,181 ms sur le GPU. L’âge de la correction neuronale atteint 33,32 / 35,12 ms. Une présentation rapide de la réelle ne garantit donc pas la fraîcheur de sa correction. Le facteur 2× reste une limite haute.

### Transitions, arrêt et reproduction

Un essai rapide avec SR et FSR a terminé ses mesures puis quitté avec `0xC0000005`. Le défaut reproduit en fermant la sortie découplée est la perte de la session SR dès la première fermeture, avec `NGX DLSS SR release (0xBAD00004)`. Le journal indiquait aussi cette erreur avec le générateur local. Le moteur NR libérait le contexte du périphérique avant SR. Le correctif rejoint le producteur et transfère NR sur la file d’affichage avant de libérer SR. La session NR reste alors prête pour une reprise, comme en mode synchrone. Sans pile du premier plantage, le lien exact avec cette exception reste à confirmer. Le plantage à la réouverture après une erreur du moteur est un autre défaut, traité dans les [correctifs après la 1.7](#mesures-1-8).

Le [test de transitions](../tests/adaptive_live_tests.cpp) passe avec DLSS SR, profondeur partagée, demi-cadence, stabilisation, HUD, comparaison, deux passes, taille refusée, désactivation et reprise asynchrone. Le statut confirme le passage de FSR au GPU local, puis à l’arrêt et de nouveau à FSR. Trois fermetures successives en mode découplé avec alternance AMD, local, AMD conservent SR dans le même processus. La quatrième ouverture génère de nouveau avec FSR et SR. Les mesures rapides en adaptatif du tableau ont été rejouées après correction.

Les tests du panneau en français et anglais couvrent le composant AMD présent, absent et la compilation sans prise en charge AMD. Ils vérifient la conservation du profil local 6× et du choix de reconstruction. CTest passe en compilation complète (27/27) et sans les extensions facultatives (24/24).

Dans `build/Validation/Fsr31/`, les journaux `fsr-gpu.log`, `wide-motion.log`, `fast-after.log`, `local-after.log`, `wgc-dxgi-after.log`, `sr-after.log`, `fsr-sr-rapid2.log`, `local-sr-rapid2.log`, `fsr-sr-rapid3.log` et `close-after.log` conservent les essais. Les comparaisons du shader local sont sous `build/Local-Synth/`. Les essais suivants supposent une compilation de test avec `BUILD_TESTING=ON`, `LENS_NGX=ON`, `LENS_STUDIO=ON`, `LENS_FSR=ON`, le modèle et les composants locaux préparés. Le banc de bureau occupe le premier plan. Pour les deux dernières commandes, installer aussi [DLSS SR](SUPER-RESOLUTION.md).

```powershell
$bin = Join-Path $PWD 'build/FG-Tests/Release'
$model = (Resolve-Path 'local/model/nvngx_dlssnr.dll').Path
& "$bin/fsr-fg-tests.exe" $PWD
& "$bin/motion-tests.exe"
& "$bin/synthesis-tests.exe" --timing
$opts = @('--1080p', '--passes', '1', '--scale', '0.5', '--seconds', '6')
& "$bin/adaptive-desktop-tests.exe" $model @opts --sync --require-dxgi --fsr-2x
& "$bin/adaptive-desktop-tests.exe" $model @opts --sync --only-dxgi-auto --rapid --local-2x
& "$bin/adaptive-desktop-tests.exe" $model @opts --only-dxgi-auto --rapid --dlss-sr --fsr-2x
& "$bin/adaptive-desktop-tests.exe" $model @opts --sr-transitions --fsr-2x
```

<a id="dlss-sr"></a>
## DLSS Super Resolution en capture externe · 29 décembre 2026

[Activer la reconstruction](SUPER-RESOLUTION.md) · Compilation locale après la 1.6. Essais sur une GeForce RTX 4090, pilote 32.0.16.2101, `nvngx_dlss.dll` x64 310.9.16.0 signée, modèle NR privé. Les composants et traces de `build/Validation/SuperResolution/` sont exclus du dépôt. Aucune extrapolation à d’autres cartes.

### La sortie de NGX est-elle utilisée ?

Le [test de pixels D3D12](../tests/super_resolution_tests.cpp) déplace une mire, provoque deux réinitialisations et relit la sortie GPU. Le tableau donne l’écart maximal du centre du rectangle par rapport à la position attendue, la part minimale de pixels dont le RGB8 diffère du bilinéaire et le temps GPU moyen de SR sur huit images en mouvement.

| Entrée → sortie | Erreur maximale | Pixels différents | GPU SR |
| --- | ---: | ---: | ---: |
| 960 × 540 → 1920 × 1080 | 0,114 px | 32,17 % | 0,386 ms |
| 1280 × 720 → 1920 × 1080 | 0,014 px | 29,38 % | 0,367 ms |

Ces différences établissent qu’un autre traitement a été exécuté. Elles ne mesurent pas la supériorité visuelle du filtre.

### Direct avec capture réelle du bureau

Le [banc de Direct](../tests/adaptive_live_tests.cpp) anime une source GDI dans un rectangle de moniteur de 1920 × 1080. Une passe NR en 960 × 540, capture DXGI confirmée, 5 s par ligne. Mesures en ms, médiane / p95. L’acquisition se termine lorsque DLSS5IT reçoit la capture. La mesure se termine à l’entrée dans `Present` de l’image réelle. Le chronomètre GPU SR isole l’évaluation de reconstruction. Le reste de la chaîne inclut notamment le calcul des entrées temporelles. Les deux dernières lignes utilisent un motif mobile à 30 Hz, les trois premières un panoramique rapide à 60 Hz.

| Configuration | Réelles fraîches acceptées | Avec SR | Intermédiaires acceptées | GPU SR | Acquisition → Present |
| --- | ---: | ---: | ---: | ---: | ---: |
| Bilinéaire, synchrone | 300 | 0 | 0 | — | 3,139 / 3,589 |
| SR Performance, synchrone | 300 | 300 | 0 | 0,400 / 0,406 | 4,532 / 5,106 |
| SR Performance, cadence adaptative et calibration | 300 | 300 | 0 | 0,402 / 0,406 | 1,964 / 2,497 |
| SR Performance et GPU local 2× | 176 | 176 | 105 | 0,387 / 0,392 | 21,430 / 22,142 |
| SR Performance et NVIDIA DLSS-G 2× | 150 | 150 | 150 | 0,388 / 0,391 | 24,422 / 25,439 |

En synchrone, l’écart entre les deux médianes d’acquisition à présentation vaut **+1,393 ms** à échelle égale. La mémoire vidéo maximale rapportée passe de 538 à 696 Mio. En adaptatif, la correction est plus ancienne que la capture affichée, avec un âge médian de **16,687 ms**. Entre le marquage avant `SetDIBitsToDevice` et le début du `Present` réel, on relève 18,105 / 19,833 ms sur ce passage adaptatif. Le facteur sélectionné est un plafond. Une publication du bureau peut répéter le contenu de la source. Les envois acceptés par DXGI ne comptent ni les images distinctes vues à l’écran ni la latence physique.

Après mutualisation de la profondeur, une nouvelle séquence DLSS-G 2× de 3 s a présenté 76 réelles sur 90 publications de la mire et 76 intermédiaires. Le temps médian de SR est resté à 0,386 ms, tandis que le délai acquisition → Present a atteint 28,429 / 32,783 ms. La mémoire vidéo globale occupée avoisinait 20 000 Mio pendant cette série. Ces passages confirment la coexistence des deux moteurs, avec une cadence variable. Ils ne garantissent pas 60 images visibles par seconde.

Quatre phases de 3 s sur le même flux découplé ont aussi vérifié le changement WGC → DXGI → DXGI automatique → WGC automatique. SR a été actif sur respectivement 180/180, 181/181, 179/179 et 167/167 présentations fraîches. Les contrôles portent sur le chemin de capture réellement actif.

### Contrôles automatisés

Les suites CTest Release passent sur les deux configurations, **26/26** avec DLSS-G et Optical Flow et **24/24** sans ces options. Les contrôles incluent la migration des préférences et profils vers le format 11, les colonnes CSV, le repli sans la DLL et la protection 64 × 64 avec moteur de substitution. Un premier passage du test `gpu-live-worker` a manqué les créneaux d’interpolation pendant une compilation concurrente. Le test isolé puis les deux suites lancées en série sont passés sans modifier les seuils. Ce scénario dépend du temps réellement disponible entre deux images.

En dehors de CTest, le banc [native-worker-tests](../tests/native_worker_tests.cpp) a détecté une image réelle manquante sur source lente avec DLSS-G découplé. Le cas ciblé `native-worker-tests.exe <racine> --redraw` demande un changement de gain pendant l’envoi de l’intermédiaire. Avant correction, cinq captures et un rafraîchissement donnent six présentations, intermédiaire comprise. Le rafraîchissement annulait la réelle en attente. Direct attend désormais la fin de la paire avant de recomposer la même capture. Une commande d’arrêt, de gel ou de changement de source peut toujours interrompre le traitement. Après correction, le banc complet passe. Le cas ciblé donne les **sept présentations** attendues, dont une intermédiaire. Sur la source lente, les 22 images réelles sont acceptées avec 19 intermédiaires, sans interpolation entre une image brute et une image corrigée.

### Changements de réglages et replis

- Le scénario `--sr-transitions` change de préréglage sans fermer la capture. Performance, Qualité avec profondeur partagée, Half Rate avec réutilisation, Équilibré avec stabilisation et HUD, Ultra perf. à deux passes, puis retour avec GPU asynchrone ont tous produit des images SR. Le changement de résolution interne avec DLSS-G découplé a également abouti.
- La comparaison et l’effet coupé suspendent SR. Le mode natif reste en 1:1. L’entrée 240 × 135 vers 1080p a été refusée et la présentation a continué en bilinéaire. Dans un second dossier sans la DLL SR, le réglage demandé reste lisible et le traitement NR continue à 960 × 540 avec un temps SR nul.
- Le test d’interface `--design-test` parcourt les boutons en anglais et en français avec les deux DLL facultatives, sans celles-ci, puis avec la compilation sans DLSS-G ni Optical Flow. La disponibilité SR est indépendante du générateur. Les captures anglaises du README proviennent de ce panneau.
- Pour rejouer les essais, compiler `super-resolution-tests` et `adaptive-desktop-tests`. Lancer le premier avec la racine locale en argument. Lancer le second depuis une racine d’essai contenant les DLL facultatives, avec le chemin absolu du modèle NR et les options ci-dessous. Le banc de bureau occupe le premier plan.

```text
--1080p --seconds 5 --scale 0.5 --only-dxgi-auto --rapid --sync
--1080p --seconds 5 --dlss-sr --only-dxgi-auto --rapid --sync
--1080p --seconds 5 --dlss-sr --only-dxgi-auto --rapid
--1080p --seconds 5 --dlss-sr --only-dxgi-auto --sync --local-2x
--1080p --seconds 5 --dlss-sr --only-dxgi-auto --sync --native-2x
--1080p --seconds 3 --dlss-sr --require-dxgi --rapid
--1080p --sr-transitions --native-2x
--1080p --sr-transitions
```

Restent à vérifier la qualité en jeu, les changements de caméra, les transparences et les désocclusions, le comportement sur d’autres GPU et la latence physique.

<a id="panneau-direct"></a>
## Direct · Moteur et résolution · 29 décembre 2026

[Guide des commandes](STUDIO.md#moteurs) · Version locale après la 1.6. Fichiers d’essai sous `build/Validation/LivePanel/` hors Git. Les figures du README viennent des captures anglaises de l’interface de test.

| Cas | Observation |
| --- | --- |
| [Panneau bilingue](../tests/design_test.hpp), DLL NVIDIA standard présente sur le PC de test | Le pilote propose 2×. Passage de GPU local 6× à NVIDIA 2×, puis retour au 6× local. Les options NVIDIA restent propres à la session. |
| Même compilation sans `nvngx_dlssg.dll` | Le bouton NVIDIA reste désactivé et signale le problème de fichier ou de signature. Le choix local reste utilisable. |
| Sélecteurs de Direct | Les clics à 50 % et 100 % préservent les passes et le moteur. Les clics Auto, 6× et Désactivée préservent l’échelle. À 50 %, une fenêtre de 640 × 640 donne un calcul de 320 × 320. |
| [Interpolation locale](../tests/live_worker_tests.cpp) | Le facteur publié correspond aux intermédiaires acceptées plus la réelle. La désactivation rétablit 1×. Une nouvelle cible silencieuse ne conserve aucune image de panneau. |
| [DLSS-G sur textures](../tests/native_worker_tests.cpp) | Les quatre essais en série et en parallèle, avec et sans changement de budget, rapportent NVIDIA 2× au dernier envoi. Chaque essai compte cinq entrées et six envois acceptés dont une intermédiaire. Les contrôles du HUD passent. |
| Mire de 400 × 400 | Source sans effet identique en RGB, comparaison figée de la première et de la dixième passe conforme aux sorties de référence, passage à demi-résolution puis arrêt d’un calcul long. |

Les suites CTest passent avec les modules NVIDIA (25/25) et sans DLSS-G ni Optical Flow (23/23). Le test d’interface passe également dans les deux compilations. Le [test de visibilité](../tests/free_visibility.hpp) vérifie la fenêtre flottante, son redimensionnement, le verrouillage, le passage en plein écran 3 840 × 2 160 et le rétablissement du panneau. En [suivi de fenêtre](../tests/peer_smoke.hpp), la mire D3D11 conserve le pixel RGB de référence aux deux positions en 560 × 320 puis en 513 × 333. Le traitement multipasse passe sur cette mire.

Le [modèle](../src/nr.cpp) travaille à taille constante. Le [filtre de sortie](../src/blend.cpp) adapte ensuite l’image aux dimensions de la fenêtre. Ces essais du panneau précèdent l’intégration de DLSS Super Resolution.

La compilation utilisateur `BUILD_TESTING=OFF` exclut les lectures de pixels réservées aux mires. La commande d’export PNG reste explicite. Le test d’interface lit le panneau pour ses captures et les tests RGB peuvent lire une mire au plus égale à 640 × 420. Ces opérations de test sont distinctes de l’ancienne lecture périodique de la sortie. La suppression de cette lecture et de la texture D3D11 correspondante a été vérifiée dans le code. Aucun gain chiffré de débit ou de latence n’a été mesuré par comparaison directe.

<a id="fraicheur-mouvement"></a>
## Fraîcheur des corrections en mouvement · 29 décembre 2026

[Réglages et compromis](ADAPTATION.md) · Travail local après la 1.6. La priorité au mouvement est facultative. Le nombre choisi dans Direct reste un maximum quand elle est active.

### THE FINALS en entraînement

Sur la machine de test, la priorité au mouvement réduit l’âge médian des corrections de **115,74 à 18,46 ms** pendant les séries de sauts avec cinq passes sélectionnées. La couverture passe de **66,5 % à 97,6 %**. Cette amélioration coûte une réduction temporaire à **1,18 passe par chaîne en moyenne**. Une nouvelle série en conservant exactement cinq passes donne un âge médian de 115,05 ms. Le changement de cadence seul n’apporte donc pas de gain comparable sur cette charge.

Windows 11 x64, GeForce RTX 4090, pilote 621.01, DLL de rendu 310.8.0.0. Jeu en plein écran sans bordure sur le moniteur local 3 840 × 2 160 à 60 Hz. Capture **DXGI Desktop Duplication** confirmée sur toutes les entrées, calcul **1 920 × 1 080** à échelle maximale 50 %, rendu découplé, cadence adaptative et calibration à 60 i/s. La sortie reste au-dessus du jeu, le jeu conserve le clavier. Aucun ajout dans le jeu. Les mesures portent sur le point de départ du terrain d’entraînement, face à la cour. Elles ne couvrent ni combat en ligne, ni rotation continue à la souris, ni diffusion du bureau.

Le [banc externe](../tests/native_fg_focus.cpp) attend la fin de la calibration et au moins deux secondes de chauffe, puis mesure cinq secondes sans toucher la caméra et vingt secondes avec 18 impulsions de saut à environ une seconde d’intervalle. Le p95 du changement d’image doit dépasser celui au repos. Deux séries par version pour la comparaison principale, dans l’ordre témoin, priorité, priorité, témoin. Les autres configurations ont une série chacune. Les deux séries de chaque version utilisent le même code de capture hors génération. La correction propre à la file NVIDIA a été apportée ensuite. Les valeurs regroupées sont calculées sur les lignes CSV, sans moyenner les percentiles.

- **Entrées/s** compte les captures fraîches présentées. **Couverture** est la proportion d’entre elles affichant une correction valide, récente ou reprojetée. Les entrées affichées brutes comptent dans le dénominateur.
- **Âge** indique, pour les entrées corrigées, l’écart entre l’horodatage de la capture courante et celui de l’entrée ayant alimenté le modèle. La limite existante de 150 ms s’applique. Il faut donc lire les percentiles et la couverture ensemble.
- **Après acquisition** va du retour de la capture recadrée au début de Present de l’image réelle, en incluant la présentation d’éventuels intermédiaires avant cette image. Le délai exclut le temps de capture préalable, le retour de Present et l’écran. Il ne mesure pas la latence des commandes.
- **Passes** donne la moyenne des passes réellement terminées par chaîne pendant la séquence. Les intervalles indiquent médiane et p95 en millisecondes.

| Configuration | Entrées/s | Corrigées / entrées | Couverture | Passes | Âge p50 / p95 | Après acquisition p50 / p95 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Témoin local avant modification, 5 fixes | 49,20 | 1 309 / 1 968 | 66,51 % | 5,00 | 115,74 / 148,58 | 10,61 / 19,93 |
| Nouvelle cadence, 5 fixes | 46,95 | 670 / 939 | 71,35 % | 5,00 | 115,05 / 148,69 | 11,69 / 20,91 |
| Priorité active, maximum 5 | 56,63 | 2 211 / 2 265 | 97,62 % | 1,18 | 18,46 / 114,98 | 6,56 / 16,29 |
| 1 passe sans génération | 59,35 | 1 187 / 1 187 | 100 % | 1,00 | 17,81 / 35,13 | 5,08 / 8,30 |
| Priorité active, maximum 10 | 55,15 | 986 / 1 103 | 89,39 % | 1,15 | 18,34 / 48,95 | 7,98 / 14,85 |
| NVIDIA 2×, 1 passe | 29,95 | 599 / 599 | 100 % | 1,00 | 33,88 / 68,48 | 23,49 / 28,41 |
| NVIDIA 2×, priorité active, maximum 5 | 30,65 | 563 / 613 | 91,84 % | 1,17 | 67,94 / 102,62 | 38,63 / 40,67 |

**Mouvements les plus rapides.** Avec le même seuil de changement ≥ 0,040 ou d’activité ≥ 0,085, le témoin a corrigé 30 des 77 entrées rapides, avec un âge médian de 133,45 ms. La priorité en a corrigé 17 sur 18 à 48,77 ms de médiane. Le p95 de ce petit sous-ensemble reste élevé, 149,53 puis 148,56 ms. Le nombre d’entrées classées rapides varie avec l’écart de temps entre les captures. Ces deux sous-ensembles ne constituent pas une comparaison image par image. Au cours des deux séries complètes, le nombre de mises à jour du bureau ignorées signalé par DXGI passe de 431 à 135.

**Génération NVIDIA.** NGX sur textures, DLL signée locale, facteur fixe 2×, génération sur file séparée, sans SM86. Le premier essai à cinq passes a révélé neuf présentations interrompues dans les 25 secondes enregistrées. Les neuf précédaient une transition entre image brute et corrigée. Le moteur laisse maintenant la file terminer la réelle précédente et commence une nouvelle paire sur la suivante. Après correction, zéro interruption sur les deux scénarios. En vingt secondes à cinq passes maximum, 613 réelles et 587 intermédiaires donnent 1 200 envois DXGI acceptés. À une passe, 599 réelles et 599 intermédiaires donnent 1 198 envois. Les sondes de pixels distinguent tous les intermédiaires testés des réelles, sans prouver leur affichage physique ni leur qualité visuelle.

**Ajustement en jeu.** La première variante relançait souvent une longue chaîne dès le sommet d’un saut. Elle couvrait 79,76 % des entrées à cinq passes maximum, avec un âge médian de 97,94 ms et un p95 de 145,27 ms. Les résultats du tableau utilisent un maintien de 600 ms après la détection. La priorité fait varier le rendu. Le contrôle visuel des transitions, en particulier le premier mouvement après une pause, reste à approfondir.

**Choix pratique.** À une passe sans génération, les 1 187 entrées sont corrigées. Le p95 après acquisition atteint 8,30 ms et l’âge au p95 35,13 ms. C’est le réglage de départ pour ce poste. Avec un maximum de dix, la couverture diminue, et l’âge des seules entrées corrigées ne reflète pas les 117 entrées brutes. Les résultats d’un seul PC ne prédisent pas le comportement des autres RTX.

**Caméra immobile à dix passes.** Pendant les cinq secondes initiales de cet essai, le jeu continuait de produire des images. Le modèle a terminé 28 chaînes complètes, avec en moyenne 174,72 ms entre les lignes signalant une fin de chaîne. Aucune des 298 entrées fraîches n’a reçu de correction valide. Le moteur conserve la limite de 150 ms et présente alors l’image brute. La cadence des fins de calcul ne donne pas directement l’âge d’une correction. Avec une source qui cesse réellement d’émettre, la dernière image conserve son horodatage et peut encore recevoir le calcul complet. Ce second cas est couvert par le test automatisé d’arrêt sur image.

### Reproduire sur le terrain d’entraînement

Le banc attend un jeu en plein écran sans bordure, avec le focus dans le jeu. Utiliser une compilation Release avec tests, NGX, Studio et DLSS-G. Dans un dossier de test privé, placer `native-fg-focus.exe`, le `lens-nvngx.dll` correspondant, le modèle sous `local/model/` et la DLL de génération signée sous `local/streamline-2.14.16/bin/x64/` pour le test 2×. La commande échoue si DXGI se replie sur WGC. Le joueur reste dans le terrain d’entraînement pendant l’essai. Rester immobile pour `motion=BASELINE` puis sauter environ une fois par seconde à partir de `motion=START`.

```powershell
$jeu = Get-Process -Name Discovery-d | Where-Object { $_.MainWindowHandle -ne 0 }
$csv = "motion-$([guid]::NewGuid().ToString('N')).csv"
& .\native-fg-focus.exe --external $jeu.Id $jeu.MainWindowHandle game --corrections `
    --dxgi --cadence --calibrate --half-scale --passes 5 --motion-priority --seconds 20 --csv $csv
```

Omettre `--motion-priority` pour garder cinq passes constantes. Ajouter `--2x --parallel` pour la génération NVIDIA en parallèle. Le banc compte les interventions du modèle, la couverture et les images intermédiaires indépendamment. Les mesures locales et les essais exploratoires restent dans `build/Validation/Freshness/` hors Git.

### Panoramiques sur mire

Le [banc de bureau](../tests/adaptive_live_tests.cpp) déplace une texture GDI de 1 920 × 1 080 à 60 images/s. Le déplacement continu vaut 20 pixels par image. En alternance, il vaut un pixel pendant deux secondes, puis 20 pendant quatre secondes, puis un pendant deux secondes. Un déplacement lent peut encore déclencher la priorité si la texture est contrastée. La source ne s’arrête pas pendant cette séquence.

Une série de huit secondes par variante après au moins deux secondes de chauffe et la fin de la calibration. Même machine, capture DXGI, calcul à 960 × 540 et génération désactivée. Le témoin utilise la version locale avec calibration et cadence adaptative, instrumentée avant le changement de politique. Chaque paire de valeurs donne le témoin puis la version finale avec priorité active. L’âge porte sur les entrées classées rapides et corrigées. Les passes moyennes et le p95 du marqueur GDI au début de Present portent sur toute la série. La capture et la composition Windows peuvent varier entre les exécutions.

| Scène et maximum | Rapides corrigées / rapides | Âge rapide p50 (ms) | Âge rapide p95 (ms) | Passes | GDI à Present p95 (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Continu, 5 | 334/334 → 480/480 | 31,30 → 16,82 | 49,18 → 32,72 | 5 → 4,39 | 27,62 → 17,37 |
| Continu, 10 | 481/481 → 476/476 | 58,79 → 16,93 | 80,72 → 33,25 | 10 → 4,45 | 24,42 → 12,28 |
| Alterné, 5 | 230/233 → 240/240 | 31,24 → 16,87 | 49,87 → 33,20 | 5 → 4,51 | 29,42 → 14,14 |
| Alterné, 10 | 241/241 → 240/240 | 59,45 → 16,86 | 82,12 → 33,35 | 10 → 4,41 | 26,92 → 14,15 |

Sur les quatre séries finales, toutes les entrées fraîches présentées ont reçu une correction. Le p95 de 12,28 ms inclut le trajet du marqueur GDI à la présentation logicielle d’une entrée qui peut réutiliser une correction antérieure. Il ne faut pas le comparer directement à l’âge de cette correction ni l’extrapoler au jeu.

Deux variantes à dix passes fixes ont été écartées sur le panoramique continu. Réduire le calcul à 720 × 405 donne un âge rapide au p95 de 82,12 ms. Préparer l’entrée suivante pendant le calcul relève le débit de 22,12 à 26,25 chaînes/s, avec un âge rapide au p95 de 83,31 ms.

```powershell
.\adaptive-desktop-tests.exe $modele --1080p --passes 10 --seconds 8 --rapid --only-dxgi-auto --scale 1 --motion-priority
```

Remplacer `--rapid` par `--bursts` pour l’alternance. Supprimer `--motion-priority` pour vérifier les passes fixes sur le code actuel. La comparaison historique exige aussi le moteur témoin. Le banc utilise une mire visible sur l’écran local pendant le test. Les journaux ne contiennent pas d’image du bureau.

### Contrôles de non-régression

Les deux compilations Release passent leurs suites CTest, 25/25 avec DLSS-G et Optical Flow et 23/23 sans ces modules. Le test `gpu-adaptive-live` étendu a ensuite été rejoué dans les deux configurations. Sur une source contrôlée de 48 images, avec un coût de modèle simulé, il observe 44 chaînes réduites, puis une dernière correction exacte à cinq ou dix passes selon la consigne. Il vérifie également le retour aux passes fixes à la désactivation. Ce test contrôle le moteur et ses compteurs, sans évaluer la qualité du modèle.

L’interface compacte, le chargement des anciennes préférences et les six cas de démarrage passent. Le test NVIDIA de la file parallèle avec une source lente enregistre 22 entrées et 19 intermédiaires. Les traces restent locales.

<a id="adaptation-locale"></a>
## Capture et adaptation au matériel · 29 décembre 2026

[Mode d’emploi et algorithme](ADAPTATION.md) · Code local après la 1.6. Aucune publication.

### Ce que montrent les mesures

Avec **dix passes**, la médiane des p95 passe de **23,82 ms** en WGC manuel à **18,88 ms** en DXGI avec les deux automatismes. Ce dernier parcours traite **960 × 540** pixels et présente en **1 920 × 1 080**. Les trois p95 valent 18,82, 18,88 et 20,41 ms. Le seuil de 20 ms reste à confirmer dans un jeu et sur d’autres machines. Les 60 entrées/s coexistent avec environ 15 chaînes neuronales/s et un âge de correction proche de 100 ms au p95.

Avec **cinq passes**, l’intervalle demandé atteint 1/3 sans réduction finale de définition. En DXGI, le débit du modèle descend de 29,88 à 17,50 chaînes/s. L’âge de correction au p95 monte de 52 à 84 ms. Avec **une passe**, toutes les configurations restent en 1/1. Pour ces deux séries uniques, le nombre de marqueurs lus varie. Les résultats ne permettent pas de classer les captures sur toutes les charges.

### Protocole et résultats

Windows 11 x64, GeForce RTX 4090, pilote 621.01, modèle local 310.8.0.0, moniteur SDR 3 840 × 2 160 à 60 Hz, échelle Windows 250 %. [Mire GDI](../tests/adaptive_live_tests.cpp) à 60 Hz au centre de l’écran, zone de capture 1 920 × 1 080. Sortie exclue de la capture. Rendu découplé dans les quatre conditions, génération, Optical Flow matériel et stabilisation désactivés. **Auto** combine cadence neuronale et calibration matérielle avec cible détectée à 60 i/s. La colonne calcul indique la dernière taille interne de la phase.

Le banc relève un horodatage juste avant `SetDIBitsToDevice` et identifie le marqueur de la source dans la capture. Le délai s’arrête au **début de Present**. Il inclut la mise à jour GDI, la composition et la capture. Il exclut l’attente dans Present, le balayage, la diffusion et la latence des commandes. Le marqueur identifie l’entrée courante même quand sa correction est plus ancienne. Seules les entrées présentées dont le marqueur change et dont l’horodatage est connu contribuent aux percentiles. Les horodatages internes WGC et DXGI ne sont pas interchangeables. Le délai après acquisition démarre au retour du recadrage par `poll()` et omet une éventuelle attente en amont.

Chaque phase comprend au moins deux secondes de chauffe après la première correction, la fin de la calibration si active, puis huit secondes chronométrées. Une série à une passe, une à cinq passes, **trois séries à dix passes**. Les cellules à dix passes donnent la médiane de chaque métrique par phase, avec l’étendue des comptes de marqueurs. Les colonnes de temps sont en millisecondes. L’âge concerne les entrées corrigées. Les entrées/s comptent les captures à horodatage distinct, les chaînes/s les calculs complets terminés. Les deux débits peuvent différer du nombre d’images visibles.

| Passes | Capture active | Auto | Calcul final | Marqueurs | Entrées/s | Chaînes/s | Délai p50 | Délai p95 | Âge p95 |
| ---: | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | WGC | Non | 1920 × 1080 | 474 | 59,88 | 59,75 | 9,64 | 15,23 | 16,67 |
| 1 | DXGI | Non | 1920 × 1080 | 478 | 60,00 | 60,00 | 8,13 | 12,24 | 21,28 |
| 1 | DXGI | Oui | 1920 × 1080 | 471 | 59,62 | 59,62 | 8,49 | 13,15 | 21,84 |
| 1 | WGC | Oui | 1920 × 1080 | 471 | 59,50 | 59,50 | 10,07 | 15,58 | 16,67 |
| 5 | WGC | Non | 1920 × 1080 | 385 | 56,38 | 29,75 | 24,32 | 30,58 | 50,01 |
| 5 | DXGI | Non | 1920 × 1080 | 308 | 54,12 | 29,88 | 21,37 | 26,62 | 52,01 |
| 5 | DXGI | Oui | 1920 × 1080 | 287 | 52,00 | 17,50 | 18,98 | 26,02 | 84,20 |
| 5 | WGC | Oui | 1920 × 1080 | 326 | 52,12 | 17,50 | 17,40 | 30,55 | 83,34 |
| 10 | WGC | Non | 1920 × 1080 | 479–481 | 60,00 | 16,00 | 18,14 | 23,82 | 116,67 |
| 10 | DXGI | Non | 1920 × 1080 | 479–480 | 60,00 | 17,38 | 16,28 | 21,02 | 112,70 |
| 10 | DXGI | Oui | 960 × 540 | 480 | 60,00 | 15,00 | 14,51 | 18,88 | 99,70 |
| 10 | WGC | Oui | 960 × 540 | 479–480 | 59,88 | 14,88 | 16,62 | 21,47 | 100,00 |

L’ordre des phases est fixe. Le bureau et les files du GPU peuvent varier entre les essais. Sur les trois phases DXGI automatiques à dix passes, 476, 477 puis 477 entrées sur 480 ont une correction utilisable. Aucune limite de mémoire détectée sur cette machine. La pression mémoire est couverte par simulation. Aucune mesure de jeu, de qualité visuelle ou de latence physique dans cette série.

### Contrôles de régression

- Deux configurations MSVC x64 Release passent CTest. Avec DLSS-G et Optical Flow, **25/25** dont 12 tests GPU. Sans les deux, **23/23** dont 11 GPU. Le test d’interface compact couvre les commandes de capture et les deux automatismes, le chargement du profil et le retour aux réglages manuels.
- Sur la compilation Release sans sondes, six [tests de démarrage](../tests/startup_dlls.ps1) passent avec modèle absent, adaptateur absent, les deux absents, nouvelle tentative, adaptateur invalide et fichiers présents. Le contrôle utilise un fichier inerte pour le modèle et ferme ses propres fenêtres.
- Les [tests de politique](../tests/performance_tests.cpp) simulent 30, 60, 90 et 120 Hz, les limites de fréquence et des budgets inconnus ou de 2, 4, 8 et 24 Gio. Ils vérifient l’hystérésis, la reprise après mouvement et le respect du plafond manuel.
- Avec 12 ms de coût neuronal injecté à cible 120, les 120 entrées sont présentées et le pas atteint 1/3. Le dernier arrêt sur image reçoit sa correction exacte. Les cas à cadence seule, calibration seule et combinés incluent demi-cadence, comparaison, gel et boucle. Une source simulée à 12 i/s termine 16 chaînes sur 16 et calibre malgré des fins de calcul entre les entrées. Le plafond mémoire forcé reste à 65 pixels de large pendant le gel et la comparaison. L’interdiction 64 × 64 est exercée avec un substitut.
- Le [test de génération NVIDIA](../tests/native_worker_tests.cpp) utilise la DLL locale signée à 2×, des textures de test et un substitut de rendu neuronal. À 15 i/s simulées, 22 entrées et 19 intermédiaires, calibration achevée. Les cas de changement de réglage, de reprise après retard et de boucle en pause passent aussi.
- [Capture du bureau](../tests/capture_tests.cpp) à 250 %. Le témoin visible donne 1 536 pixels. Après exclusion, zéro pixel témoin et zéro écart maximal par canal pour les deux captures, y compris déplacement d’un pixel et redimensionnement. DXGI couvre aussi le retour d’une capture plein moniteur à une zone, puis une perte de session simulée. La texture est invalidée et WGC prend le relais.

### Reproduire sur un écran local

Ces sondes facultatives affichent une mire temporaire. Utiliser une compilation Release avec `BUILD_TESTING=ON` et le modèle local. Le dernier argument impose un vrai passage par DXGI et fait échouer le banc en cas de repli. L’omettre pour étudier un écran incompatible. Les résultats chiffrés sont conservés localement dans `build/Validation/Adaptive/` sur le PC de validation.

```powershell
$bin = ".\build\FG-Tests\Release"
$modele = (Resolve-Path ".\local\model\nvngx_dlssnr.dll").Path
& "$bin\capture-tests.exe"
& "$bin\capture-tests.exe" --duplication
foreach ($passes in 1, 5, 10, 10, 10) {
    & "$bin\adaptive-desktop-tests.exe" $modele --1080p --passes $passes --seconds 8 --require-dxgi
}
```

<a id="version-1-6"></a>
## Version 1.6 pour Windows x64 · 29 décembre 2026

**Distribution.** La [version 1.6](https://github.com/therealshulgin/dlss5it/releases/tag/v1.6) inclut les supports NGX, DLSS-G, Optical Flow, ReShade et Vulkan. Compilation Release sans sondes de test. L’application, la source de démonstration, l’adaptateur et l’extension ReShade affichent la version 1.6. Contrôle après extraction des 17 fichiers par nom et SHA-256. Seule DLL du ZIP, `lens-nvngx.dll` accompagne l’exécutable. Le modèle, la DLL de génération et SM86 restent hors distribution.

**Démarrage.** [Sept scénarios](../tests/startup_dlls.ps1) réussis avec les binaires extraits, sans DLL de génération. Les cas couvrent l’absence du modèle, de l’adaptateur ou des deux, la nouvelle tentative, un adaptateur invalide, un adaptateur de la 1.3 et l’ouverture du panneau avec les fichiers présents. Le test vérifie les dialogues et l’ouverture du panneau sans évaluer le modèle neuronal.

**Génération sur RTX 4090.** La compilation de test correspondante a réussi 24/24 tests CTest dont 11 sur GPU. Dans un dossier isolé, seule la DLL de génération signée `nvngx_dlssg.dll` du SDK Streamline 2.14.16 a été fournie aux bancs. Le [test sur textures](../tests/texture_fg_tests.cpp) relève 2× au maximum et 12/12 séquences ordonnées. Le [test du moteur](../tests/native_worker_tests.cpp) vérifie la dernière réelle et les régions du HUD dans quatre configurations, en série et en parallèle, avec et sans changement de budget. Après un blocage injecté de 80 ms, le moteur produit 29 intermédiaires sur les 40 entrées suivant les dix premières. La pause et le pas à pas passent aussi.

Les [mesures dans THE FINALS](#finals-x2) ont été effectuées avant les [derniers correctifs](#correctifs-f55fa91) avec l’extension SM86 installée séparément. La validation de cette archive n’inclut pas de nouvelle session en jeu.

<a id="correctifs-f55fa91"></a>
## Régressions de la génération NVIDIA · 29 décembre 2026

**Résultat local sur `dev/native-dlssg`.** Les neuf défauts et le cas de configuration de la [revue contradictoire](reviews/f55fa91/README.md) sont couverts par des tests de régression. L’archive décrit le comportement avant correction. Utiliser les tests actuels ci-dessous sur cette révision. Windows 11 x64, MSVC 19.44, RTX 4090, pilote 621.01. CTest Release a réussi **24/24** avec DLSS-G, Optical Flow, ReShade et Vulkan, dont 11 tests GPU. Une compilation distincte sans ces options a réussi **22/22**, dont 10 tests GPU.

### Moteur Live et contrôles CPU

| Revue | Épreuve rejouée | Résultat après correction |
|---|---|---|
| B1 | [Horloge simulée](../tests/native_output_tests.cpp), 610 entrées, première interpolation lente, sans réinitialisation | Sur les 600 dernières entrées, 575 groupes à 2× après un pic de 12 ms avec budget de 20 ms, 589 après un pic de 48 ms en automatique, contre zéro avant dans les deux cas. Témoin sans pic à 600/600. En surcharge permanente, 5 et 8 essais au total. Les réelles continuent. |
| B1 | [Moteur Live et NGX](../tests/native_worker_tests.cpp), plafond 2×, budget automatique, retard artificiel de 80 ms pendant la première copie interpolée | Sur les 40 entrées après les 10 premières, reprise à 29 intermédiaires, contre 0 avant et 40 dans le contrôle sans retard. Les [garde-fous](../tests/performance_tests.cpp) maintiennent 1× si la cadence, le mouvement ou le budget l’exigent. |
| R2 | Même moteur, passage du budget automatique à 20 ms pendant le premier envoi intermédiaire, puis au moins 45 interrogations sans nouvelle capture | Série et parallèle donnent six envois pour cinq entrées, avec et sans modification. Dernier tampon égal à la cinquième réelle sans rafraîchissement ni sixième passe. |
| R1 | Boucle figée en pause, changement du facteur, de l’adaptatif et de la génération découplée, puis retour au mode local | Trois itérations et neuf appels préservés. Un pas volontaire donne quatre itérations et douze appels. |
| I1 | [Coûts injectés](../tests/performance_tests.cpp) à 60 i/s visées, 30 groupes par répartition | Les cinq répartitions de 18 ms, y compris 10 + 8, donnent 18 ms au panneau et au p95, avec échelle demandée de 87,5 %. Le test vérifie les interruptions, la fenêtre de 240 réelles et la file neuronale distincte. Sur les quatre essais R2, les temps GPU et les durées des images du statut correspondent aux échantillons terminés. |
| R3 | Échecs injectés aux indices 1, 2 et 3 à 4×, refus ordinaire et succès, en série et parallèle | La sortie conserve chaque envoi accepté. Sur la 4090 avec SM86, l’exception injectée avant la troisième évaluation non initiale conserve deux intermédiaires, un seul relevé interrompu et aucune réelle fictive. Live reprend sans génération. |
| B2 et B3 | [Échantillons et associations DXGI synthétiques](../tests/native_fg_metrics_tests.cpp) | Une seule différence pendant la calibration ne suffit plus. Sur 750 entrées après calibration, 37 variations au-dessus du p95 de repos échouent au test de mouvement et 38 passent. Les relevés du réamorçage complètent la paire précédente ou invalident une association incohérente. |
| I2 et I3 | [Inventaires simulés et 32 cas d’INI](../tests/fg_config_tests.cpp), puis deux démarrages du test de textures sur la 4090 avec le même INI actif et `MaxGeneratedFrames=0` | Sans option Ada, NGX standard propose 2× et la mire est ordonnée 12/12. Avec l’option Ada, le moteur signale une configuration SM86 invalide. Les permutations 4090/5090 et la présence préalable du module ont été simulées. |

Le [banc Live sans fenêtre](../tests/live_worker_fixture.hpp) remplace la capture par une mire à dates espacées de 33,33 ms pour les essais adaptatifs, le modèle DLSS-NR par une identité et DXGI par un récepteur mémoire. Les calculs D3D12 et DLSS-G sont réels. Les erreurs et retards ont été provoqués par les tests. Ils n’indiquent pas la fréquence de ces incidents sur un jeu.

### A1 · HUD et ordre des intermédiaires sur RTX 4090

Sur la [mire de 960 × 540](../tests/native_hud_tests.cpp), le rectangle de 480 × 135 reste fixe. Le motif est immobile, puis se déplace de +16 ou −12 pixels par entrée. Comparaison RVB de chaque intermédiaire hors amorçage à la réelle courante, en voie directe et sur file séparée.

| Moteur | Intermédiaires protégées vérifiées | Pixels différents dans le masque |
|---|---:|---:|
| NGX standard 2× | 84 | 0 |
| SM86 R3 2× | 84 | 0 |
| SM86 R3 6× | 420 | 0 |

Sans restauration après génération, les deux mouvements reproduisent les écarts de l’archive. Les [tests du compositeur](../tests/blend_tests.cpp) vérifient aussi l’extérieur des zones, les chevauchements, le coin d’un pixel et deux tailles impaires, avec zéro à quatre rectangles. La [mire de position](../tests/texture_fg_tests.cpp) donne 12/12 séries ordonnées à 2× en standard et à chaque facteur de 2× à 6× avec SM86.

**Coût isolé.** Avec deux textures RGBA8 préallouées et le bandeau supérieur de 12 %, les horodatages GPU donnent une médiane et un p95 de 5,12 et 6,14 µs en 1080p, puis 8,19 et 11,26 µs en 4K. Sur chaque taille, la sonde alterne des listes vides et une copie avec transitions, avec 16 tours de chauffe puis 128 mesures par cas. La médiane et le p95 des listes vides valent zéro à la résolution de mesure. Ce contrôle exclut le modèle, la génération, le CPU et la présentation.

**Limites.** Aucune nouvelle partie de THE FINALS. Les [agrégats historiques](reviews/f55fa91/evidence/archives.txt) des sauts et des déplacements franchissent les nouveaux seuils de mouvement et de distinction après calibration. Le tir avec coupure reste non concluant à 2× continu. Les observations DXGI omises lors de cette ancienne coupure ne peuvent pas être reconstituées. La lisibilité en jeu et la latence clavier-écran restent à mesurer.

### Rejouer les sondes matérielles

Après la [compilation avec tests](DLSS-G.md), utiliser une session PowerShell depuis la racine du dépôt. Les sondes sans fenêtre nécessitent le runtime NVIDIA déjà installé localement, sauf la mesure de copie seule.

```powershell
$root = $PWD.Path
$plugins = Join-Path $root 'local/streamline-2.14.16/bin/x64'
$bin = Join-Path $root 'build/FG-Tests/Release'
& "$bin/native-worker-tests.exe" $root
& "$bin/native-hud-tests.exe" $plugins
& "$bin/native-hud-tests.exe" --copy-cost
& "$bin/texture-fg-tests.exe" $plugins
```

Pour SM86, utiliser une copie de ces exécutables dans un dossier de test déjà équipé du kit R3. Pointer `$bin` sur ce dossier et définir `$env:DLSS5IT_SM86_ADA='1'` dans une session de test sur Ada. Rejouer les deux mires, puis `& "$bin/native-worker-tests.exe" $root --failures` avec un moteur proposant 4×. Les mesures de la machine restent dans `build/repair-f55/`.

<a id="finals-x2"></a>
## THE FINALS · 2× fixe en 1080p interne

**29 décembre 2026 · RTX 4090, pilote 621.01.** Face à la cour du terrain d’entraînement, le délai médian entre l’acquisition et le début du `Present` réel passe de **37,33 à 16,85 ms**. Le p95 atteint **24,62 ms**. La sortie conserve environ 30 images réelles et 30 intermédiaires par seconde. La cible de 20 ms reste à tenir sur les ralentissements.

**Protocole.** [2× fixe sur textures, génération découplée](DLSS-G.md), adaptatif désactivé. Capture Windows de la fenêtre sans bordure en 3 840 × 2 160 et sortie 4K à 60 Hz. Une passe neuronale spatiale à 50 % en 1 920 × 1 080, estimation du mouvement par blocs, interpolation sur la couleur 4K. SM86 actif sur Ada, moteur embarqué 310.9.16.0 confirmé par le journal du banc. Le jeu garde le clavier et la souris. Chaque série comprend 5 s immobile et 25 s avec des actions ponctuelles, après chauffe. Le témoin utilise la révision `2cedbb7` avec les chronomètres ajoutés. Les deux séries face à la cour reproduisent cinq sauts depuis le départ dans deux sessions d’entraînement. Les autres vues sont plus légères. Aucun réglage du jeu n’a changé.

| Scène | Paires 2× / entrées | Envois DXGI/s | Médiane / p95 en ms | Paires < 20 ms | Médiane / p95 au retour en ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Cour, témoin | 897 / 897 | 59,80 | 37,33 / 40,40 | 0 | non relevé |
| Cour, nouvelle version | 898 / 898 | 59,86 | 16,85 / 24,62 | 768 | 17,39 / 25,12 |
| Visée basse, sauts et tir avec recul | 897 / 898 | 59,83 | 15,91 / 17,84 | 871 | 16,44 / 18,64 |
| Visée basse, cinq déplacements brefs avec saut | 900 / 900 | 60,00 | 15,41 / 16,16 | 900 | 16,02 / 16,97 |

Toutes les latences du tableau portent uniquement sur les paires interpolées. Le premier délai inclut la génération et l’envoi de l’intermédiaire, le second inclut aussi le blocage de l’appel réel. Les deux excluent l’attente avant acquisition, le rendu du jeu et le balayage physique. Dans la cour, la médiane de l’horodatage WGC au début de l’appel réel passe de 43,93 à 22,33 ms. L’écart d’horloge à l’acquisition est signé et peut être négatif. Ces mesures ne déterminent pas le délai clavier-écran.

**Preuve du 2×.** Pour chaque paire mesurée, le banc relève une inférence achevée, un intermédiaire accepté, un réel accepté et trois lignes centrales distinctes entre les deux réels et l’intermédiaire. Les relevés ponctuels de `GetFrameStatistics` permettent de retrouver les deux identifiants de présentation sur deux rafraîchissements consécutifs pour 836 paires dans la cour, 885 avec le tir et 899 lors des déplacements. Parmi elles, respectivement 732, 863 et 899 sont sous 20 ms au début de l’appel réel. Les paires non retrouvées restent indéterminées. Les statistiques Windows ne permettent pas de vérifier la qualité des interpolations ou la lumière émise par l’écran.

**Mouvements.** Dans la cour, 18 des 32 paires classées rapides passent sous 20 ms, médiane 19,76 ms et p95 26,71 ms. Avec le tir, une coupure détectée entre 10 et 15 s force un réamorçage à 1×. Les trois tranches suivantes reviennent entièrement à 2×. Le contrôle strict signale cette série comme non concluante pour le 2× continu. Les deux autres séries de la nouvelle version satisfont le contrôle strict. Deux prises interrompues par un changement de focus et une prise interrompue par une assertion du banc sur le réamorçage sont exclues. Le banc reconnaît désormais cette entrée isolée comme réamorçage sans la compter parmi les paires. Les tests ne couvrent ni un match ni une rotation continue.

**Choix de mise en œuvre.** Les envois synchronisés et le regroupement du mouvement avec le rendu ont d’abord donné 29,32 ms de médiane. Le calage sur les horodatages Windows et la prise en compte du dernier envoi signalé par DXGI réduisent ensuite les attentes. Une comparaison en priorité D3D12 haute, normale puis haute dans la cour donne 15,74, 18,03 et 18,11 ms de médiane. Le bénéfice de la priorité haute ne se reproduit pas. La version retenue conserve les files normales. Les essais suivants doivent inclure des rotations soutenues et une mesure indépendante de l’affichage.

**Régressions.** Les 21 tests automatiques passent et les compilations Release avec et sans DLSS-G aboutissent. Avec Gate Run D3D12, les trois phases de 45 entrées chacune placent le focus sur la sortie, le jeu puis la sortie. À 50 %, chaque phase donne 90 envois en 2× fixe et 270 en 6× fixe, génération découplée active. Au milieu, le 2× donne 15,28 ms de médiane et 15,90 ms de p95. À pleine résolution et trois passes, le plafond adaptatif 6× avec budget de 20 ms produit le repli attendu à 1× sur les 135 entrées. Le lanceur privé de la build sans instrumentation détecte le moteur sur textures et le plafond 6× de SM86.

<a id="finals-motion"></a>
## THE FINALS · Délai en adaptatif et mouvements rapides

**29 décembre 2026, essais locaux sur la RTX 4090.** Sur cinq sauts, une passe à 50 % donne **8,14 puis 9,90 ms** de délai médian, contre **17,51 ms** pour la révision `06a1d04` dans cette session. Ces séquences en 1080p interne sont restées à 1×. Les mesures sous charge confirment l’interpolation sur les mouvements plus lents. La médiane des groupes effectivement interpolés dépasse encore 20 ms.

**Protocole.** THE FINALS, terrain d’entraînement individuel, clavier et souris dans le jeu. Pilote 621.01, SM86 dans le processus du banc, capture Windows de la fenêtre sans bordure en 4K, sortie 4K 60 Hz. [MFG adaptatif et génération découplée](DLSS-G.md) activés, plafond 6×, budget automatique sauf mention. Rendu spatial avec estimation par blocs. Le témoin utilise l’ancien moteur avec les mêmes chronomètres et le même seuil de mouvement rapide. Après chauffe, 5 s immobile puis 25 s avec cinq sauts ponctuels. Les mesures couvrent les 30 s. La charge varie entre essais. La [série précédente](#finals-adaptive) à 26,78 ms comprenait des intermédiaires et ne constitue pas un témoin à charge égale.

| Calcul interne | Réelles + générées | Envois DXGI/s | Médiane / p95 (ms) | Part < 20 ms | Rapides interpolés / détectés |
|---|---:|---:|---:|---:|---:|
| 1080p · avant | 1 626 + 0 | 54,20 | 17,51 / 25,78 | 71,5 % | 0 / 35 |
| 1080p · après | 1 766 + 0 | 58,86 | 8,14 / 21,22 | 92,6 % | 0 / 26 |
| 1080p · répétition | 1 719 + 0 | 57,30 | 9,90 / 23,68 | 86,1 % | 0 / 29 |
| 1440p · après | 1 210 + 24 | 41,13 | 25,07 / 32,11 | 13,1 % | 0 / 52 |
| 4K · avant | 580 + 521 | 36,70 | 70,71 / 77,00 | 0 % | 44 / 49 |
| 4K · après | 595 + 474 | 35,63 | 68,20 / 75,77 | 0 % | 0 / 53 |
| 1080p · après, deux passes | 877 + 76 | 31,77 | 33,21 / 47,45 | 0,1 % | 0 / 60 |

**Lecture des mesures.** Le délai part de l’acquisition de la texture et se termine au début de l’appel DXGI `Present` de l’image réelle. Il inclut l’attente des intermédiaires. Le banc compte les présentations acceptées. Ni le balayage, ni le temps de rendu du jeu, ni la latence clavier-écran ne sont mesurés. Les horodatages Windows devancent parfois l’acquisition d’environ 8 ms. Le banc conserve leur décalage signé séparément. Avec une sortie en cours à la limite du chronométrage, le nombre de présentations réelles peut différer d’une unité du nombre d’inférences achevées pendant l’intervalle.

**Groupes interpolés.** Médianes de 41,71 ms en 1440p, 70,04 ms en 4K et 47,20 ms en 1080p à deux passes. Les lignes de pixels échantillonnées sont distinctes dans les 574 groupes interpolés de ces trois séries. Aucune interpolation sur les 165 paires rapides correspondantes, définies par le même seuil de changement de 0,040 avant et après. Le second critère d’activité a été vérifié sur une mire de bandes inversées donnant un changement nul et une activité de 0,5. Il n’a pas identifié de paire rapide supplémentaire sur ces trois séries. Cette protection écarte des synthèses risquées. Elle ne quantifie pas le nombre de défauts perceptibles. Le recul de l’arme déforme également le décor dans un essai du jeu seul, sans DLSS5IT.

**Sauts et tir à la souris.** Avec le budget explicite de 20 ms à 50 %, 1 735 images réelles, aucun intermédiaire, 8,02 ms de médiane et 23,21 ms au p95. 1 547 images sur 1 735 sous 20 ms. Le budget ne borne pas la durée de l’inférence. Le témoin en budget automatique avec sauts et tir donne 16,93 ms et 1 672 images réelles. Deux passages automatiques de la nouvelle version avec tir ont chacun détecté une coupure et restent hors comparatif. Un avis sur le bureau avait aussi interrompu une tentative avant mesure. Le passage de diagnostic avec contrôle latéral a été écarté. Les séries du tableau vérifient le clic au centre et le focus dans le jeu.

**Contrôles.** Le banc signale `ONE_TO_ONE` sur les séries 1080p à une passe. Sans `--expect-1x`, son code de retour est non nul car aucune interpolation ne peut être confirmée. Les séries 1440p, 4K et deux passes du tableau donnent `GENERATED`. Les traces locales restent dans `runs/ngx-motion-1229/`. Sur Gate Run, avec le jeu actif, trois passes 4K en adaptatif donnent 90 envois pour 45 entrées. Le 6× fixe découplé à 50 % donne 270 envois pour 45 entrées dans chacune des trois phases de focus. Les 21 tests de régression passent, dont 11 sur GPU.

<a id="finals-adaptive"></a>
## THE FINALS · MFG adaptatif et génération découplée

**29 décembre 2026, essais locaux.** Avec les [deux réglages NVIDIA](DLSS-G.md), la priorité donnée aux images réelles tient le délai médian à **26,8 ms** en 1080p interne. Le meilleur débit mesuré à 2× fixe est de **52,1 envois/s**. Le 6× fixe reste coûteux en réactivité.

**Protocole.** RTX 4090, pilote 621.01, Windows 11, SM86 R3, moteur DLSS-G 310.9.16.0 embarqué. Terrain d’entraînement individuel, plein écran sans bordure, capture Windows de la fenêtre du jeu et sortie en 3 840 × 2 160 à 60 Hz. Une passe DLSS5, échelle fixe, génération NGX sur textures. Le banc instrumenté de Live vérifie le focus et échantillonne les pixels. Chaque mesure inclut 5 s immobile puis 25 s avec des actions ponctuelles. Les séries fixes du tableau utilisent cinq sauts, les séries adaptatives des sauts et un tir à la souris avec recul. La scène évolue entre les essais. Aucun test en match ou en course continue.

| Calcul interne et mode | Réelles + générées | Réelles/s | Envois DXGI/s | Médiane / p95 (ms) | Groupes avec chevauchement |
|---|---:|---:|---:|---:|---:|
| 1080p · 2× fixe, séquentiel | 638 + 638 | 21,27 | 42,53 | 44,44 / 57,46 | 0 / 638 |
| 1080p · 2× fixe, découplé | 781 + 781 | 26,03 | 52,06 | 47,76 / 58,79 | 777 / 781 |
| 1080p · 6× fixe, découplé | 288 + 1 440 | 9,60 | 57,60 | 111,61 / 124,01 | 288 / 288 |
| 1080p · adaptatif, découplé, plafond 6× | 1 123 + 99 | 37,43 | 40,73 | 26,78 / 42,02 | 643 / 1 123 |
| 4K · adaptatif, découplé, plafond 6× | 506 + 341 | 16,87 | 28,23 | 73,25 / 90,29 | 462 / 506 |

**Définitions.** Chaque image réelle compte une capture distincte, une inférence terminée et un envoi accepté dans ces cinq séries. Le jeu avait le focus à chaque présentation réelle vérifiée. Le délai va de l’acquisition de la texture au début du `Present` de l’image réelle, intermédiaires précédents inclus. Le temps d’attente avant acquisition, le rendu du jeu et le balayage physique sont exclus. Les envois correspondent aux appels DXGI acceptés. Le nombre d’images visibles et la latence clavier-écran restent à mesurer.

**Découplage.** À 2× fixe, +22,4 % d’envois et +3,3 ms de délai médian dans cette session. Le chevauchement mesure le temps commun à la préparation de la capture suivante et au traitement du groupe en sortie, attentes comprises. Sur les 777 groupes concernés, la médiane est de 8,98 ms. Cette mesure sur les threads ne démontre pas une exécution simultanée des noyaux GPU.

**Décisions adaptatives.** Avec le budget automatique, le 1080p donne 1 024 groupes à 1× et 99 à 2×. Un seul intermédiaire dans les 5 s immobiles, puis 98 pendant les 25 s suivantes. En 4K, 204 groupes à 1×, 263 à 2× et 39 à 3×. Neuf intermédiaires prévus ont été écartés. Le pilote annonce `dynamic=0`. DLSS5IT choisit le facteur de chaque groupe.

**Contrôle des images.** Pour chaque groupe interpolé, les échantillons de 512 pixels au centre des deux images réelles et de chaque intermédiaire diffèrent deux à deux. En adaptatif, même la paire la plus proche diffère d’au moins un niveau RVB moyen par composante dans 34 groupes sur 99 en 1080p et 99 sur 302 en 4K. Une différence peut aussi provenir du bruit. Ces chiffres ne mesurent ni la fidélité des contours ni la stabilité du HUD.

**Deux séries écartées.** À 2× découplé avec tir, une coupure et une reprise sur 776 entrées. En adaptatif séquentiel, quatre coupures et trois reprises sur 1 343 entrées, avec un changement d’orientation de la caméra. Le banc les déclare `INCONCLUSIVE`. Les sept processus confirment SM 89, route SM86, zéro échec de création et une fermeture propre. Traces locales sous `runs/ngx-adaptive-1229/`.

**Vérifications complémentaires sur Gate Run D3D12.** Sortie 4K 60 Hz, capture de fenêtre, trois phases de 45 entrées avec le focus successivement sur la sortie, le jeu et la sortie. À 6× fixe découplé et 50 %, l’acquisition tardive ramène le délai médian dans le jeu de 199 à 102 ms face au premier prototype parallèle, avec 270 envois. En 4K interne et trois passes, plafond 6×, le dernier contrôle donne dans le jeu 88 envois en adaptatif seul et 90 en ajoutant le découplage. À 20 ms de budget explicite, le moteur choisit 1× sur les 135 entrées des trois phases. Le délai médian de l’image réelle reste à 38,14 ms avec le focus dans le jeu. Le budget peut supprimer la génération sans accélérer le rendu déjà engagé.

<a id="finals-ngx"></a>
## THE FINALS · DLSS-G avec le clavier et la souris dans le jeu

**29 décembre 2026, branche locale.** Le [chemin NGX sur textures](DLSS-G.md) conserve la génération lorsque THE FINALS a le focus. Le [témoin Streamline](#finals-sm86) donnait 900 présentations pour 900 entrées dans cette situation. La fenêtre de sortie reste au-dessus du jeu et laisse passer les clics. DLSS5IT ne relaie aucune commande au jeu.

**Conditions.** RTX 4090, pilote 621.01, SM86 R3, moteur DLSS-G 310.9.16.0 fourni par l’extension. Plein écran sans bordure à 3 840 × 2 160 et 60 Hz. Capture Windows de la fenêtre du jeu, une passe neuronale à 1 920 × 1 080, sortie en 4K. Interpolation locale, Optical Flow matériel, stabilisation et comparaison désactivés. Le banc utilise le même moteur de rendu Live que le panneau. Le journal de chaque processus indique le moteur embarqué, SM 89, route SM86, zéro échec de création et une fermeture propre.

**Mouvement sur le terrain d’entraînement.** Après chauffe, cinq secondes immobile face à la cour puis 25 secondes avec des actions ponctuelles. Sauts au clavier, tirs à la souris avec recul et rechargement selon les séries. Pas de partie publique, de course continue ni de test de visée prolongée. Le banc vérifie l’identité de la fenêtre, le focus clavier, la couverture plein écran et la cible du clic au centre. Les deux valeurs de délai mesurent l’intervalle entre l’acquisition de la texture et le début du `Present` de l’image réelle, en incluant les intermédiaires précédents. Elles excluent le délai du jeu, l’attente avant l’acquisition et l’affichage physique.

| Série de 30 s | Entrées réelles | Intermédiaires | Envois DXGI/s | Inférences/s | Médiane / p95 (ms) | Coupures |
|---|---:|---:|---:|---:|---:|---:|
| 2×, sauts et tir | 641 | 641 | 42,73 | 21,37 | 44,74 / 55,94 | 0 |
| 6×, sauts et tir | 265 | 1 325 | 53,00 | 8,83 | 110,00 / 125,11 | 0 |
| 2×, contrôle des pixels, tir et rechargement | 627 | 623 | 41,60 | 20,90 | 45,49 / 59,11 | 2 |
| 2×, contrôle des pixels, sauts seuls | 633 | 633 | 42,20 | 21,10 | 45,03 / 58,02 | 0 |
| 6×, contrôle des pixels, sauts et tir | 266 | 1 330 | 53,20 | 8,87 | 110,40 / 124,45 | 0 |

**Interprétation.** Toutes les entrées DLSS-G ont été soumises avec le focus dans le jeu. Aucun rejet DXGI. Le troisième passage reste non concluant selon le critère strict de continuité. Deux coupures de scène réinitialisent l’historique, avec deux images de réamorçage. La génération reprend ensuite. Les 1 248 envois comptés dans les groupes DLSS-G excluent les deux images de coupure, présentées seules. Les autres passages atteignent le facteur demandé sur chaque paire mesurée. Les envois réussis ne permettent pas de compter les rafraîchissements effectivement visibles.

**Contrôle des intermédiaires.** Le [banc](../tests/fg_pixels.hpp) compare, avant présentation, une ligne centrale de 512 pixels RVB dans les deux images réelles et tous les intermédiaires. Les 266 groupes du dernier passage à 6× ont sept lignes différentes, les 633 groupes à 2× en ont trois. De faibles variations peuvent provenir du bruit. À 6×, la différence moyenne absolue entre les deux lignes les plus proches atteint au moins un niveau par composante dans 27 groupes, tous après la phase immobile. À 2× sur les sauts, ce seuil est atteint 78 fois. Les pixels restent en mémoire uniquement. Le contrôle distinct sur mire 960 × 540 vérifie la position d’un objet avançant de 24 pixels entre deux images. Les positions intermédiaires sont dans l’ordre et à moins de trois pixels de la trajectoire théorique sur 12 paires sur 12 par facteur, de 2× à 6× avec SM86 et à 2× sur le moteur standard.

**Changement de facteur et de focus.** Sur THE FINALS avec le jeu actif, 45 entrées par palier donnent respectivement 90, 135, 180, 225 et 270 envois de 2× à 6×. Sur Gate Run D3D12, en capture de fenêtre comme en capture de moniteur, les trois phases sortie → jeu → sortie donnent chacune 270 envois pour 45 entrées à 6×, sans redémarrage en cours de phase. Un essai pendant le lancement de Steam a perdu la couverture de la fenêtre et a été écarté puis rejoué seul.

**Limites observées.** À 6×, les bords du décor et de l’arme se déforment pendant les sauts. La cadence des images réelles est trop faible pour privilégier ce réglage sur l’écran 60 Hz. Pour la réactivité, commencer par [une passe à 50 % sans génération](LATENCE.md#finals-live-4090). Les résultats de la RTX 3080 Laptop concernent encore Streamline.

**Contrôles annexes.** Les 21 tests CTest passent, dont 11 tests GPU. La compilation sans DLSS-G et le contrôle de l’interface avec sélection NVIDIA puis retour au mode local passent également. La copie de production lancée avec `DLSS5IT_SM86_ADA=1` indique `dlssg.path=ngx-textures max=6` et `dlssg.sm86_backend=1` avant fermeture.

<a id="finals-sm86"></a>
## THE FINALS · Témoin Streamline et focus sur RTX 4090

**29 décembre 2026.** Sur le terrain d’entraînement, le MFG de DLSS5IT fonctionne aux cinq facteurs avec le focus clavier sur sa sortie. Quand le jeu reçoit le clavier, les 900 entrées soumises donnent 900 présentations au total. Le mod ne maintient donc pas la génération dans cette configuration de jeu.

Le [banc externe](DLSS-G.md#mesurer-un-jeu-déjà-ouvert) capture la fenêtre de THE FINALS via Windows Graphics Capture. Le jeu reste en plein écran sans bordure à 3 840 × 2 160, DLAA Transformer, sans génération interne ni VSync, limite de fréquence à zéro dans la configuration. Même 4090, écran 60 Hz, pilote 621.01, Streamline 2.14.16, modèle 310.8.0.0 et SM86 R3 que pour [Gate Run](#sm86-4090-focus). Une seule passe DLSS5, interpolation locale coupée. Le moteur SM86 et les DLL de DLSS5IT restent hors du jeu. La caméra reste au point de départ du terrain face à la cour. Deux sessions distinctes ont servi aux essais.

Après au moins 12 images de chauffe, chaque palier compte **45 entrées**. Les totaux de présentation par palier sont identiques en 4K et en 1080p internes. Le débit et le délai des deux dernières colonnes concernent uniquement les passages avec le focus sur la sortie, avec la 4K en premier. Le délai médian part de la texture acquise et s’arrête juste avant la présentation, préparation DLSS-G et attente Reflex comprises.

| Facteur | Présentations, jeu actif | Présentations, sortie active | Inférences/s, 4K · 1080p | Délai médian, 4K · 1080p (ms) |
|---|---:|---:|---:|---:|
| 2× | 45 | 90 | 24,98 · 28,98 | 39,44 · 32,96 |
| 3× | 45 | 135 | 19,98 · 19,97 | 49,97 · 49,74 |
| 4× | 45 | 180 | 14,97 · 14,99 | 66,27 · 66,24 |
| 5× | 45 | 225 | 12,01 · 12,01 | 82,37 · 80,86 |
| 6× | 45 | 270 | 10,00 · 10,00 | 99,31 · 99,62 |

- **Jeu actif.** Deux passages par définition, avec les soumissions maintenues dans le banc malgré la perte du focus de la sortie. Les débits obtenus sur les cinq paliers sont de 24,23 et 24,03 inférences/s en 4K, 59,43 et 59,65 en 1080p. Chacun des quatre journaux Streamline indique `DLSS-G disabled: window not focused`. Le compteur d’évaluations du moteur SM86 reste à zéro.
- **Sortie active.** Un passage par définition. Sur 450 soumissions, les 450 retours indiquent exactement le facteur demandé, pour 1 800 présentations signalées. Le journal SM86 compte 843 évaluations par passage, chauffe comprise. Les essais préliminaires qui ont expiré avant acquisition du focus sont exclus. Le raccourci de démarrage du banc a permis d’activer la sortie dans la seconde session.
- **Témoin avec la pause habituelle de Live.** À 6× et 1080p internes, avec le jeu actif, 45 entrées donnent 45 inférences et zéro soumission au générateur. La sortie ordinaire continue de fonctionner.
- **Vérifications.** Les sept processus mesurés confirment SM86 sur l’architecture 89, le moteur embarqué, 71 noyaux reconnus et un arrêt propre. Aucun redémarrage, aucune coupure ni mesure de présentation invalide pendant les 31 phases retenues.

À 6× avec la sortie active, le débit signalé atteint environ 60 présentations/s à partir de 10 inférences/s. Les compteurs ne prouvent ni le nombre d’images distinctes sur la dalle ni le délai souris-écran. La [comparaison Live sans SM86](LATENCE.md#finals-live-4090) mesure séparément les réglages utilisables en gardant le jeu actif. Les parties publiques, les mouvements rapides, la manette et la diffusion distante restent hors du périmètre.

<a id="sm86-4090-focus"></a>
## RTX 4090 · SM86 et focus du jeu en plein écran

**28 décembre 2026.** Sur cette machine, la génération NVIDIA de 2× à 6× fonctionne quand la sortie reçoit le clavier. Quand le jeu reprend le focus, Streamline revient à une présentation par entrée, même si la sortie reste au-dessus du jeu et continue de soumettre les images. Les cinq facteurs reviennent au niveau demandé dès que la sortie récupère le focus.

**Configuration.** Windows 11, RTX 4090, pilote 621.01, HAGS actif, écran 3 840 × 2 160 à 60 Hz. Streamline 2.14.16 et SM86 0.4.3-bugfix2 du kit R3, moteur DLSS fourni avec le mod, qualité, preset A, cinq images supplémentaires autorisées. Le journal de chaque essai Live confirme `actual_sm=89`, `router=sm86`, `image=ptx_sm86`, 71 noyaux reconnus et le moteur embarqué 310.9.16.0. Aucun échec de création et arrêt propre. Le SDK annonce `dynamic=1`. Les essais portent sur les facteurs fixes. Le [témoin sans SM86](DLSS-G.md#témoin-streamline--matériel-et-mesures-sans-mod) plafonne à 2×.

**[Banc plein écran](../tests/native_fg_focus.cpp).** Gate Run D3D12 tourne en pilotage automatique dans son propre processus, en plein écran sans bordure. Live traite le flux en 4K avec une passe du modèle DLSS5 310.8.0.0 et sans interpolation locale. Deux séries indépendantes utilisent Windows Graphics Capture. La première capture le moniteur en excluant la sortie. La seconde capture directement la fenêtre du jeu en laissant la sortie visible à la diffusion. Le banc vérifie la fenêtre de premier plan, la fenêtre active et le focus clavier de Windows. Il vérifie aussi la couverture de l’écran, le statut toujours au-dessus de la sortie et le passage du clic au centre par `WindowFromPoint`.

Chaque cellule compte les présentations signalées par `slDLSSGGetState` pour **45 entrées distinctes** après au moins 12 images de chauffe. Les deux captures donnent les mêmes totaux, indiqués ici **pour chaque capture**.

| Facteur demandé | Focus sur DLSS5IT | Focus sur Gate Run | Retour à DLSS5IT |
|---|---:|---:|---:|
| 2× | 90 | 45 | 90 |
| 3× | 135 | 45 | 135 |
| 4× | 180 | 45 | 180 |
| 5× | 225 | 45 | 225 |
| 6× | 270 | 45 | 270 |

- **Soumissions maintenues.** Sur les dix phases avec le jeu actif, 450 calculs neuronaux, 450 soumissions à DLSS-G et 450 présentations signalées. Aucune présentation supplémentaire. Le journal de Streamline indique `dlfgPresent.cpp:2549[shouldInterpolate] DLSS-G disabled: window not focused` aux cinq paliers de chaque série. Aucune mesure invalide.
- **Transitions.** Aucun redémarrage pendant les 30 fenêtres de mesure. Le générateur a été réactivé une fois entre deux fenêtres de mesure à 6× sur le moniteur. Une répétition à 6× sans réactivation sur tout le cycle confirme 270 → 45 → 270. L’essai préliminaire où Windows a refusé la restitution du focus a été exclu. Gate Run autorise désormais son lanceur de test à reprendre le focus à la fin de la phase de jeu.
- **Témoin avec la logique habituelle de Live.** À 6× sur le moniteur, 270 présentations signalées avant et après le passage au jeu. Pendant le jeu, Live suspend les soumissions à DLSS-G mais réalise bien 45 inférences sur 45 entrées. Le compteur DLSS-G reste alors à zéro et ne mesure pas la sortie ordinaire.
- **Mire D3D12 indépendante en 960 × 540.** Après 20 images de chauffe, 90 entrées par facteur donnent respectivement 180, 270, 360, 450 et 540 présentations avec le focus, contre 90 à chaque palier sans focus. Aucune erreur. Le journal SM86 compte 1 648 évaluations avec le focus et aucune sans focus, chauffe comprise.

À 6× avec le focus sur la sortie, les 45 entrées prennent environ 4,50 s, soit 10 inférences/s et 60 présentations signalées/s. Avec le focus sur le jeu, les mêmes 45 entrées prennent environ 0,76 s. Le multiplicateur ne mesure ni les images distinctes vues sur la dalle ni la latence des commandes. Ces essais couvrent un jeu de test sans bordure et le chemin de capture utilisé pour la diffusion. Le plein écran exclusif, les jeux commerciaux et une session réelle de diffusion restent à vérifier.

<a id="r3-3080"></a>
## RTX 3080 Laptop · R3 avec DLSS5 et SM86 en Live

**Résultat du second passage.** Sur Orbit en 960 × 540, le [banc Live](../tests/native_fg_live.cpp) confirme les cinq facteurs fixes de 2× à 6× en partage GPU et en capture Windows. La source vise 30 images/s. Le traitement effectue une passe DLSS5 par entrée. L’interpolation locale reste à zéro. Chaque ligne représente 60 entrées par chemin après la chauffe.

| Facteur | Partage GPU, inférences/s | Partage GPU, présentations/s | Capture Windows, inférences/s | Capture Windows, présentations/s | Présentations par chemin |
|---|---:|---:|---:|---:|---:|
| 2× | 29,93 | 59,85 | 29,97 | 59,95 | 120 |
| 3× | 30,01 | 90,02 | 29,94 | 89,82 | 180 |
| 4× | 30,01 | 120,04 | 30,07 | 120,30 | 240 |
| 5× | 23,99 | 119,94 | 23,98 | 119,91 | 300 |
| 6× | 20,00 | 120,00 | 19,97 | 119,80 | 360 |

Les dix mesures cumulent 600 inférences et 2 400 présentations signalées par Streamline. Chacune des 600 entrées a atteint son facteur exact, sans erreur de présentation comptabilisée. Les témoins sans génération, exclus du cumul, ont traité 30 images chacun à 29,93 et 30,13 inférences/s. La mire isolée du même passage a aussi confirmé les cinq facteurs sur 90 entrées chacun.

**Moteur identifié.** La dernière session de `native-fg-live.exe` dans le journal SM86 0.4.3-bugfix2 correspond aux deux séries du rapport. Les événements `runtime_redirect` et `install` confirment l’emploi du moteur DLSS-G fourni avec SM86, profil 310.9.16.0, sur la RTX 3080 Laptop. Le journal indique le préréglage A, le niveau `exact` et 71 noyaux correspondants sur 71. Les dix créations ont réussi et `fg_gate_exit` indique une fermeture propre. La première création prend 5,08 s selon `create_span_ms`, puis les neuf suivantes environ 64 à 181 ms. Ces durées de démarrage et de changement de mode sont distinctes de la latence par image.

**Réglage conseillé pour cette scène.** À 4×, les deux captures traitent environ 30 images source/s pour 120 présentations/s. À 5× et 6×, la cadence d’entrée baisse à 24 puis 20 images/s sans hausse du débit de présentation. Le test ne mesure ni les images effectivement visibles ni la latence. Pour isoler la cause du plateau, relever la fréquence de l’écran et les délais de présentation, puis varier la cadence d’Orbit et la résolution. Le MFG dynamique est annoncé disponible et reste à tester.

### Premier passage sur mire seule

Le rapport combiné contient la même mesure que `diagnostic-mire-6x.txt`. Il s’agit d’un seul passage sur la mire D3D12 de 960 × 540. Le pilote 621.24 et la planification matérielle active sont identiques à R2. Le chargeur, le module SM86 et le plugin DLSS-G ont été détectés. Avec `extra_limit=5`, Streamline annonce cinq images supplémentaires et `dynamic=1`. Le [banc](../tests/native_fg_tests.cpp) demande uniquement des facteurs fixes.

Après 20 images de chauffe par palier, les 90 entrées de chaque série ont toutes atteint le facteur demandé, sans erreur signalée. Les deux débits correspondent aux compteurs divisés par la durée de la même série.

| Facteur fixe | Durée (s) | Entrées/s | Présentations signalées | Présentations/s |
|---|---:|---:|---:|---:|
| 2× | 3,09385 | 29,09 | 180 | 58,18 |
| 3× | 3,09209 | 29,11 | 270 | 87,32 |
| 4× | 3,08693 | 29,16 | 360 | 116,62 |
| 5× | 3,71499 | 24,23 | 450 | 121,13 |
| 6× | 4,45696 | 20,19 | 540 | 121,16 |

Le passage de 5× à 6× n’ajoute que 0,03 présentation/s. À 4×, la mire conserve près de 30 entrées/s et atteint déjà 116,62 présentations/s. À 6×, la cadence d’entrée baisse de 30,7 % par rapport à 4×. La boucle vise 30 entrées/s et inclut l’attente de cadence. Ces mesures n’identifient pas la cause du plateau et ne mesurent ni la latence ni le balayage de l’écran.

Lors de ce premier passage, le rapport indiquait `SKIPPED reason=missing_model` avant les deux captures. L’essai complet ci-dessus a ensuite validé Live avec le modèle présent.

## Kit R3 · Contrôle de la mise à jour sur RTX 4090

Le [banc combiné](DLSS-G.md) a été exécuté après extraction de la mise à jour dans une copie isolée du kit témoin sans extension SM86. La configuration autorisait cinq images supplémentaires. Le SDK en annonçait une seule. Le rapport a marqué les paliers de 3× à 6× `SKIPPED reason=runtime_limit` dans les trois séries. La boîte finale est restée ouverte jusqu’à sa fermeture.

| Série à 2×, 960 × 540 | Entrées DLSS-G | Inférences DLSS5 | Présentations signalées | Mesures exactes | Erreurs |
|---|---:|---:|---:|---:|---:|
| Mire seule | 90 | 0 | 180 | 90 | 0 |
| Orbit avec partage GPU | 60 | 60 | 120 | 60 | 0 |
| Orbit avec capture Windows | 60 | 60 | 120 | 60 | 0 |

Les deux témoins Live sans génération ont traité 30 images chacun. Aucune interpolation locale n’est intervenue. Sans modèle privé, la mire a confirmé 2× et Live a indiqué `missing_model` avec un bilan incomplet. Les 21 tests CTest passent, dont la protection contre un ancien rapport 6× et les [contrôles de compteurs](../tests/bench_tests.cpp) simulant des facteurs 2× à 6×.

<a id="rtx-3080-laptop"></a>
## RTX 3080 Laptop · Comparaison des rapports R2

Les deux rapports fournis par le testeur identifient la même RTX 3080 Laptop de 8 Go, Windows 10.0.26300, le pilote 621.24 et la planification GPU accélérée active. Le [diagnostic autonome](DLSS-G.md) utilise Streamline 2.14.16 et une mire D3D12 de 960 × 540 au premier plan. Les 20 premières images de chauffe sont exclues.

| Configuration | Chargeur SM86 | Module SM86 | Plugin Streamline DLSS-G | Résultat |
|---|---|---|---|---|
| Témoin sans extension | Absent | Absent | Absent au relevé | `UNAVAILABLE` avant la mire, erreur 6 |
| SM86, une image supplémentaire demandée | Présent | Présent | Présent | `EXTRA_PRESENTS`, 180 présentations pour 90 entrées |

Les 90 entrées mesurées ont chacune donné deux présentations selon Streamline, sans erreur. La durée de 3,09465 s correspond à 29,08 entrées/s et 58,16 présentations signalées/s. La mire vise 30 entrées/s. Cette mesure ne détermine ni le débit maximal ni la latence ni le nombre d’images visibles sur la dalle.

Le rapport SM86 de R2 indique `extra_limit=1`, `max=2` et `dynamic=0`. La limite configurée entre dans le [calcul du maximum](../src/fg_compat.hpp). Le [passage R3](#r3-3080) a ensuite testé les facteurs fixes jusqu’à 6×.

## Kit portable RTX 30 · Contrôle sur RTX 4090

Le [kit de diagnostic](DLSS-G.md) décompressé dans un dossier isolé a identifié la RTX 4090 et son pilote puis signalé 180 présentations pour 90 entrées, sans erreur, sans jeu et sans modèle privé. Trois essais négatifs ont donné `UNAVAILABLE` tout en conservant l’identité du GPU dans le rapport. Les essais couvraient le SDK absent, la sélection de XeSS et une limite de six intermédiaires au lieu du maximum de cinq. Le contrôle 1080p avec Orbit et le modèle réel sur la 4090 reste à 120 présentations pour 60 entrées.

Les [tests de sélection](../tests/bench_tests.cpp) couvrent les noms 3080 et 3080 Ti Laptop, le rejet de l’iGPU Intel, les multiplicateurs et les faux positifs de présentation. Le contrôle sur la 4090 utilise le kit témoin sans mod.

## Prototype local NVIDIA DLSS-G

[Commandes et mesures](DLSS-G.md) sur RTX 4090, Windows 11 et pilote 621.01. Le [test isolé](../tests/native_fg_tests.cpp) compare la sortie au premier plan et en arrière-plan. Le [test Live](../tests/native_fg_live.cpp) utilise Orbit à 30 i/s et le modèle réel. La capture Windows et le partage GPU donnent chacun 120 présentations signalées pour 60 images traitées en 960 × 540 puis 1 920 × 1 080. Le test vérifie la continuité des calculs neuronaux après la perte du focus. La mesure ne suit pas le balayage de la dalle.

Le contrôle `--design-test` sélectionne successivement le 6× local, le 2× NVIDIA et de nouveau le 6× local sur le panneau compact. Les deux configurations de compilation, avec et sans `LENS_DLSSG`, passent les 20 tests CTest dont 11 sur GPU. Les essais de présentation avec focus restent séparés de CTest.

<a id="version-1-4-1"></a>

## 1.4.1 · Chargement des modèles communautaires

Le [contrôle de fichier](../tests/bench_tests.cpp) distingue deux empreintes et accepte les deux en-têtes x64. Il refuse un fichier absent ou tronqué, une architecture incorrecte et un exécutable sans indicateur DLL. Le fichier ouvert reste protégé contre l’écriture pendant la session. Ces contrôles s’exécutent sans charger de modèle.

La suite automatisée passe 20 tests sur 20, dont 11 sur GPU. Les [sept cas de démarrage](../tests/startup_dlls.ps1) passent sur le ZIP extrait, y compris avec une DLL leurre dans un dossier parent. Les essais interactifs `--missing-test` et `--variant-test` vérifient que l’image originale et le panneau restent accessibles après un échec. La [DLL de test](../tests/incomplete_model.cpp) omet volontairement `NVSDK_NGX_D3D12_CreateFeature`. L’adaptateur signale cette fonction avant d’appeler `Init_Ext`.

**Adaptateur de l’archive 1.4.1.** Deux DLL communautaires d’empreintes différentes ont chacune réussi six évaluations de la même mire de 512 × 512 pixels sur RTX 4090. Dans les deux cas, 255 840 pixels sur 262 144 changent après traitement et l’écart entre répétitions est nul. L’archive contient 15 fichiers, dont l’adaptateur et les instructions de configuration. Le modèle et la DLL de test en sont absents.

La compilation de développement a également produit des images avec les deux modèles en 720p, 1080p et 1440p. Le changement de DLL s’est fait entre processus. Ces essais hors écran ne garantissent pas la compatibilité d’une autre version. Les refus sur empreinte mentionnés dans les rapports historiques ci-dessous décrivent les anciennes versions.

<a id="version-1-4"></a>

## 1.4 · État des contrôles locaux

**Distribution Windows x64.** La compilation de publication utilise la configuration Release sans les outils de test. L’application, la source de démonstration, l’adaptateur et le module ReShade indiquent la version 1.4 sans marqueur de préversion. Les 15 fichiers extraits du ZIP ont chacun la même empreinte SHA-256 que leur original. Le modèle privé est absent.

La compilation de test correspondante a réussi 20 tests sur 20, dont 11 sur GPU, ainsi que les scénarios d’interface et de profils. Sur l’archive extraite, les [sept scénarios de démarrage](../tests/startup_dlls.ps1) couvrent les deux fichiers absents ensemble ou séparément, la nouvelle tentative, un adaptateur endommagé, le démarrage normal et un adaptateur de la 1.3.

<a id="correctifs-14"></a>

### Correctifs de la revue · `bade0d8`

Le 28 décembre 2026, compilation Release x64 de la 1.4 avec et sans instrumentation. **20 tests CTest réussis, dont 11 GPU.** Les cinq tests ciblés ont aussi réussi trois exécutions consécutives. Les [relevés expurgés](reviews/67e8c6f/evidence/fixes-bade0d8.txt) incluent les contrôles du panneau FR/EN, des profils, des sept scénarios de DLL et des deux fichiers CSV. Les quatre pertes de périphérique simulées pendant une chaîne de 100 passes aboutissent à une fermeture ou à la reprise attendue. Aucune panne physique provoquée.

| Point de la [revue](reviews/67e8c6f/README.md) | Correction et preuve |
|---|---|
| B1 · Mouvement diagonal | Le [shader](../src/synthesis.hlsl) partage une recherche diagonale par tuile. Le [test de synthèse](../tests/synthesis_tests.cpp) vérifie 52 trajectoires, 780 intermédiaires pour le HUD et 412 positions entières hors HUD. Zéro écart aux positions entières, y compris les carrés de 8 × 8 qui disparaissaient sur les deux grilles. Sur barres mobiles, médiane du calcul GPU et des barrières sur 120 images, 0,0266 → 0,0307 ms à 1080p et 0,0932 → 0,1085 ms à 4K. |
| A1 · Première interpolation | Précompilation HLSL à la construction et préparation du pipeline avant acquisition. Le [travailleur](../tests/live_worker_tests.cpp) vérifie que la première paire disponible produit déjà un intermédiaire. Mesure détaillée ci-dessous. |
| B2 et B4 · Témoin et raccourci | Les [tests du témoin](../tests/preferences_tests.cpp) distinguent source brute, correction, refus de présentation, gel et métriques. Les [profils](../tests/app_profiles_tests.cpp) préservent la touche globale en cas de conflit, après enregistrement et relance, lors d’un changement de cible ou d’un choix explicite. Le conflit de réservation est simulé. |
| B3 · Âge des corrections | Le [banc de cadence](../tests/rate_smoke.hpp) publie le nombre corrigé sur le nombre de captures et le p50 au rang inférieur pour une série paire. Les [tests](../tests/diagnostics_tests.cpp) couvrent série mixte, résultat exact d’âge zéro et absence de correction. |
| R1 et R2 · Cible silencieuse et refus | Aucune première image, correction ou miniature de l’ancienne génération en attente. Un refus simulé sur une image fixe récupère le pixel 91 sans nouvelle passe. Un refus persistant limite les renvois à trois, espacés de 50, 100 puis 200 ms. L’export PNG est bloqué pendant le refus et disponible après reprise. Aucun refus non fatal établi avec DXGI réel. |
| R3 et B5 · Paires interrompues | Sur une modification de budget après le deuxième intermédiaire, le récepteur et les relevés concordent sur 8 envois, 1 annulation et 12 passes. Gel après le premier intermédiaire, 7 envois, 2 annulations et 12 passes. Le [fichier complémentaire](PIPELINE.md) conserve les événements après changement de série et exclut ceux de la cible précédente. |

**Premier créneau planifié sans capture concurrente.** Test hors écran 128 × 96 avec modèle et présentateur de substitution, horodatage 30 Hz, plafond 2×, budget de 20 ms, cinq lancements indépendants par variante. On retient la première paire planifiée à partir de la quatrième capture, parfois la cinquième. Médiane entre fin d’acquisition et début du dernier appel de présentation simulé.

| Synthèse | Délai médian | Intermédiaires acceptés |
|---|---:|---:|
| Fichier de synthèse de `67e8c6f` avec création au premier usage | 98,36 ms | 0/5 |
| Nouveau shader compilé lors de la première interpolation | 76,08 ms | 0/5 |
| Nouveau shader précompilé et pipeline prêt | 18,47 ms | 5/5 |

La création du pipeline a pris jusqu’à 33,48 ms avant acquisition lors d’une mesure isolée. Du démarrage du travailleur au premier pixel relu, les médianes de 698,46 et 693,41 ms pour l’ancienne et la nouvelle synthèse sont proches au regard de la dispersion. Aucun gain global au lancement n’est établi.

**Orbit 1080p avec le modèle réel et sortie DXGI cachée.** Deux passages du banc de cadence ont réussi. Sur le dernier, en partage GPU à cinq passes, 96 captures corrigées sur 100 pour 48 chaînes terminées. L’âge p50 des corrections est de 34,67 ms. À une passe, environ 30 entrées/s et 20 ms de budget, 58 intermédiaires sur 60 captures, 58,93 envois/s, médiane et p95 de 18,97 et 19,77 ms de la fin de l’acquisition au début du dernier `Present`. Les trois essais courts en capture Windows, recadrage et client complet ont chacun 16 corrections sur 16 captures. La profondeur reste sans différence de sortie sur les scènes contrôlées. Ni le délai de l’écran ni une partie en jeu ne sont mesurés ici.

### Témoins antérieurs aux correctifs

**[Revue contradictoire du 28 décembre 2026](reviews/67e8c6f/README.md) sur `v1.3..67e8c6f`.** La compilation isolée a réussi les [20 tests CTest dont 11 GPU](reviews/67e8c6f/evidence/ctest.txt), les [essais du panneau, des profils et des DLL](reviews/67e8c6f/evidence/controls.txt), la [profondeur](reviews/67e8c6f/evidence/depth.txt) et la [cadence sur Orbit](reviews/67e8c6f/evidence/cadence.txt). Les sondes complémentaires ont isolé six points à corriger. Les [essais sur copies](reviews/67e8c6f/essais.md) n’ont pas modifié le produit.

En partage GPU à cinq passes, la série de revue a obtenu 97 captures corrigées sur 100. Le p50 d’âge de cette série inclut les trois brutes avec un âge de zéro (B3). Ne pas l’utiliser comme médiane des corrections. Les séries antérieures entièrement corrigées restent interprétables. Le pic à froid A1 concerne le travailleur hors écran avec modèle de substitution. Les contrôles de référence ci-dessous précèdent la contre-revue. Les essais sur THE FINALS ont été réalisés avant l’intégration du rendu découplé.

Deux compilations x64 Release sous MSVC avec NGX, Studio, Optical Flow, Vulkan et l’extension ReShade. La compilation de test active `BUILD_TESTING`. La compilation à essayer dans `build/1.4-Local/Release` le désactive. Les binaires et le modèle restent hors Git.

La version 1.4 a été vérifiée sur l’application, l’adaptateur, la source autonome, l’extension et le banc en ligne de commande. Les tests de démarrage et du panneau utilisent les binaires renumérotés. Le premier comparatif court sur Orbit précède la correction de version. Les séries marquées et les mesures de profondeur à échelle variable ont été effectuées sur la branche 1.4.

| Contrôle | Résultat observé | Périmètre |
|---|---|---|
| CTest | 20/20 dont 11 sur GPU | Sans le modèle privé. Inclut les préférences, l’export, les clôtures GPU, le changement de cible pendant l’attente, trois passes avec profondeur et le retour synchrone sur image figée. |
| [Démarrage](../tests/startup_dlls.ps1) | 7/7 | Deux fichiers absents, adaptateur seul absent, modèle seul absent, nouvelle tentative, fichier invalide, fichiers présents, adaptateur 1.3 avec exécutable 1.4. Fichiers factices dans des dossiers isolés. |
| [Profils](PROFILS.md) | Scénario panneau réussi | Trois emplacements, association explicite, relecture après changement de titre, réglages globaux préservés, suppression sans démarrer la capture. L’alternance entre deux applications utilise des identités simulées dans CTest. |
| [Panneau compact](../tests/design_test.hpp) | Clics et export réussis | Langues, raccourci, cadence, options expérimentales, ouverture du graphique, export et fermeture. Les 80 lignes de la vérification d’interface sont synthétiques. |
| [Découplage](../tests/live_worker_tests.cpp) | Quatre répétitions consécutives de `gpu-live-worker` réussies | Modèle de test bloqué, quatre captures présentées en mémoire avant libération, correction déplacée à 50 ms, expiration après 150 ms, horodatages répétés, ancienne source en erreur, erreur active, image fixe, interruption de 100 passes, gel puis reprise sans recréer le moteur. |
| [Génération](../tests/synthesis_tests.cpp) | 50 positions sur champs discontinus et 15 fractions de 2× à 6× | Barres, diagonales, fond révélé, détails fixes, protection du HUD au pixel près, vecteurs invalides et grille réduite. Les tests de cadence couvrent le budget Auto et fixe. Le moteur de test vérifie l’abandon des intermédiaires lorsqu’une capture attend. |
| [Banc de cadence](CADENCE.md#validation-14) | Vérifié en 1080p avec le modèle local | Capture Windows, partage GPU, retour en synchrone et sorties DXGI de test pour les trois cadrages. Envoi à DXGI sans comptage des images réellement visibles à l’écran. |
| [Orbit avec et sans découplage](PIPELINE.md#orbit-decouple) | Quatre séries de 540 marqueurs à 1080p et 60 Hz | Une passe, sans génération. Les deux séries découplées ont chacune 540 corrections sur 540 captures. Entre les appels à `Present`, 151/540 sous 20 ms en capture Windows découplée et 540/540 en GPU direct découplé. |
| [Comparaison 1080p](PIPELINE.md#essai) | 24 séries de 100 images | Modèle privé, fenêtre Orbit animée, une passe, deux entrées et deux voies. Les distributions courtes ne justifient pas un changement du réglage par défaut. |
| [Profondeur](PROFONDEUR.md) | Aucun écart FP16 sur les trois séquences en variant uniquement la profondeur | Modèle privé à 512 × 512. Image fixe et panoramique, occultations entre deux plans, parallaxe entre trois plans, trois styles et deux réglages du masque. La suppression de l’historique sert de témoin positif. |

**Précautions de reproduction.** Sur une image réécrite à horodatage égal, le test attend la publication effective de la correction. Le calcul suivant peut déjà avoir démarré à cet instant. Pour les mesures à froid, séparer le temps de chargement du modèle des débits après chauffe. Une série qui ne présente que la source brute ne permet pas de conclure sur le rendu découplé.

**Essais antérieurs au découplage.** Le [banc Orbit](PIPELINE.md#orbit) associe chaque image aux deux appels à `Present` par un marqueur. Les trois configurations longues totalisent 32 409 images sans code manqué dans les blocs. Les trois séquences du [banc de profondeur](PROFONDEUR.md) et les deux évaluations de contrôle vérifient 320 liaisons de texture avec la DLL locale. Après regroupement de la profondeur et de la première passe, les contrôles à 1080p portent sur six séries de 540 images, dont deux en capture Windows avec la 1.4.

Six séries supplémentaires de 540 images séparent le temps de lecture et le traitement après acquisition à deux intervalles DXGI, puis avec la source limitée à 30 images/s. Le [lecteur des traces Orbit](../tools/orbit-report.ps1) a rejeté sept cas de corruption simulés localement. Les cas couverts sont un changement d’intervalle DXGI en cours de bloc, une durée non finie, une durée négative, un marqueur répété, un bloc hors séquence, une fréquence invalide et une série tronquée.

Depuis la racine du dépôt sous PowerShell 7, les commandes suivantes supposent les deux compilations locales et l’archive publique 1.3 déjà extraite pour le cas de mélange d’adaptateurs. Omettre `-IncompatibleBin` pour les six scénarios ordinaires.

```powershell
ctest --test-dir build/1.4-Tests -C Release --output-on-failure
ctest --test-dir build/1.4-Tests -C Release -R '^gpu-live-worker$' --repeat until-fail:4 --output-on-failure
.\tests\startup_dlls.ps1 -Bin build/1.4-Local/Release -IncompatibleBin build/dist-1.3/windows-x64
```

Le [banc de Direct](PIPELINE.md) et le [protocole de profondeur](PROFONDEUR.md) restent séparés de CTest. La comparaison au lecteur 1.3 sur Orbit et un premier [essai sur THE FINALS](LATENCE.md#jeux-reels) sont disponibles. Il reste à qualifier les trois modes dans la durée et à mesurer les scènes rapides en jeu. Aucun résultat de cette section ne mesure le délai physique de l’écran ou du bureau distant.

### Jeu réel en capture Windows

Le terrain d’entraînement de *THE FINALS* a servi de source au suivi de fenêtre avec sortie visible en 3 840 × 2 160. Le [scénario de test](../tests/real_game.hpp) n’existe que dans la compilation de test. Il laisse les préférences et profils de l’utilisateur de côté. Les essais ont utilisé la DLL privée locale. Les exports contiennent des durées et des compteurs, sans image, titre du jeu, chemin d’exécutable ni identifiant de processus.

Les deux premières séries courtes ont couvert l’effet coupé, les quatre préréglages d’échelle, la profondeur estimée et la demi-cadence. Le [rapport](LATENCE.md#jeux-reels) précise les résolutions et les limites de l’essai. Les journaux locaux `runs/wgc-game-20261228-075703/` et `runs/wgc-game-20261228-075919/` identifient les neuf CSV. Les relevés externes de charge GPU de ces deux séries sont des échantillons espacés d’environ une seconde, regroupés par phase et hors des cinq premiers échantillons. Ils couvrent l’ensemble de la carte, jeu inclus.

La série `runs/wgc-game-20261228-080108-450/` ajoute six blocs de 60 s en alternant le suivi sans effet et une passe à 50 %. Sur ces 19 040 observations, la fenêtre suivie est restée en 4K, sans aperçu, boucle, gel ni génération. Une relecture indépendante des 15 CSV a vérifié la chronologie, les résolutions, les présentations, les pertes, les débits, les médianes et les p95 des journaux. Le [lecteur PowerShell](../tools/report-real-game.ps1) a également rejeté 16 altérations de ces mesures lors de contrôles sur des copies de test.

## Version 1.3 · Cadence et stabilité

<a id="stabilite"></a>
### Correctifs de la revue du 27 décembre

Le [rapport initial](reviews/2d2b5da/README.md) et ses sondes décrivent la révision `2d2b5da`. Les contrôles ci-dessous vérifient les comportements corrigés. **16 tests CTest réussis, dont 9 GPU** sur Windows x64, MSVC 19.44, RTX 4090, en Release. Les cinq tests ciblés ont aussi réussi trois fois de suite.

| Cas | Observation après correction | Contrôle |
|---|---|---|
| A1 · Perte du périphérique | À 64 × 64, aucune création du moteur neuronal. La source continue de changer. Deux retours à une taille autorisée relancent chacun la chaîne depuis la source. Une boucle en pause garde son état. | [Dimensions sur CPU](../tests/preferences_tests.cpp), [moteur de Direct isolé](../tests/live_worker_tests.cpp) et [barrières de l’adaptateur](../src/nr.cpp) |
| R1 · Horodatage répété | La sortie passe de 64 à 192 après deux copies, avec deux évaluations et un seul instant compté. Une translation seule conserve le premier résultat. | [Moteur de Direct](../tests/live_worker_tests.cpp) |
| R2 · Demi-cadence | Sur la mire 128 × 96, le rouge affiché reste à 242 sur les 12 288 pixels avec un gain de 0,5 quand le bleu passe de 96 à 97 puis revient à 96. Le test automatisé couvre aussi les valeurs négatives et la baisse de confiance. | [Synthèse D3D12](../tests/synthesis_tests.cpp) |
| R3 · Échelle auto | À 480/501 et 499/550 ms de GPU/intervalle, l’échelle descend à 50 % et signale sa limite. À 15/2 000, elle reste à 100 %. Elle remonte après diminution de la charge. | [Contrôleur](../tests/performance_tests.cpp) |
| R4 · Génération | À 32 entrées/s et 60 Hz, Auto et 6× planifient 1 875 présentations en 1 000 intervalles après stabilisation, contre 2 000 auparavant. Les tests incluent les changements de fréquence, les interruptions et la saturation. | [Planification](../tests/performance_tests.cpp) |
| R5 · Reprise | Après un conflit de chemin de cache, une seule demande suffit à relancer le moteur pour 11, 12 et 13 envois. Une nouvelle commande fonctionne. Avec 12 envois en attente, la fermeture aboutit aussi lorsqu’un autre fil demande simultanément une reprise. | [Reprise](../tests/recovery_tests.cpp) |
| B1 · Boucle | À l’itération 3, activer et désactiver la comparaison conserve les 9 évaluations et la totalité des pixels après l’aller-retour. Une référence absente déclenche bien trois nouveaux calculs. | [Quatre configurations de cadence](../tests/live_worker_tests.cpp) |
| B2 · Export | Après un chemin PNG inexistant, les indicateurs restent autorisés jusqu’à la septième capture. L’alerte temporaire expire et un nouvel export crée le PNG. Une vraie erreur de capture masque les indicateurs. | [Écriture WIC](../tests/live_worker_tests.cpp) et [décision d’affichage](../tests/preferences_tests.cpp) |
| B3 · Retour | Avec une liste de sources vide et des fenêtres Win32 masquées, trois allers-retours restaurent le rectangle 640 × 640 à ses coordonnées initiales. Le bouton reste autorisé et le panneau conserve son état. | [Géométrie Win32](../tests/overlay_tests.cpp) et [commandes](../src/live_controls.hpp) |

Le test de Direct utilise le moteur de production, des textures D3D12 et une présentation en mémoire. La capture et le modèle y sont simulés. Le test de géométrie n’enregistre aucun raccourci et n’énumère aucune fenêtre du bureau. Les essais sur un jeu, le clic réel en diffusion et le débit effectivement affiché restent à vérifier.

**Incident A1.** La [perte D3D12 observée](reviews/2d2b5da/incident.md) n’a pas été provoquée de nouveau. La taille exacte reste exclue de la création et de l’évaluation du modèle. La trace enregistre la taille, la capacité, les transferts et la première évaluation après redimensionnement. Cette protection ne détermine pas la cause du blocage.

**Essais séparés avec le modèle privé.** Avec une capacité de 1 920 × 1 080, les sorties à 1 680 × 945, 1 440 × 810, 1 200 × 675 et 960 × 540 correspondent bit à bit aux allocations exactes. Sur la mire 512 × 512, les séries T1 à T4, les gains 0/1/2, les chaînes de 20, 50 et 100 passes et la reprise après perte simulée ont réussi.

Pour rejouer les contrôles sans modèle, utiliser une [compilation de test](../README.md#build) avec `BUILD_TESTING=ON`, `LENS_NGX=ON`, `LENS_OPTICAL=ON` et les cibles de partage GPU activées. La dernière commande demande un bureau Windows.

```powershell
ctest --test-dir build/Stability-Final -C Release --output-on-failure
ctest --test-dir build/Stability-Final -C Release --repeat until-fail:3 -R 'gpu-live-worker|gpu-recovery|gpu-synthesis|performance-policies|preferences'
./build/Stability-Final/Release/overlay-tests.exe
```

Le premier essai de reprise a planté pendant une compilation où la structure partagée `Status` venait de changer. Une recompilation des dépendances puis une compilation dans un répertoire neuf ont réussi. L’échec initial n’a pas été reproduit avec les binaires reconstruits ensemble.

### Contrôles de publication de la 1.3

**Diagnostic des DLL.** Les six cas de `pwsh -File tests/startup_dlls.ps1 -Bin build/Release-1.3/Release` passent sur des copies isolées de la compilation de production. Le test ouvre brièvement des fenêtres Windows. Il vérifie l’alerte groupée en français, l’absence de l’adaptateur seul malgré une copie dans le répertoire de travail, l’ouverture du panneau sans modèle avec `--direct`, la reprise après restauration des deux fichiers, le rejet d’un adaptateur corrompu et le démarrage sans alerte avec les deux chemins présents. Un fichier vide tient lieu de modèle pour tester la présence sans lancer d’inférence.

**Interface.** Le test `--design-test` de la version 1.3 a produit les captures du panneau anglais et de l’éditeur de HUD du README sur une mire interne. Les changements de langue, le raccourci de l’effet, la réinitialisation et le choix de la cible 120 i/s avec demi-cadence et génération 6× ont réussi. Les 16 tests CTest passent également sur la 1.3.

### Contrôles précédents

Le binaire instrumenté refuse également l’adaptateur de la révision `88e8558`, qui ne fournit pas `resizeWithin`. Les tests `--missing-test` et `--variant-test` confirment séparément le refus du modèle absent ou d’empreinte inattendue à la première demande de calcul.

Le [rapport de cadence](CADENCE.md) décrit le banc de résolution dynamique, de demi-cadence et de génération locale jusqu’à 6×. Au premier jalon, les 14 tests CTest ont réussi, dont sept tests GPU. La suite actuelle comprend les deux [tests de régression supplémentaires](#stabilite). Les essais supplémentaires avec le modèle privé sont lancés séparément. Le test `--design-test` vérifie les commandes sur le panneau compact en français, les clics pour activer les deux options, choisir 120 i/s et 6×, et la réinitialisation. Le test `--profile-test` vérifie la restauration des trois profils au format 6.

<a id="comparaison-live"></a>

## Version 1.2 · Comparaison et gel dans Direct

Essais de développement du 27 décembre 2026 sous Windows 11 x64, RTX 4090, écran SDR à 60 Hz. Les parcours automatisés utilisent des compilations instrumentées. Le panneau ne comporte plus de page séparée pour les images fixes. Les captures du [README](../README.md) proviennent du test de l’interface en anglais.

| Vérification | Résultat et trace locale |
|---|---|
| Fenêtre flottante, capture Windows | La vidéo sous la fenêtre reprend sa lecture après le gel. L’entrée reste fixe pendant la comparaison des passes 1 et 3, le zoom et la vue des écarts. Les 61 440 pixels RGBA contrôlés dans le PNG de 450 × 320 sont identiques au rendu. La boucle reste en pause à l’itération 3 quand on masque et réaffiche la comparaison. Reprise, réinitialisation et fermeture par la barre de titre réussies. `runs/sources-20261227-104639-237-56752/1-video/ui-test.log`. |
| Fenêtre flottante, texture GPU directe | Même parcours et mêmes contrôles de pixels sur le lecteur D3D11 avec partage activé. La fenêtre et la session sont conservées lors des clics sur Figer et Reprendre. `runs/sources-20261227-104631-873-56752/1-video/ui-test.log`. |
| Mire de 400 × 400 | Série de 100 passes terminée. Après changement de la mire derrière la fenêtre figée, les pixels RVB du rideau correspondent aux passes 1 et 10 de référence, hors séparateur. La reprise retrouve la nouvelle mire. Arrêt d’urgence pendant une autre série de 100 passes. `local/cache/smoke-19808.log`. |
| Interface et profils | Les essais du HUD, du changement de langue EN/FR, du format compact, des trois profils et de la remise à zéro réussissent. Visibilité et bords de la fenêtre flottante vérifiés. `local/cache/design-test-56472.log`, `preview-test-49160.log`, `profile-test-70092.log` et `free-visibility-test-41456.log`. |
| Moteur et GPU | 11 tests CTest réussis, dont les trois vues, les zones du HUD, les dimensions impaires, le zoom et la migration des préférences v1 à v3. Les références hors ligne T1 à T4 et la reprise après perte simulée du périphérique passent dans `studio-tests`. |
| Suivi et plein écran local | La mire suit le déplacement et le redimensionnement. Changement de premier plan, réduction et reprise contrôlés. En suivi, comparaison figée des passes 1 et 3 puis vérification des nouveaux pixels du HUD après reprise. En plein écran 3 840 × 2 160 à trois passes et échelle interne 25 %, un échantillon de 64 × 64 reste identique après modification de la mire puis change à la reprise. Retour à la bonne cible et à sa géométrie, arrêt à sa fermeture. `local/cache/window-test-58192.log`. |
| Suivi GPU de la démo autonome | PNG fixe, forçage Windows, reconnexion, animation, passage à 800 × 450 et désactivation du partage. Comparaison des passes 2 et 5, zoom, écarts, export PNG et reprise de la même fenêtre. `runs/sources-20261227-113240-257-43184/1-gpu/ui-test.log`. |
| Bureau à distance | Vidéo du lecteur de test en GPU direct, bascule vers Windows et retour au GPU. Les 61 440 pixels de la zone de contrôle de 320 × 192 coïncident. Fenêtre flottante, remise à zéro, suivi, puis plein écran sur une fenêtre avec titre, qui impose la capture Windows. `runs/sources-20261227-113248-555-43184/1-video/ui-test.log`. |

Les premières tentatives de suivi et de diffusion avaient été interrompues par un défaut de premier plan ou une vidéo masquée. Les contrôles ont été repris sur bureau libre. Seuls les tests attendent plus longtemps l’activation initiale. La suspension de l’application quand la cible passe en arrière-plan reste inchangée.

Le test `--floating-compare-test` utilise une vidéo dédiée placée sous la fenêtre flottante sans exiger le focus. Les [commandes du guide](STUDIO.md) permettent d’exécuter successivement les deux variantes. Ce parcours mesure la fidélité de la comparaison. Il ne mesure pas la latence en jeu.

Après intégration de l’extension, les cinq parcours passent à nouveau. Le contrôle de suivi et de plein écran se trouve dans `local/cache/window-test-12448.log`. Les quatre journaux du processus 54260 sous `runs/sources-20261227-*` couvrent la démo autonome, la diffusion complète, puis la comparaison flottante par GPU et par Windows. Les 12 contrôles CTest réussissent, dont le [test des formats et des demandes](../tests/game_frame_tests.cpp) qui couvre RGBA8 et BGRA8 linéaires et sRGB, alpha, état du périphérique, tailles impaires, adaptateurs et fermeture du dernier lecteur. Les essais du moteur T1 à T4, les séries de 20, 50 et 100 passes, la gestion d’un échec d’export et la reprise après perte simulée du périphérique passent également.

## Version 1.3 · Panneau, raccourci et indicateurs

Contrôles du 27 décembre 2026 après les retours sur la 1.2, RTX 4090, Windows 11, écran 3 840 × 2 160 à 250 %. Les tests manipulent les fenêtres du banc et ses préférences isolées. Les [mesures sur THE FINALS](LATENCE.md#jeux-reels) ont suivi en 1.4.

| Scénario | Contrôle réussi |
|---|---|
| [Interface](../tests/design_test.hpp) et [profils](../tests/profile_smoke.hpp) | Clic sur Raccourci en français, affectation d’une touche, annulation par Échap, libération hors capture et réinitialisation. Les trois profils sont restaurés sans lancer de capture. |
| [Fenêtre flottante et plein écran](../tests/free_visibility.hpp) | Pas de témoin ON sur la fenêtre flottante. Clic direct sur le bouton de plein écran, panneau accessible, compteur seul, réduction manuelle, arrêt des miniatures et rappel par le raccourci. |
| [Suivi](../tests/window_smoke.hpp) | Remplacement du raccourci pendant le suivi, refus d’une touche occupée, bascule par messages Win32, arrêt et retour du témoin, choix du coin, redimensionnement, passage des clics et arrêt du partage. La touche de test est libérée à la fermeture. |
| [Diffusion](../tests/stream_test.hpp) | Deux exécutions sur vidéo animée, entrée Windows puis texture GPU. Panneau et indicateurs visibles avec `WDA_NONE` pendant la transition vers le plein écran. Les recadrages qui incluent la barre de titre reviennent à Windows. |

Les tests d’affectation envoient les événements au panneau de test. Ils n’injectent aucune frappe dans un jeu. L’affichage distant est vérifié au niveau des fenêtres Windows. Le transport par une application tierce reste à mesurer.

<a id="jeux-explicites"></a>

## Jeux DirectX 12 et Vulkan par ReShade

Le 27 décembre 2026, sur la même RTX 4090, trois installations de test isolées ont chargé le même module x64 avec ReShade 6.8.0. Les trois versions de Gate Run dessinent la même scène. Elles ne publient elles-mêmes aucune texture à DLSS5IT. Le [scénario de contrôle](../tests/game_capture_test.hpp) ouvre la fenêtre flottante, gèle le jeu, compare les captures brutes de la même zone de 480 × 270 et vérifie que le modèle modifie le résultat.

| Jeu | Pixels RVB identiques à Windows | Pixels modifiés par le modèle | Arrêt du partage, jeu encore actif |
|---|---:|---:|---:|
| [DirectX 12](../tests/sources/game_dx12.hpp) | 129 600 / 129 600 | 128 078 | 110 ms |
| [Vulkan](../tests/sources/game_vk.hpp) Mailbox, 60 images/s | 129 600 / 129 600 | 121 410 | 94 ms |
| Vulkan FIFO | 129 600 / 129 600 | 117 929 | 94 ms |
| DirectX 11, contrôle de non-régression | 129 600 / 129 600 | 118 397 | 78 ms |

Le partage est absent avant l’ouverture. La bascule vers Windows et la reconnexion en mouvement réussissent. Une nouvelle génération est détectée au redimensionnement, en plein écran sans bordure à 3 840 × 2 160 et au retour à 800 × 450. L’égalité pixel à pixel concerne le recadrage figé. Les [mesures de latence](LATENCE.md#jeux-explicites) portent sur des images entières en mouvement, en suivi puis en plein écran.

Les journaux locaux se trouvent sous `runs/sources-20261227-*/1-game/ui-test.log`. Les identifiants des lecteurs sont 56604 (DX12), 62952 (Mailbox), 42580 (DX11) et la série `120503-794-38648` pour FIFO. Les tests ne couvrent pas les jeux commerciaux, le HDR, le plein écran exclusif ni les chaînes de présentation protégées. [Reproduire les essais](FLUX-GPU.md#gate-run).

<a id="jeu-d3d11"></a>

## Capture d’un jeu Direct3D 11 par ReShade

Sur Windows 11, RTX 4090, écran SDR à 60 Hz et mise à l’échelle de 250 %, [Gate Run](../tests/sources/game.cpp) dessine dans sa propre chaîne DXGI en RGBA8. Son exécutable ne contient ni le protocole de partage ni le traitement neuronal. Seule l’[extension](../src/reshade_game.cpp) chargée par ReShade 6.8.0 fournit les images à DLSS5IT. L’installation de test est isolée du panneau et des jeux personnels.

| Vérification | Résultat |
|---|---|
| Début et fin du partage | Aucune texture annoncée avant la demande. Sur le dernier essai, le retour manuel à Windows et le retrait du partage sont constatés au bout de 313 ms. Après fermeture de la fenêtre flottante, le partage cesse en 125 ms pendant que le jeu continue. |
| Vérification sur image figée | Dans la zone de 480 × 270, les entrées GPU et Windows ont les mêmes valeurs RVB sur 129 600 pixels, avec une erreur maximale nulle. La première passe modifie 129 244 pixels. Les sondes lisent uniquement la zone du jeu. |
| Reprise et taille | L’image change après la reprise du vol. Passage de 960 × 540 à 800 × 450, plein écran sans bordure à 3 840 × 2 160, puis retour à 800 × 450. Au moins dix horodatages GPU distincts vérifiés après chaque changement de taille. Le recadrage flottant reste à 480 × 270. |
| Image entière | Le [test chronométré](LATENCE.md#gate-run) traite la zone cliente 1080p en suivi puis les 3 840 × 2 160 pixels en plein écran sans bordure. Retour à la fenêtre initiale. File DXGI mesurée à 3 par défaut, à 1 pendant le partage avec option, puis à 3 après bascule sur Windows et après arrêt. |

Le [parcours de capture](../tests/game_capture_test.hpp) est consigné sous `runs/sources-20261227-114404-587-53484/1-game/ui-test.log`. Le premier essai, avant la restriction par adaptateur et dimensions, figure sous `runs/sources-20261227-113159-648-25556`. Les [commandes](FLUX-GPU.md#jeux) permettent de répéter les contrôles. Le jeu ne teste ni le plein écran exclusif, ni un moteur commercial, ni la latence physique de l’écran.

<a id="direct-gpu"></a>

## GPU direct et ancien explorateur · archives du prototype

Essais du 27 décembre 2026, Windows 11 x64, RTX 4090, écran SDR à 60 Hz. Les dossiers de traces restent locaux. [Comparaison des délais et de la charge GPU](LATENCE.md#gpu-direct). Le prototype `3e919a2` ouvrait une vue distincte pour les images figées. Les résultats d’inspection ci-dessous concernent cette interface retirée. Le [guide actuel](STUDIO.md#comparer) décrit les commandes intégrées à Direct.

| Vérification | Résultat et preuve |
|---|---|
| Lecteur vidéo D3D11 dans un processus distinct | À l’image 240, coupure du partage, reprise par Windows puis reconnexion GPU. Les 61 440 pixels de la zone de 320 × 192 sont identiques avant et après chaque transition. Le témoin WGC du moniteur retrouve les 61 440 pixels traités sur trois lectures, y compris après redimensionnement et déplacement du panneau. Suivi par texture et plein écran avec titre par WGC. `runs/sources-20261227-101419-332-70144/1-video/ui-test.log`. |
| Exemple autonome | Démarrage avec PNG fixe, choix manuel de Windows puis du GPU, retour à la planète, redimensionnement de 960 × 540 à 800 × 450, pause, désactivation et reprise du partage. Image figée envoyée à l’explorateur, cinq passes et retour au suivi direct de la même fenêtre. `runs/sources-20261227-101341-830-70144/1-gpu/ui-test.log`. |
| Explorateur FR et EN | Les sélections 1 et 20, le zoom, le déplacement, le rideau, la carte, le recadrage et les retours Série et Direct passent au format normal et avec un contrôle du format compact FR. `local/cache/explorer-test-61140.log`. |
| Calcul et relecture | 12 tests CTest réussis, dont le contrôle des recettes invalides et des conflits de fichiers. Le test du moteur compare la galerie et sa relecture aux passes 0, 1, 3, 10, 20, 100 de l’historique classique. Aucun écart RVB sur Canal. Jalons personnalisés, arrêt anticipé, retour au pas à pas et recréation du moteur vérifiés. [Images de référence](DERIVES.md). |
| Régressions | Les 42 étapes sur les trois modes et les effets réussissent sur le lecteur ordinaire. Les tests de langues, profils et fenêtre flottante réussissent. Un essai de fermeture de la cible est resté bloqué. Après correction de la reconnexion sur fenêtre détruite, deux parcours successifs ont réussi, y compris la fermeture. `local/cache/window-test-60392.log` et `local/cache/window-test-32804.log`. |

### Vérifier l’entrée GPU avec les tests de la version 1.2

Pour un essai manuel avec le ZIP, suivre le [guide de la source autonome](FLUX-GPU.md#essayer-la-source-autonome). Pour les contrôles automatisés ci-dessous, [installer les dépendances](../README.md#build) et compiler avec `BUILD_TESTING=ON`. Exécuter les essais graphiques successivement sur un bureau disponible.

```powershell
.\tools\build.ps1 -Studio -Optical -GpuTests
$app = 'build/Release-ON/Release/DLSS5IT.exe'
.\tools\sources.ps1 -App $app -Source gpu -Argument '--gpu-source-test'
.\tools\sources.ps1 -Prepare -App $app -Source video -DirectGpu -Argument '--stream-test'
```

## Capture Windows et nouvelle interface · archives avant intégration du gel dans Direct

Le 27 décembre 2026, sous Windows 11 avec la RTX 4090, la compilation avec Optical Flow réussit les 11 tests CTest. Le [rapport de capture](LATENCE.md#capture-windows) compare séparément trois réglages de présentation en 1080p et les deux cadences du lecteur. Les mesures de diffusion concernent l’hôte Windows.

| Essai | Résultat et trace locale |
|---|---|
| Fenêtre flottante en diffusion | Les trois lectures de la zone de 320 × 192 pixels donnent 61 440 correspondances exactes. La vidéo en pause reste recadrable, y compris au-dessus du panneau et en cas de couverture partielle. Reprise, suivi et plein écran réussis. `runs/sources-20261227-095256-865-67240/1-video/ui-test.log`. |
| Trois modes et effets | 42 étapes sur 42, dont Optical Flow, stabilisation, HUD, combinaisons et boucle. `runs/sources-20261227-095306-450-67240/1-video/ui-test.log`. Le parcours à 1, 3, 10 et 20 passes en fenêtre flottante se termine avec les marqueurs attendus dans `runs/bench-67056-514072078`. |
| Interface | Les tests de clic, changement de langue, zones protégées, réinitialisation et fenêtre compacte réussissent. Les trois profils sont préservés. `local/cache/design-test-65520.log` et `local/cache/profile-test-63532.log`. |
| Superposition et suivi | Les bords de la fenêtre restent accessibles, le panneau réapparaît après le plein écran et la cible suivie est conservée après inspection. `local/cache/free-visibility-test-56908.log` et `local/cache/window-test-69320.log`. |
| Compilation sans sondes | La démo locale termine ses dix passes et se ferme normalement avec le code 0. Processus 58736. |

## Archives · Optimisation de la fenêtre flottante entre les versions 1.1 et 1.2

Essais du 27 décembre 2026 sur la RTX 4090, sous Windows 11. Le [rapport de latence](LATENCE.md#flottante) détaille les comparaisons avec la 1.1 et leurs limites.

| Contrôle | Résultat et trace locale |
|---|---|
| [Passage du plein écran à l’image figée](../tests/window_smoke.hpp) | Un premier essai échoue en phase 19. La fenêtre libérait l’exclusion de capture avant que le moteur reçoive la demande de gel. Après inversion des opérations, trois parcours complets consécutifs réussissent, du suivi au plein écran puis au retour au suivi. Journaux `local/cache/window-test-*.log`, échec 69440 puis succès 68736, 66896 et 57732. |
| [Visibilité](../tests/free_visibility.hpp) | La fenêtre flottante et ses commandes restent accessibles après un déplacement du panneau, un verrouillage et un retour de plein écran. `local/cache/free-visibility-test-64264.log`. |
| [Bureau à distance](../tests/stream_test.hpp) | La capture du moniteur retrouve les 61 440 pixels attendus sur 61 440, y compris après déplacement du panneau. La reprise de la vidéo, le suivi et le plein écran réussissent. `runs/sources-20261227-092917-703-8640/1-video/ui-test.log`. |
| Effets en direct | 14 configurations par mode, dont Optical Flow, stabilisation, HUD et combinaison des trois. Les 42 étapes réussissent sur la vidéo. `runs/sources-20261227-092926-627-8640/1-video/ui-test.log`. |
| [Calcul et présentation](../tests/motion_tests.cpp) | 11 tests CTest réussis sur 11. Avec le modèle local, les soumissions groupées et séparées produisent des valeurs FP16 et des pixels RGBA8 identiques à 1, 3 et 10 passes, aux échelles 100 % et 50 %, avec séparation, gain, compteur et HUD. `runs/compare-nr-20261227-093050`. |
| Images fixes et exécutable sans sondes | Les profils T1 à T4, les séries de 20, 50 et 100 passes, les exports avec gain et la reprise après perte simulée du périphérique réussissent. La compilation sans sondes termine les 10 passes de la démo avant de se fermer avec le code 0. Processus 33908 et 63548. |

<a id="version-1-1"></a>

## Archives 1.1 · Fenêtre flottante et interface

Essais du 26 décembre 2026, Windows 11, RTX 4090, écran SDR à 250 %. La compilation avec Optical Flow a réussi les 11 tests CPU et GPU de CTest. Les [captures du README](../README.md#live) proviennent du rendu interne du panneau en anglais. Le paysage illustre le placement de la fenêtre.

| Contrôle | Résultat et trace locale |
|---|---|
| [Superposition locale](../tests/free_visibility.hpp) | Déplacement du panneau et passage forcé au premier plan. La barre de titre et le rendu reprennent le dessus, le panneau garde le focus. Vérification des quatre bords, de l’opacité, du verrouillage et du retour de plein écran. `local/cache/free-visibility-test-55880.log`. |
| [Bureau à distance](../tests/stream_test.hpp) | Après déplacement du panneau sous la fenêtre active, la source vidéo reste identique et la génération de capture ne change pas. Une capture indépendante du moniteur retrouve les 61 440 pixels traités sur 61 440 dans la zone de 320 × 192 px. Le déplacement de la vidéo au premier plan conserve le rendu et l’accès à la barre de titre. La partie flottante réussit, puis le passage au suivi expire en phase 15. `runs/sources-20261226-224909-917-20720/1-video/ui-test.log`. |
| [Suivi](../tests/window_smoke.hpp) | La mire reste en arrière-plan lors de la dernière exécution et le test expire avant la sélection. `local/cache/window-test-48588.log`. La reprise du suivi après l’inspection d’une image et le passage au plein écran ont été vérifiés sur la préversion 1.1, avant le retour à l’interface d’origine. `local/cache/window-test-67876.log` et `runs/sources-20261226-220219-405-38640/1-video/ui-test.log`. |
| [Interface](../tests/design_test.hpp) et [profils](../tests/profile_smoke.hpp) | Contrôles EN et FR, icônes à 96 et 240 ppp, tracé du HUD, réinitialisation et fenêtre de taille minimale. Les trois profils sont préservés. Une ancienne préférence d’ouverture sur Lab ramène à Direct sans capturer d’image. `local/cache/design-test-61540.log` et `local/cache/profile-test-68704.log`. |
| Application sans sondes | L’exécutable et son adaptateur indiquent 1.1 dans les propriétés Windows. L’archive extraite hors du dépôt démarre sans modèle et sans capture automatique. Le même binaire avec le modèle local termine dix passes sur la scène Canal et se ferme normalement. Processus 52728 et 62328. |

Le test de diffusion vérifie la composition du bureau Windows sur cette machine. Il ne couvre ni l’encodage réseau, ni l’affichage sur un client distant. Les résultats des sections suivantes concernent la version 1.0 et ses étapes de développement.

## Banc du 26 décembre 2026

Windows 11 x64, écran SDR 3840 × 2160 à 250 %, GeForce RTX 4090, pilote 621.01, 32 processeurs logiques. Le modèle d’inférence est la DLL locale 310.8.0.0 identifiée dans [l’inventaire](TECHNIQUE.md#inventaire). Son empreinte est vérifiée avant le chargement. Elle ne fait partie ni des sources ni du livrable Git.

La validation distingue les pixels reçus par Windows Graphics Capture, les pixels composés par le moteur et la présentation. Le banc contrôle le rectangle de la fenêtre, son état visible, le routage, la taille et la réussite des appels DXGI. Après présentation, il lit deux extraits GPU aux mêmes coordonnées, l’un dans la source et l’autre dans la texture envoyée à l’écran. Les pixels restent en mémoire. Seuls des résultats numériques vont dans les journaux. Le test du panneau peut en outre enregistrer une vue locale de l’interface sur les scènes de démonstration générées. Le banc ne photographie pas l’écran physique.

Les raccourcis sont réservés auprès de Windows. Le banc les actionne via les messages du panneau ou la même fonction de commande. Pour les clics, il interroge `WindowFromPoint`, vérifie le processus de destination avant d’envoyer des messages à la seule fenêtre de test. Un changement de premier plan reproduit la suspension attendue lors d’Alt+Tab. Les limites de cette vérification concernent notamment la souris physique, les entrées brutes de jeux et les raccourcis interceptés par un autre logiciel.

Pour amorcer la matrice, le [lanceur](SOURCES.md) a effectué un clic Windows au centre de la première mire, avant le test de la lentille. Le journal `runs/sources-20261226-143346-140-29076/1-chart/pointer.log` confirme les deux événements. Les contrôles traversants sont restés synthétiques.

## Archives 1.0 · Vérifications de la version 1.0

La compilation Release avec Optical Flow a réussi les 11 tests CPU et GPU. Le [test du sélecteur](../tests/bench_tests.cpp) vérifie la priorité des GeForce RTX 40 et 50 et le repli sur la série 30 à partir de noms d’adaptateurs. Seule la RTX 4090 a fait l’objet d’un test de rendu sur matériel. Avec le nouvel identifiant moteur `dlss5it-1.0`, les quatre séries de dix passes sur Canal ont abouti dans `runs/lab-20261226-213130-797-50376`.

Le [test du panneau](../tests/design_test.hpp) a reproduit à l’octet près les deux captures anglaises du [README de la version 1.0](https://github.com/therealshulgin/dlss5it/blob/v1.0/README.md). Les propriétés Windows indiquent la version 1.0 pour `DLSS5IT.exe`, `lens-nvngx.dll` et `lens-bench.exe`. La compilation sans sondes dans `build/1.0/Release` a également été vérifiée pour l’application et son adaptateur.

## Fenêtre transparente et diffusion du bureau

Le [test de diffusion](../tests/stream_test.hpp) ouvre la fenêtre avec le bouton ImGui devant un lecteur vidéo indépendant en pause sur l’image 240. Une seconde session Windows Graphics Capture lit sur le moniteur une zone de 320 × 192 px située dans la vidéo. Elle compare ses pixels à ceux du rendu envoyé à l’écran. Aucun pixel du bureau n’est enregistré sur disque.

| Vérification | Résultat sur RTX 4090, à 250 % |
|---|---|
| Ouverture et déplacement | Panneau visible, titre accessible et clics transmis au lecteur. Les trois fenêtres ont l’attribut `WDA_NONE`. |
| Fenêtre de 450 × 320 puis de 496 × 352 px | 61 440 pixels sur 61 440 identiques au rendu à chaque lecture. Écart maximal RGB nul. Les 61 440 diffèrent de la vidéo brute. |
| Déplacement de la vidéo | Sortie de 259 × 352 puis 496 × 352 px dans un client transparent de taille constante. |
| Survol du panneau et retour sur la vidéo | Suspension sans fermeture, reprise automatique, puis fermeture par la croix sans réduction du panneau. |
| Suivi et plein écran | Une passe avec la vidéo comme source isolée, résultat visible en capture. |

Journal local `runs/sources-20261226-203551-770-3588/1-video/ui-test.log`. Cet essai vérifie le bureau composé par Windows. Il ne mesure ni l’encodage réseau ni l’affichage du client Moonlight ou Parsec. Le [test local](../tests/free_visibility.hpp) vérifie séparément le clic répété, les opacités, les bords, le verrouillage et le retour du plein écran.

Pour reproduire le test de diffusion avec la compilation de test et la vidéo locale, exécuter dans PowerShell

```powershell
.\tools\sources.ps1 -App (Resolve-Path .\build\Quality\Release\DLSS5IT.exe).Path -Source video -VideoWidth 1280 -Timeout 130 -Argument '--stream-test'
```

<a id="effets-direct"></a>

## DLSS5IT 1.0 · Options du direct et interface

Les essais des [trois effets du direct](STUDIO.md#effets) portent sur les révisions `6edcf5a`, `6590c9e` et `18fc9bb`. Le banc utilise une vidéo et une mire dans les trois modes. La matrice complète de compatibilité et le test d’endurance de 30 minutes décrits plus bas datent du jalon J6. Ces deux campagnes ont précédé l’intégration des effets et n’ont pas été répétées après celle-ci.

| Contrôle | Résultat et preuve locale |
|---|---|
| Options indépendantes | 14 contrôles par mode, 42 réussis dans `runs/sources-20261226-195211-664-62328/1-video/ui-test.log`. Les huit combinaisons à une passe, les trois effets à trois passes, la coupure de l’effet puis sa reprise, le profil détaillé, les dix passes et la boucle ont été vérifiés. |
| Pixels | Le [test vidéo](../tests/features_test.hpp) lit une zone de 512 × 192 dans le lecteur local. Pour chaque présentation sondée avec protection, les 49 152 pixels de la moitié protégée ont conservé le RGB d’origine. Des pixels de l’autre moitié ont changé sous traitement. En témoin, les deux moitiés correspondent à l’original. Les modes A et B utilisent 1280 × 720, le mode C affiche 3840 × 2160 avec calcul 1920 × 1080. |
| Déplacement et nouvelle taille | [Suivi de fenêtre](../tests/window_smoke.hpp), trois passes avec les trois options. Sur l’intérieur de la mire, protection du demi-cadre gauche jusqu’à x = 247 à 495 × 321 puis x = 267 à 536 × 308. Les 72 895 puis 75 919 pixels différents à droite confirment le traitement. Clics traversants, suspension, reprise, passage plein écran et retour via le laboratoire réussis. Journal `local/cache/window-test-53336.log`. |
| Édition | Le [test du panneau](../tests/design_test.hpp) envoie les événements de souris uniquement au contexte ImGui de l’application. À 240 ppp, activation des trois réglages, tracé à moins de 0,005 des coordonnées normalisées prévues et désactivation sans couper le modèle. Journal `local/cache/design-test-65080.log`. Contrôle visuel du direct et du laboratoire sur scènes internes. |
| Profils et lecture du format initial | Les tests de cette étape lisent les formats de préférences 1 et 2. Les trois profils et les trois modes survivent à la relecture, sans déclenchement de la capture. Le fichier du test est isolé dans `runs/profiles-47780-463871140/`. |
| Stabilisation | À force 0,60, le [test GPU de translation](../tests/stabilizer_tests.cpp) réduit la variation RGB moyenne de 6 à 2,258 niveaux, puis à 2,262 avec capture deux fois plus grande. Neuf paires par taille, oscillation imposée de ±3 et mouvement connu. Le test isole le filtre sans inférence. Les bords découverts conservent les nouveaux pixels. |
| Non-régression | 13 tests CTest sur 13 réussis en Debug et en Release dans `build/Quality` avec les deux bancs facultatifs. Tests Studio avec le modèle réel, exports, reprise après perte simulée du périphérique et séries jusqu’à 100 passes réussis. Journaux `local/cache/quality-ctest.log`, `quality-debug.log`, `quality-studio.log`, `smoke-59744.log`. |
| Latence | [Trois essais de 60 s](LATENCE.md), 10 801 changements de contenu en 1080p, une passe, aucun abandon WGC observé. Médiane 56,96 ms entre les deux appels à présentation, dont 5,01 ms après capture. |

Les tests d’interface et de capture utilisent les sondes d’une compilation de validation. La compilation de DLSS5IT 1.0 sans sondes se fait séparément. Pour la reproduire avec MSVC, le kit CUDA et les [dépendances locales](STUDIO.md), lancer les commandes suivantes.

```powershell
cmake -S . -B build/1.0 -G "Visual Studio 17 2022" -A x64 -DLENS_NGX=ON -DLENS_STUDIO=ON -DLENS_OPTICAL=ON -DBUILD_TESTING=OFF
cmake --build build/1.0 --config Release --target DLSS5IT --parallel 1
```

La première compilation sans sondes avec les effets du direct a terminé dix passes avec `--demo`, affiché le titre **DLSS5IT** et quitté normalement. Journal `local/cache/studio-59664-463904281.log`. Empreinte SHA-256 de cet exécutable de développement, `2868805EE6CC2609C23354945EE0C15A3CD66D3588D4BD7C77CBC4CA0422FCFE`.

### Correctif de la fenêtre flottante

Le [test de superposition](../tests/free_visibility.hpp) a reproduit la panne lorsque les 640 × 640 pixels de la zone étaient entièrement dans les limites du panneau. Windows signalait une fenêtre visible, mais le panneau interceptait la souris. Journal initial `local/cache/free-visibility-test-67108.log`.

Après correction, la barre de titre apparaît dès l’ouverture. Le centre et les quatre bords de la surface sont accessibles. Le déplacement et le redimensionnement à 690 × 700, le verrouillage, le retour de plein écran, la conservation de la géométrie et la fermeture par la croix ont réussi. L’opacité du rendu varie sans masquer la barre de titre. Journal `local/cache/free-visibility-test-57456.log`.

Le [test de composition Windows](../tests/ui_smoke.hpp) sur mire mesure une erreur RGB nulle au point contrôlé pour 0 %, 50 % et 100 % d’opacité. Le témoin sans traitement est identique à la source jusqu’aux bords. Les tests de suivi et les 13 contrôles CTest de Release passent aussi. Journaux `local/cache/smoke-13972.log`, `window-test-38856.log` et `floating-ctest.log`.

Exécutable de développement corrigé et vérifié avec `--direct`. Empreinte SHA-256 `5AE524800CD30DEA9BB5C3163736C534FD01FE19611201CEF3DDA9741E4A57D9`.

## J6 · Compilation et démarrage avant intégration des effets

Le code applicatif de `b2b735c` a été compilé depuis un dossier neuf, avec les dépendances locales du [banc](BANC.md#compiler-et-tester). Depuis la racine et avec CMake dans le chemin de recherche, reproduire la compilation ainsi.

```powershell
cmake -S . -B build/J6 -G "Visual Studio 17 2022" -A x64 -DLENS_NGX=ON -DLENS_STUDIO=ON -DBUILD_TESTING=OFF
cmake --build build/J6 --config Release --target DLSS5IT --parallel 1
```

Les commandes ci-dessus placent la compilation sans sondes dans `build/J6/Release/`. Le modèle privé reste dans `local/model/`. Les empreintes SHA-256 suivantes identifient les deux fichiers du banc historique de `b2b735c`, consigné dans `local/cache/build-V1.log`.

| Fichier | SHA-256 |
|---|---|
| DLSS5IT.exe | `58B0610613EFCC8A60A7D9D6D907374A7522A7FAEFD3F9F1EBC9C40366D83F8E` |
| lens-nvngx.dll | `4B5CA6E8946778B27F700D892FE0A8188F5935A46BC70EFDE93D845D567A3DBE` |

Deux lancements de cet exécutable ont affiché le titre DLSS5IT et se sont terminés avec le code 0. En mode `--demo`, le modèle a effectué dix passes avant libération des ressources. Avec `--direct`, le panneau a démarré sans activer de capture. Voir `local/cache/studio-19780-446508781.log` et `local/cache/studio-46920-446514296.log`.

Les contrôles automatisés utilisent la compilation distincte avec `BUILD_TESTING=ON`. Après recompilation, les neuf tests CTest ont réussi en Release et en Debug. Le test du laboratoire a revérifié les références de J2, les gains et la reprise après perte simulée du périphérique. Traces historiques de J6 sous `local/cache/v1-suite.log` et `runs/studio-gain-9812-446449437`.

En Release instrumentée, le dernier contrôle du cadre libre a interrompu une série à 32/100 en 31 ms, après une série complète de 100 passes et dix cycles de verrouillage. Le suivi a réussi les redimensionnements, la suspension, le rétablissement du premier plan, les passages au plein écran et au laboratoire puis la fermeture de la cible. Voir `local/cache/smoke-67780.log` et `local/cache/window-test-59880.log`.

## Géométrie, exclusion et raccourcis

| Épreuve | Observation | Preuve locale |
|---|---|---|
| 100 % et 150 % réels | Session PMv2 à 96 puis 144 DPI. Les deux lancements de `capture-tests --seconds 2` sont revenus avec le code 0. Recadrages de 208 × 128, décalage d’un pixel sur les deux axes, 183 × 107 puis retour. Aucune erreur de position détectée. | `local/cache/dpi-verification.log` et `local/dpi-validation/guard.log` |
| 250 %, exclusion sur 60 s | 1 536 pixels témoins avant exclusion, zéro après. 3 071 trames d’horodatage distinct, 1 317 changements d’animation. Erreur maximale par canal 0. | `local/cache/capture-long-130725.log` |
| Cadre libre | Le témoin reste exact sur la photo après déplacement de la visionneuse puis de la lentille. Deux processus différents sous le même cadre. Quatre coins vérifiés à (0, 0), (3440, 0), (0, 1760), (3440, 1760). Retour au cadre 400 × 400 verrouillé après plein écran. | `runs/sources-20261226-125707-044-52508/1-photo/ui-test.log` |
| Verrouillage et arrêt | Conflit de raccourci détecté. Dix cycles complets. L’interruption à 33/100 a été confirmée en 15 ms. Une série complète de 100 passes sur 400 × 400 avait pris 220,694 ms de calcul NR. | `local/cache/smoke-44084.log` |
| Suivi d’une fenêtre décorée | Intérieur exact à 432 × 304, 509 × 357 et 495 × 321. Déplacement, changement de titre, réduction, passage au second plan, retour, cinq contrôles de clic et fermeture. | `local/cache/window-test-47648.log` |
| Retour au suivi | B → C à trois passes, réglages visibles puis masqués, capture C → labo → C, puis C → B. La cible, la géométrie et l’état initial du panneau sont rétablis. | Même journal, phases 14 à 21 |
| Application D3D11 indépendante | Centre exact à 560 × 320 avant et après déplacement puis à 513 × 333. Dix passes. Fermeture normale puis arrêt du processus source sans destruction explicite de la fenêtre. Les deux essais terminent sans lentille active. | `local/cache/peer-normal-59164.log`, `local/cache/peer-abrupt-61404.log` |

La mire DPI contient un motif dépendant des coordonnées et une bande animée. Le test tolère un écart de trois niveaux par canal hors bande, exige un recadrage aux dimensions exactes et contrôle la présence puis l’absence du témoin. Les deux essais courts n’ont conservé que leurs statuts de sortie et les échelles observées. Les détails par canal sont disponibles pour le test de 60 s à 250 %. Le changement d’échelle a été temporaire sur l’unique moniteur local. Le lanceur a vérifié l’état initial et utilisé un processus de secours. Les deux ont confirmé la restauration. Une lecture séparée a ensuite retrouvé 3840 × 2160 et 240 × 240 DPI. Le [guide Microsoft sur les DPI](https://learn.microsoft.com/en-us/windows/win32/hidpi/high-dpi-desktop-application-development-on-windows) décrit le contexte PMv2. Le banc local a utilisé les indices d’échelle non documentés de DisplayConfig, tels qu’illustrés dans [cet exemple communautaire](https://github.com/lihas/windows-DPI-scaling-sample). Ce réglage de Windows est absent du produit.

## Archives 1.0 · Laboratoire, réinjection et récupération

- **Témoins historiques.** Les 40 sorties des quatre séries T1 à T4 concordent avec `runs/j2-canal`. Le test compare aussi les exports de gain 0, 1 et 2, avec le PNG et ses paramètres. Séries additionnelles à 20, 50 et 100 passes avec feedback 0,5, 0,9 et 1. Voir `local/cache/studio-suite-130709.log` et `runs/studio-gain-43500-439209875`.
- **Panneau.** Chargement d’un PNG, 143 mises à jour de l’interface pendant 100 passes, revue et zoom. Voir `local/cache/preview-test-20312.log`. Le titre de la fenêtre est DLSS5IT. L’en-tête du panneau donne accès aux deux usages sans logo.
- **Profils.** Le test `local/cache/profile-test-53708.log` a enregistré les trois emplacements et relu le fichier isolé `runs/profiles-53708-443341765/preferences-v1.txt` après effacement des copies en mémoire. Les trois modes ont retrouvé le rectangle (43, 51) à (474, 328), les 17 passes de la dernière session et leurs réglages. Les profils nommés ont conservé séparément 3, 4 et 100 passes. Aucune source n’a été sélectionnée ni capturée pendant la restauration.
- **Direct.** Le témoin 400 × 400 coïncide en RGB avec l’original figé. Les passes 1 et 10 concordent avec le labo. Le retour de 10 à 1 et la réduction d’échelle sont opérationnels. Dans l’essai sur la photo et la mire, dix pas de boucle vivante à β = 1 reproduisent dix passes à la suite. Pause après 110 itérations, remise à zéro à β = 0 identique à la première passe. Intensité 10, tonalité 4, structure 5, style 2, masque coupé, gain 2 et cinq passes ont modifié la sortie.
- **Mouvement et dérive.** La [comparaison avec les vecteurs nuls](MOUVEMENT.md) utilise les mêmes entrées et les mêmes contrôles pour les deux chemins. L’[étude de dérive](DERIVES.md) suit les altérations du texte, de la couleur et de la structure jusqu’à 200 passes. Les images du corpus sont distinctes des essais sur l’émulateur.
- **Modèle absent ou incorrect.** Démarrage du panneau, refus à la première demande d’inférence, original conservé et chargement d’une autre mire possible. La variante Streamline de même nom a été refusée sur son empreinte avant chargement. Voir `local/cache/missing-test-48392.log` et `local/cache/variant-test-70024.log`. Le dossier de modèle actif est resté intact.
- **Erreurs provoquées.** Une exception de capture injectée a forcé la reconstruction de la session sur la même cible dans chacun des trois modes. La révocation effective de l’exclusion de la lentille a provoqué l’arrêt. La perte du périphérique a été simulée dans le moteur. Le panneau a masqué la lentille et relancé le calcul. Le test hors écran compare l’original et la première sortie avant et après recréation. Une panne matérielle ou une réinitialisation réelle du pilote reste hors du champ de ce test. Un export vers un dossier inexistant a signalé l’erreur, puis le calcul a repris.

## Incidents rencontrés

| Observation | Correction et contrôle |
|---|---|
| Le retour du plein écran pouvait perdre sa cible après un passage par le labo. | Mémorisation de la cible précédente et du verrouillage. Le trajet complet figure dans le journal 47648. |
| La mire de comparaison de la boucle, au coin inférieur droit, a été recouverte après retour du plein écran. | Séparation du contrôle des quatre coins et de la comparaison des passes, effectuée à distance de la barre des tâches. Le premier essai interrompu est conservé dans `sources-20261226-125541-540-58644`. |
| Hausse du nombre de handles après les arrêts. Le premier test court en compte 1 132 puis 1 169 au repos. | Un test isolé sans modèle a reproduit la hausse de 451 à 575 sur 32 ouvertures. Le périphérique d’échange, les fabriques WinRT et le descripteur du moniteur sont désormais conservés sur le fil de travail. La session, les surfaces et les recadrages sont fermés à chaque arrêt. |
| La réutilisation d’un même pool pour une autre session a renvoyé `0x8000FFFF`. Une piste conservant les fabriques au-delà de l’appartement WinRT a échoué à la fermeture. | Ces deux variantes ont été écartées. Le nouveau test crée 32 sessions distinctes en alternant moniteur et fenêtre. 608 handles après huit ouvertures et 608 à la fin. Voir `local/cache/capture-lifecycle-130358.log`. La répétition courte après correction, `runs/soak-12988-439093796`, donne 1 270 puis 1 264 au repos. |
| Premier chronométrage perturbé par les requêtes synchrones au lecteur. Une autre série s’est arrêtée après 14 relevés suite à la perte de premier plan. | Passage à un tableau d’horodatages partagé et exclusion des séries incomplètes. Les mesures de chaque série officielle repartent d’une chauffe complète. |
| Une première avance après une coupe survenue pendant la pause réutilisait une trame déjà en attente. | Le moteur vide maintenant le pool tout en préservant les deux textures figées. Dans `runs/sources-20261226-141740-244-6976/1-photo`, après 110 itérations, déplacer le cadre sur une seconde mire identique redonne exactement la première passe. Changer la mire sans déplacer le cadre provoque une coupe, et la première sortie concorde en RGB avec un recalcul à historique vierge. |

## Endurance sur les trois modes

**30 min 02,625 s de traitement actif dans un même processus.** Les 24 séquences ont alterné la capture de la fenêtre du lecteur et celle du moniteur, en totalité ou en partie. Le film local contient deux mires distinctes avec coupe toutes les quatre secondes. Le même lecteur est resté ouvert pendant toute la session. Le changement entre applications distinctes est couvert séparément par la [matrice de compatibilité](COMPATIBILITE.md).

Deux interruptions de premier plan de 26,797 s et 15,656 s ont suspendu le suivi. L’affichage a repris avec une nouvelle génération de capture. Ces temps et les transitions sont exclus des 30 min. Une lecture du marqueur a été invalide en B à trois passes. Les changements valides ont continué. Le comptage du débit de cette session mesure les codes observés en activité, y compris les paliers volontairement limités à 12 étapes/s.

Deux tentatives préalables, `soak-58000-442983453` puis `soak-66240-443634046`, ont été interrompues à la suite d’une perte de premier plan et de l’ouverture du panneau. L’ouverture des réglages n’annule plus tout le contrôle. Le banc suspend le compteur et attend que la source ou le panneau de test revienne au premier plan. La sortie d’urgence ou la perte d’exclusion reste éliminatoire. Chaque essai d’endurance est reparti de zéro.

Le nombre de handles au repos est identique aux cycles 1 et 4. La mémoire vidéo au repos est restée à 645,19 Mio. La mémoire privée a reculé de 1,18 Mio et le jeu de travail a augmenté de 1,38 Mio au terme du dernier cycle. Un objet USER supplémentaire est compté. Aucune croissance continue sur les quatre mesures comparables. Ces résultats portent sur la durée de l’essai.

Pour refaire le test puis régénérer le rapport de la session archivée, utiliser les commandes suivantes.

```powershell
.\tools\sources.ps1 -App (Resolve-Path .\build\Release-ON\Release\DLSS5IT.exe).Path -Source video -VideoWidth 1280 -Timeout 2200 -Argument '--soak'
python -B tools/report-soak.py runs/soak-15972-444500015 -o runs/endurance-j6.md
```

Dossier soak-15972-444500015, journal runs/sources-20261226-143521-910-51392/1-video/ui-test.log. Clip 1280x720, 240 ppp.

4 cycles de 6 étapes dans le même processus, 983 relevés. Durée active de **1802,625 s** sur 1869,016 s écoulées. Deux interruptions suivies d’une reprise, 42,453 s exclues au total, maximum 26797 ms. 81 024 progressions du marqueur.

Entre le premier et le dernier relevé, charge moyenne CPU de 0,34 % et GPU de 47,0 %. CPU du processus pondéré par le temps sur 32 processeurs logiques. GPU global selon la moyenne des relevés NVML. Les données indisponibles sont exclues.

### Arrêts et gels

24 restaurations du rectangle et du panneau, aucune fenêtre de superposition orpheline aux contrôles. Le panneau conserve une fenêtre de rendu masquée. Les délais vont de l’envoi de WM_HOTKEY au premier constat de masquage puis au retour complet, première passe du gel incluse.

| Action | Nombre | Masquage médian (ms) | Max (ms) | Retour médian (ms) | Max (ms) |
| --- | --- | --- | --- | --- | --- |
| Arrêt Ctrl+Alt+X | 20 | 16,0 | 31 | 31,0 | 47 |
| Gel Ctrl+Alt+C | 4 | 7,5 | 15 | 78,0 | 109 |

### Charge par étape

Les quatre répétitions sont réunies. Le débit compte les changements du marqueur vidéo par seconde active. Les pics de mémoire sont exprimés en Mio. A désigne la zone libre, B le suivi et C le plein écran. Les étapes 1 et 4 activent l’historique et le mouvement. La quatrième ajoute la boucle à 50 %.

| Étape | Interne | Actif (s) | Clip/s | Marqueurs invalides | CPU % | GPU % | Pic RAM | Pic privée | Pic VRAM |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 · B ×1 | 1280×720 | 300,439 | 60,0 | 0 | 0,25 | 23,5 | 625,0 | 1015,0 | 589,1 |
| 2 · B ×3 | 960×540 | 300,438 | 59,9 | 1 | 0,34 | 47,9 | 647,7 | 1065,4 | 540,6 |
| 3 · C ×5 | 1280×720 | 300,437 | 59,2 | 0 | 0,44 | 85,8 | 640,6 | 1135,3 | 780,2 |
| 4 · A ×10 | 640×360 | 300,437 | 11,8 | 0 | 0,20 | 32,7 | 631,0 | 1056,5 | 579,8 |
| 5 · B ×20 | 640×360 | 300,438 | 18,8 | 0 | 0,43 | 85,7 | 490,1 | 835,2 | 488,2 |
| 6 · A ×1 | 1280×720 | 300,436 | 59,9 | 0 | 0,24 | 25,0 | 631,2 | 1073,5 | 664,0 |

### Ressources et recherche de fuites

RAM résidente, mémoire privée engagée et mémoire vidéo locale DXGI en Mio. Les maxima indépendants couvrent tous les relevés. Les références comparent la fin du direct A ×1 à sa sortie, au même point de chaque cycle.

| Relevé | RAM | Privée | VRAM | Handles | GDI | USER |
| --- | --- | --- | --- | --- | --- | --- |
| Maximum | 647,72 | 1135,29 | 780,25 | 1293 | 13 | 33 |
| Cycle 1 · direct | 486,73 | 921,82 | 663,94 | 1285 | 13 | 29 |
| Cycle 1 · repos | 486,70 | 921,77 | 645,19 | 1264 | 13 | 27 |
| Cycle 2 · direct | 481,73 | 915,47 | 663,94 | 1280 | 13 | 30 |
| Cycle 2 · repos | 481,70 | 915,42 | 645,19 | 1259 | 13 | 28 |
| Cycle 3 · direct | 484,45 | 918,69 | 663,94 | 1279 | 13 | 30 |
| Cycle 3 · repos | 484,42 | 918,64 | 645,19 | 1258 | 13 | 28 |
| Cycle 4 · direct | 488,11 | 920,64 | 663,94 | 1283 | 13 | 30 |
| Cycle 4 · repos | 488,08 | 920,59 | 645,19 | 1264 | 13 | 28 |

#### Variations entre les cycles 1 et 4

Chaque écart compare le même point de l’étape. La dernière colonne signale les compteurs qui augmentent strictement sur les trois intervalles successifs. Quatre cycles ne suffisent pas à confirmer ou exclure une fuite. Une croissance persistante au repos mérite un suivi.

| Étape et état | RAM | Privée | VRAM | Handles | GDI | USER | Hausse continue |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 · direct | 1,63 | 54,65 | 37,36 | 3 | 0 | 1 | — |
| 1 · gel | -1,06 | 62,07 | 18,56 | -4 | 0 | 1 | — |
| 2 · direct | -4,56 | 29,03 | 0,00 | -2 | 0 | 0 | — |
| 2 · repos | -4,61 | 29,03 | -13,31 | -3 | 0 | 0 | — |
| 3 · direct | -5,25 | 30,57 | 0,00 | -10 | 0 | 0 | — |
| 3 · repos | -5,25 | 30,57 | 0,00 | -10 | 0 | 0 | — |
| 4 · direct | -3,61 | 2,48 | 0,00 | -9 | 0 | 1 | — |
| 4 · repos | -3,62 | 2,48 | 0,00 | -9 | 0 | 1 | — |
| 5 · direct | -1,82 | 2,48 | 0,00 | -8 | 0 | 1 | — |
| 5 · repos | -1,83 | 2,46 | 0,00 | -8 | 0 | 1 | — |
| 6 · direct | 1,38 | -1,18 | 0,00 | -2 | 0 | 1 | — |
| 6 · repos | 1,38 | -1,18 | 0,00 | 0 | 0 | 1 | — |
