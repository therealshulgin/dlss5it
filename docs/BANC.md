# Banc d’essai Windows

[Accueil](../README.md) · [Conception](TECHNIQUE.md) · [Feuille de route](../ROADMAP.md)

Le banc en ligne de commande traite un PNG SDR ou génère une mire et deux scènes de référence. Tous les résultats restent dans le dossier indiqué par `--out`. Chaque lancement exige un **nouveau dossier** pour éviter d’écraser une expérience.

## Compiler et tester

Dans PowerShell à la racine du dépôt, avec Visual Studio Build Tools 2022 x64, les outils CMake de Visual Studio et le SDK Windows 10.0.26100.0 ou compatible.

```powershell
# Chemin de contrôle sans SDK NVIDIA ni DLL communautaire
.\tools\build.ps1 -Config Debug -WithoutNgx -GpuTests
.\build\Debug-OFF\Debug\lens-bench.exe --scene chart --out runs/ma-mire

# Banc complet. Le premier appel récupère uniquement les en-têtes et bibliothèques de liaison.
.\tools\get-ngx.ps1
.\tools\build.ps1 -Config Debug -GpuTests
.\tools\build.ps1 -Config Release -GpuTests
```

Le script `get-ngx.ps1` vérifie les empreintes des cinq fichiers issus de [NVIDIA/DLSS, révision 9981c63](https://github.com/NVIDIA/DLSS/tree/9981c6350dc58c0ce21f024fd65e31e851c31689). Ils restent sous `local/ngx/`. Les fichiers déjà présents sont vérifiés sans téléchargement. Aucun poids de modèle n’est récupéré. Les tests CPU vérifient les PNG et le refus des modèles absent ou incorrect. L’option `-GpuTests` ajoute une copie réelle sur RTX 4090, sans inférence.

## Une passe avec témoin

Le modèle utilisé sur cette machine est `local/model/nvngx_dlssnr.dll`. Il provient du RAR communautaire fourni localement. Seule [l’empreinte du candidat](TECHNIQUE.md#inventaire) est admise. La vérification Authenticode de cette version signale `HashMismatch`. Le fichier est modifié et le contrôle de son identité ne garantit pas sa sûreté. Aucune découverte automatique et aucun chargement du modèle sans `--model`.

```powershell
$bench = '.\build\Release-ON\Release\lens-bench.exe'
$model = '.\local\model\nvngx_dlssnr.dll'
& $bench --scene lake --out runs/mon-lac --model $model
& $bench --scene canal --out runs/mon-canal --model $model
& $bench --input runs/mon-lac/source.png --out runs/mon-rejeu --model $model
```

Les scènes `lake`, `canal` et `chart` mesurent 512 × 512. Pour le premier essai avec un fichier externe, choisir un PNG SDR opaque. Les valeurs 8 bits sont normalisées vers RGBA16F sans appliquer une deuxième courbe de transfert. La résolution d’entrée est conservée. Le modèle peut refuser certains formats ou certaines tailles. `--debug` demande la couche de diagnostic D3D12 de Windows, à distinguer du choix du build Debug.

| Sortie | Lecture |
|---|---|
| `source.png` | Image d’essai telle que décodée |
| `control.png` | Après conversion RGBA16F, transfert GPU et retour RGBA8. Les pixels doivent être identiques à la source. |
| `nr.png` | Sortie de la première évaluation du modèle |
| `delta-x8.png` | Valeur absolue de la différence RGB par canal, multipliée par huit pour être visible |
| `run.log` | Configuration, étapes, codes, temps, écarts et mémoire locale du processus. Peut contenir un chemin privé. |

Le test répète cinq fois le calcul à partir de la **même entrée** après la première évaluation. Chaque appel demande la remise à zéro de l’historique. Il rejette une sortie inchangée, uniforme, non finie ou indiscernable du bruit mesuré. Les différences sont mesurées en flottants avant quantification sur les canaux RGB. Les timestamps GPU couvrent l’évaluation et ses transitions de ressources. Les transferts, l’encodage PNG et l’initialisation sont exclus. Un code de sortie non nul ou l’absence de `Completed` dans le journal indique un essai à examiner.

## Intégration et diagnostic

Le chargement expérimental du modèle depuis le processus principal a renvoyé `0xBAD00002` à l’initialisation. Le chargeur officiel a indépendamment signalé la signature non valide et `0xBAD0000B` à la création. Ces deux tentatives sont consignées dans les essais locaux `j1-lake-01` et `j1-core`.

L’architecture retenue sépare l’hôte C++ du modèle (`lens-nvngx.dll`, compilé avec le projet) du banc. NGX fournit le bloc de paramètres. L’hôte utilise directement l’interface D3D12 de la DLL locale pour créer, évaluer et libérer la fonctionnalité 18. Le nom de l’hôte fait partie du contrat de compatibilité observé. Laisser cet hôte auprès de l’exécutable du banc. Aucune modification du pilote, des jeux ou des fichiers du modèle. La version sans NGX peut être compilée et testée séparément.

Les références d’intégration consultées comprennent [le banc D3D12 pour images fixes](https://github.com/ysamtme/dlss5-nr-media-poc) et [l’intégration de captures dans Magpie](https://github.com/Shangyuwang11/DLSS5-AnyWindow#dlssnr-ai-filter). Ni DFC ni ReShade ne sont nécessaires au banc.

## Résultats du 26 décembre 2026

RTX 4090, pilote 621.01, Windows 11 25H2, version Release, trois processus indépendants. Intensité, structure et tonalité à 1, style 0, masque automatique activé, profondeur 0,5 et mouvement nul.

| Essai local | Médiane GPU sur 5 passes indépendantes | Écart absolu RGB moyen à la source | Écart moyen maximal entre répétitions |
|---|---:|---:|---:|
| `j1-host` · Lac | 2,258 ms | 0,014893 | 0 |
| `j1-host-repeat` · Lac rechargé depuis le PNG | 2,260 ms | 0,014893 | 0 |
| `j1-canal` · Canal | 2,263 ms | 0,024229 | 0 |

Les deux PNG du lac traités dans des processus distincts ont la même empreinte SHA-256, `814598d344c2ef4e7c85a6e9e781fa256c5e34a5a4b9734823b677f70807f48a`. Le pic DXGI échantillonné pendant ces essais était de 357,6 Mio pour le processus, après environ 21,3 Mio avant initialisation du modèle. Sur la première scène, les variations se concentrent notamment sur les crêtes et les reflets. Sur la seconde, elles concernent les façades, les fenêtres et la surface du canal. Ces mesures sur images fixes ne prédisent pas le débit en jeu.

<a id="laboratoire"></a>

## Laboratoire hors ligne

Une fois le banc compilé en Release, **PowerShell 7** permet de lancer une série avec le modèle local. Chaque commande crée un nouveau dossier horodaté sous `runs/`. Pour un premier essai, la première commande suffit.

```powershell
.\tools\lab.ps1 -Scene canal -Passes 10
.\tools\lab.ps1 -Scene canal -Passes 100 -Series T2
.\tools\lab.ps1 -Scene canal -Passes 10 -Series T2 -Tone 4 -Structure 5
.\tools\lab.ps1 -Png .\local\photo.png -Passes 10 -Series T2
```

Ouvrir `comparaison.html` dans le dossier créé. Glisser la poignée, avancer avec les flèches ou utiliser Espace pour la lecture à trois images par seconde. A montre l’original, B la sortie, C le comparateur. Ce rapport autonome embarque les images et les mesures, sans appel réseau. Les séries longues produisent des fichiers volumineux. Utiliser `-NoHtml` pour conserver seulement les résultats bruts et les métadonnées. Pour créer un rapport après coup, utiliser `./tools/compare.ps1 -Run <dossier> -Out <nouveau-fichier.html>`.

Le script appelle le banc avec `--passes` et crée un `manifest.json` avec les empreintes des fichiers, la révision Git de travail, la configuration, les valeurs demandées et le nombre d’évaluations terminées. `mesures.csv` indique pour chaque passe l’écart à l’original, l’écart à l’étape précédente, la fraction des composantes RGB hors de [0,1] avant export, le drapeau de réinitialisation et le temps GPU. L’activation de l’historique demande de garder l’état interne du modèle entre évaluations. Le banc n’a pas accès à son contenu.

| Option | Domaine testé par l’interface |
|---|---|
| `-Passes` | 1 à 100 par série |
| `-Series` | `all` par défaut, ou T1 à T4. T1 et T3 répètent l’original. T2 et T4 réinjectent la sortie précédente en RGBA16F. T1 et T2 réinitialisent l’historique à chaque passe. |
| `-Intensity`, `-Tone`, `-Structure` | −10 à 10, valeur initiale 1. Bornes du banc, sans garantie d’effet au-delà de 1. |
| `-Mask`, `-Style` | Masque automatique 0 ou 1, style 0, 1 ou 2 |

### Observations sur les premières séries

Chaque scène a produit 40 évaluations et 44 PNG numérotés avec l’étape initiale de chaque série. Les quatre premières passes coïncident et les dix images traitées de T1 sont identiques dans chaque scène. Un rejeu du canal dans un autre processus a reproduit chaque PNG des quatre séries.

| Scène | Écart moyen RGB à l’original, passe 1 | T2, passe 10 | T3, passe 10 | T4, passe 10 |
|---|---:|---:|---:|---:|
| Canal | 0,02423 | 0,11301 | 0,02453 | 0,11410 |
| Lac | 0,01489 | 0,08358 | 0,01667 | 0,07262 |
| Mire | 0,02077 | 0,10991 | 0,02085 | 0,10528 |

Dans `j2-canal-long`, les dix premières sorties T2 reproduisent exactement la série courte. À la passe 10, les couleurs des façades sont déjà délavées. À 35, des étages se rejoignent et les toits à gauche sont entamés. À 70, les lignes de fenêtres fusionnent en bandes et les reflets se fragmentent. À 100, les maisons ressemblent à une structure continue avec des tours arrondies. L’écart atteint 0,19427. Ce sont des repères visuels sur une scène synthétique, sans seuil universel d’hallucination.

L’intensité 0 donne l’original sur le canal et 0,5 réduit approximativement de moitié l’écart de la première passe. Les dix PNG du canal à intensités 1 et 2 sont identiques, tout comme ceux du lac à 1 et 5. À réglages égaux par ailleurs, une tonalité de 4 ou une structure de 5 changent chacune la première passe du canal. Leur combinaison à la dixième passe donne un écart de 0,40655, avec des reflets cyan et des hautes lumières très fortes. Les styles 1 et 2 et la désactivation du masque ont produit des écarts distincts. Ces observations concernent ce runtime, ces images et cette configuration.
