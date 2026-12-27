# A1 · Perte du périphérique D3D12 pendant l’essai de redimensionnement

[Décision de revue](README.md) · [Journal complet](evidence/dxgi.txt) · [Avis rouge](contre-bleu.md) · [Avis bleu](contre-rouge.md)

**Décision de précaution.** Je suspendrais la diffusion jusqu’à ce que le moteur évite la paire interne 64 × 64 et que l’on puisse localiser une éventuelle récidive. Un incident a été enregistré. La dimension à elle seule n’est pas identifiée comme cause.

## Ce qui a été fait

Sur la RTX 4090, pilote 621.01, un test hors écran a utilisé la mire Canal de 1 920 × 1 080 et le modèle local accepté. Le test part de [scale_model_tests.cpp](../../../tests/scale_model_tests.cpp). Les quatre combinaisons prévues par le projet ont d’abord produit des images identiques, avec et sans réutilisation de la capacité réservée. [Témoin](evidence/scale.txt).

Le test complémentaire conserve le même moteur pendant toute la séquence. À chaque taille, il calcule d’abord une passe avec une allocation exacte, remonte à 1 920 × 1 080 puis demande la même taille en réutilisant cette capacité. Il compare les sorties FP16. Les largeurs choisies sont 1 679, 1 599, 1 353, 963, 961, 480, 127, 65 et 64 pixels. La hauteur suit le rapport 9/16, arrondi à l’entier le plus proche avec un minimum de 64. Ces tailles ont été imposées au moteur hors du panneau.

| Étape du journal | Constat |
|---|---|
| Lignes 1 à 101 | Huit paires terminées, jusqu’à 65 × 64 inclus. Pour chacune, erreur moyenne et maximale nulles et zéro pixel différent. |
| Lignes 102 à 105 | La demande suivante porte sur l’allocation exacte de 64 × 64. La création NGX termine et affiche 9,2969 ms. |
| Lignes 106 à 110 | Libération des ressources puis message `D3D12 device status failed (HRESULT 0x887A0006)`. Le processus renvoie 1. La ligne de fin de la passe exacte 64 × 64 manque. La variante à capacité conservée pour cette taille n’a pas été exécutée. |

Le [contrôle D3D12](../../../src/gpu.cpp#L162) lit `GetDeviceRemovedReason()`. L’en-tête du SDK Windows 10.0.26100.0, `shared/winerror.h`, ligne 59396, associe le code à `DXGI_ERROR_DEVICE_HUNG`. Le journal Système a enregistré une erreur `nvlddmkm` 153 le 27 décembre 2026 à 23 h 45 min 48 s, heure locale, environ quatre secondes avant la fermeture du journal du test. Cette concordance ne suffit pas à conclure au redémarrage du pilote. La carte répondait ensuite à `nvidia-smi` et les essais D3D12 sans modèle ont abouti.

## Ce que la preuve permet de conclure

Les [transferts des textures de mouvement et de profondeur](../../../src/nr.cpp#L249) et [l’évaluation suivante](../../../src/nr.cpp#L278) peuvent tous passer par le même contrôle D3D12. Le journal situe l’intervalle de détection. Il ne permet pas de choisir l’opération en cause, d’attribuer l’erreur à la DLL ou au pilote, ni d’exclure l’effet des redimensionnements qui précèdent. Une exécution réussie à 65 × 64 ne définit pas un seuil sûr.

Le [curseur](../../../src/app.cpp#L1416) autorise 12,5 %. Le [calcul de chaque axe](../../../src/studio.cpp#L663) arrondit la dimension multipliée par l’échelle puis la borne entre 64 et 8 192. À 480 × 320 et 12,5 %, les dimensions 60 × 40 deviennent 64 × 64. Cette géométrie est donc accessible dans Live sur une petite source. Une source de 1 920 × 1 080 au minimum du curseur donne 240 × 135. Aucune panne n’a été observée sur une fenêtre réelle pendant cette revue.

## Correctif et critère de sortie

1. Vérifier la taille de travail et la capacité avant création et avant évaluation, sur le chemin commun aux trois modes. Si la paire de travail vaut 64 × 64, afficher temporairement la source brute avec une consigne pour augmenter l’échelle ou agrandir la source. Invalider les historiques et désactiver le témoin ON pendant le repli. Conserver l’accès au panneau.
2. Tester cette décision sans pilote avec 480 × 320 à 12,5 %, puis avec les valeurs de part et d’autre de l’arrondi. À 12,5 %, 515 devient 64 et 516 devient 65. Vérifier qu’aucune commande neuronale n’est soumise pour la paire écartée, et que la reprise repart d’un historique vierge.
3. Journaliser et vider les traces avant et après création, transferts, évaluation et attente de clôture GPU. Conserver la taille demandée, la capacité et la dernière opération réussie. En cas d’erreur, proposer une seule reprise explicite et éviter de relancer automatiquement la même configuration.
4. Réserver la recherche de cause à une machine d’essai disponible pour une éventuelle interruption graphique. Isoler d’abord la taille exacte et la séquence de changements de taille. Le script de revue exclut cet essai.

Les deux équipes ont relu le code du banc et sa trace de manière indépendante. L’essai qui a perdu le périphérique n’a pas été relancé.
