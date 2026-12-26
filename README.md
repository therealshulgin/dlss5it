# DLSS5IT

Une lentille Windows pour appliquer **DLSS 5 Neural Rendering** à une zone du bureau et observer comment l’image évolue quand le modèle retraite sa propre sortie.

**V1.1 locale · 26 décembre 2026** · Les trois modes proposent **NVIDIA Optical Flow**, une **stabilisation temporelle** et la **protection du HUD**. Chaque option possède son propre interrupteur. Le direct permet de choisir **1 à 100 passes par image**. Le dépôt ne fournit ni modèle ni bibliothèque NVIDIA.

## Essayer la lentille

Sur ce poste, ouvrir **`build/V1.1/Release/DLSS5IT.exe`**. L’interface démarre en anglais. Le sélecteur **EN / FR** en haut à droite permet de passer au français à tout moment. Le choix reste enregistré. En anglais, choisir **Live → Floating window → Open window**.

Commencer à **1×**. La capture démarre uniquement à la demande. Laisser l’exécutable dans le projet à côté de son adaptateur `lens-nvngx.dll`. Le modèle privé est chargé depuis `local/model/`.

| Pour… | Choisir | Puis… |
|---|---|---|
| Déplacer des photos, fenêtres ou vidéos sous une loupe fixe | **Fenêtre flottante** | Cliquer sur **Ouvrir la fenêtre**, la placer par la barre de titre et régler **Opacité**. Les bords permettent de la redimensionner. |
| Suivre un jeu fenêtré | **Fenêtre suivie** | Choisir le jeu dans **Source**, cliquer sur **Suivre la fenêtre** puis **Jouer** |
| Étendre le traitement à l’écran | **Plein écran** | Sur l’écran 4K de test, essayer 33 % pour un calcul 720p. Cliquer sur **Activer le plein écran** |

**Bureau à distance** est activé par défaut dans **Direct → Rendu**. Le panneau reste ouvert à côté de la fenêtre flottante, qui traite automatiquement une application à la fois. Pour inclure tout le bureau en local, désactiver cette option avant la capture. Windows peut alors masquer DLSS5IT dans une diffusion.

**Ctrl + Alt + X** arrête la capture. **Ctrl + Alt + L** bascule le verrou de la fenêtre flottante ou affiche et masque le panneau dans les deux autres modes. **Ctrl + Alt + F** étend au moniteur et revient au mode précédent. **Ctrl + Alt + E** coupe ou réactive l’effet.

Dans **Direct → Rendu**, commencer avec **Équilibré** pour le mouvement et **0,60** pour la stabilité. Activer **Protection du HUD** puis tracer sur l’aperçu les zones à garder intactes. **Terminer le tracé** ferme l’éditeur et laisse la protection active. [Guide des trois réglages](docs/STUDIO.md#effets).

Pour faire varier la force, ouvrir **Modèle**. Pour réinjecter le résultat, choisir **10×** ou ajuster le nombre de passes. **Ctrl + Alt + Page haut** ajoute une passe et **Ctrl + Alt + Page bas** en retire une. Chaque nouvelle capture amorce sa propre série, sauf si l’on active volontairement la boucle.

**Ctrl + Alt + C** envoie l’image brute au laboratoire et calcule la première passe. Choisir dix passes puis **Reprendre**, et glisser le séparateur. **Boucle** continue jusqu’à la pause. **Retour au direct** reprend la capture.

## Documentation

| Pour… | Ouvrir |
|---|---|
| Installer, régler et dépanner l’application | [Guide d’utilisation](docs/STUDIO.md) |
| Examiner les dérives de la première à la 200ᵉ passe | [Dérives visuelles](docs/DERIVES.md) |
| Comparer les vecteurs nuls et le mouvement estimé | [Mesures de stabilité temporelle](docs/MOUVEMENT.md) |
| Choisir un profil de mouvement | [Optical Flow en direct et banc de comparaison](docs/OPTICAL-FLOW.md) |
| Comprendre le délai de la V1.1 après capture et entre applications | [Mesures de latence](docs/LATENCE.md) |
| Voir les contrôles d’alignement, les erreurs provoquées et les limites | [Rapport de validation](docs/VALIDATION.md) |
| Vérifier les sources et les nombres de passes essayés dans chaque mode | [Matrice de compatibilité](docs/COMPATIBILITE.md) |
| Choisir un réglage pour jouer, traiter des photos ou regarder des vidéos | [Recommandations et performances RTX 4090](docs/PERFORMANCES.md) |
| Comprendre les choix techniques, les trois modes d’affichage et les expériences | [Dossier technique](docs/TECHNIQUE.md) |
| Suivre le développement, ses dépendances et ses critères de validation | [Feuille de route](ROADMAP.md) |
| Examiner les effets sur une capture de jeu et une photo | [Corpus et mesures J2](docs/CORPUS.md) |
| Identifier la bonne DLL locale | [Inventaire et empreintes](docs/TECHNIQUE.md#inventaire) |
| Comparer dix passes dans des conditions reproductibles | [Protocole expérimental](docs/TECHNIQUE.md#protocole) |
| Consulter le détail du premier jalon | [Premier lot de travail](ROADMAP.md#premier-lot) |

## Lancer une série locale

Après la [configuration du banc](docs/BANC.md), lancer cette commande dans PowerShell 7, puis ouvrir le fichier `comparaison.html` indiqué à la fin.

```powershell
.\tools\lab.ps1 -Scene canal -Passes 10
```

[Explorer 100 passes, ajuster la force ou utiliser son propre PNG](docs/BANC.md#laboratoire).

## Deux usages

- **Direct** · Suivre une fenêtre de jeu ou traiter une zone du moniteur avec une fenêtre flottante transparente, déplaçable et extensible à tout l’écran.
- **Laboratoire** · Figer une image, pousser les réglages, avancer passe par passe, comparer avec l’original et exporter le PNG sélectionné. En boucle continue, régler la part de la sortie précédente réinjectée à chaque étape. Le banc en ligne de commande permet d’exporter toute la séquence.

## Première mesure

Une passe de DLSS-NR sur deux scènes de 512 × 512 pixels prend environ 2,26 ms GPU après chauffe, hors capture et transferts. Les cinq répétitions d’une même scène donnent un écart RGB nul. [Résultats et protocole](docs/BANC.md).

## Dépôt local

Le projet cible Windows x64, C++20, CMake, Direct3D 12, HLSL et Dear ImGui. Les fichiers privés restent hors du suivi Git. Les entrées de test personnelles vont dans `local/`, les résultats dans `runs/` et les compilations dans `build/`. Conserver les archives tierces à leur emplacement d’origine.
