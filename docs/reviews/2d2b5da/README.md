# DLSS5IT · Revue contradictoire du 27 décembre 2026

**Décision proposée · reporter la prochaine publication.** Les deux équipes ont reproduit huit comportements indésirables dans des conditions contrôlées. L’arbitrage a aussi révélé **un incident D3D12 sur le modèle réel**. Je traiterais en premier la perte du périphérique, la reprise du moteur et la conservation des résultats en pause.

Révision examinée `2d2b5da950bf6c6228f7350201ee7a4d1932f757` · Windows 11 x64 · RTX 4090 · pilote 621.01 · MSVC 19.44 · SDK 10.0.26100.0 · Release x64.

| Première lecture indépendante | Contre-revue par l’autre équipe | Pièces |
|---|---|---|
| [Rapport rouge](rouge.md) · moteur, capture, cadence et GPU | [Avis de l’équipe bleue](contre-rouge.md) · essais avec des entrées différentes | [Premiers relevés](evidence/rouge.txt) · [Variantes](evidence/contre-rouge.txt) |
| [Rapport bleu](bleue.md) · boucle, interface et erreurs | [Avis de l’équipe rouge](contre-bleu.md) · recompilation et contrôle des transitions possibles | [Premiers relevés](evidence/bleue.txt) · [Seconde exécution](evidence/contre-bleu.txt) |
| [Incident A1](incident.md) · test du modèle local | Les deux équipes ont relu la trace et le code du banc. | [Journal D3D12](evidence/dxgi.txt) |

## Arbitrage et corrections proposées

Les priorités combinent l’impact, les moyens de récupération et le niveau de preuve. Les mesures synthétiques caractérisent une condition précise. Aucune fréquence d’apparition en jeu n’a été extrapolée.

### Avant diffusion

| ID | Preuve et portée | Correctif et critère de validation |
|---|---|---|
| **A1** · Incident GPU | Après huit tailles vérifiées, la création exacte à 64 × 64 réussit, puis D3D12 renvoie `0x887A0006` avant la fin de la première passe. Un client de 480 × 320 à 12,5 % peut demander cette paire dans Live. La cause exacte reste ouverte. [Analyse](incident.md) | Écarter temporairement la paire interne 64 × 64, afficher la source brute et conserver le panneau. Vérifier sans GPU que les chemins de création et d’évaluation sont tous deux protégés. Instrumenter chaque opération avant de reprendre l’enquête. |
| **R5** · Reprise impossible | Une erreur d’initialisation est corrigée sur disque. Avec 11 demandes en attente, la reprise réussit. Avec 12, trois tentatives échouent. L’équipe bleue retrouve le défaut avec 13 envois. Il s’agit d’une saturation injectée via l’API du moteur. [Résultat](evidence/recovery.txt) · [File](../../../src/studio.cpp#L1008) | Sous le verrou, remplacer les demandes périmées par une seule réinitialisation lorsque le moteur est perdu. La première demande doit relancer le moteur même à saturation. Vérifier aussi la fermeture concurrente. |
| **B1** · Boucle en pause | Avec la demi-cadence ou la génération 2× mémorisée, basculer Comparer ramène l’itération 3 à 1. Le nombre d’appels passe de 9 à 12, puis 15 au retour. Le témoin reste à 9. L’arbitrage exécute la boucle réelle avec un modèle de substitution. [Relevé](evidence/worker.txt) · [Contrat existant](../../../tests/stream_test.hpp#L493) | Suspendre le motif de redémarrage lié à la cadence quand la boucle est active. Préserver les autres remises à zéro, notamment si une référence demandée manque. Exiger une itération, un compteur et une image inchangés à l’aller-retour avec une référence disponible. |

### Ensuite, fidélité de l’image et cadence

| ID | Preuve et portée | Correctif et critère de validation |
|---|---|---|
| **R1** · Ancienne image en suivi | Deux textures distinctes de même horodatage donnent une seule évaluation. L’entrée passe de 64 à 192, la sortie reste à 64. Avec deux temps distincts, la sortie atteint 192. En suivi, la fréquence réelle des doublons Windows reste inconnue. Le partage GPU direct impose des temps croissants. [Relevé](evidence/worker.txt) · [Décision](../../../src/studio.cpp#L609) | Distinguer une nouvelle copie de pixels d’une simple translation au moyen d’un numéro de contenu. Recalculer la dernière image sans compter deux instants distincts ni créer de faux mouvement. Tester aussi le déplacement sans copie. |
| **R2** · Discontinuité du Half Rate | À gain 0,5 et rouge FP16 synthétique de 1,25, une variation de 1/255 du bleu fait passer le rouge affiché de 242 à 197 sur 12 288 pixels. L’équipe bleue retrouve 220 → 197 avec 1,125. Les shaders sont réels. [Pixels](evidence/shaders.txt) · [Shader](../../../src/synthesis.cpp#L56) | Garder le résidu en FP16 à forte confiance et limiter progressivement les corrections incertaines. Viser un écart maximal d’un niveau sur le canal inchangé. Tester aussi les valeurs négatives et les contours. |
| **R3** · Résolution dynamique | À charge fixe de 480 ms GPU, 120 captures espacées de 500 ms font descendre l’échelle à 50 %. À 501 ms elle reste à 100 % sans alerte. Le seuil traite une charge soutenue comme une pause. [Balayage indépendant](evidence/adaptive.txt) · [Filtre](../../../src/adaptive_scale.hpp#L26) | Tenir compte de la part de l’intervalle occupée par le GPU sur plusieurs images. Exiger une baisse à 480/501 et 499/550, et une échelle stable sur l’image au repos à 15/2 000. |
| **R4** · Créneaux excédentaires | À 32 entrées/s sur une sortie 60 Hz, Auto et 6× demandent 64 présentations/s. À 30 ms, le plan atteint 66,67/s. Le nombre de présentations réellement acceptées par DXGI reste à mesurer. [Séquences](evidence/contre-rouge.txt) · [Planificateur](../../../src/cadence.hpp#L33) | Reporter les fractions de créneau disponibles entre images, plafonner le crédit et le réinitialiser après interruption. Limiter les intermédiaires sans freiner la source. Vérifier la somme sur 1 000 intervalles et les témoins 30 et 10 entrées/s à 60 Hz. |

### Interface et récupération

| ID | Preuve et portée | Correctif et critère de validation |
|---|---|---|
| **B2** · Indicateurs masqués | Après un échec WIC réel `0x80070003`, la capture continue de 1 à 7 images distinctes et l’erreur persiste. La logique du panneau masque alors ON et FPS. L’échec a été injecté après le choix du chemin. [Moteur](evidence/worker.txt) · [Décision du panneau](evidence/blue.txt) · [Condition](../../../src/app.cpp#L611) | Séparer les erreurs d’export des défauts de capture. Garder l’alerte et les indicateurs quand le rendu reste valide. Masquer les indicateurs lors d’une vraie perte de source. |
| **B3** · Retour indisponible | En plein écran diffusé sans source admissible, le bouton Retour reste désactivé pendant 90 secondes simulées. Le raccourci Ctrl + Alt + F et Arrêter restent disponibles. [Simulation](evidence/bleue.txt) · [Boutons](../../../src/app.cpp#L1282) | Autoriser Retour une fois le délai anti-double-clic écoulé, même sans image. Donner un conseil adapté au plein écran. Vérifier la restauration de la géométrie après réduction de la seule fenêtre admissible. |

## Quatre essais avant et après

Les [variantes expérimentales](probes/trials.py) sont générées dans un dossier de compilation neuf. **Le code distribué et l’exécutable de test restent inchangés.** Ces essais réduisent l’incertitude sur le mécanisme de chaque défaut. Ils ne valent pas une validation complète du correctif proposé.

| Cas | Révision examinée | Variante temporaire |
|---|---|---|
| B1 · Comparer en pause | [3 → 1 et 9 → 12 appels](evidence/worker.txt) | [3 → 3 et 9 → 9](evidence/trial-worker.txt) avec et sans demi-cadence ou 2×, dans les deux sens |
| R5 · 12 demandes | [Échec trois fois](evidence/recovery.txt) | [Reprise au premier essai](evidence/trial-recovery.txt) |
| R2 · Bleu 96 → 97 → 96 | [Rouge 242 → 197 → 242](evidence/shaders.txt) | [Rouge 242 → 242 → 242](evidence/trial-shaders.txt) |
| R3 · GPU 480 ms, intervalle 501 ms | [100 %, saturation absente](evidence/shaders.txt) | [50 %, saturation signalée](evidence/trial-shaders.txt). Le témoin photo reste à 100 %. Le seuil expérimental de 80 % reste à calibrer. |

La variante du shader passe aussi les [tests de synthèse](evidence/trial-regression.txt). La variante de l’échelle passe les [tests de cadence existants](evidence/trial-policies.txt).

## Couverture et limites

- **Compilation propre de référence.** [14 tests CTest réussis](evidence/ctest.txt), dont sept sur GPU. Les options NGX, Studio, Optical Flow, ReShade et Vulkan étaient activées.
- **Modèle privé.** [T1 à T4, séries de 20, 50 et 100 passes, exports et reprise après perte simulée](evidence/studio.txt) réussis. Les [quatre tailles standard](evidence/scale.txt) donnent des sorties FP16 identiques. Une perte simulée réussie sur file ordinaire ne couvre pas R5.
- **Moteur et interface.** La [sonde Live](probes/worker.cpp) exécute le traitement des commandes de l’application et de vraies textures D3D12. La source, l’effet identité et la sortie en mémoire remplacent la capture, le calcul neuronal et la présentation physique. La [sonde du panneau](probes/blue.py) extrait et compile les décisions de la révision examinée avec des fenêtres simulées. Les mesures de la 4090 sur les shaders sont réelles.
- **À vérifier en situation réelle.** Cette revue n’a lancé aucun jeu, manipulé aucune fenêtre utilisateur ni mesuré le balayage physique. Elle ne permet pas de conclure sur THE FINALS, sur la fréquence des doubles horodatages Windows, sur la latence de bout en bout ou sur la compatibilité des jeux DX12 et Vulkan. Les scénarios prioritaires en jeu sont le retour de pause, la surcharge, les changements de taille et les cadences source voisines de 30 i/s.

## Vérification des preuves

Depuis la racine du dépôt, la première commande contrôle les résultats enregistrés avec Python 3, sans lancer le GPU. La seconde reconstruit les sondes sur Windows avec PowerShell 7, Python 3, Visual Studio 2022 et les [dépendances locales du projet](../../../README.md). Utiliser la révision indiquée en tête pour que les fragments vérifiés correspondent. Le dossier de résultats est créé sous `build/`.

```powershell
python docs/reviews/2d2b5da/probes/check.py docs/reviews/2d2b5da/evidence --trial
pwsh -NoProfile -File docs/reviews/2d2b5da/probes/run.ps1 -Trial
```

Le vérificateur affiche `OK` quand l’observation attendue est retrouvée, y compris pour un défaut de la révision de référence. Il compare séparément les variantes. Le script ne charge aucun modèle privé et exclut le cas A1. Les relevés publiables omettent les chemins locaux, les lignes de compilation et les identifiants de périphérique. Les versions initiales des rapports ont été conservées avec des liens vers les pièces regroupées.
