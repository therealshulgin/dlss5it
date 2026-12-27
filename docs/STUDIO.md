# DLSS5IT 1.1 · Guide d’utilisation

[Accueil](../README.md) · [Dérive visuelle à 200 passes](DERIVES.md) · [Mouvement](MOUVEMENT.md) · [Jalons](../ROADMAP.md#j4)

<a id="explorateur"></a>

## Nouveautés de la compilation locale

Ces commandes nécessitent une compilation des sources de développement. La version 1.1 publiée conserve son interface d’origine.

### Choisir l’entrée GPU directe

Ouvrir **DLSS5IT-Source.exe** à côté de **DLSS5IT.exe**, puis choisir **Fenêtre suivie → DLSS5IT Source → Suivre la fenêtre**. La case **Priorité au GPU direct** est cochée à chaque démarrage. La décocher pour forcer la capture Windows pendant cette session. La barre d’état indique la voie utilisée lorsque le panneau est visible. **Ctrl + Alt + L** rappelle le panneau s’il est réduit.

Dans la fenêtre source, **G** coupe et rétablit le partage. **Espace** suspend l’animation. Déposer un PNG dans cette fenêtre pour afficher une image fixe et **R** pour revenir à la planète. Avec **Bureau à distance**, la fenêtre flottante peut lire la texture lorsqu’elle tient dans l’image de la source. Une zone qui inclut la barre de titre utilise la capture Windows. Les jeux sans intégration continuent à fonctionner comme avant. [Guide du flux D3D11](FLUX-GPU.md).

### Explorer les hallucinations

1. Dans **Direct**, cliquer sur **Explorer →**. Pendant une capture, la lentille s’arrête sur l’image source. Sinon, choisir **Scènes** ou **Ouvrir PNG**. Après **Ctrl + Alt + C**, le bouton **Explorer →** est aussi disponible depuis la série classique.
2. Garder les cinq jalons proposés ou saisir cinq nombres croissants entre 1 et 100 par double-clic. La passe **0** reste l’original. Pour observer une dérive rapide, commencer avec **1 → 5**. Dans **Modèle**, régler le feedback et l’historique temporel. Un feedback de 1 réinjecte entièrement la sortie précédente.
3. Cliquer sur **Lancer la série**. La sélection B suit la dernière passe disponible. **Arrêter** conserve les jalons atteints. Chaque relance repart de l’original. Un changement de réglage prépare la prochaine série.
4. Choisir deux passes avec les lignes **A** et **B**. Comparer **Côte à côte**, glisser le **Rideau** ou examiner les **Écarts**. La molette zoome les deux images ensemble jusqu’à 16×. Le clic droit glissé déplace la vue. Cliquer sur le pourcentage pour recadrer.
5. **Exporter la planche** devient disponible une fois les cinq jalons atteints. Pour `canal.png`, l’application écrit aussi `canal.png.input.png` (original en pleine résolution) et `canal.png.json` (recette). Conserver ensemble ces trois fichiers. **Rejouer la recette** ouvre le JSON et recalcule les cinq images. On peut aussi déposer le JSON directement dans l’explorateur. Choisir un nouveau nom à chaque export. La planche et l’original peuvent contenir tout ce qui était visible dans la source.
6. **← Série** rend les commandes d’inspection classique et libère la série comparée. **Retour au direct** reprend la capture si elle était active.

Sur la carte, le noir indique des pixels identiques. Chaque canal de couleur représente la différence absolue entre A et B, multipliée par un facteur réglable de 1 à 16. L’amplification agit uniquement sur la carte. Pour distinguer un changement de teinte d’un détail inventé, revenir au rideau et comparer la même zone avant et après. [Exemples de dérive](DERIVES.md).

## Premier essai en une minute

Télécharger [DLSS5IT 1.1 pour Windows x64](https://github.com/therealshulgin/dlss5it/releases/download/v1.1/DLSS5IT-1.1-windows-x64.zip), extraire l’archive dans un dossier accessible en écriture et [ajouter le modèle local](../README.md#add-your-own-dll). Ouvrir `DLSS5IT.exe` depuis ce dossier. Après une [compilation depuis les sources](../README.md#build), ouvrir `build/Release-ON/Release/DLSS5IT.exe`.

L’interface s’ouvre en anglais par défaut. Choisir **FR** en haut à droite pour retrouver les libellés de ce guide. **EN** rétablit l’anglais. La langue change immédiatement, même pendant une capture. DLSS5IT mémorise ce choix pour tous les profils. Les commandes natives des boîtes de dialogue suivent la langue de Windows.

L’application s’ouvre sur **Live** (**Direct**), même si les anciennes préférences indiquaient l’onglet **Lab**. Elle restaure les réglages sans démarrer la capture. La première image capturée remplace le paysage de démonstration.

1. Ouvrir une photo bien détaillée. Dans **Direct → Fenêtre flottante**, choisir **1×** et une échelle de **100 %**.
2. Cliquer sur **Ouvrir la fenêtre**. Le panneau reste ouvert. Faire glisser la barre de titre de la nouvelle fenêtre pour couvrir la moitié de la photo. Tirer sur un bord pour ajuster ses dimensions. Déplacer la photo. Seule la zone couverte par la lentille est retraitée.
3. Appuyer sur **Ctrl + Alt + E** pour voir la source, puis une seconde fois pour réactiver l’effet. Essayer **Ctrl + Alt + Page haut**. En mode verrouillé, le nouveau nombre de passes s’affiche brièvement après le calcul.
4. Cliquer sur **Figer l’image** ou appuyer sur **Ctrl + Alt + C**. L’inspection s’ouvre sur l’original et sa première passe. Choisir dix passes, puis **Reprendre**. Déplacer le séparateur et utiliser la molette pour examiner les détails. **Retour au direct** redémarre la capture dans le même mode.

**Ctrl + Alt + X arrête immédiatement la capture et rappelle le panneau.** Les commandes de traitement s’interrompent entre deux évaluations GPU. L’arrêt de la surcouche est indépendant du temps de calcul.

<a id="suivi"></a>

## Choisir une source

| Mode dans Direct | Mise en route | Pendant le traitement |
|---|---|---|
| **Fenêtre flottante** | Cliquer sur **Ouvrir la fenêtre**. Aucune sélection préalable. | La barre de titre permet de déplacer la fenêtre, les bords permettent de la redimensionner. **Verrouiller** masque la barre et réduit le panneau. |
| **Fenêtre suivie** | Choisir le jeu par son exécutable et son titre dans **Source**. Sélectionner **Suivre la fenêtre** puis **Jouer**. | La lentille suit la zone cliente en pixels physiques. Elle est traversante dès le départ. Réduire la cible ou passer à une autre application suspend la capture. Revenir au jeu la réactive. |
| **Plein écran** | Choisir l’échelle de calcul, puis **Activer le plein écran**. Le panneau se réduit. | Le traitement couvre l’application au centre de l’écran en diffusion, ou le moniteur entier en capture locale. **Ctrl + Alt + L** ouvre les réglages au-dessus du rendu. **Masquer** les réduit. **Ctrl + Alt + F** revient à l’affichage précédent. |

**Bureau à distance** est activé au lancement dans **Direct → Rendu**. Le panneau, la fenêtre et le résultat restent visibles dans les captures du bureau Windows. En mode flottant, les clics traversent le centre dès l’ouverture. Faire glisser la fenêtre transparente sur le jeu, la photo ou la vidéo. DLSS5IT privilégie l’application sous le centre et traite une seule fenêtre à la fois. La partie qui dépasse reste transparente. La capture par fenêtre peut montrer des parties de l’application recouvertes par une autre fenêtre. Sans source compatible, la barre reste disponible. Le fond d’écran et la barre des tâches ne sont pas traités.

**Déplacer le panneau ou la source.** Avec **Bureau à distance**, faire glisser le panneau sous une lentille active conserve la source. La fenêtre flottante reste au-dessus du panneau. Si la vidéo glisse sous la lentille et couvre toujours la même zone, le rendu reste visible. Placer la lentille sur le panneau sans source active suspend le rendu pour éviter que DLSS5IT se capture lui-même. Replacer la lentille sur une application pour reprendre.

Pour traiter plusieurs applications et le fond du bureau ensemble sur un écran local, arrêter la capture puis désactiver **Bureau à distance**. En capture locale, Windows peut masquer entièrement DLSS5IT dans une retransmission. **Ctrl + Alt + X** arrête la capture et rétablit le panneau.

**Transparence de la fenêtre flottante.** Lors de l’ouverture à distance, la fenêtre se place à côté du panneau si sa position enregistrée le recouvre et si la place suffit. Le curseur **Opacité** se trouve à droite des dimensions. À 100 %, elle affiche les pixels traités de la zone située dessous. À 50 %, Windows les mélange avec le fond. À 0 %, l’intérieur est transparent et la barre reste accessible. Ce réglage revient à 100 % au démarrage. L’aperçu montre le résultat avant ce mélange. Pour suspendre aussi le calcul, utiliser **Ctrl + Alt + E**.

Quand on déplace ou redimensionne la fenêtre flottante elle-même, l’image traitée s’efface puis revient à la nouvelle position. La croix de la barre de titre arrête la capture sans fermer le panneau. **Ctrl + Alt + L** déverrouille la fenêtre si la barre a été masquée.

En suivi, rouvrir **Source** pour actualiser la liste. Le survol indique le titre complet et le PID. Le panneau peut rester au premier plan pour régler l’effet. Pendant un changement de taille, la scène originale réapparaît brièvement. Après 100 ms de stabilité, la première nouvelle capture compatible autorise le retour de la lentille. La fermeture de la cible arrête le suivi. Si le jeu recrée sa fenêtre, la sélectionner de nouveau. Pour choisir une nouvelle cible, arrêter la lentille puis rouvrir la liste.

Privilégier les jeux fenêtrés ou plein écran sans bordure sur moniteur SDR. Sur un écran local, désactiver **Bureau à distance** et essayer la fenêtre flottante si la capture directe d’une fenêtre est refusée ou mal cadrée et si son contenu est capturable sur le bureau. Les bordures et titres standard sont retirés en suivi. Les interfaces dessinées à l’intérieur même du jeu ou du navigateur restent dans l’image.

| Raccourci global pendant la capture | Effet |
|---|---|
| **Ctrl + Alt + X** | Arrêter, masquer la lentille et rappeler le panneau |
| **Ctrl + Alt + L** | Verrouiller ou déverrouiller la fenêtre flottante. Dans les deux autres modes, rappeler ou réduire le panneau |
| **Ctrl + Alt + F** | Étendre au moniteur ou revenir au mode précédent |
| **Ctrl + Alt + E** | Désactiver ou réactiver le traitement sans perdre les réglages |
| **Ctrl + Alt + Page haut / Page bas** | Quand l’effet est actif, ajouter ou retirer une passe dans les limites de 1 à 100 |
| **Ctrl + Alt + C** | Figer l’image brute et ouvrir l’inspection sur la première passe |

Si X, L, F ou C est occupé, le panneau indique le conflit et reste accessible. Si E ou les touches de pages sont indisponibles, utiliser **Activer le modèle** et le curseur **Passes**. Restaurer le panneau depuis la barre des tâches rappelle aussi les réglages. Windows peut indiquer la capture par un contour distinct.

<a id="effets"></a>

## Régler le mouvement et protéger le HUD

Dans **Direct → Rendu**, les trois interrupteurs fonctionnent en fenêtre flottante, en suivi de fenêtre et en plein écran. Ils sont éteints à la première utilisation. On peut les combiner pendant le traitement. **Ctrl + Alt + L** rappelle le panneau. **Ctrl + Alt + E** coupe tout le traitement et le rétablit avec les réglages choisis.

| Interrupteur | Premier essai | Ce qu’il faut surveiller |
|---|---|---|
| **NVIDIA Optical Flow** | Choisir **Équilibré** sur un panoramique. Passer à **Détaillé** pour examiner une petite zone. | Le mouvement matériel guide la première passe avec son propre historique. En 1080p, le calcul du mouvement seul a pris environ 1,5 ms en équilibré et 11,6 ms en détaillé. [Profils et limites](OPTICAL-FLOW.md). |
| **Stabilisation temporelle** | Commencer à **0,60**. Baisser la valeur en présence de traînées. | Le filtre aligne et mélange les résultats de deux captures après la dernière passe. Quand Optical Flow est éteint, il utilise le mouvement estimé par blocs. Le réglage **Historique temporel** du modèle reste indépendant. |
| **Protection du HUD** | Tracer un rectangle autour de la barre de vie, d’un compteur ou de sous-titres. | Les pixels d’origine remplacent la sortie traitée dans les zones désignées. Les bords sont nets. Le décor qui passe dans une zone reste lui aussi intact. |

### Tracer les zones

1. Activer **Protection du HUD**. La première zone couvre les 12 % supérieurs de l’image. Sélectionner son numéro et glisser sur l’aperçu pour la remplacer. Les boutons **Haut**, **Bas**, **Gauche** et **Droite** proposent des positions de départ.
2. Cliquer sur **+** pour ajouter une zone, jusqu’à quatre. Sélectionner un numéro puis **Retirer** pour l’enlever. Pour suspendre toutes les zones, éteindre l’interrupteur.
3. Choisir **Terminer le tracé**. **Modifier les zones** rouvre l’éditeur sans perdre les coordonnées.

Une fois la capture lancée, régler les zones sur l’aperçu réel. Les rectangles suivent les proportions de la zone traitée, quelle que soit l’échelle de calcul. Si un jeu déplace ses éléments d’interface, ajuster les rectangles manuellement. La commande **Figer l’image** conserve toujours l’original brut.

## Régler le direct

Consulter les [réglages de départ par usage](PERFORMANCES.md) et les mesures de temps de traitement, de délai et de charge de la RTX 4090.

**Passes.** Choisir **1×, 3×, 5×, 10× ou 20×** ou régler le curseur jusqu’à **100**. En fonctionnement normal, chaque nouvelle capture démarre sa propre série. À 10 passes, la capture passe dix fois dans le modèle. La sortie de chaque évaluation alimente la suivante. Seul le résultat complet est présenté. La valeur demandée est conservée lorsque la cadence baisse. Un changement de configuration interrompt le calcul périmé.

**Échelle.** La fenêtre conserve ses dimensions à l’écran. Sur un moniteur 3840 × 2160, les boutons 33 %, 50 %, 67 % et 100 % font travailler le modèle respectivement en 1280 × 720, 1920 × 1080, 2560 × 1440 et 3840 × 2160. La baisse de résolution peut adoucir les textes. **Comparaison avant / après** montre à gauche l’original à sa taille d’affichage, à droite le résultat de cette même prise.

**Modèle → Historique.** Sans Optical Flow et à une passe, cocher l’historique temporel pour garder l’état entre les captures. **Estimation standard** ajoute un guidage calculé sur les images brutes. Tester sur un panoramique lent. Désactiver l’historique en présence de traînées. À partir de deux passes par image, hors boucle et sans Optical Flow, **Historique entre les passes** agit au sein de chaque série. La capture suivante repart avec un historique vierge.

**Boucle en direct.** Activer **Boucle en direct** pour réinjecter volontairement une partie du résultat final de l’étape précédente dans la nouvelle source. Le curseur **Feedback** va de 0, capture courante, à 1, résultat précédent intégral. À 0,5, le mélange s’effectue à parts égales en lumière linéaire. **Cadence** limite les étapes par seconde. Chaque étape conserve le nombre de passes choisi. Cette boucle avance même si le contenu est immobile. **Pause** conserve le dernier résultat et sa source. Utiliser **+ 1 étape**, **Reprendre** ou **Réinitialiser**. Une coupe détectée réamorce le calcul depuis la scène courante. Pour examiner une dérive sur un original unique, choisir **Figer l’image**.

**Profils locaux.** Choisir **Direct**, **Image fixe** ou **Expérimental** puis **Charger**. Le deuxième profil, auparavant nommé **Laboratoire**, conserve les réglages enregistrés. **Sauver** remplace les réglages du profil sélectionné. La langue, les derniers paramètres, le mode et la position de la fenêtre flottante sont enregistrés dans `local/preferences-v3.txt`. Si ce fichier est absent, DLSS5IT lit `local/preferences-v2.txt`, puis à défaut `local/preferences-v1.txt`. Les anciens fichiers restent intacts. Les effets et leurs zones font partie des profils. Aucune image, aucun titre ni identifiant de fenêtre n’y figure. Resélectionner la fenêtre suivie après redémarrage. Un fichier invalide est préservé jusqu’au prochain enregistrement explicite.

**Réinitialiser les réglages** (**Reset settings**) reste accessible en bas du panneau de droite en direct et pendant l’inspection. Un clic rétablit les valeurs par défaut du rendu, du modèle et de l’affichage, dont une passe en direct, une échelle de 100 % et une opacité de 100 %. La capture en cours continue. En inspection, la série se met en pause et les passes déjà calculées restent consultables. La langue, les profils enregistrés, la source, la position de la fenêtre et le mode de capture sont conservés.

**Statistiques.** Le panneau donne le débit de captures WGC distinctes, les trames écartées à la lecture, les temps GPU et la mémoire du processus. Le p95 porte sur les dernières présentations, jusqu’à 240. **NR total** additionne les évaluations de la dernière image complète. **Après capture** mesure le temps entre acquisition de l’image et appel de présentation. Survoler les deux lignes pour lire les temps du mouvement et de la stabilisation ainsi que l’écart signé à l’horodatage WGC. Le [délai entre applications](LATENCE.md) exige une source instrumentée. Le débit du jeu peut être différent.

## Explorer une image

L’onglet **Lab** a été retiré. Depuis une capture active, choisir **Figer l’image** (**Ctrl + Alt + C**). Pour explorer une scène sans capturer le bureau, lancer `.\build\Release-ON\Release\DLSS5IT.exe --demo` depuis la racine du dépôt et laisser les dix passes sur Canal se terminer. **Retour au direct** reprend la capture précédente ou affiche le panneau Direct après la démo.

Dans la vue d’inspection, une fois le calcul arrêté, glisser un PNG sur le panneau, utiliser **Ouvrir PNG** ou choisir une scène. Les images Wesnoth et Curiosity apparaissent dans **Scènes** quand leurs [PNG locaux](CORPUS.md) sont présents. Utiliser de préférence un PNG SDR opaque de 64 à 8192 pixels par côté, dans la limite de 16 mégapixels. La DLL peut refuser certains formats.

- **Lancer** démarre une série de 1 à 100 passes. **Reprendre** poursuit une série en cours jusqu’au nombre demandé. Si la série est déjà terminée, elle repart de l’original. **Relancer** repart toujours du début. La cadence est une limite, le calcul et la lecture GPU prennent aussi du temps.
- **Boucle** continue jusqu’à **Pause** ou **Effacer**. **+ 1 passe** prolonge la dernière étape calculée. **Effacer** revient à l’original sans modifier les réglages.
- **Comparer** affiche deux images au même zoom. Glisser le séparateur, utiliser la molette pour zoomer et le bouton droit pour déplacer l’image. Cliquer sur le pourcentage pour recadrer.
- En pause, déplacer le curseur **Passe**. Le bouton **0** montre la source. La consultation ne crée pas de branche dans le calcul. Les résultats FP16 récents sont conservés dans la limite de 100 passes et de 384 Mio. Pour une grande image, seules les dernières passes et l’original restent accessibles.
- **Exporter** écrit la passe sélectionnée en PNG à taille native avec le gain affiché, sans séparateur ni commandes. Un fichier voisin `.png.json` consigne les réglages de la passe. Les fichiers existants sont protégés contre l’écrasement. Pour garder une séquence entière et ses mesures, utiliser le [banc hors ligne](BANC.md#laboratoire).

## Trois expériences à comparer

| Expérience | Réglages | Ce qu’on peut observer |
|---|---|---|
| Répétition T1 | Feedback 0, historique temporel désactivé | La même source repart dans le modèle à chaque étape. |
| Dérive T2 | Feedback 1, historique temporel désactivé, gain 1 | Chaque nouvelle entrée reprend toute la sortie précédente. Sur Wesnoth, regarder le vert du compteur « 33/39 » aux passes 1, 7 et 10. |
| Forces élevées | Cocher **Étendre les forces à 10**, intensité 1, tonalité 4, structure 5 | Sur Canal, comparer les reflets et les hautes lumières après dix passes avec T2. |

L’historique temporel du modèle et la réinjection d’images sont indépendants. Activer l’historique pour obtenir T3 ou T4. Le feedback intermédiaire mélange la source et la passe précédente en lumière linéaire. Un changement du modèle, du feedback ou de l’historique relance la série à la prochaine évaluation.

Le [gain externe](BANC.md#gain) agit sur l’affichage et l’export de 0 à 4. Il laisse les entrées suivantes intactes. Les intensités supérieures à 1 ont parfois donné exactement les mêmes pixels qu’à 1. Les réglages extrêmes peuvent écrêter des couleurs ou dégrader l’image.

## Limites de la version 1.1

Consulter la [compatibilité GPU](COMPATIBILITE.md#gpu) pour distinguer les cartes visées et la configuration testée.

Le modèle reçoit une profondeur constante de 0,5. Les mouvements estimés proviennent des deux dernières images et restent approximatifs. Le suivi se suspend sous 64 pixels par côté. Le HDR, le plein écran exclusif, les contenus protégés et les configurations multi-écrans restent hors du périmètre validé. Le logiciel n’intervient pas dans le processus du jeu.

L’image figée reprend le recadrage brut à sa résolution d’origine. La reprise de la capture efface l’historique de l’inspection. Exporter d’abord les résultats à conserver. Les images du bureau restent en mémoire, sauf export volontaire. Les journaux du processus restent sous `local/cache/`.

### En cas de problème

- **Écran noir ou contenu absent** · Arrêter par Ctrl + Alt + X. Vérifier la compatibilité avec la capture Windows et choisir une application fenêtrée non protégée.
- **Fichier manquant ou empreinte inattendue** · Vérifier la présence et l’empreinte de `local/model/nvngx_dlssnr.dll` avec [l’inventaire](TECHNIQUE.md#inventaire). La variante Streamline du même nom est distincte. Relancer le calcul avec le fichier local retenu.
- **Capture interrompue** · Le traitement tente de reconnecter la même source. Si elle reste indisponible, la lentille se ferme. Restaurer la fenêtre puis relancer.
- **Périphérique graphique indisponible** · Utiliser **Réinitialiser le moteur** si le panneau le propose. La reprise conserve l’image d’origine et vide l’historique. Si le panneau lui-même a perdu le périphérique, rouvrir l’application.

## Compiler et vérifier

Le [rapport de validation](VALIDATION.md#version-1-1) décrit les contrôles de la version 1.1. Les commandes ci-dessous créent la version de développement et les exécutables de test dans un dossier distinct.

Utiliser la [configuration MSVC du banc](BANC.md#compiler-et-tester) et le kit CUDA. L’option `-Optical` prépare également les en-têtes NVIDIA. Sans cette option, seul l’interrupteur matériel devient indisponible. Depuis la racine du dépôt sous PowerShell 7, exécuter les commandes suivantes.

```powershell
.\tools\get-ngx.ps1
.\tools\build.ps1 -Studio -Optical -Config Release -GpuTests
.\build\Release-ON\Release\DLSS5IT.exe
```

Le build interactif utilise Dear ImGui 1.91.9b. Le script vérifie le SHA-256 de l’archive et conserve ses sources sous `local/`. Le modèle communautaire reste dans `local/model/nvngx_dlssnr.dll`. Seule [l’empreinte retenue localement](TECHNIQUE.md#inventaire) est admise. Cette DLL modifiée signale `HashMismatch` au contrôle Authenticode. Aucun téléchargement de modèle, aucune injection dans le jeu. Les tests CTest du build ne chargent pas cette DLL.

Pour exercer aussi l’inférence locale et les fenêtres de test, fermer toute autre lentille et laisser le bureau disponible. Les tests graphiques font apparaître brièvement des fenêtres. Lancer les commandes séparément pour lire le journal de chacun.

```powershell
$bin = Resolve-Path .\build\Release-ON\Release
& "$bin\studio-tests.exe" $PWD.Path "$PWD\local\model\nvngx_dlssnr.dll"
& "$bin\capture-tests.exe" --long
Start-Process "$bin\DLSS5IT.exe" -ArgumentList '--free-visibility-test' -WindowStyle Hidden -Wait
Get-Content .\local\ui-test.log
Start-Process "$bin\DLSS5IT.exe" -ArgumentList '--design-test' -WindowStyle Hidden -Wait
Get-Content .\local\ui-test.log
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

Le test du labo compare les 40 sorties à `runs/j2-canal/` si ce dossier existe. Sinon, fournir en troisième argument un dossier produit par `tools/lab.ps1 -Scene canal -Passes 10` pour activer cette comparaison. Les tests de fenêtre enregistrent uniquement les vues du panneau sur des scènes synthétiques avant toute capture. Le test animé s’active si l’écran principal mesure au moins 1360 × 800.

## Premiers essais locaux du 26 décembre 2026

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
