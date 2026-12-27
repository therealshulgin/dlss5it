# Revue rouge de DLSS5IT · 2d2b5da

Essais locaux sans fenêtre, sans jeu et sans modèle privé. La machine de test utilise Windows x64, MSVC 2022 et une RTX 4090. Le [script de reprise](probes/run.ps1) réunit les [sondes GPU](probes/probe-red.cpp), le [moteur instrumenté](probes/worker.cpp) et la [reprise après erreur](probes/reset-red.cpp). Les observations ci-dessous précèdent la contre-revue. [Sorties initiales](evidence/rouge.txt) · [Avis de l’équipe bleue](contre-rouge.md).

## R1 · Une dernière capture peut garder le rendu précédent en suivi

**Impact moyen à élevé.** Dans `src/capture.cpp:646-653`, une nouvelle texture de fenêtre est publiée avec le temps fourni par Windows. Les doubles horodatages sont explicitement envisagés dans le chemin voisin (:485-493). En suivi, `src/overlay.hpp:637` fournit un moniteur nul. À horodatage égal, `src/studio.cpp:609-612,668` traite la texture comme déjà calculée. Si la source devient statique, l’écart peut durer.

**Preuve.** `worker.cpp` compile le véritable worker du dépôt avec une source synthétique qui renvoie deux publications distinctes, un effet identité sauvegardé en texture et une présentation en mémoire. Rendu D3D12 sur 128 × 96. Avec des temps différents, 2 inférences et seconde sortie 192. À temps égal, 2 présentations, 1 inférence et sortie 64 pour une seconde entrée 192. Le test prouve le traitement fautif d’une telle séquence, sans mesurer la fréquence réelle des doublons WGC.

**Correctif proposé.** Distinguer une publication ayant modifié les pixels d’une simple translation de la fenêtre. Faire progresser un numéro de contenu dans Capture lors de la copie et utiliser ce numéro dans le worker. Garder les horodatages pour le compteur et la cadence. Tester les deux temps identiques, la translation sans copie et le dernier changement avant une pause.

## R2 · Half Rate fait varier le rouge quand seul le bleu change

**Impact moyen, conditionnel.** `src/synthesis.cpp:56-67` préserve les valeurs FP16 seulement si tous les canaux sont strictement égaux. Une différence d’un niveau sur un seul canal déclenche la saturation des trois avant le mélange de gain dans `src/blend.cpp:163-171`.

**Preuve GPU.** `probe-red.cpp` utilise les shaders du dépôt, un champ nul, rouge brut 96, rouge traité 1,25 comme dans `tests/synthesis_tests.cpp:77-85`, gain 0,5. Pour bleu 96 → 97 → 96, confiance 1 et rouge brut constant, le rouge FP16 vaut 1,25 → 1 → 1,25 et l’octet affiché 242 → 197 → 242 sur les 12 288 pixels. L’entrée FP16 est synthétique. La fréquence en jeu reste à mesurer.

**Correctif proposé.** Préserver le résidu FP16 à pleine confiance, y compris pour un écart inférieur au seuil, et limiter les corrections incertaines progressivement. Reporter la saturation SDR après application du gain. Exiger une variation du rouge inférieure ou égale à un octet dans ce test. Ajouter une valeur négative.

## R3 · Échelle automatique aveugle à certaines surcharges durables

**Impact moyen.** `src/adaptive_scale.hpp:26-27` rejette toute capture espacée de plus de 500 ms si le GPU a travaillé moins de 500 ms. À 60 i/s, le budget GPU visé est de 13,33 ms. La politique de photo immobile assimile également une charge GPU presque continue à une pause.

**Preuve.** Sur 120 échantillons synthétiques du contrôleur original, 480 ms GPU tous les 500 ms donnent 50 % et la saturation. Avec les mêmes 480 ms tous les 501 ms, le résultat reste 100 % sans alerte. 499/550 donnent aussi 100 %, et 500/550 donnent 50 %. Le témoin photo 15/2000 reste à 100 %.

**Correctif proposé.** Pour les grands intervalles, intégrer la part du temps occupée par le GPU ou la présence répétée d’images en attente. Tester les cinq séquences, exiger une baisse dans les quatre surcharges soutenues et aucune réaction à la photo.

## R4 · Le planificateur peut dépasser la fréquence de l’écran

**Impact modéré, sur le plan de présentation.** L’arrondi `+0.2` dans `src/cadence.hpp:33-35` crédite des fractions de créneau à chaque capture. `src/studio.cpp:330-344` espace les envois selon ce calcul.

**Preuve.** Sur 1 800 intervalles réguliers, mesure des 1 000 derniers à 60 Hz en Auto et ×6. Le plan pour 32 entrées/s réclame 64 sorties/s, et celui à 30 ms réclame 66,67/s. À 29,99 ms il tombe à 33,34/s. Il s’agit des créneaux demandés. La perte ou le blocage réels du compositeur ne sont pas mesurés.

**Correctif proposé.** Accumuler les fractions de créneau au lieu de réutiliser une tolérance fixe. Plafonner la dette à un créneau et remettre à zéro après interruption. Vérifier le total sur les mêmes séquences, avec une tolérance d’un créneau sur la durée totale, sans dégrader 30/60 ni 10/60.

## R5 · Réinitialisation du moteur impossible si la file est pleine

**Impact élevé, déclenchement peu fréquent.** `src/studio.cpp:1008-1023` laisse passer uniquement Reinitialize après une panne mais lui impose encore la limite de douze demandes. Le worker attend cette même commande avant de vider la file (:1075-1083). L’interface ne peut alors rétablir le moteur sans relancer le programme.

**Preuve.** `reset-red.cpp` appelle la vraie bibliothèque Studio de production. Une collision fichier/dossier dans un cache temporaire provoque une erreur récupérable à l’initialisation (:209). On envoie des rafraîchissements au démarrage puis on déplace le seul fichier de test pour résoudre la collision. Avec 11 demandes, la première réinitialisation recrée le cache. Avec 12 demandes, trois tentatives de 1,5 s chacune échouent sans création du cache. La file est ensuite immuable d’après les deux branches ci-dessus. Il s’agit de l’API du worker, sans simulation de douze clics.

**Correctif proposé.** Lorsque le moteur est en erreur, remplacer atomiquement la file par une seule demande de réinitialisation et réveiller le worker. Tester 11, 12 et 13 rafraîchissements, puis vérifier la reprise et la fermeture.
