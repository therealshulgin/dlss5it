# Équipe bleue · Revue de DLSS5IT 2d2b5da

## Périmètre et méthode

Audit des transitions du panneau Direct et du moteur, des préférences, des raccourcis et du chargement. Les trois résultats retenus ont été reproduits dans une simulation C++ locale, compilée avec MSVC 19.44 en Release x64. Le script extrait les décisions du code original et utilise les vrais types de l’application. Les états du rendu et des fenêtres sont simulés. Le test B2 appelle réellement l’encodeur WIC. Aucun bureau, jeu ou modèle n’est utilisé. Les tests prouvent les comportements logiques. La qualité des pixels et la durée réelle du rendu restent à vérifier séparément.

Depuis la racine du dépôt, lancer `python docs/reviews/2d2b5da/probes/blue.py . build/review-blue-replay` avec Python 3, CMake et Visual Studio 2022. Le script accepte également un autre chemin pour le dossier de travail. [Source du test](probes/blue.py) · [Sortie obtenue](evidence/bleue.txt) · [Avis de l’équipe rouge](contre-bleu.md).

## B1 · La comparaison détruit l’étape de boucle tenue en pause

**Impact élevé pour les essais de dérive.** Une action de visualisation change le résultat que l’utilisateur voulait examiner. Le contrat est explicite dans `tests/stream_test.hpp:493–515` et dans le commentaire de `src/studio.cpp:532–534`.

**Reproduction.** Activer Demi-cadence ou la génération 2×, figer une source valide, activer la boucle, laisser trois itérations, mettre en pause. Basculer Comparer en gardant la référence originale. À 640 × 640, trois passes et horodatage constant, le témoin sans ces deux options reste à 3. Avec chacune des deux options, les deux sens de bascule font passer de 3 à 1. La simulation montre l’entrée dans le calcul même si aucune nouvelle capture n’est demandée.

**Cause.** `src/studio.cpp:43–48, 538, 618–620, 668, 714–717` utilise les options enregistrées pour décider de réinitialiser quand Comparer change. L’exécution de ces options est pourtant suspendue pendant la boucle. Le drapeau de réinitialisation force le calcul, remet le compteur à zéro et l’incrémente même en pause.

**Correction proposée.** Ne déclencher la réinitialisation liée à la comparaison que lorsque les modes de cadence ont un effet réel hors boucle. Conserver la remise à zéro lors de l’entrée ou de la sortie de boucle et le calcul d’une référence de passe absente. Étendre le test de boucle existant avec Demi-cadence puis 2×. Contrôler que le compteur d’étapes, celui des appels neuronaux et l’image conservée restent identiques après l’aller-retour.

## B2 · Une erreur d’export PNG masque le témoin ON et le compteur

**Impact moyen.** L’effet reste actif et la capture fonctionne, mais les indicateurs demandés disparaissent tant qu’aucune nouvelle commande ne remet l’erreur à zéro.

**Reproduction.** En suivi avec une image courante et les deux indicateurs activés, simuler un dossier devenu indisponible après le choix du fichier. `savePng` échoue réellement avec `0x80070003`. La simulation passe de `badge before=1` à `after=0` avec `live=1`. Une erreur d’écriture n’implique aucune modification du rendu.

**Cause.** `src/studio.cpp:848–863` place l’erreur dans le statut commun. La fonction de capture ne l’efface pas. `src/app.cpp:611–616` masque les deux indicateurs dès que ce champ contient du texte. Les images suivantes ne suffisent donc pas à les rétablir.

**Correction proposée.** Séparer les erreurs d’export des défauts de capture. Garder l’alerte dans le panneau, piloter les indicateurs selon la validité du rendu, l’état de l’effet et les protections de capture. Ajouter à un essai en suivi un échec d’écriture déterministe suivi de plusieurs images. Vérifier la visibilité des indicateurs, l’erreur dans le panneau puis une nouvelle sauvegarde réussie.

## B3 · Le bouton Retour du plein écran reste indisponible en attente d’une source

**Impact limité à l’ergonomie.** Le raccourci Ctrl + Alt + F et le bouton Arrêter restent disponibles. La session ne se bloque pas complètement.

**Reproduction.** En mode Bureau à distance et plein écran, aucune application éligible sous la fenêtre après réduction de la source. `src/overlay.hpp:404–432, 441–443` suspend la capture, ce qui empêche la vue d’être prête. La simulation rejoue 90 secondes de cet état et obtient `backDisabled=1` et `timeoutAge=0ms`. Elle ne simule pas le gestionnaire de fenêtres.

**Cause.** `src/app.cpp:596–605, 1243–1255, 1282–1289` réarme le délai pendant la suspension et désactive Retour avec le même critère que le verrouillage. Le panneau invite alors à placer la fenêtre transparente sur une source alors que le mode plein écran ne dispose pas de barre de déplacement.

**Correction proposée.** Laisser Retour utilisable en plein écran suspendu en dehors du délai de protection contre le double-clic. Adapter le conseil au plein écran et indiquer comment rendre la source visible. Tester la réduction de la seule fenêtre admissible puis Retour sans raccourci. Vérifier la restauration du mode précédent et de sa géométrie.
