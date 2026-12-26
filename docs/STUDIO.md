# DLSS5IT · Guide d’utilisation

[Accueil](../README.md) · [Résultats J2](CORPUS.md) · [Technique](TECHNIQUE.md#capture) · [Jalons](../ROADMAP.md#j3)

## Premier essai en jeu

1. Lancer `build/Release-ON/Release/DLSS5IT.exe` depuis l’Explorateur. La fenêtre porte le titre **DLSS5IT**. Le labo démarre sur la scène Canal, sans capture du bureau. Ajouter `--demo` pour voir dix passes sur cette scène ou `--direct` pour accéder directement aux réglages de la lentille.
2. Ouvrir le jeu en mode fenêtré ou plein écran sans bordure sur un écran SDR. Dans **Lentille en jeu → Source**, choisir le jeu par son exécutable et son titre. Rouvrir la liste pour l’actualiser. Le survol affiche le titre complet et l’identifiant du processus.
3. Cliquer sur **Suivre la fenêtre**. La capture commence et remplace les passes du laboratoire en mémoire. Exporter d’abord les images à conserver.
4. Choisir les **Passes par image** et éventuellement **Comparer dans la lentille** pour garder l’original à gauche. Cliquer sur **Jouer** pour réduire le panneau. Le jeu reçoit les clics même avec le panneau ouvert.
5. Si le jeu ralentit, réduire l’échelle de calcul. À 0,5 sur une zone de 3840 × 2160, le modèle travaille en 1920 × 1080. L’image affichée conserve les dimensions du jeu.

<a id="suivi"></a>

## Suivi automatique ou cadre libre

En **suivi de fenêtre**, la lentille capture uniquement la fenêtre sélectionnée. Elle se cale sur sa zone cliente, sans les bordures et la barre de titre standard de Windows. Le titre peut changer pendant la partie. Déplacer ou redimensionner le jeu comme d’habitude. Pendant un changement de taille, l’image d’origine réapparaît brièvement. Après 100 ms de stabilité, le traitement reprend dès la première image aux bonnes dimensions.

Si le jeu est réduit ou masqué, ou si une autre application passe au premier plan, la lentille disparaît et la capture est suspendue. Revenir au jeu la réactive. Le panneau DLSS5IT peut rester au premier plan pour régler l’effet. Fermer le jeu arrête le suivi. Si le jeu recrée sa fenêtre, la sélectionner de nouveau. Pour changer de source, arrêter la lentille puis rouvrir **Source**.

En **cadre libre**, cliquer sur **Ouvrir la lentille** et déplacer le cadre orange par son centre. Tirer ses bords pour choisir les dimensions. Le cadre retrouve sa position et sa taille après une session de suivi. Verrouiller pour transmettre les clics au contenu situé derrière la lentille.

| Raccourci global pendant la capture | Effet |
|---|---|
| **Ctrl + Alt + X** | Arrêter la capture, masquer le cadre et rappeler le panneau |
| **Ctrl + Alt + L** | Jouer ou rappeler les réglages. En cadre libre, verrouiller ou déverrouiller |
| **Ctrl + Alt + F** | En cadre libre uniquement, couvrir le moniteur ou revenir au cadre |
| **Ctrl + Alt + Page haut** | Ajouter une passe, jusqu’à 100 |
| **Ctrl + Alt + Page bas** | Retirer une passe, jusqu’à 1 |
| **Ctrl + Alt + C** | Figer la dernière source brute et calculer la première passe au labo |

En cas de conflit sur Page haut ou Page bas, utiliser le curseur du panneau. Pour un conflit sur X, L, C ou sur F en cadre libre, la lentille reste fermée et le panneau indique la combinaison concernée. Restaurer le panneau depuis la barre des tâches permet aussi de quitter le verrouillage. Le panneau et la lentille sont exclus de la capture pendant le direct. Windows peut indiquer la capture par un contour distinct.

## Plusieurs passes en jeu

Le direct démarre à **1 passe**. Choisir **1×, 3×, 5×, 10× ou 20×** pour un changement immédiat, ou utiliser le curseur de 1 à 100. Le nombre de passes du labo est indépendant. En mode verrouillé, le nouveau nombre apparaît brièvement dans le cadre dès qu’une image complète est prête.

À 10 passes, la lentille capture une image puis la traite dix fois de suite. Chaque évaluation reprend la totalité du résultat précédent. Seul le résultat final est affiché. Le gain externe et le séparateur s’appliquent après les dix passes. La capture suivante commence une nouvelle série sur l’image la plus récente disponible. Le nombre de passes reste celui demandé même si la cadence baisse.

L’historique temporel est désactivé au départ. À une passe, l’activer conserve l’état du modèle entre les images. À deux passes ou plus, **Historique entre les passes** conserve l’état à l’intérieur de la série et le réinitialise à chaque nouvelle capture.

La barre du bas affiche le nombre de passes présenté ou la progression d’un calcul long. **NR total** additionne les temps GPU des évaluations de la dernière image terminée. Une modification du nombre de passes ou une demande d’arrêt interrompt le calcul entre deux évaluations. Si la latence devient gênante, réduire le nombre de passes ou l’échelle de calcul.

## Explorer une image

Glisser un PNG sur le panneau, utiliser **Ouvrir PNG**, ou choisir une scène. Les images Wesnoth et Curiosity apparaissent dans **Scènes** quand leurs [PNG locaux](CORPUS.md) sont présents. Utiliser de préférence un PNG SDR opaque de 64 à 8192 pixels par côté, dans la limite de 16 mégapixels. La DLL peut refuser certains formats.

- **Lancer** poursuit jusqu’au nombre demandé, de 1 à 100. Si la série est déjà terminée, elle repart de l’original. **Relancer** repart toujours du début. La cadence est une limite, le calcul et la lecture GPU prennent aussi du temps.
- **Boucle** continue jusqu’à **Pause** ou **Effacer**. **+ 1 passe** prolonge la dernière étape calculée. **Effacer** revient à l’original sans modifier les réglages.
- **Comparer** affiche deux images au même zoom. Glisser le séparateur, utiliser la molette pour zoomer et le bouton droit pour déplacer l’image. Cliquer sur le pourcentage pour recadrer.
- En pause, déplacer le curseur **Passe**. Le bouton **0** montre la source. La consultation ne crée pas de branche dans le calcul. Les résultats FP16 récents sont conservés dans la limite de 100 passes et de 384 Mio. Pour une grande image, seules les dernières passes et l’original restent accessibles.
- **Exporter** écrit la passe sélectionnée en PNG à taille native avec le gain affiché, sans séparateur ni commandes. Les fichiers existants sont protégés contre l’écrasement. Pour garder une séquence entière et ses mesures, utiliser le [banc hors ligne](BANC.md#laboratoire).

## Trois expériences à comparer

| Expérience | Réglages | Ce qu’on peut observer |
|---|---|---|
| Répétition T1 | Feedback 0, historique temporel désactivé | La même source repart dans le modèle à chaque étape. |
| Dérive T2 | Feedback 1, historique temporel désactivé, gain 1 | Chaque nouvelle entrée reprend toute la sortie précédente. Sur Wesnoth, regarder le vert du compteur « 33/39 » aux passes 1, 7 et 10. |
| Forces élevées | Cocher **Étendre les forces à 10**, intensité 1, tonalité 4, structure 5 | Sur Canal, comparer les reflets et les hautes lumières après dix passes avec T2. |

L’historique temporel du modèle et la réinjection d’images sont indépendants. Activer l’historique pour obtenir T3 ou T4. Le feedback intermédiaire mélange la source et la passe précédente en lumière linéaire. Un changement du modèle, du feedback ou de l’historique relance la série à la prochaine évaluation. **Réglages d’origine** restaure les paramètres de référence.

Le [gain externe](BANC.md#gain) agit sur l’affichage et l’export de 0 à 4. Il laisse les entrées suivantes intactes. Les intensités supérieures à 1 ont parfois donné exactement les mêmes pixels qu’à 1. Les réglages extrêmes peuvent écrêter des couleurs ou dégrader l’image.

## Limites de cette version

Le direct utilise des vecteurs de mouvement nuls et une profondeur constante à 0,5. Il n’a pas accès à la géométrie du jeu. En cas de traînées, désactiver l’historique. Décocher **Activer le modèle** pour isoler la capture et la présentation. Le passage au labo repart du recadrage brut à sa résolution d’origine, indépendamment de l’échelle et du nombre de passes choisis pour le direct.

Le cadre libre traite tous les pixels de la zone du moniteur, y compris les applications qui la recouvrent. En suivi, le jeu doit exposer une fenêtre compatible avec Windows Graphics Capture. Les interfaces dessinées à l’intérieur même du jeu font partie de l’image traitée. Le suivi se suspend sous 64 pixels de largeur ou de hauteur. Le HDR, le plein écran exclusif, les contenus protégés et les configurations multi-écrans restent hors du périmètre validé.

Le temps NR correspond au travail GPU de l’évaluation. L’âge de la capture est mesuré avant présentation. Le débit indique les trames traitées reçues de Windows et peut baisser sur un bureau immobile. Il ne mesure pas les images distinctes produites par le jeu. Aucun enregistrement automatique du bureau. Les journaux du processus restent sous `local/cache/`.

## Compiler et vérifier

Utiliser la [configuration MSVC du banc](BANC.md#compiler-et-tester). Depuis la racine du dépôt sous PowerShell 7, exécuter les commandes suivantes.

```powershell
.\tools\get-ngx.ps1
.\tools\build.ps1 -Studio -Config Release -GpuTests
.\build\Release-ON\Release\DLSS5IT.exe
```

Le build interactif utilise Dear ImGui 1.91.9b. Le script vérifie le SHA-256 de l’archive et conserve ses sources sous `local/`. Le modèle communautaire reste dans `local/model/nvngx_dlssnr.dll`. Seule [l’empreinte retenue localement](TECHNIQUE.md#inventaire) est admise. Cette DLL modifiée signale `HashMismatch` au contrôle Authenticode. Aucun téléchargement de modèle, aucune injection dans le jeu. Les tests CTest du build ne chargent pas cette DLL.

Pour exercer aussi l’inférence locale et les fenêtres de test, fermer toute autre lentille et laisser le bureau disponible. Les tests graphiques font apparaître brièvement des fenêtres. Lancer les commandes séparément pour lire le journal de chacun.

```powershell
$bin = Resolve-Path .\build\Release-ON\Release
& "$bin\studio-tests.exe" $PWD.Path "$PWD\local\model\nvngx_dlssnr.dll"
& "$bin\capture-tests.exe" --long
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

Le test du labo compare les 40 sorties à `runs/j2-canal/` si ce dossier existe. Sinon, fournir en troisième argument un dossier produit par `tools/lab.ps1 -Scene canal -Passes 10` pour activer cette comparaison. Les tests de fenêtre enregistrent uniquement les vues du panneau sur des scènes synthétiques avant toute capture. Le test animé s’active si l’écran principal mesure au moins 1360 × 800.

## Essais locaux du 26 décembre 2026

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

Le test de clic interroge Windows avec `WindowFromPoint` puis envoie les messages de clic uniquement à la mire du test. Il ne déplace pas la souris de l’utilisateur. Le test de plein écran vérifie l’aller-retour de la géométrie sans traiter la totalité du bureau. Les essais courts ne mesurent ni la fluidité en jeu, ni les pertes d’images, ni la latence complète. La [validation J4/J5](../ROADMAP.md#j4) reste ouverte.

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

Le test Win32 dépend du premier plan de Windows. Un lancement s’est interrompu avant la sélection, la mire n’ayant pas obtenu le premier plan. La relance a réussi. Le test de cadre libre `--smoke` (processus 68848) a également réussi. Ces essais utilisent des fenêtres de test. La compatibilité avec les jeux réels reste à vérifier.
