# Banc d’essai Windows

[Accueil](../README.md) · [Conception](TECHNIQUE.md) · [Corpus J2](CORPUS.md) · [Feuille de route](../ROADMAP.md)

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

Le script `get-ngx.ps1` vérifie les empreintes des cinq fichiers issus de [NVIDIA/DLSS, révision 9981c63](https://github.com/NVIDIA/DLSS/tree/9981c6350dc58c0ce21f024fd65e31e851c31689). Ils restent sous `local/ngx/`. Les fichiers déjà présents sont vérifiés sans téléchargement. Aucun poids de modèle n’est récupéré. Les tests CPU vérifient les PNG et le refus d’un modèle absent ou incorrect. L’option `-GpuTests` ajoute les contrôles de copie et de [gain externe](#gain) sur GPU, sans inférence.

## Une passe avec témoin

L’option `--model` indique le chemin de la DLL à charger. Sans cette option, le banc exécute uniquement le témoin. Pour tester un modèle communautaire, utiliser une DLL x64 nommée `nvngx_dlssnr.dll` compatible avec la [fonctionnalité 18 de NGX sous D3D12](TECHNIQUE.md#modele). Le banc exécute son code sans confirmation. Choisir une source de confiance. L’empreinte SHA-256 et le statut Authenticode consignés dans `run.log` permettent de distinguer les essais.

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

## Banc hors ligne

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

Pour essayer le [réseau rapide](TECHNIQUE.md#reseau) des fichiers de modèle récents, ajouter `--fast 1` à un appel direct de `lens-bench.exe`. Le banc s’arrête avec un message si le fichier ne le contient pas ou si le modèle le refuse. `run.log` note `fast=1`.

### Observations sur les premières séries

Chaque scène a produit 40 évaluations et 44 PNG numérotés avec l’étape initiale de chaque série. La passe 1 est identique dans les quatre séries et les dix images traitées de T1 sont identiques dans chaque scène. Un rejeu du canal dans un autre processus a reproduit chaque PNG des quatre séries.

| Scène | Écart moyen RGB à l’original, passe 1 | T2, passe 10 | T3, passe 10 | T4, passe 10 |
|---|---:|---:|---:|---:|
| Canal | 0,02423 | 0,11301 | 0,02453 | 0,11410 |
| Lac | 0,01489 | 0,08358 | 0,01667 | 0,07262 |
| Mire | 0,02077 | 0,10991 | 0,02085 | 0,10528 |

Dans `j2-canal-long`, les dix premières sorties T2 reproduisent exactement la série courte. À la passe 10, les couleurs des façades sont déjà délavées. À 35, des étages se rejoignent et les toits à gauche sont entamés. À 70, les lignes de fenêtres fusionnent en bandes et les reflets se fragmentent. À 100, les maisons ressemblent à une structure continue avec des tours arrondies. L’écart atteint 0,19427. Ce sont des repères visuels sur une scène synthétique, sans seuil universel d’hallucination.

L’intensité 0 donne l’original sur le canal et 0,5 réduit approximativement de moitié l’écart de la première passe. Les dix PNG du canal à intensités 1 et 2 sont identiques, tout comme ceux du lac à 1 et 5. À réglages égaux par ailleurs, une tonalité de 4 ou une structure de 5 changent chacune la première passe du canal. Leur combinaison à la dixième passe donne un écart de 0,40655, avec des reflets cyan et des hautes lumières très fortes. Les styles 1 et 2 et la désactivation du masque ont produit des écarts distincts. Ces observations concernent ce runtime, ces images et cette configuration.

### Validation sur jeu, photo et mire

Le [rapport du corpus J2](CORPUS.md) donne les sources, les commandes, les six dossiers de mesures et les coordonnées des détails examinés. Le 26 décembre 2026, sur RTX 4090, deux exécutions par image ont produit 240 évaluations. La seconde a reproduit **132 PNG numérotés sur 132** à l’octet près. Les témoins de conversion et les passes 0 coïncident avec les originaux réencodés.

Dans Wesnoth, le compteur de vie « 33/39 » passe sous la moitié de son nombre initial de pixels nettement verts à la passe 7, dans les deux séries avec réinjection. Le texte reste lisible à la passe 10. Sur la photo de Curiosity, le ciel s’assombrit dès la première passe. Sur la mire, le jaune pâlit. Ces observations sur images fixes ne permettent pas de fixer un seuil général d’hallucination.

<a id="gain"></a>

### Gain externe du rendu

Dans [Direct](STUDIO.md#comparer), le gain agit sur la composition affichée et enregistrée en PNG. Les passes suivantes reçoivent le résultat brut du modèle. Le banc `lab.ps1` fournit la référence sans amplification. L’option `-Intensity` règle la force interne du modèle.

Le [shader](../src/blend.hlsl) calcule `original + g × (sortie − original)` en lumière linéaire. Sur une même passe, choisir **0** pour retrouver l’original, **1** pour voir la sortie du modèle et **2** pour doubler l’écart en lumière linéaire. À 2, des composantes peuvent sortir de la plage SDR et être écrêtées dans le PNG.

Le [test GPU de mélange](../tests/blend_tests.cpp) a réussi sur RTX 4090. À 0 et à 1, il compare bit à bit les composantes RGBA16F de deux images opaques avec les résultats attendus, à résolution égale. L’essai distinct à gain 2 vérifie la formule sur deux gris à un niveau près en 8 bits et la conservation des valeurs supérieures à 1 en sortie flottante. Pour rejouer ce contrôle sans charger le modèle, utiliser `-GpuTests` lors de la [compilation](#compiler-et-tester).

Le [test interne d’export du moteur](../tests/studio_tests.cpp) reprend la passe 10 de T2 sur le canal aux gains 0, 1 et 2. Il enregistre les trois PNG sous `runs/studio-gain-*/`, avec le gain dans chaque nom de fichier. Il relit les PNG, compare leurs composantes RGB à l’aperçu et consigne dans `verification.log` les comparaisons avec l’original et la passe sans amplification.

Dans `runs/studio-gain-66512-432112703/`, le gain 0 reproduit les composantes RGB de la source, le gain 1 celles du PNG de référence T2. Le gain 2 change 772 353 composantes par rapport au gain 1. Les trois contrôles ont réussi.
