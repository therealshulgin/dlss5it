# Revue d’intégration de Live · f55fa91

**Priorité au budget GPU.** La même image peut afficher 10 ms dans Live et 18 ms dans le relevé détaillé. Cette différence modifie aussi la décision d’échelle automatique. Les deux autres écarts concernent la sélection de SM86 dans des configurations particulières.

## Reproduction

Sur Windows x64 à la révision `f55fa91`, avec Python, CMake et Visual Studio 2022 C++, exécuter depuis la racine du dépôt

```powershell
python docs/reviews/f55fa91/probes/integration/run.py
```

Le [script](probes/integration/run.py) extrait les lignes de production indiquées dans le code de la révision, puis compile la [sonde](probes/integration/integration.cpp) avec et sans `LENS_DLSSG`. Les fichiers temporaires restent dans `build/review-f55-integration/`. [Résultats enregistrés](evidence/integration-cpu.txt). La sortie zéro confirme la reproduction des comportements actuels, y compris les écarts. Adapter les assertions et les numéros de ligne après correction.

**Portée.** Les durées, les retours de présentation, les inventaires matériels et les capacités du runtime sont simulés sur CPU. Les décisions, le traitement des résultats, le décodage des préférences et la lecture des fichiers INI temporaires emploient le code du projet. Aucune fenêtre, capture WGC ou directe, DLL de modèle, instance NGX ou carte graphique sollicitée. Ces essais ne mesurent ni la latence ni les images visibles.

## I1 · Le coût de la génération manque dans Live et dans l’échelle auto

**Priorité élevée pour les essais de performances.** En mode textures NGX, le MFG adaptatif ou la génération découplée activent une file de sortie spécifique. Le cas adaptatif seul permet de constater l’écart même lorsque le producteur attend la sortie à chaque groupe.

- [studio.cpp, lignes 1032–1048 et 1306–1312](../../../src/studio.cpp#L1032) choisit cette voie. [native_output.hpp, lignes 184–190 et 234–245](../../../src/native_output.hpp#L184) mesure le travail de la file qui interpole et copie les images.
- [studio.cpp, lignes 1511–1513 et 1532–1545](../../../src/studio.cpp#L1511) alimente déjà le contrôleur, la série du p95 et le statut avec le temps du producteur. [Lignes 1597–1600](../../../src/studio.cpp#L1597), la sortie reçoit ensuite le groupe. [Lignes 387–460](../../../src/studio.cpp#L387), la collecte ajoute le coût de sortie à `FrameSample.gpuMs` uniquement. Le [panneau](../../../src/app.cpp#L1205) et le [badge](../../../src/app.cpp#L653) lisent le statut. Le [contrat du contrôleur](../../../src/adaptive_scale.hpp#L6) inclut l’interpolation.

**Contre-épreuve.** Trente groupes ×2 simulés avec présentation acceptée, intervalle de 33,33 ms, cible 60 i/s, plafond 100 %, rendu neuronal synchrone. La sonde applique le calcul du p95 à chaque itération. Les 30 valeurs de chaque série sont constantes.

| Producteur + sortie | Échantillon GPU | Statut et p95 | Échelle demandée |
|---|---:|---:|---:|
| 18 + 0 ms | 18 ms | 18 ms | 87,5 % |
| 10 + 8 ms | 18 ms | 10 ms | 100 % |
| 15 + 3 ms | 18 ms | 15 ms | 87,5 % |
| 10 + 2 ms | 12 ms | 10 ms | 100 % |

**Impact.** Le panneau peut sous-évaluer le travail, y compris dans une comparaison avant et après activation du MFG adaptatif. À coût total identique, la répartition des travaux peut suffire à empêcher une baisse d’échelle.

**Correction proposée.** Transporter avec le groupe son intervalle, son admissibilité au contrôleur et l’éventuel coût neuronal séparé. À la collecte, actualiser une seule fois le budget de travail GPU par source et les indicateurs de l’image terminée. Exclure les présentations refusées du p95 des présentations. Invalider les groupes d’une série précédente lors des réinitialisations. Conserver séparément les temps muraux, car le travail de deux files peut se chevaucher.

## I2 · Le choix SM86 varie avec l’ordre Plug-and-Play à GPU de rendu identique

**Priorité modérée sur les machines mixtes.** [native_fg.cpp, lignes 22–57](../../../src/native_fg.cpp#L22) décide du chargement d’après la première GeForce préférée dans l’inventaire Plug-and-Play. [gpu.cpp, lignes 25–45](../../../src/gpu.cpp#L25) sélectionne la première GeForce préférée dans l’ordre haute performance DXGI. Les deux suivent le même [classement](../../../src/adapter_selection.hpp#L11), avec des ordres d’énumération distincts.

**Contre-épreuve.** Pour deux cartes simulées, avec l’option Ada active et la 4090 choisie par DXGI, le chargement est demandé si la 4090 arrive en tête de Plug-and-Play et ignoré si la 5090 arrive en tête. Lorsque DXGI conserve la 5090, une 4090 en tête de Plug-and-Play déclenche encore la demande. Sans l’option Ada, les deux inventaires commençant par une 4090 donnent bien une absence de demande.

**Impact.** Une installation configurée peut ignorer l’option voulue ou tenter d’initialiser SM86 pour un autre GPU. La preuve concerne la décision préalable au chargement. Elle ne démontre ni l’ordre réel sur une machine donnée ni un succès de l’extension.

**Correction proposée.** Pour la voie textures, décider sur l’identité de l’adaptateur DXGI sélectionné, avant l’initialisation NGX et sous réserve de l’ordre d’amorçage requis par l’extension. Pour Streamline, préserver l’initialisation antérieure à DXGI. En cas d’inventaire ambigu, conserver le moteur standard et expliquer la raison, ou identifier le même périphérique dans les deux étapes avant d’autoriser l’extension.

## I3 · Une configuration SM86 inactive peut limiter ou bloquer le moteur standard

**Priorité modérée en présence d’un INI résiduel.** [native_fg.cpp, lignes 173–192](../../../src/native_fg.cpp#L173) vérifie la configuration avant de déterminer si l’extension est requise et la retourne même lorsque la condition de chargement est fausse. [studio.cpp, lignes 129 et 321](../../../src/studio.cpp#L321) transmet ensuite son plafond à [texture_fg.cpp, ligne 61](../../../src/texture_fg.cpp#L61).

**Contre-épreuve.** Une seule 5090 simulée, aucune extension chargée ou demandée, trois images supplémentaires déclarées dans la sonde. Sans INI ou avec `Enabled=0`, le facteur proposé atteint ×4. Avec `Enabled=1`, `Engine=DLSS` et `MaxGeneratedFrames=1`, il tombe à ×2. La valeur zéro lève `Invalid SM86 configuration` avant tout démarrage du moteur. Le test commence après la vérification du fichier NVIDIA, avec des fonctions factices qui interdiraient tout chargement de DLL.

**Impact.** Des réglages pour un autre GPU peuvent restreindre le choix standard ou rendre indisponible la génération NVIDIA. L’interpolation locale reste distincte. Le [guide](../../DLSS-G.md#L65) documente la formule de limitation pour le kit SM86. Il serait utile de préciser explicitement la portée de l’INI hors de ce kit.

**Correction proposée.** Si l’extension est absente du processus et non demandée pour l’adaptateur, renvoyer les paramètres neutres avant de valider son plafond. Si elle est requise ou déjà active, conserver la validation stricte et le plafond du mod. Tester aussi le cas où elle reste résidente lors d’une réinitialisation.

## Contrôle des préférences

Le même profil produit un contenu version 8 identique octet par octet dans les deux compilations. Le facteur local ×4 et le budget de 20 ms survivent au décodage. La demande native ×6 et ses options adaptative et parallèle reviennent aux valeurs de démarrage. Ce contrôle porte sur le [codec des préférences](../../../src/preferences.hpp), sans lancer l’interface.
