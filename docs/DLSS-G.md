# DLSS5IT · Génération NVIDIA en sortie de Live

**Option expérimentale de DLSS5IT 1.7 pour Windows 11 x64.** L’[archive publique](../README.md#nvidia-frame-generation) propose la génération NVIDIA à la place de [FSR 3.1 FG](FSR-FG.md) pour la session en cours. Elle ne contient ni le modèle neuronal, ni la DLL de génération NVIDIA, ni l’extension communautaire SM86.

Pour la [configuration NVIDIA standard](STUDIO.md#installer-dlss-g-en-option), conserver le modèle dans `local\model\nvngx_dlssnr.dll` et copier uniquement `bin\x64\nvngx_dlssg.dll` du [SDK Streamline 2.14.16](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16) dans `local\streamline-2.14.16\bin\x64\` sous le dossier de l’application. DLSS5IT vérifie sa signature Authenticode au démarrage. Aucun composant de génération n’est installé dans le jeu.

**[THE FINALS avec le jeu au premier plan](VALIDATION.md#finals-hud).** Live confie les intermédiaires à [NGX D3D12](https://github.com/NVIDIA/DLSS/blob/9981c6350dc58c0ce21f024fd65e31e851c31689/include/nvsdk_ngx_helpers_dlssg_d3d.h) et les présente dans sa propre fenêtre. Le [premier essai à 2×](VALIDATION.md#finals-x2) utilisait SM86. Sur un écran 60 Hz, essayer une passe à 50 % et la génération coupée comme référence. Pour privilégier les images réelles, essayer les deux options ci-dessous en budget automatique. Pour augmenter le débit des envois, essayer 2× fixe avec génération découplée.

Les kits R2 et R3 décrits ci-dessous sont des archives de test distinctes du ZIP public. Leurs diagnostics utilisent Streamline. Leurs compteurs et leur contrainte de focus concernent ce chemin historique. Le nouveau chemin sur textures reste à vérifier sur la RTX 3080 Laptop.

## Direct · Deux réglages indépendants

Dans **DLSS5IT 1.7**, ouvrir **Direct → Génération d’images** (*Live → Frame generation*), choisir **NVIDIA DLSS-G**, puis **Facteur → 2×**. La mention **SM86** signale que l’extension communautaire est chargée. Les facteurs proposés dépendent du moteur et du matériel. La version 1.6 réunissait ces choix dans le menu **Rendu → Génération d’images**.

Sur une scène animée, vérifier le dernier envoi. À **1×**, seule l’image réelle est partie vers DXGI. À **2×**, une image intermédiaire l’accompagne. Vérifier également le nom du moteur. Une pause de la génération NVIDIA ne change pas le moteur sélectionné.

Dans la version 1.7, [Direct](STUDIO.md#moteurs) choisit [**AMD FSR 3.1**](FSR-FG.md) à 2× par défaut à la première ouverture et après réinitialisation. Si FSR est indisponible, la génération reste **Désactivée**. Seule une sélection explicite active **NVIDIA DLSS-G** pour la session. Les [profils](PROFILS.md) conservent le choix FSR ou Désactivée. Le générateur **GPU local** reste disponible dans une compilation avec `-LocalFG`.

Dans **Rendu**, les deux options suivantes sont désactivées au départ et limitées à la session.

- **MFG adaptatif** transforme le facteur en plafond. [La politique de DLSS5IT](../src/native_cadence.hpp) estime le temps de production à partir de la durée du traitement et du rythme de la source corrigé des captures manquées. Elle exclut l’attente de la sortie précédente. En régime normal, le passage à un palier supérieur exige trois observations concordantes, la baisse en exige deux. Le mouvement, le coût des intermédiaires et le délai restant peuvent réduire immédiatement le facteur jusqu’à 1×. Après 1×, la prochaine paire active réamorce NGX sans diffuser d’intermédiaire périmé. Le champ `dynamic=0` du pilote est compatible avec cette commande applicative. Si une ancienne mesure de coût suffit à maintenir le facteur à 1×, la sortie réessaie à 2× après 500 ms de cadence source admissible. Elle espace les essais jusqu’à 4 s en doublant le délai à chaque surcharge persistante. Le mouvement rapide, une cadence déjà saturée ou un budget insuffisant empêchent cet essai.
- **Génération découplée** confie NGX et la présentation à [un second thread et une file D3D12 dédiée](../src/native_output.hpp). Le producteur copie la couleur, les vecteurs et la profondeur, puis attend la fin de la copie avant le transfert. Un seul groupe peut être en cours. En adaptatif et aux facteurs fixes 3× à 6×, la prochaine acquisition vise une avance de 2 à 8 ms sur la présentation réelle prévue. Le 2× fixe suit la cadence décrite ci-dessous. Le producteur peut préparer l’image suivante pendant les envois. Il récupère les textures après la fin du groupe. Ce réglage fonctionne à facteur fixe aussi. **Rendu découplé** reste indépendant.
- **Budget MFG** désactivé laisse le mode adaptatif calculer un délai cible plafonné à 95 ms. Activé, il accepte 8 à 100 ms. Le décompte va de l’acquisition au début du `Present` réel. Si le temps vient à manquer, la sortie écourte les intermédiaires et conserve l’image réelle. Le calcul déjà engagé peut dépasser la cible. Un changement de budget pendant une paire NVIDIA prend effet au groupe suivant. Une fermeture, un gel ou un changement de cible peut toujours interrompre le groupe en cours.

**Protection du HUD.** Chaque groupe conserve ses propres rectangles. Après l’interpolation, la [copie D3D12](../src/blend.cpp) rétablit ces zones depuis l’image réelle courante sur chaque intermédiaire avant la présentation et la lecture de contrôle. Les deux sorties NGX utilisent les mêmes limites de pixels. Cette copie conserve le décor et les éventuels éléments animés du rectangle à la cadence de la source.

**Coût et interruptions.** Le [suivi GPU](../src/frame_costs.hpp) additionne le travail du rendu et celui de la sortie une seule fois par réelle acceptée. Une erreur en cours de génération conserve les envois déjà acceptés dans un relevé interrompu. Ce groupe reste hors du p95 et du réglage automatique d’échelle.

### 2× fixe et génération découplée

DLSS5IT espace les acquisitions de deux périodes d’écran. Lorsque les intervalles horodatés de la capture Windows suivent un, deux ou trois rafraîchissements à 8 % près, il rapproche progressivement la capture du milieu de la période. La correction est limitée à un huitième de période par paire. La capture GPU partagée conserve sa propre horloge. Si les statistiques de présentation indiquent que les deux derniers identifiants restent à observer, la nouvelle acquisition peut attendre au plus un rafraîchissement supplémentaire. Les attentes avant acquisition sont exclues du délai après acquisition.

Les deux présentations utilisent `Present(1, 0)`. La synchronisation verticale cadence les images. Pour limiter les appels rapprochés, la sortie attend au moins une demi-période avant le réel, ramenée à un quart si DXGI a déjà signalé le réel précédent avant l’envoi de l’intermédiaire. Cette durée sépare les appels CPU. Pour vérifier le rythme rapporté par Windows, utiliser les numéros de rafraîchissement du banc.

### Délai et mouvements rapides

En adaptatif, le détecteur compare deux captures brutes sur 4 096 points. Le score de coupure compare les moyennes de 256 zones. L’activité mesure la moyenne des différences absolues maximales entre composantes RVB par point. Elle repère notamment les textures dont les variations se compensent dans une même zone. Le calcul utilise les mêmes lectures, avec le détecteur par blocs ou Optical Flow.

- Dès 0,040 de changement ou 0,085 d’activité, DLSS5IT conserve uniquement l’image réelle. La protection reste active jusqu’à deux observations consécutives sous 0,025 et 0,055. Sans pointe préalable, un mouvement modéré limite le facteur à 2×. La détection des coupures reste à 0,16.
- Si le rendu spatial peut se passer des vecteurs et du score, DLSS5IT enregistre leur calcul dans la liste de commandes de la dernière passe. Il lit le résultat après la même clôture GPU, avant le choix du facteur. Une coupure réinitialise alors l’historique de génération. L’analyse reste séparée avec le mode temporel, les vecteurs du modèle, la stabilisation, Optical Flow, Half Rate ou le rendu neuronal découplé.
- Dans la file de sortie, chaque interpolation destinée à l’écran et sa copie vers DXGI partagent désormais une soumission. Le contrôle de fin avant `Present` reste en place. Le facteur fixe ignore les seuils de protection adaptative.

### Reproduire les essais du banc

Utiliser la version instrumentée avec le modèle et les bibliothèques dans le dossier du banc. Remplacer les deux valeurs entre chevrons par le PID et le HWND décimal de la fenêtre plein écran. Garder le jeu au premier plan. Rester immobile les cinq premières secondes puis bouger après `motion=START`.

```text
native-fg-focus.exe --external <pid> <hwnd> game --textures --half-scale --6x --moving --adaptive --parallel
native-fg-focus.exe --external <pid> <hwnd> game --textures --half-scale --2x --moving --parallel
native-fg-focus.exe --external <pid> <hwnd> game --textures --half-scale --2x --moving
```

Remplacer `--half-scale` par `--two-thirds` pour 1440p interne sur une source 4K. Omettre les deux pour la taille native. Avec `--adaptive`, ajouter par exemple `--budget-ms 35` pour essayer une limite. Le banc accepte `--passes 1` à `--passes 6`. Le 6× demande un runtime qui l’autorise. Comparer les groupes planifiés (`plan_*x`) et effectivement envoyés (`sent_*x`), les intermédiaires acceptés (`generated`) et les intermédiaires écartés (`trimmed`). Un passage intégral à 1× est possible et ne valide aucune interpolation. Par défaut, le banc exige une interpolation effective. Pour vérifier le repli, utiliser `--adaptive --parallel --passes 3 --budget-ms 20 --expect-1x` en 4K. Dans ce cas, il exige que toutes les entrées soient planifiées et envoyées à 1×. Voir les rapports [2× fixe](VALIDATION.md#finals-x2) et [adaptatif](VALIDATION.md#finals-motion).

Le banc rapporte la part des présentations réelles strictement sous 20 ms (`under20_pct`), la médiane et le p95 à 1× et après interpolation. Les séries adaptatives échouent si un groupe rapide reçoit un intermédiaire. `fast_n` utilise le même seuil de changement sur les deux versions. `texture_fast_n` compte les déclenchements dus à la seule activité. `motion_batched` compte les analyses groupées, dont le temps GPU est inclus dans le total et ne possède plus de chronométrage isolé. Le temps de copie de sortie inclut l’attente de l’interpolation groupée. Les temps d’attente et les temps GPU se chevauchent.

En **2× fixe découplé**, chaque groupe mesuré doit provenir du thread de sortie et fournir exactement un intermédiaire accepté et un réel accepté. Le banc vérifie que le délai avant le premier envoi (`x2_first`) et l’intervalle entre les deux appels (`x2_gap`) reconstituent le délai après acquisition. `x2_return` inclut aussi le temps passé dans le dernier `Present`. `late_capture_n` indique combien de captures ont attendu après la fin du groupe précédent. Une telle attente peut remplacer le chevauchement lorsque le rendu est rapide.

Les sondes comparent les identifiants attribués par `GetLastPresentCount` aux relevés ponctuels de `GetFrameStatistics` dans le même intervalle. `x2_observed_pairs_n` exige les deux identifiants distincts d’une paire. `x2_adjacent_refresh_n` exige aussi deux valeurs de `PresentRefreshCount` consécutives dans l’ordre intermédiaire puis réel. Les compteurs `x2_adjacent_refresh_under20_distinct_n` et `x2_adjacent_refresh_return_under20_distinct_n` demandent en plus des lignes distinctes et un délai inférieur à 20 ms, respectivement au début et au retour de l’appel réel. Une absence peut résulter de la fréquence des sondes. L’écart d’identifiants ne mesure pas directement la taille de la file. Le contrôle de pixels compare une ligne centrale de 512 pixels aux deux images réelles et ne quantifie ni la qualité globale ni le balayage physique. Le banc recueille aussi les observations du groupe à 1× qui réamorce NGX après une coupure. Elles peuvent compléter ou invalider une association précédente sans ajouter de paire à 2×.

**Validation de `--moving`.** Le [banc](../tests/native_fg_metrics.hpp) sépare les cinq premières secondes de calibration des 25 secondes suivantes. `generated_counts_ok` rend compte des envois. `motion_ok` exige que le p95 du changement après calibration dépasse celui du repos. `pixels_ok` exige au moins une différence minimale moyenne d’un niveau RVB après calibration. À facteur fixe, chaque groupe de cette période doit aussi avoir un échantillon de lignes distinctes. Les groupes partiels en adaptatif peuvent être dépourvus de lignes exploitables. Vérifier `post_interpolated`, `post_sampled_linesets`, `post_distinct_sets` et `post_min_diff_ge_1`. Le témoin volontaire à 1× demande du mouvement, sans comparaison d’intermédiaires. Le verdict ne garantit pas un mouvement continu.

## Kit R3 · Essai combiné de 2× à 6×

**[Résultat sur la RTX 3080 Laptop](VALIDATION.md#r3-3080).** La mire, le partage GPU et la capture Windows confirment tous les facteurs fixes de 2× à 6× avec SM86. Sur Orbit en 960 × 540 avec une passe DLSS5, commencer à **4×**. Ce palier conserve 30 inférences/s pour environ 120 présentations signalées/s. Le 6× atteint le même débit avec 20 inférences/s. Vérifier la qualité, la latence et la cadence dans le jeu visé.

Sur le portable, fermer DLSS5IT puis extraire la mise à jour `DLSS5IT-6x-R3-update.zip` directement dans le dossier `SM86` du kit précédent. Sauvegarder les éventuels réglages personnalisés avant de remplacer les sept fichiers. Pour repartir de zéro, utiliser le kit complet `DLSS5IT-6x-R3-SM86.zip` dans un dossier séparé. Ajouter le modèle privé dans `SM86/local/model/nvngx_dlssnr.dll`. Les deux archives en sont dépourvues.

**Double-cliquer sur `native-fg-live.exe`**, garder les fenêtres de test au premier plan et attendre le bilan. L’option `--report-only` supprime la boîte finale pour les tests automatisés. Lire [les instructions du kit](kit-6x.txt) pour les détails. Les rapports R2 restent intacts.

| Série | Entrée | Mesure |
|---|---|---|
| Mire seule | D3D12, sans modèle privé | 20 images de chauffe et 90 mesures par facteur disponible |
| Live, partage GPU | Orbit à 30 images/s visées en 960 × 540 | Une passe DLSS5 par nouvelle image. Témoin de 30 images sans génération, puis 60 images distinctes au minimum par facteur après 15 images de chauffe |
| Live, capture Windows | Même fenêtre Orbit, via Windows Graphics Capture | Même protocole après fermeture et réouverture de la sortie |

Le [banc combiné](../tests/native_fg_live.cpp) utilise la même bibliothèque Studio et le même adaptateur NGX que l’application. Il attend la fin du processus de mire avant de lancer Live et coupe l’interpolation locale. En l’absence du modèle, la mire fonctionne seule et Live indique `missing_model`.

Le rapport `diagnostic-6x.txt` réunit les trois séries. Le fichier `diagnostic-mire-6x.txt` conserve le détail de la première. R3 configure `MaxGeneratedFrames=5` pour autoriser cinq images supplémentaires. La valeur `runtime_extra_max` vient du SDK, avant application du plafond de configuration. Le maximum proposé vaut `1 + min(5, runtime_extra_max, MaxGeneratedFrames)`. Chaque facteur fixe est évalué séparément. `dynamic=0` concerne le MFG dynamique.

- `SKIPPED` indique un essai omis. Les motifs `runtime_limit` et `sm86_limit` distinguent les plafonds.
- `CONFIRMED` exige au moins 90 % de présentations au facteur exact parmi les entrées soumises, des totaux cohérents et aucune erreur de présentation comptabilisée. En Live, le test exige aussi une inférence au minimum par image distincte en moyenne et la soumission à DLSS-G d’au moins 90 % de ces images.
- `SUITE_RESULT=AVAILABLE_MODES_CONFIRMED` porte sur les seuls facteurs proposés. Vérifier `live_6x_both=1` pour conclure à 6× sur les deux captures. Les compteurs Streamline ne prouvent ni le nombre d’images visibles sur la dalle ni le moteur choisi par un mod. Conserver également le journal SM86.

Le [script de préparation local](../tools/package-fg-6x.ps1) exige l’archive communautaire R2 d’origine et les builds Release de production et de test ci-dessous. Il vérifie les empreintes des fichiers. Les archives privées restent dans `build/`.

## Essai sur une GeForce RTX 30 ou 3080 Laptop

La [matrice NVIDIA](https://www.nvidia.com/en-us/geforce/technologies/dlss/) réserve officiellement le Frame Generation aux GeForce RTX 40 et 50. Une RTX 30 peut servir au rendu de DLSS5IT. La compatibilité de son modèle DLSS5 et celle du générateur d’images se vérifient séparément. Sur un portable hybride, le sélecteur ignore le GPU intégré Intel ou AMD et accepte la 3080 Laptop. En présence de plusieurs GeForce, les RTX 40 et suivantes restent prioritaires. Le rapport identifie la carte retenue.

La voie communautaire est expérimentale. Le [rapport Live sur RTX 3080 Laptop](VALIDATION.md#r3-3080) confirme l’usage de [dlssg_for_sm86](https://github.com/sdli1995/dlssg_for_sm86/blob/main/README.en.md) avec le modèle réel. Le [script de préparation](../tools/package-fg-test.ps1) crée `build/DLSS5IT-FG-RTX30.zip` à partir des deux compilations ci-dessous. Il inclut les bibliothèques de production du SDK vérifié et leurs licences. Le mod et le modèle privé sont exclus.

1. Décompresser le ZIP dans un nouveau dossier accessible en écriture. Lancer `native-fg-tests.exe` par double-clic. Si la mire apparaît, la laisser au premier plan. Le diagnostic teste directement la sortie D3D12 sans jeu, capture du bureau ou modèle neuronal. Le résultat reste à l’écran jusqu’à validation, même si la carte est refusée avant la mire. Le programme réécrit `diagnostic-dlssg.txt` dans son propre dossier. Conserver cette première copie pour le témoin officiel.
2. Pour l’essai communautaire hors ligne, décompresser une seconde copie du ZIP dans un autre dossier réservé à DLSS5IT. Si vous faites confiance à l’extension, y placer les trois éléments du projet SM86 à côté des exécutables, soit `version.dll`, `dlssg_sm86.ini` et le dossier complet `dlssg_sm86/`. Aucun fichier à placer dans les jeux, les dossiers Windows ou le SDK Streamline. L’extension exécute du code tiers dans le processus. Pour revenir au témoin, fermer l’application et ouvrir la première copie.
3. Dans les [réglages du projet](https://github.com/sdli1995/dlssg_for_sm86/blob/main/dlssg_sm86.ini), utiliser `Enabled=1` sous `[General]`, puis `Engine=DLSS` et `MaxGeneratedFrames=1` sous `[FrameGeneration]`. Relancer le diagnostic dans la seconde copie. Comparer les deux rapports et vérifier le moteur indiqué par le journal du mod.
4. Si le test passe, ajouter son propre `local/model/nvngx_dlssnr.dll` à la seconde copie pour essayer Live. Vérifier la commande **SM86 DLSS-G 2×** et les compteurs. Le facteur proposé reste borné par la configuration et le maximum déclaré par Streamline. Aucun réglage ne transforme un refus matériel en succès.

Le champ `sm86_config` indique la configuration activée et `sm86_backend` la présence du module dans le processus. Ni l’un ni l’autre ne démontre à lui seul que le moteur a généré des images. Le résultat `EXTRA_PRESENTS` exige au moins 81 mesures sur 90 au facteur demandé après chauffe pour chaque palier testé, sans erreur DXGI ou Streamline, avec un total cohérent. Il ne prouve pas l’identité du moteur derrière un mod. `UNAVAILABLE` précise le motif d’indisponibilité. `INCONCLUSIVE` couvre notamment la perte de focus ou un débit insuffisant. Sous **Direct**, le survol de **DLSS-G indisponible** donne le motif du refus. Dans les anciens kits et la 1.6 publiée, l’interpolation locale reste accessible.

### Premier essai sur le portable et diagnostic R2

**Résultat R2.** Sur la 3080 Laptop, le témoin reste refusé. Avec SM86, les trois modules sont présents et Streamline signale 180 présentations pour 90 entrées sans erreur. Conserver le journal `dlssg_sm86/logs/dlssg_sm86.log` de la session avant de relancer le mod. Le test limite la demande à une seule image intermédiaire.

Sur la RTX 3080 Laptop de 8 Go, pilote 32.0.16.2124, les deux premiers rapports indiquent `DLSS-G support: Result::eErrorNoSupportedAdapterFound (6)`. La version avec SM86 a lu la configuration pour une image supplémentaire. Aucun journal du mod n’a été trouvé. Le premier diagnostic relevait `sm86_backend=0` après la fermeture de Streamline en cas de refus. Ces résultats ne permettent pas de conclure sur l’initialisation du mod. Ni la mire ni la mesure de cadence n’ont commencé.

Le diagnostic R2 initialise Streamline avant sa première requête DXGI. Pour décider du chargement facultatif de SM86, il utilise l’inventaire Plug-and-Play des cartes présentes. DXGI choisit ensuite le GPU de rendu. L’appel de contrôle par périphérique reste obligatoire, conformément au [guide NVIDIA](https://github.com/NVIDIA-RTX/Streamline/blob/v2.14.16/docs/ProgrammingGuideDLSS_G.md). Le panneau Live garde son propre démarrage D3D11.

| Champ du rapport R2 | Interprétation |
|---|---|
| `hags` | État de la planification matérielle Windows sur le GPU D3D12. `unknown` indique une lecture impossible. Aucune modification du système. |
| `sm86_loader`, `sm86_backend`, `sl_dlssg_module` | Présence de la DLL locale `version.dll`, du module SM86 et du plugin Streamline au relevé avant fermeture du SDK lorsqu’il est initialisé. |
| `requirements` | Réponse du SDK à la demande des prérequis. Les versions détectées et minimales sont indiquées si disponibles. |
| `sm86_log` | État du fichier `dlssg_sm86/logs/dlssg_sm86.log` dans le kit communautaire. Il peut dater d’un essai précédent. |

Pour reprendre un essai du premier kit, remplacer uniquement `native-fg-tests.exe` dans le dossier du témoin ou dans `SM86/`, puis relancer le diagnostic. Commencer par la copie SM86. Pour automatiser le même test sans boîte de résultat, utiliser `native-fg-tests.exe --report-only`. La mire reste visible si la génération est disponible. Les codes de sortie sont 0 pour un succès, 1 pour un essai non concluant ou une erreur de fichier, 2 pour des arguments invalides et 3 pour une indisponibilité.

## Sélection de SM86

- En mode textures, DLSS5IT utilise l’adaptateur réellement choisi par DXGI, avant de créer le périphérique D3D12. Si le kit est activé, SM86 est demandé sur RTX 30 et sur RTX 40 avec `DLSS5IT_SM86_ADA=1`. Un autre GPU présent dans le PC ne déclenche pas l’extension à sa place.
- Le diagnostic Streamline doit démarrer avant DXGI. Quand les cartes admissibles de l’inventaire Plug-and-Play ne conduisent pas toutes au même choix, il démarre en mode standard et signale l’ambiguïté.
- Si l’extension n’est ni demandée ni chargée, un ancien `dlssg_sm86.ini` ne réduit pas le plafond et ses réglages de génération ne bloquent pas le moteur standard. Le diagnostic distingue `sm86_config` sur disque et `sm86_applied` au démarrage. Si l’extension est demandée ou son module déjà résident, un INI actif doit choisir `Engine=DLSS` et `MaxGeneratedFrames` entre 1 et 5. Fermer puis relancer l’application après modification du kit.

## Essayer la sortie

**Ancien kit de test R2 sur le portable.** Utiliser le dossier `SM86/` du kit complet R2. Si seul `native-fg-tests.exe` a été remplacé dans le premier kit, fermer DLSS5IT et mettre à jour ensemble `DLSS5IT.exe` et `lens-nvngx.dll` depuis `DLSS5IT-Live-R2.zip`. Conserver l’extension et ajouter le modèle privé dans `local/model/nvngx_dlssnr.dll`. Lancer l’application depuis ce dossier. Le sélecteur indique **SM86 DLSS-G 2×** quand le module est détecté. Le journal `local/cache/studio-*.log` indique l’état du module et les capacités relevées au démarrage de Live.

1. Lancer `DLSS5IT.exe` dans le dossier extrait ou `build/FG-Local/Release/DLSS5IT.exe` pour la compilation CMake ci-dessous. Utiliser une animation qui continue en arrière-plan. Pour une première vérification, lancer `DLSS5IT-Source.exe` du même dossier et appuyer sur **R** dans sa fenêtre.
2. Sélectionner la fenêtre source dans **Direct**, activer l’effet et ouvrir la sortie. Garder une passe et désactiver la comparaison, le gel et la boucle.
3. Choisir **NVIDIA DLSS-G** à **2×** dans **Génération d’images** (*Frame generation*). Revenir au jeu et garder le clavier dans sa fenêtre.
4. Vérifier le moteur, le facteur et les envois DXGI par rapport aux entrées. Une source animée et deux images exploitables sont nécessaires. La sélection native vaut pour la session en cours.

**Essai facultatif sur RTX 40 avec SM86.** Utiliser une copie séparée avec l’extension de confiance et le modèle privé, selon la disposition du kit R3. Le lancer depuis ce dossier dans une nouvelle session PowerShell. Le processus enfant hérite de l’option. Fermer cette session après l’essai. Le chemin standard reste disponible depuis le dossier sans extension.

```powershell
$env:DLSS5IT_SM86_ADA = '1'
.\DLSS5IT.exe
```

Le panneau indique **SM86** quand le module est chargé. Les facteurs possibles sont bornés par NGX, la configuration du mod et le maximum 6× de l’interface. Dans la 1.6 publiée, le choix **Auto** de l’interpolateur GPU local reste distinct du **MFG adaptatif** NVIDIA. Dans la version 1.7, seul NVIDIA propose ce réglage adaptatif. Les moteurs AMD et NVIDIA sont exclusifs.

## Témoin Streamline · matériel et mesures sans mod

Windows 11 x64, GeForce RTX 4090, pilote 621.01, écran 60 Hz. Le runtime [NVIDIA Streamline 2.14.16](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16) signale une image intermédiaire au maximum, le MFG dynamique indisponible et un minimum de 100 pixels par axe. Le sélecteur affiche les facteurs fixes de 2× à `min(6, 1 + numFramesToGenerateMax)`. Seul **2×** a été validé. La version signée de `nvngx_dlssg.dll` fournie localement, 310.9.16.0, est identique à celle du SDK.

Les compteurs proviennent de `slDLSSGGetState` sur le thread qui appelle `Present`. Les fenêtres de mesure excluent le démarrage. La mire isolée présente chaque image à Streamline, y compris sans focus. Le moteur Live suspend volontairement les appels de génération quand la sortie perd le focus.

| Essai | Images source | Présentations signalées par NVIDIA |
|---|---:|---:|
| Mire D3D12 au premier plan, 960 × 540 | 90 | 180 |
| Même mire en arrière-plan | 90 | 90 |
| Orbit et modèle réel, partage GPU, 960 × 540 | 60 | 120 |
| Orbit et modèle réel, capture Windows, 960 × 540 | 60 | 120 |
| Orbit et modèle réel, partage GPU, 1 920 × 1 080 | 60 | 120 |
| Orbit et modèle réel, capture Windows, 1 920 × 1 080 | 60 | 120 |

Orbit fournit environ 30 images/s. Le test Live vérifie une passe neuronale, aucune interpolation locale, une fermeture avec DLSS-G actif, une réouverture puis une désactivation et une reprise avec l’échelle auto plafonnée à 67 %. En phase désactivée et après retour du focus à la source, 30 inférences sur 30 captures distinctes progressent sans soumission à DLSS-G. Le compteur de **Statistiques** suit les appels acceptés de l’application à DXGI. Les présentations supplémentaires signalées par NVIDIA ont leur propre compteur. Ni l’un ni l’autre ne mesure le balayage de l’écran ou la latence manette-écran.

Les interruptions de plus de 100 ms lors de certains changements de mode ont provoqué une réinitialisation de la cadence par Streamline. Les résultats après stabilisation ne décrivent donc pas la fluidité de ces transitions. Dans le kit de test historique, un démarrage de contrôle sans le dossier Streamline a validé l’ouverture du panneau et la sélection du 6× local. Le motif d’indisponibilité de DLSS-G figurait dans le journal.

## Compiler et reproduire

Partir du [projet configuré](../README.md) avec MSVC 2022, NGX, Dear ImGui et le modèle privé `local/model/nvngx_dlssnr.dll`. Le script [get-streamline.ps1](../tools/get-streamline.ps1) vérifie le SHA-256 de l’archive NVIDIA, puis chaque fichier extrait. Ajouter `-Offline` si l’archive est déjà dans `local/streamline-2.14.16`. La commande `.\tools\build.ps1 -Studio -DlssG -Config Release` exécute ce script avant la compilation. Depuis la 1.7, `-Studio` prépare aussi FSR par défaut. Ajouter `-Fsr:$false` pour une compilation NVIDIA sans FSR. L’application ne télécharge rien au démarrage. Les bibliothèques restent hors Git. Pour séparer les compilations de production et de test, procéder ainsi.

```powershell
.\tools\get-ngx.ps1
.\tools\get-streamline.ps1
$flags = @('-G','Visual Studio 17 2022','-A','x64','-DLENS_NGX=ON','-DLENS_STUDIO=ON','-DLENS_DLSSG=ON')
cmake -S . -B build/FG-Local @flags -DBUILD_TESTING=OFF
cmake --build build/FG-Local --config Release --parallel 4
cmake -S . -B build/FG-Tests @flags -DBUILD_TESTING=ON
cmake --build build/FG-Tests --config Release --parallel 4
ctest --test-dir build/FG-Tests -C Release --output-on-failure
```

La machine de développement inclut aussi `-DLENS_OPTICAL=ON -DLENS_RESHADE=ON -DLENS_VULKAN=ON` avec leurs dépendances installées. Les [tests de régression sur textures et du moteur Live](VALIDATION.md#correctifs-f55fa91) peuvent s’exécuter sans fenêtre. Les contrôles graphiques suivants demandent un bureau interactif libre. Ils restent séparés de CTest. La première commande interroge uniquement la carte.

```powershell
$bin = "$PWD/build/FG-Tests/Release"
$sl = "$PWD/local/streamline-2.14.16/bin/x64"
& "$bin/native-fg-tests.exe" $sl
& "$bin/texture-fg-tests.exe" $sl
& "$bin/native-fg-tests.exe" $sl --foreground
& "$bin/native-fg-tests.exe" $sl --background
& "$bin/native-fg-live.exe" "$PWD" "$bin/DLSS5IT-Source.exe" --1080p
& "$bin/native-fg-live.exe" "$PWD" "$bin/DLSS5IT-Source.exe" --wgc --1080p
```

L’option `--1080p` agrandit la mire de 960 × 540 à 1 920 × 1 080. Le partage GPU republie sa texture pendant le redimensionnement. La capture Windows peut assurer la transition. Le test attend la reconnexion, puis exige que le chemin demandé reste actif durant toute la mesure. Définir `$env:DLSS5IT_SL_LOG = '1'` avant le lancement pour obtenir les messages détaillés de Streamline.

### Reproduire le test de focus sur Ada avec SM86

Le [banc de focus](../tests/native_fg_focus.cpp) demande un bureau disponible. Il ouvre Gate Run D3D12 sur l’écran principal en plein écran sans bordure et alterne le focus entre ce jeu de test et la sortie. Échap interrompt l’essai. L’application habituelle ne reprend jamais le focus automatiquement.

1. Extraire une copie privée du kit R3 dans `runs/focus/SM86` avec le moteur embarqué et `MaxGeneratedFrames=5`. Ajouter le modèle privé dans `runs/focus/SM86/local/model/nvngx_dlssnr.dll`.
2. Depuis la racine du dépôt, après la compilation **FG-Tests**, copier les binaires de test ci-dessous. Le dossier `Game` doit être neuf et ne contenir que Gate Run. La version d’origine du kit ne contient pas ce banc.
3. Exécuter les essais un à un dans une nouvelle session PowerShell. Avec `--textures`, le banc utilise le même chemin que le panneau Live. Sans cette option, il mesure le témoin Streamline. Le commutateur `--control` reproduit la suspension sur perte de focus de cette ancienne version.

```powershell
$bin = "$PWD/build/FG-Tests/Release"
$trial = "$PWD/runs/focus/SM86"
$game = "$PWD/runs/focus/Game/GateRun12.exe"
New-Item -ItemType Directory -Path "$PWD/runs/focus/Game" -ErrorAction Stop | Out-Null
Copy-Item "$bin/GateRun12.exe" $game
Copy-Item "$bin/texture-fg-tests.exe","$bin/native-fg-focus.exe","$bin/native-fg-tests.exe","$bin/lens-nvngx.dll" $trial
Push-Location $trial
try {
    $env:DLSS5IT_TEST_SM86_ADA = '1'
    $env:DLSS5IT_SL_LOG = '1'
    .\texture-fg-tests.exe
    .\native-fg-focus.exe $game --window --half-scale --textures --6x
    .\native-fg-tests.exe --report-only
    .\native-fg-tests.exe "$trial/local/streamline-2.14.16/bin/x64" --background *> ../pattern-background.log
    .\native-fg-focus.exe $game *> ../monitor-all.log
    .\native-fg-focus.exe $game --window *> ../window-all.log
    .\native-fg-focus.exe $game --6x --control *> ../monitor-control.log
    .\native-fg-focus.exe $game --6x *> ../monitor-repeat.log
} finally {
    Remove-Item Env:DLSS5IT_TEST_SM86_ADA,Env:DLSS5IT_SL_LOG -ErrorAction SilentlyContinue
    Pop-Location
}
```

Pour le témoin Streamline, lire les lignes `factor=` et le journal SM86 du processus correspondant. Le banc exige que le jeu ait réellement le focus pendant la phase `game`. Il maintient les soumissions uniquement pour ce jeu et cette sortie plein écran. `ONE_TO_ONE` indique une présentation par soumission, `GENERATED` confirme le facteur et `APP_PAUSED` indique que le témoin a interrompu les soumissions. Un test terminé avec succès peut donc constater une absence de génération en jeu. `--window` choisit la capture de fenêtre utilisée en diffusion, sans lancer de client distant.

### Mesurer un jeu déjà ouvert

Le même banc accepte une fenêtre plein écran sans bordure sur son moniteur. Lancer le jeu normalement, choisir une scène autorisée et relever le PID dans le Gestionnaire des tâches. Conserver les dossiers et les deux variables d’environnement de test de la procédure précédente. Le mode externe utilise exclusivement la capture Windows de la fenêtre. Il vérifie son appartenance au processus et ne lance, ne déplace ni ne ferme le jeu.

```powershell
$gameProcess = Get-Process -Id (Read-Host 'PID du jeu')
$gameWindow = $gameProcess.MainWindowHandle.ToInt64()
$probe = "$trial/native-fg-focus.exe"
& $probe --external $gameProcess.Id $gameWindow game
& $probe --external $gameProcess.Id $gameWindow output
& $probe --external $gameProcess.Id $gameWindow game --textures --half-scale
& $probe --external $gameProcess.Id $gameWindow game --textures --half-scale --6x --moving
```

Effectuer les commandes séparément. Pour `game`, revenir au jeu et garder son focus. Pour `output`, activer la fenêtre de test. Si le banc propose **Ctrl + Maj + F8**, ce raccourci active sa sortie depuis le jeu pendant l’attente uniquement. Ajouter `--half-scale` pour diviser par deux chaque axe du calcul neuronal en gardant la sortie à la taille initiale. Sur un écran 4K, cela correspond à 1 920 × 1 080 internes. Pour `--moving`, choisir `--6x` ou `--2x`. Rester immobile les cinq premières secondes puis bouger à l’indication `motion=START`. Le banc observe les 25 secondes suivantes. Il vérifie la fenêtre au premier plan et le passage des clics. Il compare en mémoire 512 pixels au centre de chaque sortie. Une coupure ou une reprise rend le contrôle strict non concluant. Les séries chiffrées sont décrites dans le [rapport](VALIDATION.md#finals-ngx).

Les champs `after_p50` et `after_p95` mesurent en millisecondes la durée entre l’acquisition de la texture et le début de la présentation. Le compteur `timed` porte sur les entrées fraîches évaluées et présentées, à raison d’une observation par entrée. Un changement de focus, un gel ou une interruption de la mesure invalide l’essai. Lire séparément les journaux du moteur et les compteurs par palier.

## Fonctionnement et limites

- [NativeFg](../src/native_fg.cpp) vérifie la signature Authenticode de `nvngx_dlssg.dll` et prépare l’extension facultative avant la création du GPU. Le témoin Streamline vérifie également les modules `sl.*`. Le modèle privé `nvngx_dlssnr.dll` conserve sa politique indépendante.
- [TextureFg](../src/texture_fg.cpp) interroge NGX, puis évalue les indices de 1 à N − 1. La [sortie DXGI](../src/presenter.hpp) reçoit chaque texture interpolée avant l’image réelle. Le premier groupe initialise l’historique. Chaque envoi réussi exige un retour `S_OK`. Le panneau ne demande jamais le focus pour cette génération. Le journal de démarrage indique `dlssg.path=ngx-textures` ou le motif du refus.
- Le [moteur Live](../src/studio.cpp) fournit des vecteurs de déplacement et une profondeur estimés, une caméra virtuelle fixe et l’image finale SDR. Il réinitialise l’historique lors des changements de taille, des coupures de scène et des bascules de correction en mode découplé. Les attentes sont interruptibles. Le chemin NGX n’utilise ni proxy Streamline ni marqueurs Reflex. La copie asynchrone de fin de trame reste suspendue pendant le traitement natif.
- Les données du moteur du jeu et les calques du HUD sont absents de la capture. L’interface est déjà mélangée à l’image couleur. Les silhouettes, les textes et les déplacements rapides demandent une évaluation visuelle. Ces mesures sur mire ne valident ni la jouabilité d’un titre commercial, ni la qualité des images générées.

Références NVIDIA · [Intégration DLSS-G](https://github.com/NVIDIA-RTX/Streamline/blob/v2.14.16/docs/ProgrammingGuideDLSS_G.md) et [interfaces D3D12 manuelles](https://github.com/NVIDIA-RTX/Streamline/blob/v2.14.16/docs/ProgrammingGuideManualHooking.md).
