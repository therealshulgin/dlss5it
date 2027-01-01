# Profils par application · DLSS5IT

[Guide de Direct](STUDIO.md) · [Feuille de route](../ROADMAP.md#version-1-4)

Le profil d’une application se charge quand on choisit une fenêtre de cette application. Il faut d’abord créer le lien. Choisir une source ou charger un profil ne démarre aucune capture.

## Associer un jeu

1. Dans **Direct → Fenêtre suivie**, choisir le jeu dans **Source**. Il peut rester à l’arrêt dans DLSS5IT pendant le réglage.
2. Régler les passes, l’échelle, les effets, la cadence et le HUD. On peut aussi charger un des trois **Profils locaux** comme point de départ.
3. En bas du panneau de droite, sous **Profil par application**, vérifier le nom de l’exécutable et cliquer sur **Lier les réglages actuels** (*Link current settings*).
4. Choisir une autre application, puis revenir au jeu. Le repère **Auto** indique qu’un profil est associé. Après redémarrage, choisir de nouveau la source pour retrouver ses réglages.

**Sauver** (*Update*) actualise le profil de cette application. **Recharger** (*Reload*) annule les essais faits depuis le dernier enregistrement. **Délier** (*Unlink*) supprime l’association et rétablit les réglages qui précédaient le choix de l’application. Les trois profils locaux possèdent leurs propres boutons de chargement et d’enregistrement.

## Ce qui change au passage d’une application à l’autre

- Le profil contient les réglages de rendu et de modèle, le comparateur, la boucle, les effets, les zones du HUD, la cadence, les options expérimentales, les indicateurs et le raccourci de l’effet. Le format 8 ajoute le rendu découplé et le budget de génération. Tous deux démarrent désactivés lors de la migration.
- Depuis la version 1.7, les profils conservent le choix [**AMD FSR 3.1**](FSR-FG.md) ou **Désactivée**. La sélection de [NVIDIA DLSS-G](DLSS-G.md), son facteur, le MFG adaptatif et la génération découplée valent uniquement pour la session en cours. Sélectionner de nouveau NVIDIA dans [Direct → Génération d’images](STUDIO.md#moteurs) après redémarrage. Dans la version 1.6, les profils conservent le réglage de génération locale et les commandes se trouvent dans **Rendu**.
- La langue, le mode de capture, la géométrie, l’opacité, le choix de la capture directe et les trois profils locaux restent indépendants. Si Windows refuse le raccourci demandé, DLSS5IT conserve le précédent et affiche un avertissement.
- Le rappel se fait une fois en changeant d’exécutable. Déplacer ou redimensionner la fenêtre, changer son titre ou basculer entre deux fenêtres du même exécutable conserve les ajustements en cours.
- Quitter une application liée rétablit les réglages précédents ou charge le profil de la nouvelle cible. Les ajustements d’essai se perdent si on quitte la cible sans cliquer sur **Sauver**. Ils ne remplacent pas le profil global à la fermeture.

Si une autre application occupe le raccourci global au moment du retour, la touche précédente reste utilisable pendant la capture. L’enregistrement automatique conserve la préférence globale. DLSS5IT réessaie de la réserver à la prochaine ouverture. Choisir explicitement une nouvelle touche remplace la préférence en attente.

## Modes et limites

Le suivi utilise la fenêtre sélectionnée, y compris avant le démarrage de la capture. En **Fenêtre flottante** et **Plein écran**, activer **Bureau à distance** pour qu’une fenêtre précise serve de cible. Le profil de cette cible est accessible pendant la capture. En capture de moniteur, DLSS5IT n’attribue aucun profil au bureau entier et ne déduit pas la cible à partir de la fenêtre au premier plan.

Un émulateur partage un seul profil entre ses jeux si tous utilisent le même exécutable. Deux copies installées dans des répertoires différents ont chacune leur profil. Déplacer l’exécutable oblige à refaire le lien. Si Windows refuse l’identification du processus, les réglages manuels restent disponibles. Le test sur deux jeux tiers en alternance reste à réaliser.

## Formats des réglages

La 1.8 enregistre au format **14**, qui ajoute le [choix du réseau](STUDIO.md#reseau). Les formats 1 à 13 gardent le réseau complet. La 1.7 ne lit pas un profil d’application enregistré au format 14. Sauvegarder `local/app-profiles` avant d’y revenir.

Le format **13** ajoute la protection automatique du HUD. Elle reste désactivée lors de la lecture des formats 1 à 12. Les rectangles manuels conservent leur état. Le format 12 a introduit le choix de génération dans les préférences globales, les trois profils nommés et les profils par application. Le budget de génération et le filtre de résolution sont indépendants. Sauver un profil pendant une session NVIDIA conserve le choix FSR ou Désactivée qui précédait la sélection de NVIDIA.

| Situation | Réglage de génération |
| --- | --- |
| Premier démarrage, réinitialisation ou ancien profil des formats 1 à 5 | AMD FSR 3.1 à 2× si disponible |
| Ancien profil des formats 6 à 11 avec GPU local en Auto ou 2× à 6× | Migration vers AMD FSR 3.1 à 2× si disponible |
| Ancien profil des formats 6 à 11 avec génération explicitement désactivée (`mfg=1`) | Désactivée |
| Profil au format 12, 13 ou 14 | AMD FSR 3.1 à 2× ou Désactivée selon le choix enregistré |

Sans prise en charge de FSR, Direct laisse la génération désactivée et conserve la préférence FSR pour le prochain démarrage. Il ne sélectionne jamais NVIDIA automatiquement. **Réinitialiser les réglages** préserve les profils nommés.

Le format 9 ajoute la préférence DXGI, la cadence adaptative et la calibration aux réglages globaux et aux profils. Le format 10 ajoute la priorité au mouvement, désactivée à la lecture des versions précédentes. Elle reste mémorisée si la cadence adaptative est coupée et reprend uniquement avec elle. Le profil conserve le nombre maximal de passes. Les mesures de session restent en mémoire. La préférence DXGI reste inactive en suivi de fenêtre et en diffusion. Vérifier la [source effective](ADAPTATION.md) avant de comparer deux profils.

Le format 11 ajoute le choix entre **Détail d’origine**, nommé **Bilinéaire GPU** dans la 1.7, et [**DLSS Super Resolution**](SUPER-RESOLUTION.md) aux préférences et aux profils. La migration conserve l’échelle et laisse SR désactivé jusqu’à son activation explicite. Un profil demandant SR reste lisible sur une autre machine, même si sa DLL manque. L’état actif reste propre à la session.

## Stockage local

Chaque lien crée un fichier dans `local/app-profiles/`. Son nom est l’empreinte SHA-256 du chemin de l’exécutable, normalisé sans tenir compte de la casse. Cette empreinte permet de reconnaître une installation. On peut retrouver une correspondance si l’on connaît déjà son chemin. Conserver ce dossier privé.

Les fichiers ne contiennent ni chemin, ni titre de fenêtre, ni image, ni DLL. L’enregistrement réutilise la validation et le remplacement atomique des préférences. Si un fichier est illisible, le panneau l’indique et laisse le fichier en place jusqu’à une demande explicite de remplacement. L’échange JSON de profils reste à développer.

## Vérification

Le test [app-profiles](../tests/app_profiles_tests.cpp) utilise des identités synthétiques et un répertoire temporaire. Il couvre les chemins Unicode, les homonymes, le changement de cible, les raccourcis refusés, les fichiers endommagés et la suppression d’une association. Le test vérifie aussi qu’un verrou empêchant le remplacement du fichier préserve l’ancien profil et ne laisse aucun fichier temporaire. La commande suivante suppose une compilation de test avec `BUILD_TESTING=ON` et `LENS_NGX=ON`.

```powershell
ctest --test-dir build/Release-ON -C Release -R '^app-profiles$' --output-on-failure
```

Le scénario [`--profile-test`](../tests/profile_smoke.hpp) exerce en plus le panneau Windows avec un dossier isolé. Il identifie son propre processus, modifie le titre de sélection, vérifie le rappel après relecture des préférences et contrôle que la capture reste arrêtée.
