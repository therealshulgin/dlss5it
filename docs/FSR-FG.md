# AMD FSR 3.1 Frame Generation dans Direct

[Guide du panneau](STUDIO.md#moteurs) · [Cadence](CADENCE.md) · [Essais](VALIDATION.md#fsr31) · [Roadmap](../ROADMAP.md)

**AMD FSR 3.1 est le choix par défaut de DLSS5IT 1.7** lors d’une première ouverture ou d’une réinitialisation. Dans **Direct → Génération d’images**, choisir **Désactivée** pour conserver les seules images réelles ou **NVIDIA DLSS-G** pour changer de moteur pendant la session. Le facteur AMD est fixe à **2×**. Pour chaque paire d’images réelles admissible, le moteur calcule au plus une image au milieu. DLSS5IT conserve sa fenêtre et décide quand la présenter.

Les [profils](PROFILS.md) enregistrent FSR ou Désactivée. Le générateur GPU local est désactivé dans le ZIP 1.7. Les anciens profils Auto et 2× à 6× passent à FSR. Un ancien profil désactivé le reste. Le réglage de la résolution est indépendant.

## Essayer la fonction

Le [ZIP de la version 1.7](https://github.com/therealshulgin/dlss5it/releases/download/v1.7/DLSS5IT-1.7-windows-x64.zip) contient `local\fsr\amd_fidelityfx_dx12.dll` et `licenses\LICENSE-AMD.txt`. Extraire l’archive complète dans un dossier accessible en écriture. La génération AMD ne nécessite aucun téléchargement supplémentaire.

1. Conserver [le modèle NR et son adaptateur](../README.md#add-your-own-dll). Le générateur AMD est indépendant de la DLL de [DLSS-G](DLSS-G.md) et de celle de [DLSS Super Resolution](SUPER-RESOLUTION.md).
2. Démarrer DLSS5IT. Choisir une passe, **AMD FSR 3.1**, une résolution de calcul à 50 % et une scène animée. Une source de 30 images/s sur un écran à 60 Hz laisse davantage de place à une intermédiaire qu’une source de 60 images/s sur le même écran. Pour isoler l’effet, comparer avec **Désactivée** puis **NVIDIA DLSS-G → 2×** si disponible à définition constante.
3. Lire le dernier envoi dans Direct. **1×** signifie qu’une réelle seule est partie. **AMD FSR 3.1 · 2×** indique une intermédiaire et la réelle acceptées par DXGI. Le moniteur peut en afficher moins. Pour privilégier la réponse des commandes, ajuster le **Budget MFG** dans **Rendu**.

L’interpolation s’applique après la correction et la reconstruction éventuelle. La protection des zones HUD recopie les pixels de la réelle courante sur l’intermédiaire. Le gel, la comparaison, la boucle, une coupe et les changements de source interrompent la paire. La prochaine interpolation repart des images de la nouvelle séquence. La profondeur et le mouvement nécessaires à la génération restent disponibles même si leurs options dédiées au rendu NR sont désactivées.

Windows peut republier une capture identique avec une date plus récente. En génération AMD ou locale avec l’estimation de mouvement par blocs, DLSS5IT vérifie chaque pixel RVB avant de regrouper ces répétitions. La moindre variation de couleur conserve l’image. Le chemin AMD avec Optical Flow NVIDIA contrôle aussi les répétitions comme indiqué ci-dessous. Les créneaux utilisables dépendent aussi des pertes à la capture, de la fréquence de l’écran, du budget et de l’arrivée de la prochaine réelle.

## Si le moteur ne démarre pas

Si la bibliothèque AMD manque au démarrage, Direct affiche **Désactivée** et continue d’envoyer les images réelles. Fermer DLSS5IT et récupérer `local\fsr` dans le ZIP 1.7. Le profil garde sa demande FSR pour la prochaine ouverture, sauf si l’utilisateur choisit explicitement de désactiver la génération. Le bouton grisé affiche la cause au survol. Vérifier la compilation et le fichier x64 de la version prévue. Si la DLL manque ou ne correspond pas au composant AMD vérifié, le moteur reste indisponible. Ce contrôle est propre au composant FidelityFX et ne change pas la prise en charge des variantes communautaires du modèle DLSS NR. DLSS5IT ne change pas de moteur de génération en silence.

Une sortie d’au moins 128 × 128 est demandée par cette intégration. Le cas interne exact 64 × 64 reste exclu avant soumission au modèle. Une erreur de création ou de calcul laisse passer la réelle lorsque le périphérique le permet. Pour réessayer après correction, changer de moteur et revenir à FSR. Une perte du périphérique suit la procédure de récupération de Direct.

## Compiler depuis les sources

Le script `.\tools\build.ps1 -Studio` prépare les fichiers AMD avant de compiler. On peut ajouter `-DlssG` et `-Optical` indépendamment. L’option `-Fsr:$false` permet de tester une compilation sans le moteur AMD. Aucun téléchargement n’a lieu au démarrage de l’application.

Pour CMake, exécuter `.\tools\get-fsr.ps1` puis activer `-DLENS_FSR=ON`. Le script installe les en-têtes, la licence et `local\fsr\amd_fidelityfx_dx12.dll` du [SDK AMD 1.1.4](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/tag/v1.1.4). Il vérifie les empreintes des fichiers ainsi que la signature du binaire. L’option `-Offline` vérifie les empreintes d’une installation existante. `-HeadersOnly` convient pour compiler sans installer la DLL.

## Chemin D3D12

Dans la version 1.7, la copie finale de l’image réelle peut démarrer pendant l’attente qui suit l’intermédiaire. Le planificateur tient compte des petites variations d’horodatage autour d’une entrée à la moitié du rafraîchissement. Il peut rattraper jusqu’à un quart de créneau sur deux paires successives. Une nouvelle capture en mode découplé ou un budget épuisé garde la priorité.

Avec NVIDIA Optical Flow et la génération FSR, le test des répétitions vérifie chaque pixel RVB lorsque l’activité échantillonnée est nulle. À taille native, il lit les tampons existants. Avec une définition de mouvement réduite, une texture mémorise la capture en pleine résolution. Un duplicata confirmé préserve le dernier point de référence et évite le passage dans le moteur matériel. Une variation d’un niveau sur un seul pixel reste une nouvelle image. Les demandes de réaffichage et les résultats neuronaux tardifs conservent leur chemin normal.

Quand **Protection auto du HUD** est activée, le masque appliqué à la réelle est aussi restauré dans la liste de commandes FSR. La [validation locale](VALIDATION.md#hud-auto) distingue la précision sur viseur, le coût de la restauration et la cadence de présentation.

Le [module FSR](../src/fsr_fg.cpp) appelle les fonctions de la [bibliothèque AMD](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v1.1.4/ffx-api/src/ffx_provider_framegeneration.cpp) sur la file d’affichage de DLSS5IT. Les étapes de préparation et d’interpolation partagent un identifiant croissant. Le drapeau `FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY` permet de conserver la présentation existante. Il n’y a ni seconde capture, ni transfert de l’image vers le CPU, ni modification du jeu.

La [méthode d’AMD](https://gpuopen.com/manuals/fidelityfx_sdk/techniques/frame-interpolation/) combine son propre flux optique avec la profondeur et les vecteurs fournis par l’application. La sortie SDR est en RGBA8. Les vecteurs RG16F vont de l’image courante à la précédente en pixels de calcul. La profondeur R32F inversée est partagée avec les autres traitements sur la même file quand possible. DLSS5IT utilise une caméra de référence fixe à 60° verticaux, sans décalage sous-pixel. La caméra réelle du jeu, sa profondeur géométrique et les surfaces masquées restent inconnues.

Le [planificateur](../src/cadence.hpp) conserve les deux couleurs réelles successives. Après une interruption ou un intervalle sans créneau, il réamorce l’historique sur la couleur précédente avant de calculer le milieu. Cette amorce ne fait l’objet d’aucune présentation. Elle peut augmenter le temps de calcul de la première paire. La création initiale du contexte peut également occasionner une pause. Une image générée n’alimente jamais le calcul neuronal suivant.

Voir [les résultats sur mire](VALIDATION.md#fsr31) et les [mesures dans THE FINALS](VALIDATION.md#finals-hud). Les commandes et le code de génération sont communs aux trois modes. La compatibilité avec plusieurs familles de GPU et la qualité en combat restent à mesurer. La présence d’un générateur AMD ne change pas les prérequis NVIDIA de DLSS NR.
