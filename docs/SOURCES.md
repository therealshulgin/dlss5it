# Sources contrôlées pour les essais Windows

[Accueil](../README.md) · [Guide](STUDIO.md) · [Corpus photographique et jeu](CORPUS.md) · [Jalons](../ROADMAP.md#j4)

Le [pilote PowerShell](../tools/sources.ps1) ouvre une application indépendante à la fois. Il transmet à DLSS5IT le type de source, le PID et le HWND de la fenêtre qu’il vient de créer. Chaque essai dispose de son propre dossier sous `runs/sources-…/`. Le pilote attend la fermeture du test, archive son journal, puis ferme sa propre source. Aucune fenêtre préexistante ne sert de cible.

## Reproduire les essais

Depuis la racine du dépôt avec PowerShell 7.4 ou plus récent, utiliser les Build Tools C++ de Visual Studio 2022. Sans sélection explicite, le pilote parcourt les huit sources. Seule la création initiale du clip vidéo demande FFmpeg dans le PATH. Les deux PNG de référence sont décrits dans le [corpus J2](CORPUS.md). Pour le premier lancement avec émulateur, renseigner `$env:DLSS5IT_SNES9X` avec le chemin du fichier Snes9x x64 1.63 local. Le paramètre `-Emulator` accepte aussi ce chemin. Quand la copie locale est déjà présente, le chemin d’origine est inutile.

```powershell
# Compiler et contrôler les deux animations autonomes sans fichier multimédia.
.\tools\sources.ps1 -Prepare -Source animated,d3d -Check

# Préparer toutes les sources, y compris le clip et la copie locale de Snes9x.
.\tools\sources.ps1 -Prepare

# Ouvrir puis contrôler les sources sans faire intervenir DLSS5IT.
.\tools\sources.ps1 -Source chart,animated,photo,text,win32,video,d3d,emulator -Check
.\tools\sources.ps1 -Source video -VideoWidth 1920 -Check

# Exclure l’émulateur sur une autre machine qui en serait dépourvue.
.\tools\sources.ps1 -Prepare -Source chart,animated,photo,text,win32,video,d3d -Check
```

Pour piloter la lentille, employer un build de DLSS5IT avec les tests activés. Exécuter un seul pilote à la fois. Les essais graphiques ont besoin du premier plan, des raccourcis libres et de l’accès au journal commun `local/ui-test.log`. Le pilote copie ce dernier dans le dossier du scénario. Il exige un code de retour nul et un nouveau journal dont la dernière ligne se termine par `OK`.

Si la barre des tâches garde le premier plan sur un bureau de test laissé libre, l’option explicite `-FixtureMouse` autorise un clic Windows au centre de la fenêtre créée par `source-fixture.exe`. Le programme vérifie que la barre des tâches est active et que le centre visible appartient bien à sa fenêtre. Il remet le pointeur à sa position initiale si personne ne l’a déplacé entre-temps. Ce contrôle est désactivé par défaut et ne s’applique ni à l’émulateur ni à une fenêtre tierce. Le journal `pointer.log` indique si le clic a été émis.

```powershell
$app = (Resolve-Path .\build\Release-ON\Release\DLSS5IT.exe).Path
.\tools\sources.ps1 -App $app -Source chart,animated,photo,text,win32,video,d3d,emulator -Argument '--source-test'
.\tools\sources.ps1 -App $app -Source video -VideoWidth 1280 -Argument '--benchmark-quick'
```

Les paramètres `-VideoWidth 1280` et `-VideoWidth 1920` règlent la zone cliente initiale du lecteur et de la fenêtre de texte. On peut allonger le délai maximal avec `-Timeout` en secondes. Les valeurs par défaut sont de 180 secondes pour les tests courts, 1 800 pour les mesures et 2 200 pour l’endurance.

Après une interruption de premier plan du protocole long, compter uniquement les essais entièrement validés avant l’interruption dans le journal. Par exemple, après onze essais terminés, la reprise utilise `-Argument '--benchmark=11'` et la même largeur. En plein écran, utiliser `--benchmark-full=11`. Le nombre après le signe égal est le nombre total d’essais déjà acquis dans la série. La reprise crée un dossier neuf et recommence la chauffe. Dans [report-bench.py](../tools/report-bench.py), fournir le premier dossier parmi les dossiers habituels et ajouter `--resume dossier-initial dossier-suite`. En cas de reprises multiples, répéter cette option avec le même dossier initial et les suites dans l’ordre chronologique. Les journaux, les configurations et la continuité des indices d’essais sont contrôlés avant agrégation.

## Navigateur et outil de création

Le [banc complémentaire](../tools/extra-sources.ps1) lance une nouvelle instance isolée de Chrome ou Edge, puis de Blender. La page de test contient une animation CSS locale. Blender charge la scène d’usine hors ligne, avec des dossiers utilisateur temporaires. Aucun projet ou profil personnel n’est utilisé. Le test du cadre libre cible un rectangle de 512 × 384 px au centre de chaque zone cliente. Le script vérifie les processus et les identifiants de fenêtres avant fermeture.

```powershell
.\tools\extra-sources.ps1 -App (Resolve-Path .\build\Release-ON\Release\DLSS5IT.exe).Path
```

## Ce qui produit l’image

| Option | Application et contenu | Limite de l’essai |
|---|---|---|
| `chart` | [Visionneuse Win32](../tests/sources/source.cpp), mire interne de 512 × 512 pixels | Couleurs et coordonnées déterministes, image immobile |
| `animated` | Mire Win32 GDI de 512 × 512 pixels, chevrons colorés en translation | Animation procédurale avec références fixes, sans fichier ni décodage vidéo |
| `photo` | Même visionneuse, photo de Curiosity décodée par WIC en 1 024 × 930 | Photographie réelle affichée à sa taille native au démarrage |
| `text` | Même visionneuse, capture de Wesnoth en 1 024 × 768 | Image d’interface d’un jeu ancien. Le jeu reste fermé. |
| `win32` | Application Win32 de test, véritable contrôle Windows `EDIT` multiligne en lecture seule et barre de défilement | 200 lignes générées, caractères accentués et glyphes proches |
| `video` | Lecteur D3D11 indépendant, vidéo locale non protégée, lecture, pause et accès direct à une image | Vidéo de mires animées, sans audio. Le lecteur est spécifique à ce format. |
| `d3d` | Scène 3D originale Direct3D 11 en 1 280 × 720, planète en rotation avec anneaux et satellites | Rendu matériel en temps réel, scène synthétique indépendante du lecteur |
| `emulator` | Snes9x x64 1.63 exécutant [Diamond Grid](../tests/sources/chart.ps1) | Émulateur réel, programme de test original. Aucun jeu commercial testé par ce script. |

### Mire animée et scène 3D

Chaque source procédurale utilise la fenêtre principale `DLSS5IT.Source` du processus lancé par le pilote. Un minuteur de fenêtre demande un rendu toutes les 16 ms. La position des objets dépend du temps écoulé, même si Windows regroupe des messages. Les deux sources sont autonomes. Elles n’ouvrent aucun média et n’utilisent ni le compteur ni l’horloge du lecteur vidéo. Leurs dimensions initiales sont indépendantes de `-VideoWidth`.

- **Mire GDI.** Une image BGRA est recalculée en mémoire puis affichée par `StretchDIBits`. Les quatre bandes centrales de chevrons se déplacent alternativement à gauche et à droite à 144 px/s. Les aplats, la rampe de gris et les paires de lignes de 1, 2, 4 et 8 px restent fixes. Ils facilitent la distinction entre déformation des contours en mouvement et perte de détail sur les zones immobiles.
- **Scène Direct3D 11.** Un périphérique matériel de niveau 11_0 présente deux tampons RGBA8 en mode fenêtre. Le [shader HLSL](../tests/sources/orbit.hpp) calcule les intersections des rayons avec trois sphères et deux anneaux inclinés. Des bandes turquoise, ocre et blanches tournent avec la planète au centre de l’image. Les satellites passent devant et derrière les anneaux. La planète projette son ombre sur les anneaux et les satellites.

Pour ces deux sources, `-Check` examine six points dans les **256 × 160 pixels physiques centraux**, dont le centre exact. Le pilote effectue vingt relevés espacés d’environ 51 ms. Il vérifie le PID, le premier plan et la fenêtre sous chaque point avant lecture. Il exige au moins trois couleurs et quatre changements d’au moins 24 niveaux sur un canal RGB. Seuls les comptes sont inscrits dans `source.log`.

Le [test des trois modes](../tests/source_test.hpp) vérifie séparément le traitement dans la région centrale de 256 × 160 px commune à la source et à la lentille. Il compare le témoin et le résultat d’une même capture. Les contrôles autonomes de mouvement ne valident pas à eux seuls cette étape.

### Vidéo et horloge

FFmpeg 8.0 a produit `local/sources/charts.y4m`, un fichier YUV4MPEG2 de 1 492 994 960 octets. Les 480 images YUV 4:2:0 à 1 920 × 1 080 défilent à une cadence cible de 60 images par seconde. La vidéo enchaîne quatre secondes de mire animée puis quatre secondes de barres SMPTE avec un défilement horizontal, créées avec les [filtres de FFmpeg](https://ffmpeg.org/ffmpeg-filters.html). La coupe intervient à la trame 240 puis à chaque retour au début. Le lecteur lit les trois plans du fichier et les convertit en RGB dans le shader de présentation.

Chaque trame contient un numéro de lecture sur 16 bits, inscrit au moment du rendu. Le bit de poids faible commence en (16, 16). Les bits suivants sont espacés de 8 pixels vers la droite. Une valeur verte supérieure à 127 indique un bit à 1. Le numéro continue à chaque tour et repasse à zéro après 65 535. L’accès direct à quatre secondes replace le compteur à 240. Les commandes `WM_APP + 123`, valeurs 1 à 4 de `wParam`, demandent respectivement la pause, le positionnement à quatre secondes en pause, la reprise et la lecture du compteur. Un retour nul indique une erreur. Les autres réponses contiennent le numéro de lecture augmenté de 1.

Le lecteur enregistre un horodatage `QueryPerformanceCounter` immédiatement avant chaque appel à `Present`. Pour les mesures de débit, le banc ouvre en lecture seule la mémoire partagée `Local\DLSS5ITClip-<PID>` du lecteur, avec son identifiant de processus en décimal. Les 65 536 entrées de 64 bits, soit 512 Kio, sont initialement nulles. Le lecteur publie le compteur par écriture atomique à l’index du numéro de trame lu sur l’image brute. Le compteur est remplacé au tour suivant. La différence avec le compteur relevé avant la présentation de la lentille mesure le délai entre les deux appels. Elle exclut le temps ultérieur de composition et de balayage de l’écran.

Pour le diagnostic ponctuel, `WM_APP + 123` avec `wParam = 5` et le numéro sur 16 bits dans `lParam` interroge un historique circulaire distinct de 256 entrées. Les requêtes synchrones par trame peuvent ralentir les deux boucles de messages. Les essais chronométrés utilisent donc la mémoire partagée. Les deux méthodes renvoient zéro en l’absence d’horodatage et les deux historiques sont vidés au repositionnement à quatre secondes.

Le fichier `video.log` donne le nombre d’appels réussis à `Present`, les sauts de l’horloge du lecteur et le dernier numéro de trame. Ces données incluent la mise en route et l’arrêt. Une trame peut encore être écartée par le compositeur, puis par la capture. Pour le débit utile du traitement, compter les changements de numéro réellement lus dans les images capturées durant la fenêtre de mesure.

### Émulation

Le pilote copie uniquement l’exécutable vérifié dans `local/sources/`, puis dans le répertoire neuf de chaque essai. Il crée une configuration locale verrouillée, en fenêtre Direct3D, sans son ni demande d’association de fichiers. Les variables de profil, de données et de fichiers temporaires du processus enfant pointent vers le répertoire d’essai. Les jeux, configurations et sauvegardes personnels restent à leur emplacement d’origine.

Le [générateur](../tests/sources/chart.ps1) crée une [cartouche LoROM](https://snes.nesdev.org/wiki/ROM_header) de 128 Kio, sans SRAM. Le programme 65C816 affiche une grille de losanges en mode graphique 0 et décale horizontalement le fond à chaque rafraîchissement vertical grâce aux [registres du circuit vidéo](https://snes.nesdev.org/wiki/PPU_registers). Le pilote vérifie que la cartouche est bien ouverte avant de remettre la fenêtre à DLSS5IT. Avec `-Check`, il compte les couleurs et les changements à six positions de la fenêtre contrôlée au premier plan sur vingt relevés. Seuls les comptes sont conservés.

## Contrôle des sources le 26 décembre 2026

Sur la machine Windows 11 à 250 %, le contrôle autonome des six sources initiales a réussi dans `runs/sources-20261226-122542-323-61684`. Le second contrôle vidéo 1080p se trouve dans `runs/sources-20261226-122552-332-61684`. Ces relevés précèdent l’ajout de `animated` et `d3d`. Les résultats de ces deux sources doivent être consignés séparément.

| Vérification | Résultat |
|---|---|
| Mire, photo, image de jeu, application de texte | Les quatre fenêtres ont obtenu le premier plan aux dimensions attendues, dont 1 280 × 720 pour le contrôle de texte. |
| Vidéo 720p | Le compteur est passé de 12 à 71 puis est resté à 71 en pause. Le saut à 240 a réussi, puis le compteur a atteint 270 après la reprise. Un saut de l’horloge source sur l’ensemble de la session courte. |
| Vidéo 1080p | Même séquence avec 12, 72, 72, 240 et 270. Aucun saut d’horloge relevé. |
| Snes9x, zone cliente 936 × 696 | Cartouche reconnue, somme de contrôle correcte, CRC32 `b5186d2a`, SRAM de 0 Kbit. 14 couleurs et 15 changements détectés. |

Lors de la mise au point, l’exécutable lancé avec un chemin relatif ouvrait sa propre fenêtre sans charger la cartouche. La commande emploie maintenant un chemin absolu et contrôle le titre de la fenêtre appartenant au PID créé. Une première version de la grille de 32 Kio fonctionnait avec une somme de contrôle valide, mais le diagnostic de taille indiquait une erreur. Après passage à 128 Kio, Snes9x identifie une cartouche de 1 Mbit. Les contrôles ci-dessus utilisent cette dernière version.

| Fichier local | SHA-256 |
|---|---|
| Clip YUV4MPEG2 | `9253EF17142E62C94ADED310EED13D150ED778C70CA52EAB028EE443A6D42A6E` |
| Cartouche Diamond Grid | `30072010F1C1AE2328D1743AB023EEC3106DC83BCB4EF39FEEF0B9B4161AE1E1` |
| Snes9x x64 1.63 | `C843D906C1FA1FEFA672E99CFD218041D229EF7598BCE720465FE7A0905F3A4B` |
| Application de test Release lors du contrôle autonome | `68BC70C9C72FEB6C414BF51669BF9ABA647EDBF3BBEB16C55A353B42D4AACFDA` |
| Application de test Release avec horodatage avant présentation | `573663BE72AF42BDDCA4F05FD90A9212B497C0D95E7080FEA7B0ADCD6DB8F299` |
| Application de test Release avec horodatage en mémoire partagée | `C007312120BE3E50796D6391FF2634095829B98E82A2ED17CC01BE0AADFF25E6` |
