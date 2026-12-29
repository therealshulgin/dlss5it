# Revue contradictoire de la génération NVIDIA · 29 décembre 2026

**Différer la publication de la branche expérimentale.** Je retiens neuf défauts reproductibles et une décision de compatibilité. Trois corrections sont prioritaires. Le MFG adaptatif doit réessayer après un pic, le changement de budget doit préserver la dernière image réelle et Live doit comptabiliser le travail de génération. Le contrôle porte sur `v1.4.1..f55fa91`, 44 fichiers modifiés dans `dev/native-dlssg`. La version publique 1.4.1 ne contient pas ce prototype.

[Équipe rouge](rouge.md) · [Contre-revue par la bleue](contre-rouge.md) · [Équipe bleue](bleue.md) · [Contre-revue par la rouge](contre-bleu.md) · [Intégration](integration.md) · [Arbitrage sur la 4090](arbitrage.md)

## Décision par constat

Les liens donnent la reproduction, les témoins, le chemin du code et les limites de chaque preuve. P1 désigne les corrections à faire en premier, P2 les autres défauts fonctionnels ou de validation, P3 les diagnostics en situation dégradée. La priorité tient compte des conséquences et des conditions nécessaires, sans estimation de fréquence en jeu.

| Priorité | Preuve et portée | Correctif proposé et critère de sortie |
|---|---|---|
| **P1 · B1** | [Reprise de l’adaptatif](bleue.md). À budget et charge constants, le coût d’un premier appel lent reste mémorisé à ×1. Zéro nouvel essai sur 600 groupes simulés. [Live sur GPU](evidence/worker.txt) donne 0/40 intermédiaires après un retard injecté contre 40/40 en contrôle. | Faire expirer la mesure devenue ancienne. Réamorcer puis essayer ×2 à intervalles bornés si la marge le permet. Exiger une reprise sans action, sans essais pendant un mouvement rapide ou quand la cadence de l’écran est déjà saturée. |
| **P1 · R2** | [Annulation en cours de paire](rouge.md). Si le budget change pendant l’envoi de l’intermédiaire et si la source cesse d’émettre, la dernière réelle manque en série et en parallèle. [Le récepteur mémoire](arbitrage.md) conserve l’intermédiaire après 45 lectures vides. | Prendre en compte le nouveau budget au groupe suivant et terminer la réelle déjà prête. Garder les annulations de fermeture et de changement de cible. Exiger la dernière réelle sans nouvelle entrée ni nouvelle passe. |
| **P1 · I1** | [Coût GPU incomplet dans Live](integration.md). Pour 10 + 8 ms injectées, le relevé indique 18 ms, le panneau et son p95 indiquent 10 ms. L’échelle reste à 100 % au lieu de 87,5 %. [Écart reproduit](arbitrage.md) sur la même image du moteur Live. | Compter le travail des files une fois par capture terminée, à la collecte, pour le panneau, le badge, le p95 et l’échelle. Exiger une décision identique à travail égal. Préserver les mesures de temps écoulé indépendantes. |
| **P2 · R1** | [Boucle en pause](contre-rouge.md). Modifier une option NVIDIA sans effet sur la boucle ramène les itérations de 3 à 1. Trois appels supplémentaires, y compris [avec le moteur complet](evidence/worker.txt) et le modèle de substitution. | Différer ces options jusqu’à la sortie de boucle. La pause doit conserver les neuf appels et trois itérations jusqu’au prochain pas volontaire. |
| **P2 · A1** | [Zones HUD](arbitrage.md). La réelle reste protégée. Toutes les intermédiaires de la mire mobile ont des pixels modifiés dans le masque à ×2, ainsi qu’à ×6 avec SM86. L’avertissement de l’interface ne précise pas cette limite de la protection. | Restaurer les zones après interpolation sur les deux chemins de sortie. Le [témoin GPU](evidence/hud.txt) restitue exactement les pixels internes et conserve l’extérieur. Mesurer ensuite le coût et la lisibilité en mouvement. |
| **P2 · B2** | [Essai en mouvement](contre-bleu.md). Une seule ligne suffisamment différente au dernier groupe de calibration peut faire accepter 900 groupes, même sans signal de mouvement après calibration. | Séparer génération, mouvement et distinction des lignes. Rendre l’essai de mouvement non concluant si le signal ou les différences manquent après calibration. Afficher la couverture par tranche. |
| **P2 · I2** | [Choix du GPU](integration.md). Dans les inventaires mixtes simulés 4090/5090 avec option Ada, permuter l’ordre Plug-and-Play inverse la demande de SM86 pour un même choix DXGI. | Fonder la décision sur l’adaptateur de rendu dans la voie textures. Préserver l’ordre d’initialisation de Streamline. Si le choix est ambigu, conserver le moteur standard et expliquer la décision. Tester les deux ordres. |
| **P3 · R3** | [Erreur en milieu de groupe](contre-rouge.md). À ×4, une exception injectée à la troisième évaluation efface le compte de deux intermédiaires déjà acceptées. Un refus ordinaire préserve ces comptes. | Transmettre le résultat partiel et l’exception ensemble. Consigner les succès une seule fois et l’interruption avant le repli, sans réelle fictive. |
| **P3 · B3** | [Statistiques DXGI du banc](bleue.md). Les observations faites lors d’un réamorçage à ×1 après coupure tardive peuvent manquer à la paire précédente. [Contre-épreuve](contre-bleu.md) avec une observation répétée. | Collecter les observations valides avant de filtrer les paires ×2. Retrouver la paire précédente si les associations concordent. La rejeter en cas de conflit. Maintenir le réamorçage hors du nombre de paires. |

**I3 · Décision de compatibilité distincte.** Un INI SM86 actif peut [plafonner ou bloquer le moteur standard](integration.md) même lorsque le mod n’est ni demandé ni résident. Le comportement est prouvé avec des configurations temporaires et des capacités simulées. La portée du plafond hors du kit n’est pas spécifiée. Je recommande de neutraliser cet INI hors extension, de conserver sa validation stricte quand le mod est requis ou chargé et de le préciser dans le guide. Ne pas déduire du scénario simulé qu’une 4090 standard offre ×4.

## Ce que la revue change pour les performances

Les défauts de reprise et de comptage justifient de corriger le moteur avant de poursuivre les optimisations. **Les 16,85 ms de médiane et 24,62 ms de p95 dans la cour de THE FINALS restent étayées** pour l’essai historique en ×2 fixe, de l’acquisition au début du `Present` réel, en 1080p interne sur une sortie 4K à 60 Hz. Ce chronométrage est indépendant du cumul GPU de I1. La [relecture des journaux](arbitrage.md) vérifie que les deux essais sans coupure ne dépendent pas du faux positif B2. Le tir avec coupure reste non concluant pour du ×2 continu. Aucun nouvel essai en jeu ni mesure clavier-écran pendant la revue.

## Méthode et reproduction

Les équipes ont d’abord produit leurs sondes indépendamment. Chacune a rejoué les sondes CPU de l’autre et varié les entrées. L’équipe rouge a également rejoué l’intégration. Les deux ont relu les résultats GPU de l’arbitrage. Les essais complémentaires de la boucle et des durées par image ont été effectués à l’arbitrage. Les [21 tests existants](evidence/controls.txt), dont 11 GPU, passent. Ces contrôles ne couvraient pas les contre-exemples ci-dessus.

Exécuter les commandes depuis la racine du dépôt avec les sources à `f55fa91` et le présent dossier de revue disponible. Les sondes extraient des portions de code de cette révision. Elles caractérisent les défauts et leurs témoins. Un code de retour zéro signifie que les assertions de la revue sont satisfaites. Pour transformer les sondes en tests de régression, adapter les extractions et remplacer les attentes de défaut par les critères de sortie.

**CPU.** PowerShell 7 x64, MSVC 2022 avec SDK Windows, CMake et Python. Les variantes réemploient les extraits créés par les premières commandes. Les durées, erreurs, capacités matérielles et retours de présentation simulés sont détaillés dans chaque rapport.

```powershell
$review = 'docs/reviews/f55fa91/probes'
pwsh -NoProfile -File "$review/rouge/replay.ps1"
pwsh -NoProfile -File "$review/bleue/run.ps1"
python "$review/integration/run.py"
pwsh -NoProfile -File "$review/contre-rouge/run.ps1"
pwsh -NoProfile -File "$review/contre-bleu/run.ps1"
```

**GPU.** Utiliser les dépendances locales du [guide DLSS-G](../../DLSS-G.md#L143) et le runtime NVIDIA compatible. La compilation de la machine inclut aussi Optical Flow, ReShade et Vulkan. Le modèle DLSS-NR est remplacé par une opération déterministe dans les deux sondes d’arbitrage. Laisser le GPU libre pendant les tests de cadence.

```powershell
cmake -S . -B build/FG-Tests -G "Visual Studio 17 2022" -A x64 -DLENS_NGX=ON -DLENS_STUDIO=ON -DLENS_DLSSG=ON -DBUILD_TESTING=ON -DLENS_OPTICAL=ON -DLENS_RESHADE=ON -DLENS_VULKAN=ON
cmake --build build/FG-Tests --config Release --parallel 4
ctest --test-dir build/FG-Tests -C Release --output-on-failure
pwsh -NoProfile -File ./docs/reviews/f55fa91/probes/arbitrage/hud.ps1
pwsh -NoProfile -File ./docs/reviews/f55fa91/probes/arbitrage/worker.ps1
```

**SM86, contrôle facultatif.** Dans un dossier de test séparé déjà équipé du kit local R3, placer les deux exécutables `build/review-f55-arbitrage/hud/hud.exe` et `build/FG-Tests/Release/texture-fg-tests.exe`. Depuis ce dossier, en indiquant le chemin absolu du dépôt dans `$root`, exécuter dans une session dédiée sur Ada. Aucune DLL n’est fournie dans cette revue.

```powershell
$plugins = Join-Path $root 'local/streamline-2.14.16/bin/x64'
$env:DLSS5IT_SM86_ADA = '1'
.\hud.exe $plugins
.\texture-fg-tests.exe $plugins
```

Contrôler `community=1` et `max=6` avant d’interpréter les résultats ×6. Le premier champ indique la présence du module dans le processus. Pour les anciennes séries, [archives.ps1](probes/arbitrage/archives.ps1) lit uniquement les trois fichiers locaux déjà disponibles dans `runs/ngx-x2-1229`. Les [compteurs extraits](evidence/archives.txt) sont fournis sans traces brutes de la machine.
