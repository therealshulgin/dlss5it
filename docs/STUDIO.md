# DLSS5IT · Guide d’utilisation

[Accueil](../README.md) · [Dérive visuelle à 200 passes](DERIVES.md) · [Mouvement](MOUVEMENT.md) · [Jalons](../ROADMAP.md)

<a id="moteurs"></a>
## Choisir la génération et la résolution de calcul

Depuis la 1.7, **Direct** (*Live*) regroupe ces deux réglages à gauche, quel que soit le mode de capture. Pour voir le résultat, regarder la fenêtre de sortie. Le panneau ne duplique plus l’image et ne demande plus de copie périodique des pixels au GPU.

### Génération d’images

À la première ouverture ou après **Réinitialiser les réglages**, Direct choisit **AMD FSR 3.1** à **2×** si le moteur est disponible. Sinon, la génération reste **Désactivée**. Le traitement neuronal doit être actif pour utiliser un générateur. Ces commandes s’appliquent aux trois modes de capture.

| Choix | Facteur | Quand l’utiliser |
| --- | --- | --- |
| **Désactivée** (*Off*) | 1× | Mesurer le rendu seul ou limiter le délai en jeu. |
| **NVIDIA DLSS-G** | De 2× au maximum détecté, jusqu’à 6× | Utiliser la [DLL de génération](#installer-dlss-g-en-option). La mention **SM86** identifie l’extension communautaire lorsqu’elle est chargée. Sélection à refaire après redémarrage. |
| **AMD FSR 3.1** | 2× fixe | Calculer au plus une image au milieu de chaque paire avec [FidelityFX](FSR-FG.md). Le profil conserve ce choix. |

Le choix exprime une demande. Vérifier aussi le moteur et le facteur du dernier envoi. À **1×**, seule l’image réelle a été envoyée. À **2×**, DXGI a accepté une intermédiaire et l’image réelle. Le moniteur peut en afficher moins. Le gel, la boucle et la comparaison suspendent la génération. Survoler un bouton grisé pour connaître la cause. Si FSR est indisponible, Direct conserve la préférence pour le prochain démarrage. Il faut toujours choisir NVIDIA manuellement.

Les [profils](PROFILS.md) enregistrent **AMD FSR 3.1** ou **Désactivée**. Depuis la 1.7, les anciens réglages **GPU local → Auto** ou **2× à 6×** deviennent **AMD FSR 3.1 → 2×** si le moteur est disponible. Un choix explicite **Désactivée** est conservé. La sélection de **NVIDIA DLSS-G** vaut pour la session en cours.

Pour [essayer AMD FSR 3.1](FSR-FG.md), choisir une sortie d’au moins 128 × 128, une passe et une échelle de 50 %. Comparer la même scène animée avec **Désactivée** puis **AMD FSR 3.1**. Le filtre de résolution reste indépendant. La génération AMD utilise le mouvement et la profondeur estimés de la capture. Elle fonctionne sans les DLL de DLSS-G ou de DLSS SR. Le traitement DLSS NR requiert toujours une carte NVIDIA compatible et le modèle de l’utilisateur.

Dans **Rendu**, ajuster le **Budget MFG** pour [AMD](FSR-FG.md). Avec [NVIDIA](DLSS-G.md), **MFG adaptatif** permet de descendre sous le facteur choisi et donne accès au budget. **Génération découplée** peut fonctionner aussi avec un facteur NVIDIA fixe.

### Résolution de calcul

Le curseur règle la taille de l’image traitée par **DLSS NR**. Le modèle garde les mêmes dimensions en entrée et en sortie. Le choix placé au-dessus règle le passage à la taille de sortie. Il reste indépendant de la génération d’images.

- **Détail d’origine**, par défaut, conserve la capture en pleine résolution et y ajoute seulement ce que le modèle a changé. Dans la 1.7, ce bouton s’appelait **Bilinéaire GPU**. Il agrandissait l’image entière et adoucissait les textes et les traits fins. La **Boucle en direct** fonctionne encore ainsi.
- [**DLSS Super Resolution**](SUPER-RESOLUTION.md) demande `nvngx_dlss.dll`. Commencer par **Qualité**, puis lire le moteur actif sous les dimensions. La comparaison et la boucle le suspendent.

Pour une sortie 4K à **50 %**, lire **1 920 × 1 080 → 3 840 × 2 160**. Le calcul se fait en 1080p et la fenêtre reste en 4K. À **100 %**, si les dimensions sont identiques, la sortie est native **1:1**. Avec **Échelle auto** ou **Calibration matérielle** dans **Rendu**, le curseur indique le plafond. Suivre alors les dimensions effectives pendant la capture.

Si vous utilisiez la version 1.6, le choix du moteur et le facteur ont quitté le menu **Rendu**. Le nouveau panneau de gauche remplace aussi le réglage **Échelle**. Vérifier le résultat dans la fenêtre de sortie.

## Capture DXGI et adaptation à la charge

Ces commandes sont désactivées par défaut.

- Pour essayer **Priorité à la capture DXGI**, fermer la sortie puis désactiver **Bureau à distance** sur un écran local. Choisir la fenêtre flottante ou le plein écran. Vérifier la source affichée dans Direct. Garder **Bureau à distance** si l’on regarde la sortie en streaming, sinon elle peut disparaître du flux.
- Dans **Direct → Rendu**, activer **Cadence neuronale adaptative** pour espacer les calculs, **Calibration matérielle** pour ajuster automatiquement la cible et l’échelle, ou les deux. Laisser tourner une scène animée. Une photo immobile ne suffit pas pour estimer la charge.
- Pour retrouver les réglages manuels, décocher les deux automatismes. Voir le [guide de réglage et les limites](ADAPTATION.md).

**Priorité au mouvement** apparaît sous **Cadence neuronale adaptative**. L’activer pour autoriser moins de passes pendant une action rapide. Si les calculs coûtent beaucoup de temps GPU, cette option raccourcit aussi les chaînes sur une scène calme qui continue de changer. **Correction 2/5** indique que l’effet visible provient de deux passes sur les cinq sélectionnées. Une image arrêtée retrouve toutes les passes. Pour les comparaisons à nombre de passes fixe, laisser cette option désactivée.

**Trois corrections sont arrivées trop tard.** Ce message en rendu découplé indique que trois calculs complets consécutifs avaient déjà dépassé les 150 ms de validité à leur arrivée sur une source continue. Le temps GPU doit représenter au moins la moitié du retard observé. Direct suggère un nombre de passes plus faible, ou une échelle plus basse à une passe. Le message laisse vos réglages intacts.

Le fichier `local/preferences-v14.txt` conserve ces choix. Les [profils](PROFILS.md) des versions précédentes restent lisibles.

## Configuration de Direct

La [génération NVIDIA DLSS-G](DLSS-G.md) est disponible en option dans **Direct**. Elle fonctionne sur les textures de sortie de DLSS5IT et laisse le jeu recevoir les entrées au clavier et à la souris. Depuis la 1.7, [FSR 3.1](FSR-FG.md) remplace le générateur **GPU local** de la 1.6.

DLSS5IT accepte les [modèles communautaires compatibles](#changer-de-modèle-communautaire) sans liste de versions autorisées. Le ZIP contient l’adaptateur. Le modèle reste à fournir séparément.

### Réglages de Direct

Ces réglages se trouvent dans **Direct** (*Live*) et fonctionnent en fenêtre flottante, en suivi de fenêtre et en plein écran.

- **Rendu → Performances → Durées par image** affiche les [durées et les débits](PIPELINE.md). Figer la courbe permet d’exporter les valeurs sans interrompre le traitement.
- **Profil par application** se trouve en bas du panneau de droite. Sélectionner une fenêtre et [lier les réglages](PROFILS.md) pour les rappeler à la prochaine sélection.
- Les interrupteurs **GPU asynchrone** et [**Profondeur estimée**](PROFONDEUR.md) sont indépendants. Ils sont éteints à la première utilisation. Pour une comparaison, changer une seule option à la fois.
- Dans **Rendu**, essayer **Rendu découplé** avec la génération coupée. Sur une scène en mouvement, comparer les i/s de la source, du modèle et des envois. **Source brute** indique une image sans correction utilisable. Le nombre de millisecondes après **Correction** indique l’écart entre les deux captures utilisées.
- Pour comparer les temps de rendu et les envois de chaque moteur, consulter le [guide de cadence](CADENCE.md#rendu-decouple) et les [essais sur THE FINALS](VALIDATION.md#finals-hud).
- Après [installation de la DLL NVIDIA](#installer-dlss-g-en-option), ouvrir la sortie puis choisir **NVIDIA DLSS-G** et **Facteur → 2×**. Revenir au jeu pour utiliser le clavier et la souris. Sous le sélecteur, le facteur indique les envois acceptés par Windows pour la dernière entrée. La sélection vaut pour cette session. Un facteur élevé peut augmenter le délai de réponse et déformer les contours pendant les mouvements rapides.
- **MFG adaptatif** fait du facteur NVIDIA choisi un plafond. Le calcul tient compte de la fréquence de l’écran, du coût de rendu, du mouvement et du délai disponible. Pendant les mouvements rapides, il revient à 1× et envoie uniquement les images réelles. Deux captures calmes sont nécessaires avant de réamorcer l’interpolation. Si le jeu remplit déjà les créneaux de l’écran, 1× peut rester affiché. Le traitement DLSS5 continue. **Budget MFG** permet de choisir une limite de 8 à 100 ms. Laisser ce réglage désactivé pour utiliser le budget automatique. Un rendu lent peut dépasser la limite même sans intermédiaire. Après un ralentissement isolé, l’application réessaie automatiquement à 2× dès que la charge, le mouvement et la fréquence de l’écran le permettent. Changer le budget laisse finir la paire NVIDIA en cours.
- **Génération découplée** permet de commencer la capture et le rendu suivants pendant que la génération NVIDIA prépare et présente les images précédentes. Elle fonctionne aussi à facteur fixe. **Rendu découplé** reste une option séparée qui déplace le calcul neuronal sur une autre file. Modifier le facteur ou ces options pendant une boucle en pause conserve sa progression. Les réglages NVIDIA prennent effet au retour au direct.
- Pour essayer les réglages du [2× fixe en 1080p interne](VALIDATION.md#finals-x2) sur un bureau 4K à 60 Hz, choisir une passe à **50 %**, **SM86 DLSS-G 2×** ou **NVIDIA DLSS-G 2×**, **Génération découplée** activée et **MFG adaptatif** désactivé. Laisser la résolution dynamique, Half Rate, Optical Flow, la stabilisation, le rendu temporel et le rendu découplé désactivés pour cette comparaison. En 2× fixe, une image réelle est prévue tous les deux rafraîchissements. Le jeu reste libre de sa cadence. En cas de déformations sur les mouvements rapides, réactiver le mode adaptatif pour laisser passer les images réelles seules.

Les associations d’applications restent séparées dans `local/app-profiles/`.

## Installer la version 1.8

1. Télécharger [DLSS5IT-1.8-windows-x64.zip](https://github.com/therealshulgin/dlss5it/releases/download/v1.8/DLSS5IT-1.8-windows-x64.zip) et extraire l’archive dans un dossier accessible en écriture.
2. Placer sa propre DLL x64 dans `local\model\nvngx_dlssnr.dll` à partir du dossier extrait. Garder `lens-nvngx.dll` à côté de `DLSS5IT.exe`. Le ZIP fournit aussi `local\fsr\amd_fidelityfx_dx12.dll` pour la génération AMD. Les DLL de [DLSS-G](#installer-dlss-g-en-option) et de [DLSS Super Resolution](SUPER-RESOLUTION.md) sont facultatives et à installer séparément.
3. Ouvrir **DLSS5IT.exe**. Le [premier essai](#premier-essai-en-une-minute) fonctionne avec la capture Windows, sans modifier le jeu.

**Avant de jouer en ligne, vérifier les règles du jeu.** DLSS5IT affiche son résultat dans une fenêtre placée au-dessus du jeu, quelle que soit la capture choisie. Certains jeux interdisent ce type de surcouche et refusent de démarrer. En cas de doute, garder DLSS5IT pour les jeux hors ligne, les photos et les vidéos. [Précisions et exemple de THE FINALS](COMPATIBILITE.md#jeux-en-ligne).

**Mise à jour depuis la 1.7 ou une version antérieure.** Fermer DLSS5IT et garder une copie du dossier `local`. Extraire l’archive par-dessus l’ancien dossier en remplaçant les fichiers. Le modèle, les préférences et les profils restent en place. Pour partir d’un nouveau dossier, y recopier le modèle, les préférences, les profils et les éventuelles DLL NVIDIA depuis l’ancien dossier `local` avant la première ouverture de la 1.8, sans remplacer le nouveau sous-dossier `local\fsr`. Utiliser `DLSS5IT.exe` et `lens-nvngx.dll` de la même archive 1.8.

**Revenir à la 1.7.** Elle retrouve ses propres préférences dans `local/preferences-v13.txt`. Elle ne lit pas un profil d’application enregistré par la 1.8. Reprendre alors les profils dans la copie du dossier `local` faite avant la mise à jour.

### Installer DLSS-G en option

1. Fermer DLSS5IT et télécharger `streamline-sdk-v2.14.16.zip` depuis la [publication officielle de NVIDIA](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16).
2. Copier uniquement `bin\x64\nvngx_dlssg.dll` dans `local\streamline-2.14.16\bin\x64\` sous le dossier de DLSS5IT. Créer le dossier si nécessaire. Conserver `nvngx_dlssnr.dll` dans `local\model\` pour le rendu neuronal. Aucun fichier ne va dans le jeu.
3. Relancer DLSS5IT, ouvrir la sortie puis choisir **Direct → Génération d’images → NVIDIA DLSS-G**, puis **Facteur → 2×**. Les facteurs proposés dépendent du GPU et du moteur chargé. Si l’option manque, vérifier le chemin et la signature Authenticode de la DLL, puis consulter le [guide DLSS-G](DLSS-G.md).

### Ouvrir la sortie

Dans **Direct** (*Live*), choisir le mode de capture puis lancer la sortie. Le gel de l’image, la comparaison et l’enregistrement PNG fonctionnent dans les trois modes.

- **Fenêtre flottante** → **Ouvrir la fenêtre**. Le [premier essai](#premier-essai-en-une-minute) décrit les commandes de cette fenêtre.
- **Fenêtre suivie** → sélectionner la source puis cliquer sur **Suivre la fenêtre**.
- **Plein écran** → **Activer le plein écran**.

### Protections et reprise

- Si les deux dimensions de calcul tombent à 64 pixels, Direct affiche la source originale. Le panneau reste disponible. Augmenter **Échelle** ou agrandir la source pour réactiver le traitement. Par exemple, une source de 480 × 320 à 12,5 % déclenche cette protection. À 25 %, le traitement reprend à 120 × 80. La boucle reste en pause si elle l’était avant le changement.
- En plein écran diffusé, **Retour** reste accessible après le délai de double-clic, même si la fenêtre capturée a été réduite et qu’aucune autre source n’est disponible.
- Si l’enregistrement PNG échoue, l’alerte reste six secondes dans la barre d’état. Survoler **Enregistrer PNG** pour relire l’erreur jusqu’au prochain essai. Les indicateurs continuent de fonctionner tant que la capture reste valide.
- En boucle et en pause, activer puis désactiver **Comparer** conserve l’itération et le résultat si la référence est disponible. Demander une passe de référence absente nécessite un nouveau calcul.

### DLL au démarrage

Avant d’ouvrir le panneau, DLSS5IT réunit dans une seule alerte les chemins complets des fichiers manquants. Le message suit la langue enregistrée dans les préférences.

- **Adaptateur manquant**. Remettre `lens-nvngx.dll` à côté de `DLSS5IT.exe` depuis la même archive, puis cliquer sur **Réessayer**. Si le fichier est présent mais incompatible, fermer l’application et extraire à nouveau la paire.
- **Modèle manquant**. Placer son propre `nvngx_dlssnr.dll` au chemin indiqué. Si seul le modèle manque, **OK** ouvre le panneau. Le modèle peut être ajouté avant le premier calcul, sans redémarrage.

Le contrôle porte sur ces deux fichiers. Windows gère les bibliothèques Visual C++ avant le lancement. Les composants facultatifs pour DLSS-G, FSR 3.1 FG, DLSS SR, Optical Flow ou ReShade peuvent rester absents. Si la DLL AMD manque, la génération reste désactivée. Pour la rétablir, extraire à nouveau le dossier `local\fsr` du ZIP 1.8. Survoler le bouton **AMD FSR 3.1** dans Direct pour lire le motif.

### Changer de modèle communautaire

Fermer DLSS5IT, remplacer `local\model\nvngx_dlssnr.dll` dans le dossier extrait, puis relancer l’application. Pour une compilation personnelle, utiliser le même chemin à la racine du dépôt. Au premier calcul, DLSS5IT charge automatiquement la DLL choisie, sans confirmation ni recompilation.

Choisir une DLL x64 de confiance, car son code s’exécute dans l’application. Elle doit prendre en charge la [fonctionnalité 18 de NGX sous D3D12](TECHNIQUE.md#modele). Si une fonction requise manque, le panneau indique son nom. Fermer DLSS5IT et rétablir le modèle précédent pour reprendre les essais.

### Régler la cadence

**Échelle auto** et **Demi-cadence** démarrent désactivées. Les réglages suivants s’appliquent à la fenêtre flottante, au suivi et au plein écran. **Échelle auto** et **Demi-cadence** se trouvent dans **Rendu**. Pour la génération, voir le [choix du moteur](#moteurs).

- **Échelle auto** vise un budget GPU par capture pour 30, 60 ou 120 i/s. Régler le maximum à 100 % pour autoriser toute la plage de 50 à 100 %. Un maximum de 50 % ou moins conserve cette valeur fixe. La taille de la fenêtre reste identique.
- **Demi-cadence** réduit les appels au modèle en réutilisant la correction précédente sur l’image courante. Sur les mouvements rapides, comparer le résultat avec et sans **NVIDIA Optical Flow**. Désactiver la demi-cadence si les détails scintillent.
- Avec **Génération d’images → AMD FSR 3.1**, une source à 30 images/s sur un écran 60 Hz laisse de la place à une intermédiaire par paire. La génération peut augmenter le délai de réponse. En jeu compétitif, commencer avec **Désactivée** et vérifier le dernier envoi après chaque changement.

Dans **Statistiques**, les i/s suivent les captures distinctes. **Modèle** compte les images traitées par le réseau par seconde, même si chacune demande plusieurs passes. **Envoi** compte les présentations acceptées par DXGI, images intermédiaires comprises. Les images effectivement visibles dépendent aussi du moniteur et de Windows. Le gel et la boucle suspendent ces automatismes. **Comparer** impose une évaluation complète sans interpolation. [Détails et protocole](CADENCE.md).

### Choisir l’entrée GPU directe

Pour un **jeu DirectX 11, DirectX 12 ou Vulkan x64 en SDR** qui autorise les extensions, suivre le [guide ReShade](FLUX-GPU.md#jeux). Le sous-dossier `ReShade` contient l’extension facultative `DLSS5IT-Game.addon64` et sa licence `LICENSE-ReShade.txt`. ReShade lui-même s’installe séparément. Ouvrir **Fenêtre suivie**, choisir le jeu et lancer le suivi. En plein écran sans bordure, la zone cliente peut couvrir tout l’écran. Avec **Bureau à distance**, une fenêtre flottante contenue dans cette zone peut lire le même flux GPU. Une capture du bureau complet utilise Windows. Le modèle reste dans DLSS5IT.

Pour essayer le partage GPU sans jeu ni extension, ouvrir **DLSS5IT-Source.exe** dans le dossier extrait. Dans DLSS5IT, choisir **Fenêtre suivie → DLSS5IT Source → Suivre la fenêtre**. La case **Priorité au GPU direct** est cochée à chaque démarrage. La décocher pour forcer la capture Windows pendant cette session. La barre d’état indique la voie utilisée lorsque le panneau est visible. **Ctrl + Alt + L** rappelle le panneau s’il est réduit.

Dans la fenêtre source, **G** coupe et rétablit le partage. **Espace** suspend l’animation. Déposer un PNG dans cette fenêtre pour afficher une image fixe et **R** pour revenir à la planète. Avec **Bureau à distance**, la fenêtre flottante peut lire la texture lorsqu’elle tient dans l’image de la source. Une zone qui inclut la barre de titre utilise la capture Windows. Les jeux sans intégration continuent à fonctionner comme avant. [Guide du flux D3D11](FLUX-GPU.md).

<a id="comparer"></a>

### Comparer deux passes dans Direct

1. Lancer la capture d’une vidéo ou d’un jeu. Dans **Rendu**, régler **Passes** sur 10. Descendre jusqu’à **Affichage et boucle**, puis activer **Comparer** (*Compare*).
2. Choisir la **Référence** (*Reference*). Avec 10 passes, **0** compare l’original à la sortie et **9** isole ce que change la dernière passe. Ce réglage apparaît à partir de deux passes. Sa valeur maximale correspond à la passe qui précède la dernière.
3. Choisir **Rideau** (*Wipe*) et régler **Séparation** (*Split*). **Côte à côte** (*Side by side*) montre les deux images en entier. **Écarts** (*Difference*) affiche en noir les pixels identiques hors des zones protégées. Régler **Amplifier** (*Amplify*) de 1× à 16× pour repérer les petites variations.
4. Monter le **Zoom** jusqu’à **16×**, puis ajuster **Centre X** et **Centre Y** pour viser le même détail dans les deux vues. Vérifier le cadrage dans la sortie. Cliquer sur **Image entière** (*Fit image*) pour revenir à **1×**.

### Garder la même image pendant les réglages

Choisir **Figer l’image** (*Freeze frame*) ou appuyer sur **Ctrl + Alt + C** pendant la capture. Le panneau et la fenêtre de sortie restent en place. Ajuster le nombre de passes et la **Réinjection** (*Pass feedback*) sur la même source. Pour chercher le moment où du texte devient illisible, commencer par 1, 3, 10 puis 20 passes et resserrer l’intervalle dès que les lettres changent.

Dans l’en-tête, **Enregistrer PNG** (*Save PNG*) écrit le rendu à la taille de la fenêtre, avant le mélange d’opacité de Windows. La comparaison apparaît dans le PNG si elle est active. Désactiver **Comparer** pour ne conserver que le rendu. Le PNG peut contenir des informations privées visibles dans la capture. Pour conserver toutes les passes et leurs paramètres, utiliser le [banc hors ligne](BANC.md#laboratoire).

Choisir **Reprendre** (*Resume*) ou appuyer de nouveau sur **Ctrl + Alt + C** pour suivre le mouvement. Changer de source, de zone de capture ou de mode libère également l’image figée.

## Premier essai en une minute

Après [compilation depuis les sources](../README.md#build), ouvrir `build/Release-ON/Release/DLSS5IT.exe`. Avec le ZIP, ouvrir `DLSS5IT.exe` dans le dossier extrait.

L’interface s’ouvre en anglais par défaut. Choisir **FR** en haut à droite pour retrouver les libellés de ce guide. **EN** rétablit l’anglais. La langue change immédiatement, même pendant une capture. DLSS5IT mémorise ce choix pour tous les profils. Les commandes natives des boîtes de dialogue suivent la langue de Windows.

L’application s’ouvre sur **Live** (**Direct**) et restaure les réglages sans démarrer la capture.

1. Ouvrir une photo bien détaillée. Dans **Direct → Fenêtre flottante**, régler **Passes** sur **1**, choisir **100 %** et laisser la génération désactivée.
2. Cliquer sur **Ouvrir la fenêtre**. Le panneau reste ouvert. Faire glisser la barre de titre de la nouvelle fenêtre pour couvrir la moitié de la photo. Tirer sur un bord pour ajuster ses dimensions. Déplacer la photo. Seule la zone couverte par la lentille est retraitée.
3. Appuyer sur **Ctrl + Alt + E** pour voir la source, puis une seconde fois pour réactiver l’effet. Essayer **Ctrl + Alt + Page haut**. En mode verrouillé, le nouveau nombre de passes s’affiche brièvement après le calcul.
4. Appuyer sur **Ctrl + Alt + C** pour maintenir la photo pendant les réglages. Choisir dix passes. Activer **Comparer** et essayer le **Rideau**. Appuyer à nouveau sur **Ctrl + Alt + C** et déplacer la photo pour voir le résultat suivre le mouvement.

**Ctrl + Alt + X arrête immédiatement la capture et rappelle le panneau.** Les commandes de traitement s’interrompent entre deux évaluations GPU. L’arrêt de la surcouche est indépendant du temps de calcul.

<a id="suivi"></a>

## Choisir une source

| Mode dans Direct | Mise en route | Pendant le traitement |
|---|---|---|
| **Fenêtre flottante** | Cliquer sur **Ouvrir la fenêtre**. Aucune sélection préalable. | La barre de titre permet de déplacer la fenêtre, les bords permettent de la redimensionner. **Verrouiller** masque la barre et réduit le panneau. |
| **Fenêtre suivie** | Choisir le jeu par son exécutable et son titre dans **Source**. Sélectionner **Suivre la fenêtre**. Le bouton **Masquer** réduit le panneau sur demande. | La lentille suit la zone cliente en pixels physiques. Elle est traversante dès le départ. Réduire la cible ou passer à une autre application suspend la capture. Revenir au jeu la réactive. |
| **Plein écran** | Choisir l’échelle de calcul, puis **Activer le plein écran**. Le panneau reste ouvert. **Masquer** le réduit sur demande. | Le traitement couvre l’application au centre de l’écran en diffusion, ou le moniteur entier en capture locale. **Ctrl + Alt + L** affiche ou masque le panneau au-dessus du rendu. **Ctrl + Alt + F** revient à l’affichage précédent. |

**Bureau à distance** est activé au lancement dans **Direct → Rendu**. Le panneau, la fenêtre et le résultat restent visibles dans les captures du bureau Windows. En mode flottant, les clics traversent le centre dès l’ouverture. Faire glisser la fenêtre transparente sur le jeu, la photo ou la vidéo. DLSS5IT privilégie l’application sous le centre et traite une seule fenêtre à la fois. La partie qui dépasse reste transparente. La capture par fenêtre peut montrer des parties de l’application recouvertes par une autre fenêtre. Sans source compatible, la barre reste disponible. Le fond d’écran et la barre des tâches ne sont pas traités.

**Déplacer le panneau ou la source.** Avec **Bureau à distance**, faire glisser le panneau sous une lentille active conserve la source. La fenêtre flottante reste au-dessus du panneau. Si la vidéo glisse sous la lentille et couvre toujours la même zone, le rendu reste visible. Placer la lentille sur le panneau sans source active suspend le rendu pour éviter que DLSS5IT se capture lui-même. Replacer la lentille sur une application pour reprendre.

Pour traiter plusieurs applications et le fond du bureau ensemble sur un écran local, arrêter la capture puis désactiver **Bureau à distance**. En capture locale, Windows peut masquer entièrement DLSS5IT dans une retransmission. **Ctrl + Alt + X** arrête la capture et rétablit le panneau.

**Transparence de la fenêtre flottante.** Lors de l’ouverture à distance, la fenêtre se place à côté du panneau si sa position enregistrée le recouvre et si la place suffit. Le curseur **Opacité** se trouve à droite des dimensions. À 100 %, elle affiche les pixels traités de la zone située dessous. À 50 %, Windows les mélange avec le fond. À 0 %, l’intérieur est transparent et la barre reste accessible. Ce réglage revient à 100 % au démarrage. Le PNG conserve le rendu avant ce mélange. Pour suspendre aussi le calcul, utiliser **Ctrl + Alt + E**.

Quand on déplace ou redimensionne la fenêtre flottante elle-même, l’image traitée s’efface puis revient à la nouvelle position. La croix de la barre de titre arrête la capture sans fermer le panneau. **Ctrl + Alt + L** déverrouille la fenêtre si la barre a été masquée.

En suivi, rouvrir **Source** pour actualiser la liste. Le survol indique le titre complet et le PID. Le panneau peut rester au premier plan pour régler l’effet. Pendant un changement de taille, la scène originale réapparaît brièvement. Après 100 ms de stabilité, la première nouvelle capture compatible autorise le retour de la lentille. La fermeture de la cible arrête le suivi. Si le jeu recrée sa fenêtre, la sélectionner de nouveau. Pour choisir une nouvelle cible, arrêter la lentille puis rouvrir la liste.

Privilégier les jeux fenêtrés ou plein écran sans bordure sur moniteur SDR. Sur un écran local, désactiver **Bureau à distance** et essayer la fenêtre flottante si la capture directe d’une fenêtre est refusée ou mal cadrée et si son contenu est capturable sur le bureau. Les bordures et titres standard sont retirés en suivi. Les interfaces dessinées à l’intérieur même du jeu ou du navigateur restent dans l’image.

| Raccourci global pendant la capture | Effet |
|---|---|
| **Ctrl + Alt + X** | Arrêter, masquer la lentille et rappeler le panneau |
| **Ctrl + Alt + L** | Verrouiller ou déverrouiller la fenêtre flottante. Dans les deux autres modes, rappeler ou réduire le panneau |
| **Ctrl + Alt + F** | Étendre au moniteur ou revenir au mode précédent |
| **Ctrl + Alt + E** par défaut | Désactiver ou réactiver le traitement sans perdre les réglages |
| **Ctrl + Alt + Page haut / Page bas** | Quand l’effet est actif, ajouter ou retirer une passe dans les limites de 1 à 100 |
| **Ctrl + Alt + C** | Figer la source en place ou reprendre la capture. |

Si X, L, F ou C est occupé, le panneau indique le conflit et reste accessible. Si le raccourci de l’effet ou les touches de pages sont indisponibles, utiliser **Rendu neuronal · DLSS NR** et le curseur **Passes**. Restaurer le panneau depuis la barre des tâches rappelle aussi les réglages. Windows peut indiquer la capture par un contour distinct.

<a id="indicateurs"></a>

### Raccourci et indicateurs

**Direct → Rendu → Raccourci** permet de remplacer la bascule **Ctrl + Alt + E**. Cliquer sur la combinaison puis appuyer sur une touche, par exemple **F8**, seule ou avec Ctrl, Alt ou Maj. **Échap** annule. Les touches réservées et les conflits sont signalés. Une touche seule est réservée à DLSS5IT pendant toute la capture, même si l’effet est éteint. Choisir une touche que le jeu n’utilise pas. Si une autre application l’occupe au démarrage, l’interrupteur **Rendu neuronal · DLSS NR** reste utilisable.

Sous **Indicateurs à l’écran**, deux options indépendantes sont désactivées par défaut. Choisir le coin supérieur gauche ou droit. Le réglage est commun aux trois profils.

- **Témoin DLSS5 ON** apparaît en suivi ou en plein écran après la première image traitée. En rendu découplé, il reste éteint pendant le démarrage et chaque fois que la sortie revient à la source brute. Il disparaît aussi en cas de présentation refusée, à la désactivation, à la suspension ou à l’arrêt. La fenêtre flottante ne l’affiche jamais.
- **FPS et temps GPU** fonctionne aussi dans la fenêtre flottante et lorsque l’effet est coupé. Les FPS correspondent aux images source distinctes présentées par DLSS5IT. Les ms GPU mesurent le travail de rendu de DLSS5IT. Le temps de capture, d’affichage ou de transport à distance reste hors de ce chiffre. Un tiret indique une valeur indisponible, par exemple la cadence d’une image figée.

L’indicateur laisse passer les clics et reste en dehors des exports PNG. Le compteur du panneau **Statistiques** est indépendant. Le traitement et les indicateurs restent actifs quand le panneau est réduit.

Si le présentateur refuse une image sans signaler de panne, le panneau indique **En attente d’affichage** et suspend l’export PNG. Sur une source fixe, DLSS5IT tente jusqu’à trois nouveaux envois du résultat. La reprise de l’affichage réactive l’export.

<a id="effets"></a>

## Régler le mouvement et protéger le HUD

Dans **Direct → Mouvement et interface**, les quatre interrupteurs fonctionnent en fenêtre flottante, en suivi de fenêtre et en plein écran. Ils sont éteints à la première utilisation. On peut les combiner pendant le traitement. **Ctrl + Alt + L** rappelle le panneau. Le raccourci de l’effet (**Ctrl + Alt + E** par défaut) coupe tout le traitement et le rétablit avec les réglages choisis.

| Interrupteur | Premier essai | Ce qu’il faut surveiller |
|---|---|---|
| **NVIDIA Optical Flow** | Choisir **Équilibré** sur un panoramique. Passer à **Détaillé** pour examiner une petite zone. | Le mouvement matériel guide la première passe avec son propre historique. En 1080p, le calcul du mouvement seul a pris environ 1,5 ms en équilibré et 11,6 ms en détaillé. [Profils et limites](OPTICAL-FLOW.md). |
| **Stabilisation temporelle** | Commencer à **0,60**. Baisser la valeur en présence de traînées. | Le filtre aligne et mélange les résultats de deux captures après la dernière passe. Quand Optical Flow est éteint, il utilise le mouvement estimé par blocs. Le réglage **Historique temporel** du modèle reste indépendant. |
| **Protection auto du HUD** | Viser un fond qui défile. Comparer les contours et le point du viseur, puis sauter ou changer de cible. | Le masque expérimental prend effet au plus tôt à la quatrième capture. Il recherche aussi les traits clairs bordés de sombre et les petits points lumineux. Il tolère certaines variations d’opacité. Il peut retenir un détail du décor ou perdre les bras d’un viseur qui s’écarte. Les zones manuelles restent indépendantes. |
| **Zones HUD manuelles** | Tracer un rectangle autour de la barre de vie, d’un compteur ou de sous-titres. | Les pixels d’origine remplacent la sortie traitée dans les zones désignées. Avec FSR et la génération NVIDIA sur textures, chaque intermédiaire reprend ces zones de la dernière image réelle. Les bords sont nets. Le décor qui passe dans une zone reste lui aussi intact. |

Avec FSR, un viseur, des chiffres ou une barre fixes restent en place sur les images intermédiaires sans activer ces protections. Cette [protection](FSR-FG.md#mouvement-rapide) est toujours active depuis la 1.8.

La détection automatique utilise les pixels de la capture. Elle se met en pause en mode comparaison, gel ou boucle. Elle protège les images réelles et restaure les détails détectés après interpolation FSR ou NVIDIA, y compris sur la file NVIDIA parallèle. Les rectangles manuels restent utiles pour les éléments translucides, les grands aplats, les menus et le texte qui change. Voir les [contrôles sur mire](VALIDATION.md#hud-auto) et les [essais en jeu](VALIDATION.md#finals-hud).

Sur un écran 60 Hz, si Direct reçoit déjà 60 images réelles par seconde, FSR peut rester à 1×. Il privilégie la prochaine image réelle quand il n’y a pas de place pour intercaler la sienne. Pour savoir si la génération travaille, vérifier le moteur actif et le nombre d’intermédiaires. Le facteur choisi seul ne suffit pas.

### Tracer les zones

1. Activer **Zones HUD manuelles** (**Protection du HUD** en version 1.6). La première zone couvre les 12 % supérieurs de l’image. Sélectionner son numéro et faire glisser le pointeur sur la grille à gauche pour la remplacer. Dans la 1.6 publiée, tracer sur l’aperçu. Les boutons **Haut**, **Bas**, **Gauche** et **Droite** proposent des positions de départ.
2. Cliquer sur **+** pour ajouter une zone, jusqu’à quatre. Sélectionner un numéro puis **Retirer** pour l’enlever. Pour suspendre toutes les zones, éteindre l’interrupteur.
3. Choisir **Terminer le tracé**. **Modifier les zones** rouvre l’éditeur sans perdre les coordonnées.

La grille locale représente le cadrage sans afficher les pixels du jeu. Contrôler le résultat dans la sortie et ajuster les rectangles sur la grille. Les rectangles suivent les proportions de la zone traitée, quelle que soit l’échelle de calcul. Les zones protégées conservent les pixels de la source dans les deux vues, quelle que soit la passe de référence. Le tracé suspend l’affichage de la comparaison jusqu’à **Terminer le tracé**.

## Régler le direct

Consulter les [réglages de départ par usage](PERFORMANCES.md) et les mesures de temps de traitement, de délai et de charge de la RTX 4090.

**Passes.** Choisir **1×, 3×, 5×, 10× ou 20×** ou régler le curseur de 1 à **100**. En fonctionnement normal, chaque nouvelle capture démarre sa propre suite de passes. Seul le résultat complet est présenté, avec la référence choisie si **Comparer** est actif. La valeur demandée est conservée lorsque la cadence baisse. Un changement de configuration interrompt le calcul périmé.

**Réinjection** (*Pass feedback*). Le curseur apparaît à partir de deux passes. Après la première passe, **0** renvoie la source au modèle et **1** transmet la totalité de la sortie précédente. À **0,5**, l’entrée combine les deux à parts égales en lumière linéaire. Ce réglage est indépendant de la **Boucle en direct** entre deux images.

**[Résolution de calcul](#moteurs).** La fenêtre conserve ses dimensions à l’écran. Sur un moniteur 3840 × 2160, les boutons 33 %, 50 %, 67 % et 100 % font travailler le modèle respectivement en 1280 × 720, 1920 × 1080, 2560 × 1440 et 3840 × 2160. Avec **Détail d’origine**, les textes et les traits fins de la capture restent nets. À partir d’une vingtaine de passes, le modèle a trop changé l’image pour que ce détail aide encore.

<a id="reseau"></a>

**Modèle → Réseau.** Ce choix est arrivé avec la 1.8. Certains fichiers de modèle récents contiennent deux réseaux. **Complet** (*Full*) garde le rendu des versions précédentes. **Rapide** (*Fast*) utilise le second, plus petit. Sur une RTX 4090 en 1920 × 1080, une passe descend de 3,7 à 2,1 ms. L’image change et l’effet est souvent un peu plus léger à une passe. Le choix est enregistré avec les profils. Changer de réseau recrée le modèle et réinitialise l’historique. L’image se fige alors environ 0,2 à 0,5 seconde sur ce PC. En rendu découplé, la source brute reste affichée pendant ce temps. Si le fichier n’a pas ce réseau, le bouton reste grisé et DLSS5IT garde le réseau complet.

**Modèle → Historique.** Sans Optical Flow et à une passe, cocher l’historique temporel pour garder l’état entre les captures. **Estimation standard** ajoute un guidage calculé sur les images brutes. Tester sur un panoramique lent. Désactiver l’historique en présence de traînées. À partir de deux passes par image, hors boucle et sans Optical Flow, **Historique entre les passes** agit au sein de chaque série. La capture suivante repart avec un historique vierge.

**Boucle en direct.** Activer **Boucle en direct** pour réinjecter volontairement une partie du résultat final de l’étape précédente dans la nouvelle source. Le curseur **Feedback** va de 0, capture courante, à 1, résultat précédent intégral. À 0,5, le mélange s’effectue à parts égales en lumière linéaire. **Cadence** limite les étapes par seconde. Chaque étape conserve le nombre de passes choisi. Cette boucle avance même si le contenu est immobile. **Pause** conserve le dernier résultat et sa source. Utiliser **+ 1 étape**, **Reprendre** ou **Réinit.**. Une coupe détectée réamorce le calcul depuis la scène courante. **Figer l’image** immobilise la source. La boucle peut continuer sur cet original. Pour examiner une passe précise, désactiver la boucle et choisir le nombre de passes.

**Profils locaux.** Choisir **Direct**, **Image fixe** ou **Expérimental** puis **Charger**. **Sauver** remplace les réglages du profil sélectionné. La langue, les derniers paramètres, le mode et la position de la fenêtre flottante sont enregistrés dans `local/preferences-v14.txt`. La version 1.3 utilisait `local/preferences-v6.txt`, les versions 1.4 à 1.6 `local/preferences-v8.txt` et la version 1.7 `local/preferences-v13.txt`. Si le fichier manque, DLSS5IT recherche les formats antérieurs du plus récent au plus ancien, sans les écraser. Les profils incluent les réglages de cadence, le choix [FSR ou Désactivée](PROFILS.md), le filtre de reconstruction, les effets, les zones du HUD, la vue de comparaison, la référence et le cadrage. Pour les versions antérieures au format 4, la réinjection entre passes reste à 1 pour reproduire le comportement du direct des versions précédentes. Aucune image, aucun titre ni identifiant de fenêtre n’y figure. Resélectionner la fenêtre suivie après redémarrage. Un fichier invalide est préservé jusqu’au prochain enregistrement explicite.

**Réinitialiser les réglages** (*Reset settings*) rétablit les valeurs par défaut du rendu, du modèle et de l’affichage, dont une passe en direct, une échelle de 100 % et une opacité de 100 %. La génération revient à **AMD FSR 3.1** si disponible et à **Désactivée** sinon. La capture en cours continue. La langue, les profils enregistrés, la source, la position de la fenêtre et le mode de capture sont conservés.

**Statistiques.** Le panneau donne le débit de captures distinctes, les trames écartées à la lecture, les temps GPU et la mémoire du processus. Le temps GPU affiché inclut la génération et les copies de sortie, même si elles s’exécutent sur une file séparée. Le p95 porte sur les 240 dernières images réelles acceptées au maximum. Le travail de rendu neuronal découplé est relevé séparément. Ces durées GPU peuvent se chevaucher. **NR total** additionne les évaluations de la dernière image complète. **Après capture** mesure le temps entre acquisition de l’image et appel de présentation. Survoler les deux lignes pour lire les temps du mouvement et de la stabilisation ainsi que l’écart signé à l’horodatage WGC. Le [délai entre applications](LATENCE.md) exige une source instrumentée. Le débit du jeu peut être différent.

## Trois expériences à comparer

Ouvrir une image du [corpus](CORPUS.md) dans une visionneuse ou la déposer dans **DLSS5IT-Source.exe**. Placer la fenêtre flottante sur la zone à étudier, figer l’image et désactiver la boucle, la stabilisation, le HUD et Optical Flow. Pour limiter les variations de cadrage, conserver une échelle de 100 % et la même position pendant les trois essais.

| Expérience | Réglages | Ce qu’on peut observer |
|---|---|---|
| Répétition T1 | Réinjection 0, historique temporel désactivé | La même source repart dans le modèle à chaque étape. |
| Dérive T2 | Réinjection 1, historique temporel désactivé, gain 1 | Chaque nouvelle entrée reprend toute la sortie précédente. Sur Wesnoth, regarder le vert du compteur « 33/39 » aux passes 1, 7 et 10. |
| Forces élevées | Cocher **Étendre les forces à 10**, intensité 1, tonalité 4, structure 5 | Sur Canal, comparer les reflets et les hautes lumières après dix passes avec T2. |

L’historique temporel du modèle et la réinjection d’images sont indépendants. Activer l’historique entre les passes pour se rapprocher des configurations T3 ou T4 du [banc hors ligne](BANC.md#laboratoire). Le rendu dépend du cadrage et du redimensionnement de la source. Les [observations archivées](DERIVES.md) indiquent les détails à surveiller.

Le [gain externe](BANC.md#gain) dans **Modèle → Sortie** agit sur l’affichage et l’export de 0 à 4. Il laisse les entrées suivantes intactes. Les intensités supérieures à 1 ont parfois donné exactement les mêmes pixels qu’à 1. Les réglages extrêmes peuvent écrêter des couleurs ou dégrader l’image.

## Limites et dépannage

Consulter la [compatibilité GPU](COMPATIBILITE.md#gpu) pour distinguer les cartes visées et la configuration testée.

Par défaut, le modèle reçoit une profondeur constante de 0,5. L’option expérimentale [Profondeur estimée](PROFONDEUR.md) la remplace par une carte relative. Les mouvements estimés proviennent des deux dernières images et restent approximatifs. Le suivi se suspend sous 64 pixels par côté. Le HDR, le plein écran exclusif, les contenus protégés et les configurations multi-écrans restent hors du périmètre validé. La capture Windows fonctionne sans module dans le jeu. Si elle est installée, l’extension ReShade partage les images depuis le jeu et le calcul neuronal reste dans DLSS5IT.

Les images du bureau restent en mémoire, sauf export volontaire. Les journaux du processus restent sous `local/cache/`.

### En cas de problème

- **Écran noir ou contenu absent** · Arrêter par Ctrl + Alt + X. Vérifier la compatibilité avec la capture Windows et choisir une application fenêtrée non protégée.
- **Fichier manquant ou incompatible** · Vérifier le chemin indiqué, le format x64 et les fonctions NGX requises. En cas d’erreur au premier calcul, fermer DLSS5IT et rétablir le modèle qui fonctionnait.
- **Capture interrompue** · Le traitement tente de reconnecter la même source. Si elle reste indisponible, la lentille se ferme. Restaurer la fenêtre puis relancer.
- **Périphérique graphique indisponible** · Utiliser **Réinitialiser le moteur** si le panneau le propose. Si le panneau lui-même a perdu le périphérique, rouvrir l’application.
- **Erreur du moteur ou de la capture avec la version 1.7** · Passer à la 1.8, ou rouvrir l’application avant de relancer Direct. Dans la 1.7, relancer Direct avec DLSS SR après une erreur pouvait fermer l’application, et NVIDIA DLSS-G restait indisponible.

## Compiler et vérifier

Le [rapport de validation](VALIDATION.md#comparaison-live) détaille les essais de comparaison, de gel et de partage GPU. Les commandes ci-dessous créent une compilation de test de la branche courante. Pour reconstruire également l’extension, consulter le [guide de compilation ReShade](FLUX-GPU.md#jeux).

Utiliser la [configuration MSVC du banc](BANC.md#compiler-et-tester) et le kit CUDA. L’option `-Optical` prépare également les en-têtes NVIDIA. Sans cette option, seul l’interrupteur matériel devient indisponible. L’option `-DlssG` prépare le SDK Streamline et active la génération NVIDIA. Depuis la racine du dépôt sous PowerShell 7, exécuter les commandes suivantes.

```powershell
.\tools\get-ngx.ps1
.\tools\build.ps1 -Studio -DlssG -Optical -Config Release -GpuTests
.\build\Release-ON\Release\DLSS5IT.exe
```

La commande `.\tools\build.ps1 -Studio` active **AMD FSR 3.1** par défaut. Le [script de préparation](../tools/get-fsr.ps1) récupère et vérifie les en-têtes, la licence et la DLL x64 signée du SDK FidelityFX 1.1.4 sous `local\fsr\`. Ajouter `-Fsr:$false` pour compiler sans FSR. En cas de bouton grisé, vérifier la présence de `local\fsr\amd_fidelityfx_dx12.dll` puis relancer DLSS5IT. Voir le [guide FSR](FSR-FG.md) pour les vérifications hors ligne.

Le générateur **GPU local** est conservé pour les comparaisons internes. Seule une compilation dédiée avec `.\tools\build.ps1 -Studio -LocalFG` rétablit son sélecteur dans cette branche.

Le build interactif utilise Dear ImGui 1.91.9b. Le script vérifie le SHA-256 de l’archive et conserve ses sources sous `local/`. Pour le modèle, [l’empreinte et le statut Authenticode](TECHNIQUE.md#inventaire) servent uniquement au diagnostic. Les scripts ne téléchargent pas le modèle et n’installent rien dans le jeu. Les tests CTest du build ne chargent pas cette DLL.

Pour exercer aussi l’inférence locale et les fenêtres de test, fermer toute autre lentille et laisser le bureau disponible. Les tests graphiques font apparaître brièvement des fenêtres. Lancer les commandes séparément pour lire le journal de chacun.

```powershell
$bin = Resolve-Path .\build\Release-ON\Release
& "$bin\studio-tests.exe" $PWD.Path "$PWD\local\model\nvngx_dlssnr.dll"
& "$bin\capture-tests.exe" --long
Start-Process "$bin\DLSS5IT.exe" -ArgumentList '--free-visibility-test' -WindowStyle Hidden -Wait
Get-Content .\local\ui-test.log
Start-Process "$bin\DLSS5IT.exe" -ArgumentList '--design-test' -WindowStyle Hidden -Wait
Get-Content .\local\ui-test.log
.\tools\sources.ps1 -App "$bin\DLSS5IT.exe" -Source video -Argument '--floating-compare-test'
.\tools\sources.ps1 -App "$bin\DLSS5IT.exe" -Source video -Argument '--floating-compare-test' -DirectGpu
.\tools\sources.ps1 -App "$bin\DLSS5IT.exe" -Source video -VideoWidth 1280 -Timeout 130 -Argument '--features-test'
Start-Process "$bin\DLSS5IT.exe" -ArgumentList '--preview-test' -WindowStyle Hidden -Wait
Get-Content .\local\ui-test.log
Start-Process "$bin\DLSS5IT.exe" -ArgumentList '--smoke' -WindowStyle Hidden -Wait
Get-Content .\local\ui-test.log
Start-Process "$bin\DLSS5IT.exe" -ArgumentList '--window-test' -WindowStyle Hidden -Wait
Get-Content .\local\ui-test.log

# Test du suivi d’un rendu Direct3D dans un processus distinct
$test = Start-Process "$bin\DLSS5IT.exe" -ArgumentList '--peer-test' -WindowStyle Hidden -PassThru
Start-Sleep -Milliseconds 1200
Start-Process "$bin\DLSS5IT.exe" -ArgumentList '--peer-fixture' -WindowStyle Hidden -Wait
$test.WaitForExit()
Get-Content .\local\ui-test.log
```

Le test du moteur compare les 40 sorties à `runs/j2-canal/` si ce dossier existe. Sinon, fournir en troisième argument un dossier produit par `tools/lab.ps1 -Scene canal -Passes 10` pour activer cette comparaison. Les tests de fenêtre enregistrent uniquement les vues du panneau sur des scènes synthétiques avant toute capture. Le test animé s’active si l’écran principal mesure au moins 1360 × 800.

## Archives 1.0 · Premiers essais locaux du 26 décembre 2026

Ces relevés datent du développement de la version 1.0. Les [contrôles récents](VALIDATION.md) incluent ensuite le rendu de toute la surface du moniteur, la détection des erreurs et le retour du plein écran vers la cible suivie.

Windows 11, RTX 4090, pilote 621.01, modèle 310.8.0.0, échelle Windows 250 %. Le profil Release a servi pour les essais avec modèle.

| Contrôle | Résultat |
|---|---|
| CTest en Debug et Release | 7 sur 7 dans les deux configurations |
| Laboratoire | 40 sorties RGB identiques à J2, séries de 20, 50 et 100 passes, pause, pas suivant, erreur volontaire d’export et reprise |
| Fenêtre de laboratoire, processus 64092 | Chargement PNG, 149 rafraîchissements du panneau pendant les 100 passes, retour à la passe 5, comparaison au zoom 200 % |
| Capture animée sans NR, 60 s | 2 100 trames, 1 332 changements d’animation, aucun pixel témoin. Écart maximal nul après un déplacement d’un pixel et un redimensionnement |
| Lentille sur mire, processus 62172 | Deux couleurs contrôlées à l’écran via DWM avant capture. Exclusions confirmées, 10 cycles avec routage du clic de test vers la mire, conflit de raccourci détecté, verrouillage plein écran puis restauration de la géométrie, calcul à demi-échelle et arrêt d’urgence suivi d’une remise à zéro |
| Direct vers le labo | Source figée identique au motif 400 × 400. À échelle 1 et historique réinitialisé, écart maximal nul en RGB entre la première passe du labo et l’aperçu direct dans la zone intérieure |
| Animation synthétique 1280 × 720, une passe | Après une seconde de chauffe, 201 présentations sur 5 s, soit 40,2 par seconde. Temps NR médian de 2,73 ms sur 198 échantillons, 628 Mio signalés en fin d’essai. Premier essai de 5 s à 39,2 présentations par seconde |

Le test de clic interroge Windows avec `WindowFromPoint` puis envoie les messages de clic uniquement à la mire du test. Il ne déplace pas la souris de l’utilisateur. Le test de plein écran vérifie l’aller-retour de la géométrie sans traiter la totalité du bureau. Les essais courts ne mesurent ni la fluidité en jeu, ni les pertes d’images, ni la latence complète. Les contrôles suivants sont décrits dans le [journal du projet](../ROADMAP.md#j4).

<a id="multipasse"></a>

### Direct de 1 à 100 passes

Essai Release `1750b7b`, processus 52708, même machine. Le test `--smoke` utilise une mire animée 1280 × 720, échelle interne 1, lentille verrouillée, mouvement nul et historique désactivé. Chaque réglage est mesuré pendant 3 secondes après au moins 600 ms de chauffe. Les temps médians portent sur les images terminées échantillonnées par le panneau. Le débit compte les présentations de la lentille.

| Passes par capture | Présentations en 3 s | Débit | Temps NR cumulé médian |
|---:|---:|---:|---:|
| 1 | 115 | 38,3 i/s | 2,73 ms |
| 3 | 115 | 38,3 i/s | 8,56 ms |
| 10 | 76 | 25,3 i/s | 29,69 ms |
| 20 | 40 | 13,3 i/s | 59,23 ms |

Un premier essai sur la version de travail (processus 35952) a donné respectivement 39,3, 38,7, 26,7 et 14,0 présentations par seconde. La cadence dépend aussi de la source, de la capture et de la présentation. Le jeu partagera le GPU avec la lentille.

Sur mire fixe 400 × 400, le changement de 1 à 10, puis à 11 et de nouveau à 10, a reproduit la même image à 10 passes. L’écart RGB maximal avec le labo à la passe 10 de T2 était nul à l’intérieur du cadre. Une image complète à 100 passes a demandé 235,02 ms de calcul NR. Le test a aussi confirmé les raccourcis en mode verrouillé. En 720p, un arrêt demandé pendant la série de 100 passes à la progression 29/100 a masqué la fenêtre immédiatement. Le panneau a constaté l’arrêt au bout de 31 ms.

### Suivi de fenêtre

Essais Release `cd47a60` sur RTX 4090, Windows à 250 %. Le sélecteur a exclu le panneau et la lentille. Les tests de suivi ont conservé les pixels en mémoire et produit des journaux texte.

| Fenêtre de test | Résultat observé |
|---|---|
| Win32 avec titre et bordures, processus 53920 | Alignement exact de la lentille sur le rectangle client. RGB identique sur la zone intérieure à 432 × 304, 509 × 357 et 495 × 321, avec une marge de 8 px pour les coins arrondis. Cinq clics synthétiques reçus par la cible. |
| Même fenêtre avec panneau réduit | Déplacement, redimensionnement et changement de titre suivis. Suspension à la réduction de la cible et lors du passage à une autre fenêtre, reprise au retour. Trois passes actives avant fermeture. La fermeture a masqué la lentille et restauré les dimensions du cadre libre. |
| Rendu Direct3D 11 animé sans bordure, processus 49156, panneau 57328 | Sélection depuis un autre processus. Couleur de référence exacte au centre avant et après déplacement à 560 × 320, puis après redimensionnement à 513 × 333. Dix passes appliquées au dernier format. Arrêt du suivi à la fermeture de la cible. |

Le test Win32 dépend du premier plan de Windows. Un lancement s’est interrompu avant la sélection, la mire n’ayant pas obtenu le premier plan. La relance a réussi. Le test de cadre libre `--smoke` (processus 68848) a également réussi. Ces essais utilisent des fenêtres de test. La matrice étendue inclut un véritable émulateur utilisant un programme de test dédié. La compatibilité avec un jeu commercial reste à vérifier par titre.
