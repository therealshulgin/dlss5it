# Profils par application · DLSS5IT 1.6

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
- Le facteur [NVIDIA DLSS-G](DLSS-G.md), le MFG adaptatif et la génération découplée valent uniquement pour la session en cours. Après un redémarrage, choisir à nouveau ces options dans **Direct → Rendu**.
- La langue, le mode de capture, la géométrie, l’opacité, le choix de la capture directe et les trois profils locaux restent indépendants. Si Windows refuse le raccourci demandé, DLSS5IT conserve le précédent et affiche un avertissement.
- Le rappel se fait une fois en changeant d’exécutable. Déplacer ou redimensionner la fenêtre, changer son titre ou basculer entre deux fenêtres du même exécutable conserve les ajustements en cours.
- Quitter une application liée rétablit les réglages précédents ou charge le profil de la nouvelle cible. Les ajustements d’essai se perdent si on quitte la cible sans cliquer sur **Sauver**. Ils ne remplacent pas le profil global à la fermeture.

Si une autre application occupe le raccourci global au moment du retour, la touche précédente reste utilisable pendant la capture. L’enregistrement automatique conserve la préférence globale. DLSS5IT réessaie de la réserver à la prochaine ouverture. Choisir explicitement une nouvelle touche remplace la préférence en attente.

## Modes et limites

Le suivi utilise la fenêtre sélectionnée, y compris avant le démarrage de la capture. En **Fenêtre flottante** et **Plein écran**, activer **Bureau à distance** pour qu’une fenêtre précise serve de cible. Le profil de cette cible est accessible pendant la capture. En capture de moniteur, DLSS5IT n’attribue aucun profil au bureau entier et ne déduit pas la cible à partir de la fenêtre au premier plan.

Un émulateur partage un seul profil entre ses jeux si tous utilisent le même exécutable. Deux copies installées dans des répertoires différents ont chacune leur profil. Déplacer l’exécutable oblige à refaire le lien. Si Windows refuse l’identification du processus, les réglages manuels restent disponibles. Le test sur deux jeux tiers en alternance reste à réaliser.

## Stockage local

Chaque lien crée un fichier dans `local/app-profiles/`. Son nom est l’empreinte SHA-256 du chemin de l’exécutable, normalisé sans tenir compte de la casse. Cette empreinte permet de reconnaître une installation. On peut retrouver une correspondance si l’on connaît déjà son chemin. Conserver ce dossier privé.

Les fichiers ne contiennent ni chemin, ni titre de fenêtre, ni image, ni DLL. L’enregistrement réutilise la validation et le remplacement atomique des préférences. Si un fichier est illisible, le panneau l’indique et laisse le fichier en place jusqu’à une demande explicite de remplacement. L’échange JSON de profils reste à développer.

## Vérification

Le test [app-profiles](../tests/app_profiles_tests.cpp) utilise des identités synthétiques et un répertoire temporaire. Il couvre les chemins Unicode, les homonymes, le changement de cible, les raccourcis refusés, les fichiers endommagés et la suppression d’une association. Le test vérifie aussi qu’un verrou empêchant le remplacement du fichier préserve l’ancien profil et ne laisse aucun fichier temporaire. La commande suivante suppose une compilation de test avec `BUILD_TESTING=ON` et `LENS_NGX=ON`.

```powershell
ctest --test-dir build/Release-ON -C Release -R '^app-profiles$' --output-on-failure
```

Le scénario [`--profile-test`](../tests/profile_smoke.hpp) exerce en plus le panneau Windows avec un dossier isolé. Il identifie son propre processus, modifie le titre de sélection, vérifie le rappel après relecture des préférences et contrôle que la capture reste arrêtée.
