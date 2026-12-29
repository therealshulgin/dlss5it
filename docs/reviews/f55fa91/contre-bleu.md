# Contre-revue rouge · Génération, intégration et arbitrage

**Les six écarts sont confirmés dans le périmètre de leurs essais.** B1 est le plus directement gênant pendant une session. B2 et B3 concernent le banc de validation. Les résultats d’intégration I1 à I3 dépendent de la voie de rendu et de la configuration. Les observations GPU de l’arbitrage ont fait l’objet d’une relecture du code et des traces, sans seconde exécution GPU.

## Rejouer les contre-épreuves CPU

À la racine de `f55fa91`, exécuter dans cet ordre sous Windows x64 avec MSVC 2022, SDK Windows, CMake, Python et PowerShell 7

```powershell
pwsh -NoProfile -File ./docs/reviews/f55fa91/probes/bleue/run.ps1
python docs/reviews/f55fa91/probes/integration/run.py
pwsh -NoProfile -File ./docs/reviews/f55fa91/probes/contre-bleu/run.ps1
```

Les deux premières commandes reproduisent les [résultats bleus](evidence/bleue.txt) et [d’intégration](evidence/integration-cpu.txt). La [troisième](probes/contre-bleu/run.ps1) réemploie leurs extraits de production sans modifier les décisions. Elle change les entrées dans `build/review-f55-contre-bleu`. Les [résultats des variantes](evidence/contre-bleu.txt) sont des simulations de temps et de matériel. Les fichiers INI sont lus localement par le code du projet.

## [Rapport bleu](bleue.md)

**B1 confirmé, reprise conditionnelle.** À 144 Hz, acquisition simulée à 60 Hz et travail amont de 8 ms, le premier coût de 11 ms laisse les 600 groupes suivants à ×2. À 12 ms, aucun de ces groupes ne réessaie. Porter le budget de 20 à 21 ms **entre** les groupes 10 et 11 rétablit 599 groupes interpolés sur 600, sans reset. Le premier réamorce les textures. Ce test isole le seuil de 11,4 ms du [contrôleur](../../../src/native_cadence.hpp#L52) et la conservation du coût dans [NativeOutput](../../../src/native_output.hpp#L234). En production, la réelle acceptée entretient `nativeLast=1` et le [transfert suivant](../../../src/studio.cpp#L1459) ne réinitialise rien en l’absence de coupure. Un autre budget ou une baisse du travail amont peuvent suffire à débloquer le cas. La durée d’un recul à ×1 sur un jeu reste inconnue.

**B2 confirmé, seuil et période identifiés.** Sur 900 groupes simulés, une différence moyenne minimale de 0,75 au seul groupe 150 échoue. À 1,00 sur ce même dernier groupe de calibration, le verdict devient `GENERATED` sans groupe distinct après le départ. Placer l’unique différence sur le groupe 151 conserve le succès, même sans signal de mouvement dépassant le p95 de repos. Le [contrôle](../../../tests/native_fg_focus.cpp#L600) est donc sensible au seuil global et indifférent au découpage dans ce scénario. [FgPixels](../../../tests/fg_pixels.hpp#L39) compare une bande de 512 pixels sur une ligne centrale de chaque image, avec trois images à ×2. Il ne valide pas toute la surface. Les compteurs de soumission ne sont pas réfutés.

**B3 confirmé pour une coupure tardive.** La variante garde une paire, un groupe réamorcé observant ses deux identifiants puis une autre paire qui observe encore l’identifiant de la réelle précédente. Le banc retrouve la réelle seule et ignore l’adjacence. Le [filtre](../../../tests/native_fg_focus.cpp#L165) rejette les observations du groupe à zéro intermédiaire. Cette chronologie est pertinente quand [le calcul du mouvement est différé](../../../src/studio.cpp#L1128) et la coupure [connue après constitution du groupe](../../../src/studio.cpp#L1427). Une coupure détectée plus tôt peut sortir de cette voie. Le conflit d’identifiants du témoin bleu reste synthétique.

## [Rapport d’intégration](integration.md)

**I1 confirmé pour le travail GPU.** À 18 ms cumulées et cible 60 i/s, les variantes 14 + 4 et 14,25 + 3,75 donnent respectivement 100 % et 87,5 % d’échelle demandée. Le seuil vaut 14 ms et sa comparaison est stricte. [Le contrôleur](../../../src/adaptive_scale.hpp#L6) prévoit l’interpolation, mais [le producteur](../../../src/studio.cpp#L1511) l’alimente avant la collecte du groupe courant. Le p95 de production est recalculé périodiquement, celui de la sonde à chaque passage. Les séries constantes lèvent cette ambiguïté. Ce cumul par capture ne donne pas une latence de 18 ms, puisque les files peuvent se chevaucher.

**I2 confirmé pour la décision de chargement.** Avec l’option Ada, les permutations 4090/5090 reproduisent la divergence à sélection DXGI constante. Sans l’option, les deux permutations supplémentaires aux ordres discordants refusent bien la demande d’extension. Il s’agit du [choix préalable](../../../src/native_fg.cpp#L22). La présence d’un INI actif et l’absence de module déjà résident conditionnent son utilisation. Aucun chargement de DLL n’est testé.

**I3 confirmé également sur 4090 simulée sans option Ada.** Avec trois supplémentaires annoncées, la limite 2 de l’INI actif donne ×3, la limite 5 donne ×4, la valeur 6 est rejetée. Le fichier désactivé à limite 0 laisse ×4. [La validation](../../../src/native_fg.cpp#L173) précède la décision de charger et [la limite](../../../src/texture_fg.cpp#L61) reste applicable sans chargement. La qualification de défaut produit dépend de la portée voulue pour l’INI. L’effet sur le moteur standard est établi.

## Contre-lecture de l’arbitrage GPU

- **[Worker](probes/arbitrage/worker.cpp) · [trace](evidence/worker.txt).** Les deux exécutions avec modification du budget pendant le cinquième envoi confirment [R2](rouge.md). À cinq captures distinctes, le récepteur mémoire compte cinq envois au lieu de six. Après 45 lectures vides, 3 506 pixels de la zone diffèrent de la dernière référence et 1 311 diffèrent des deux d’au moins huit niveaux. Un redessin restitue la dernière image entière. Le gel du récepteur et la source sont simulés. Le résultat établit le contenu remis au récepteur, sans caractériser un affichage physique.
- **[HUD](probes/arbitrage/hud.cpp) · [trace](evidence/hud.txt).** La protection conserve les zones des réelles, puis [la génération](../../../src/native_output.hpp#L241) copie directement les intermédiaires. Le même ordre existe dans [la voie sans file de sortie](../../../src/studio.cpp#L613). Sur la mire mobile, chaque intermédiaire comporte des pixels à huit niveaux ou plus des deux références. Le seuil utilise le maximum des écarts absolus RVB pour chaque référence. La mire fixe présente aussi de faibles différences, aucune au seuil retenu. La recomposition de contrôle restaure exactement la zone courante et laisse le reste intact. Ces résultats contredisent la conservation intégrale annoncée par [le réglage](../../../src/app.cpp#L910) pour les intermédiaires de cette voie. Ils ne mesurent ni la lisibilité d’un vrai HUD, ni le coût GPU du correctif, ni la qualité d’une présentation Streamline.
