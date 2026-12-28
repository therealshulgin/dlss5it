# Contre-revue du rapport bleu par l’équipe rouge

**Quatre constats confirmés sur leurs chemins respectifs et une limite de mesure.** Le défaut d’interpolation B1 existe aussi avec le shader de la 1.3. B5 et R3 décrivent la même interruption. Le contrat du CSV en limite la portée.

## Reproduction

Révision `67e8c6f`, Windows x64, PowerShell 7.6.9, MSVC 2022 Release, `LENS_OPTICAL=1`. Recompilation indépendante du [banc bleu](probes/bleue/run.ps1) sous Developer PowerShell avec `-Work build/review-contre-bleue14`. Ses 51 lignes B1 à B5 et C1 concordent avec la [preuve initiale](evidence/bleue.txt). Les lignes V1 à V5 de la [contre-épreuve](evidence/contre-bleu.txt) ajoutent les variations décrites ci-dessous.

Le [script complémentaire](probes/rouge/contre-bleu.ps1) initialise MSVC, rejoue le banc bleu, compile la [seconde sonde](probes/rouge/contre-bleu.cpp) et place les variantes dans `build/`. Depuis la racine du dépôt avec les bibliothèques 1.4-Tests Release disponibles, lancer

```powershell
& .\docs\reviews\67e8c6f\probes\rouge\contre-bleu.ps1
```

Le shader et les files D3D12 tournent hors écran. Les entrées du worker, le modèle et la présentation sont simulés. Aucune capture WGC ou partagée, réservation de raccourci système, inférence réelle ni présentation DXGI. Les compteurs du récepteur décrivent des acceptations simulées. La visibilité des images reste inconnue.

## B1 · Perte du mobile confirmée, limite antérieure à la 1.4

En V1, le carré de 8 × 8 traverse en diagonale une texture de 160 × 160 sans HUD, à vitesse constante. Le champ arrière exact est fourni sur une grille pleine ou réduite de moitié. À mi-parcours, on compare le canal rouge de chaque pixel avec le carré attendu. `lost` compte les erreurs dans le carré, `background` celles qui prennent exactement la valeur du fond et `outside` les erreurs ailleurs.

| Grille et déplacement par axe | 1.3 | 1.4 | 1.4 sans seuil de différence |
|---|---:|---:|---:|
| 160, 8 px | 48 | 0 | 0 |
| 160, 12 px | 60 | 32 | 0 |
| 80, 12 px | 58 | 36 | 36 |
| 80, 16 px | 64 | 64 | 64 |
| 80, 20 px | 64 | 64 | 60 |

Valeurs en pixels erronés sur les 64 attendus. La colonne 1.3 utilise uniquement `src/synthesis.cpp` de `v1.3` avec le même banc GPU. À 12 px sur grille 80, les erreurs hors du carré passent aussi de 60 à zéro. À 16 px, les 64 pixels attendus deviennent le fond sur les deux grilles de la 1.4.

La variante temporaire `ungated` supprime uniquement `fixedError>.04` dans [la recherche diagonale](../../../src/synthesis.cpp#L127). Elle confirme le rôle de ce seuil à pleine résolution et l’insuffisance de sa seule suppression à demi-résolution. Tester plusieurs distances dans la grille, la validation des extrémités, les détails fixes et le HUD avant de retenir un changement. Aucune fréquence en jeu ne se déduit d’un champ fourni.

## B2 · Décision du témoin confirmée

V2 active trois passes et la soumission asynchrone sur une entrée synthétique 128 × 96. Le [prédicat](../../../src/app.cpp#L630) de suivi indique ON dès le pixel brut 64, avant toute passe terminée. Le pixel 93 reçoit sa correction exacte. À 150 ms entre les horodatages des captures de référence et courante, le pixel 96 reste corrigé. À 200 ms, le pixel brut 68 retrouve pourtant ON. Le [guide](../../STUDIO.md#indicateurs) attend au moins une image traitée.

La condition proposée `!state.decoupled || state.corrected` coupe les deux faux positifs et conserve ON sur l’image exacte, à 150 ms et en gel synchrone. Tester aussi le témoin de performances indépendant et le dessin Win32. Le comportement à froid contredit directement le guide. Après une première correction, la signification souhaitée du témoin pendant les retours au brut mérite d’être explicitée.

## B3 · Âge médian biaisé confirmé dans le banc

V3 injecte sept lignes de type GPU direct dans [RateSmoke::report](../../../tests/rate_smoke.hpp#L219), dont une correction exacte à 0 ms pour les séries non vides. Les autres corrections ont 12, 24, 36 ms et ainsi de suite, mesurés entre horodatages des captures. Les lignes brutes complètent chaque série.

| Captures corrigées | P50 journalisé | P50 des corrections |
|---|---:|---:|
| 7/7 | 36 ms | 36 ms |
| 5/7 | 12 ms | 24 ms |
| 3/7 | 0 ms | 12 ms |
| 0/7 | 0 ms puis refus du bloc | absent |

Les effectifs impairs écartent toute ambiguïté de rang. Filtrer avec `corrected` conserve le zéro légitime. Conserver séparément le contrôle de couverture du banc. Le cas tout brut est déjà rejeté après écriture de la ligne. Le test vise le calcul statistique isolé, sans prétendre qu’une image fixe ferait partie des lignes fraîches du banc réel.

## B4 · Remplacement persistant du raccourci confirmé sous conflit

V4 écrit un fichier v8 initial, active un profil F9 puis le délie. Après le retour, le test active seulement les métriques et appelle la sauvegarde automatique. Le fichier global conserve Ctrl + Alt + E durant l’association. Après déliaison, il contient F9 uniquement lorsque la sortie est supposée active **et** que le double refuse Ctrl + Alt + E. Sans conflit ou avec la sortie inactive, la touche globale reste intacte.

Le [retour du profil](../../../src/profile_controls.hpp#L11) doit distinguer la touche effective de la préférence à persister, conformément au [guide des profils](../../PROFILS.md). Vérifier que le prochain choix explicite remplace bien la préférence et que le changement isolé des métriques est sauvegardé. Le refus est injecté. La fréquence des conflits Windows reste inconnue.

## B5 et R3 · Écart reproduit, contrat CSV respecté

V5 utilise 4× et un budget de 100 ms. Une paire sans interruption donne trois intermédiaires dans le récepteur, l’état et le relevé. En demandant le gel au premier intermédiaire, on obtient une acceptation, deux annulations et zéro dans les deux colonnes des lignes disponibles. Le [scénario rouge R3](rouge.md) reproduit l’écart en modifiant le budget.

Je révise le classement initial de R3. Le [contrat des mesures](../../PIPELINE.md) réserve une ligne aux itérations atteignant le dernier appel à `Present`. L’écart limite la réconciliation entre état et CSV. Il ne prouve ni perte visible ni anomalie du fichier selon son contrat actuel. Si une comptabilité exhaustive est requise, journaliser les interruptions séparément en conservant les percentiles actuels.
