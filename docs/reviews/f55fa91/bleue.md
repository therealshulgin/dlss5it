# Revue indépendante bleue · MFG NVIDIA

Périmètre `v1.4.1..f55fa91`. Un défaut de reprise dans la sortie adaptative et deux défauts du banc de mesure. Le premier peut priver une session d’interpolation jusqu’à une coupure ou un changement de conditions. Les deux autres concernent l’interprétation des essais.

## Rejouer

Depuis la racine de la révision examinée, utiliser PowerShell 7 x64 avec MSVC 2022 et le SDK Windows.

```powershell
pwsh -NoProfile -File ./docs/reviews/f55fa91/probes/bleue/run.ps1
```

Le [script](probes/bleue/run.ps1) extrait dans `build/review-f55-bleue/` la classe `NativeOutput` en remplaçant son horloge, puis les métriques et les conditions du verdict du banc. La [sonde](probes/bleue/blue.cpp) inclut directement `native_cadence.hpp`, `studio.hpp` et les fragments extraits. Les assertions caractérisent les défauts de cette révision. Deux exécutions consécutives donnent les [mêmes résultats](evidence/bleue.txt).

Exécution CPU, horloge déterministe et appels graphiques simulés pour B1. Échantillons et compteurs synthétiques pour B2 et B3. Aucune capture réelle, inférence, DLL privée, fenêtre ou opération GPU. Les nombres imposés en entrée ne mesurent ni les performances du jeu ni un affichage physique.

## B1 · Un pic isolé peut bloquer le MFG adaptatif à 1×

**Priorité haute, moteur.** Lancer 610 groupes synchrones à plafond 2×, sans perte, mouvement rapide ou coupure. De l’acquisition au transfert à la sortie, le coût imposé est de 8 ms. De l’entrée dans l’interpolation à la fin de la copie, il est de 1 ms sauf sur un appel choisi, hors amorçage. Toutes les présentations simulées réussissent. La sonde exécute `submit` puis `take` pour chaque groupe.

| Source et écran | Budget | Pic unique | Groupes interpolés du 11ᵉ au 610ᵉ sans pic | Pic au premier appel | Même pic et reset au groupe 11 | Pic au quatrième appel |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| 60 Hz sur 144 Hz | 20 ms | 12 ms | 600 | 0 | 597 | 600 |
| 30 Hz sur 60 Hz | automatique | 48 ms | 600 | 0 | 597 | 600 |

**Mécanisme.** [NativeOutput](../../../src/native_output.hpp#L177) transmet `cost_` au contrôleur. Au premier appel normal, la mesure vaut directement le coût du pic. [NativeCadence](../../../src/native_cadence.hpp#L41) retient le maximum entre la période de rafraîchissement et ce coût. Dans le premier essai, la marge exploitable vaut 20 − 8 − 0,6 = 11,4 ms pour un coût mémorisé de 12 ms. Dans le second, elle vaut environ 43,1 ms pour 48 ms. La décision suivante tombe donc à 1×. La [boucle des intermédiaires](../../../src/native_output.hpp#L234) (lignes 234–246) est alors vide. Elle est le seul endroit qui rafraîchit le coût hors reset. Les 600 groupes suivants ne font **aucun nouvel essai**. Les images réelles continuent, `nativeLast` vaut 1, ce qui ne déclenche pas la [réinitialisation](../../../src/studio.cpp#L1459) (voir aussi ligne 427). Tant que les entrées restent identiques, la même décision se répète.

**Correction proposée.** Dater la dernière mesure de coût et autoriser un essai 2× après une période de repli quand le mouvement, la cadence et le temps disponible le permettent. Réamorcer l’historique avant l’essai. Espacer les tentatives en cas de surcharge persistante, préserver les garde-fous de mouvement et la priorité à l’image réelle. Compléter les [tests actuels](../../../tests/performance_tests.cpp#L145), qui réinjectent eux-mêmes un coût faible, par ces deux essais en boucle fermée. Vérifier la reprise sans reset et l’absence de tentative si le budget restant ne couvre même pas un intervalle écran. Ce résultat ne permet pas d’attribuer les séries 1× de THE FINALS à ce défaut.

## B2 · Le banc valide un essai en mouvement avec une seule ligne distincte pendant la calibration

**Priorité moyenne, validation.** Rejouer les conditions de `--external … game --textures --2x --parallel --moving` avec 900 groupes sur 30 s. Les 900 acquisitions fraîches, 900 inférences terminées, 900 intermédiaires et 900 réels acceptés sont encodés dans les échantillons et compteurs. Le focus est déclaré sur le jeu. Les 150 premiers groupes représentent la calibration. Chaque groupe contient une mesure de la différence minimale entre les trois lignes centrales. La différence vaut 2 pour les groupes distincts et 0 pour les autres.

| Groupes au-dessus du p95 de repos sur les 25 s | Lignes distinctes pendant la calibration | Groupes distincts sur les 25 s | Verdict et succès |
| ---: | ---: | ---: | --- |
| 0 | 0 | 0 | INCONCLUSIVE, non |
| 0 | 1 | 0 | GENERATED, oui |
| 750 | 1 | 0 | GENERATED, oui |
| 750 | 150 | 750 | GENERATED, oui |

**Mécanisme.** Le [banc](../../../tests/native_fg_focus.cpp#L538) calcule et affiche le nombre de variations au-dessus du p95 de repos par tranche. Le [verdict global](../../../tests/native_fg_focus.cpp#L579) englobe les 30 s. Les lignes 593–603 vérifient le nombre de mesures de scène et de pixels, puis exigent seulement `m.substantial > 0` sur l’ensemble. La seule différence significative peut donc précéder la consigne de mouvement. La ligne 630 accepte ce verdict. Une ligne identique ne démontre pas deux images complètes identiques. Le défaut porte sur l’absence de preuve de mouvement et de distinction après la calibration, même quand les décomptes DXGI sont corrects.

**Correction proposée.** Séparer le résultat de génération, la présence de mouvement mesurable et la couverture des lignes distinctes. Conserver les compteurs globaux, évaluer ces deux derniers critères sur les 25 s demandées et rendre un essai `--moving` non concluant en l’absence de signal ou de groupe distinct sur cette période. Publier le numérateur et le dénominateur de chaque critère. Exiger tous les groupes distincts pour une affirmation portant sur toutes les paires. Conserver les quatre témoins. Le [rapport de THE FINALS](../../VALIDATION.md#finals-x2) détaille déjà ses compteurs indépendamment du verdict.

## B3 · Une coupure efface des observations utiles pour la paire précédente

**Priorité basse, diagnostic DXGI.** Donner au banc deux paires 2× puis un troisième groupe, soit 2×, soit réamorcé à 1× lors d’une coupure. Les observations concernent des envois antérieurs. Seuls changent la nature et les données de présentation du troisième groupe.

- Le troisième groupe observe les identifiants 3 et 4 aux rafraîchissements 10 et 11. Le banc compte une paire adjacente avec un troisième groupe 2×, zéro en cas de coupure. Les deux observations disponibles sont perdues.
- Témoin contradictoire synthétique. Les groupes précédents ont associé les identifiants 1 et 2 aux rafraîchissements 10 et 11. Le troisième groupe associe à nouveau l’identifiant 2 au rafraîchissement 12. Le banc invalide cette paire en 2×. Il la conserve en cas de coupure. Ce témoin exerce la règle de rejet des conflits, sans supposer la fréquence de tels relevés sur Windows.

**Mécanisme.** La sortie [interroge DXGI](../../../src/native_output.hpp#L171) au début et [avant le réel](../../../src/native_output.hpp#L274) même lors du réamorçage 1× en mode fixe. [Studio](../../../src/studio.cpp#L442) transmet les relevés. [Metrics](../../../tests/native_fg_focus.cpp#L165) n’appelle `observe` qu’à l’intérieur de `f.generated == 1` aux lignes 176–178. Les relevés du groupe réamorcé échappent à la collecte et au contrôle de cohérence des lignes 145–155. Le défaut concerne les statistiques de correspondance. Le contrôle strict du 2× continu reste négatif lors d’une coupure.

**Correction proposée.** En mode `measurePairs`, collecter les relevés non nuls de chaque groupe valide avant de sélectionner les paires 2× pour les calculs de délai et de dénombrement. Les deux essais sans conflit doivent donner une paire adjacente et les deux avec conflit zéro. Le groupe de réamorçage reste exclu de `x2_n`. Aucun de ces compteurs ne prouve le balayage physique.
