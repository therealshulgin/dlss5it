# DLSS5IT · Dossier technique

[Accueil](../README.md) · [Feuille de route](../ROADMAP.md) · Révision initiale du 26 décembre 2026

**État du 26 décembre 2026** — Le [banc D3D12](BANC.md) et le [laboratoire interactif](STUDIO.md) ont reproduit les séries sur RTX 4090 avec la DLL locale. La lentille permet de régler de 1 à 100 passes par capture. Les sections suivantes décrivent la conception cible. La [feuille de route](../ROADMAP.md) distingue les essais effectués et les vérifications restantes.

[Expérience utilisateur](#usages) · [Inventaire](#inventaire) · [Architecture](#architecture) · [Capture et rendu](#capture) · [Modèle](#modele) · [Expériences](#experiences) · [Protocole](#protocole) · [Performances](#mesures) · [Risques](#risques)

<a id="usages"></a>

## 1. Expérience utilisateur

La lentille donne l’impression de regarder à travers la fenêtre. Elle affiche à l’échelle 1:1 les pixels du bureau situés sous son rectangle client, après traitement. Une opacité réduite mélangerait deux images potentiellement décalées dans le temps. Pour comparer, on affiche plutôt l’original et le résultat issus de **la même capture**, séparés par un curseur.

| Mode | Ce que fait l’utilisateur | Source et comportement |
|---|---|---|
| Lentille | Déplacer et redimensionner un cadre, puis le verrouiller | Capturer le moniteur, découper la zone couverte, laisser les clics atteindre l’application derrière quand le cadre est verrouillé. |
| Plein écran | Étendre l’effet au moniteur choisi | Afficher sans bordure sur ce moniteur. Privilégier les jeux fenêtrés ou plein écran sans bordure. |
| Suivi d’application | Choisir un jeu, un émulateur ou un lecteur | Capturer directement sa fenêtre et suivre sa zone cliente. Suspendre si elle est réduite ou fermée. Éviter de recouvrir une autre application au premier plan. |

Deux interfaces partagent le même moteur.

- **Direct** — Une commande pour activer l’effet, une pour figer, un séparateur avant/après, le choix de la zone, de la résolution interne et du nombre de passes. Afficher le débit, le coût GPU et la mémoire sur demande.
- **Laboratoire** — Charger une image ou figer le direct, conserver l’original, changer un réglage, avancer d’une étape ou en série, revenir à une passe et exporter. Conserver un aperçu des étapes, avec comparaison à taille réelle sur la même zone. Le retour à une étape pour inspection ne restaure pas implicitement l’état interne du modèle.

Un raccourci global de sortie doit rester actif même en mode traversant. En cas de conflit de raccourcis, laisser le panneau accessible et refuser le verrouillage tant qu’une sortie fiable manque. La position et la taille de la lentille restent indépendantes de la résolution de calcul.

<a id="inventaire"></a>

## 2. Inventaire et niveau de preuve

### Vérifié localement

Relevé en lecture seule le 26 décembre 2026. Lors de cet inventaire initial, aucune DLL des archives n’a été chargée. Les essais suivants sont documentés dans le [journal du banc](BANC.md). Les empreintes portent sur les **fichiers décompressés en mémoire**, ce qui permet de les reconnaître si les archives changent de nom.

| Élément | Valeur relevée |
|---|---|
| Système | Windows 11 25H2, build 26200.10251, x64 |
| GPU | GeForce RTX 4090, 24 564 Mio signalés par `nvidia-smi`, pilote 621.01 |
| Compilation | Visual Studio Build Tools 2022, MSVC 19.44, CMake 3.31.6 fourni par Visual Studio, Ninja présent |
| Shaders | Windows SDK 10.0.26100.0, DXC 1.8.2502.11 |
| Premier build vérifié | NGX API 0x15, MSVC 19.44, Debug et Release, test D3D12 réussi |

Le chemin source a pour dernier dossier `DLSS5 pour Mango\DLSS5 modded files`. Il reste externe au dépôt. La configuration locale devra accepter un chemin explicite sans dépendre d’une lettre de lecteur.

| Archive abrégée | Fichier | Version | Rôle pressenti |
|---|---|---|---|
| `Renodx Dlss5 for 20-30-40-50…rar` | `nvngx_dlssnr.dll` | 310.8.0.0 | Candidat communautaire à tester sur Ada |
| `Streamline…zip` | `streamline/nvngx_dlssnr.dll` | 310.8.0.0 | Référence RTX 50, contenu distinct |
| `Streamline…zip` | `streamline/sl.dlss_nr.dll` | 2.13.0.0 | Plugin Streamline associé, option de recherche |
| `Dlss5 For Rtx 40…rar` | `renodx-dlss5.addon64` | 0.2026.827.2036 | Module ReShade, hors du chemin principal |

**Empreintes SHA-256** des deux DLL de même nom et de même taille (165 840 496 octets).

```text
RAR communautaire   8270b350cd82de5ce89806872cdd6b6a9249b80836b91bbeb3573470744cc206
ZIP Streamline      e16bcf15e16e13f527491cdf7845b2fe6521a738d8f7c9c721866a8496e1fc8e
```

La table des exports x64 du candidat contient notamment `NVSDK_NGX_D3D12_Init`, `CreateFeature`, `EvaluateFeature`, `ReleaseFeature` et `Shutdown` avec le même préfixe. Cette inspection ne donne ni les signatures C++ complètes ni la garantie que le pilote acceptera la création ou l’évaluation.

### Ce que montrent les autres intégrations

| Source | Enseignement et limite |
|---|---|
| [NVIDIA Research](https://research.nvidia.com/labs/adlr/DLSS5/) | DLSS 5 NR génère des détails d’apparence en une étape conditionnée par l’image, les vecteurs moteur, l’historique et la direction artistique. NVIDIA décrit ici les RTX 50. |
| [NVIDIA Omniverse](https://github.com/NVIDIA-Omniverse/ovrtx/blob/main/docs/sensors/cameras/render_modes/dlss_nr.rst#controls) | Cette intégration utilise aussi la profondeur, borne les forces à 0–1 et propose 1 à 4 évaluations en chaîne avec historiques indépendants. Notre objectif de dix passes exige son propre essai. |
| [DLSS5-Feeder, discussion 131](https://github.com/jlrouzies-fr/DLSS5-Feeder/issues/131) | Le couple exact d’empreintes ci-dessus a été comparé sur une RTX 4080 Laptop. Le RAR correspond à la variante qui y a fonctionné. Machine, pilote et hôte diffèrent ici. |
| [Full-Screen DLSS5 Wrapper](https://github.com/ThioJoe/Full-Screen-DLSS5-Wrapper/blob/main/Readme_Advanced.md) | Précédent pour la capture sans injection, les passes et les forces hors plage sur 310.8. Cet hôte exige des signatures valides et ne constitue pas un test de notre DLL modifiée. |
| [DLSS5-AnyWindow](https://github.com/Shangyuwang11/DLSS5-AnyWindow#dlssnr-ai-filter) | Précédent SDR pour des fenêtres arbitraires via les exports D3D12 du modèle et un bloc de paramètres NGX. Les éléments d’interface intégrés à l’image restent exposés aux déformations. |

L’empreinte identifie un fichier. Elle n’établit ni son innocuité ni sa provenance à elle seule. Avant tout essai, relever la signature Authenticode, la provenance disponible et le chemin effectif. Refuser toute substitution silencieuse. Charger uniquement le binaire explicitement retenu dans un processus de test sans privilèges élevés. Si une vérification du pilote refuse le modèle, consigner le diagnostic et arrêter cette voie. Aucune modification du pilote, des protections Windows ou des jeux.

<a id="architecture"></a>

## 3. Architecture retenue

**Un cœur C++20 x64, deux points d’entrée.** Le banc de test en ligne de commande et l’application graphique appellent la même fonction de traitement. Cela permet de rejouer une anomalie visuelle sur une entrée figée en supprimant la variabilité de la capture.

| Choix | Motif |
|---|---|
| CMake, MSVC, Windows SDK et DXC | Outils déjà présents. Figer les versions effectivement utilisées au premier build. |
| Win32 et C++/WinRT | Gestion des fenêtres, raccourcis et sessions de capture Windows. |
| D3D11 pour la capture, D3D12 pour le traitement, HLSL pour les conversions | Accéder aux surfaces WGC, partager les ressources GPU et régler explicitement les synchronisations. |
| NGX, fonctionnalité 18, via un adaptateur local | Isoler la dépendance expérimentale à `nvngx_dlssnr.dll`. Tester une passe à résolution constante sans Super Resolution ni génération d’images. |
| DirectComposition, DXGI et Dear ImGui | Séparer la présentation de l’image du panneau de réglages et des outils d’inspection. |

Rust est crédible, y compris [avec une 4090 sous Vulkan dans Bevy](https://github.com/AlrikOlson/bevy_dlss5). Le choix C++ réduit le travail d’interopérabilité pour la première intégration D3D12/NGX. Réévaluer une interface Rust ou C# seulement si le panneau natif devient limitant. Python reste facultatif pour analyser les exports hors ligne.

```text
PNG décodé ou image figée ────────────────┐
                                         ▼
Bureau → WGC → recadrage D3D11 → image source D3D12 conservée
                                         │
                              préparation couleur et guidage
                                         │
                              calcul des passes A ⇄ B ← état précédent
                                         │
                          ┌──────────────┴──────────────┐
                     comparaison et rendu         lecture différée
                     DXGI / DirectComposition     PNG + journal de série
```

| Module proposé | Responsabilité | Invariant à tester |
|---|---|---|
| `source` | Fournir image, identifiant, instant, taille, zone et espace couleur | La source d’une série reste immuable. |
| `gpu` | Posséder périphériques, textures, files, barrières, synchronisation et mesures | Aucune ressource réutilisée avant la fin de sa lecture. |
| `nr` | Vérifier les capacités, créer, évaluer, réinitialiser et libérer le modèle | Toute erreur indique l’étape, le code natif et la version. |
| `experiments` | Ordonner les passes, gérer l’historique, le feedback et les témoins | Le nombre d’appels réel est journalisé. |
| `shell` | Gérer lentille, panneau, raccourcis et affichage | Masquer la lentille et libérer les clics en cas d’échec. |
| `recording` | Exporter les captures, mesures et réglages | Écriture bornée, annulation possible, aucune capture personnelle dans Git. |

Les noms décrivent des responsabilités futures. La première livraison ne crée que les modules nécessaires au banc de test.

<a id="capture"></a>

## 4. Capture, synchronisation et présentation

### Chemin réalisé dans le prototype

Le panneau Win32 exécute Dear ImGui sur D3D11 et traite les raccourcis. Le [fil de travail](../src/studio.cpp) possède la session WinRT multithread, la capture, la file D3D12, le modèle et la présentation de la lentille. Le panneau reçoit un instantané immuable du résultat. La fermeture continue de traiter les messages de fenêtre pendant la libération de DXGI.

La [capture](../src/capture.cpp) prend la plus récente des trois trames WGC disponibles. En cadre libre, elle garde une copie GPU du moniteur pour pouvoir redécouper un bureau immobile. En suivi, elle appelle `CreateForWindow` avec le HWND choisi, sans capture du moniteur en secours. Une texture BGRA8 partagée et une barrière de synchronisation partagée à valeurs croissantes sérialisent la copie D3D11 et la lecture D3D12. La file attend la fin de chaque soumission dans cette version. Le tampon circulaire et le comptage des pertes décrits plus bas restent des optimisations à mesurer.

Le [sélecteur de fenêtres](../src/window_source.hpp) actualise la liste à l’ouverture. Il vérifie le HWND, le processus, le fil propriétaire et la classe. Un changement de titre seul conserve la sélection. La lentille suit les deux coins de la zone cliente en pixels physiques. Le recadrage utilise les bornes DWM ou Win32 dont les dimensions correspondent à la surface WGC. Il écarte les images incompatibles pendant une transition. Les titres et les chemins des jeux ne sont pas consignés.

Un déplacement seul déplace la [surcouche](../src/overlay.hpp) sans recréer la session. Un changement de taille masque la surcouche et invalide les images précédentes. Après 100 ms sans nouvelle taille, la capture redémarre avec une zone stable. Une génération identifie le cadrage attendu. Seule une image terminée de cette génération autorise le réaffichage. Si une autre application prend le premier plan ou si la cible est réduite, la session de capture est libérée jusqu’à la reprise. La fermeture de la cible arrête le suivi et rétablit le dernier rectangle libre.

Le [shader](../src/blend.cpp) aligne les centres des pixels et les arrondis FP16 sur ceux du banc. Le modèle reçoit des valeurs SDR normalisées. Les interpolations de taille, la réinjection et le gain utilisent la lumière linéaire. Les textures d’historique de travail restent en RGBA16F. La lentille utilise directement une chaîne DXGI `FLIP_DISCARD` sur HWND, sans dépendance à DirectComposition. Le cadre est opaque et reproduit le fond traité à sa position réelle. Une fois verrouillé, il laisse passer les clics et suspend la copie de l’aperçu vers le panneau. Le mode réglage lit un aperçu réduit environ quatre fois par seconde et lors des changements de réglage.

### Cible et optimisations à évaluer

1. **Préparer la zone.** Démarrer en SDR sur un seul écran. Utiliser [Per-Monitor V2](https://learn.microsoft.com/en-us/windows/win32/hidpi/high-dpi-desktop-application-development-on-windows), convertir la zone cliente en pixels physiques et soustraire l’origine signée du moniteur. Recalculer sur déplacement, redimensionnement et `WM_DPICHANGED`. Limiter le rectangle à l’écran choisi. Une lentille à cheval sur deux écrans sera recadrée et signalée.
2. **Empêcher la recapture.** Avant affichage, demander [WDA_EXCLUDEFROMCAPTURE](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwindowdisplayaffinity) pour chaque fenêtre de premier niveau de l’outil. Vérifier le retour et l’absence d’un motif témoin dans les pixels capturés. Masquer la surcouche en cas d’échec. La boucle expérimentale se fera entièrement en mémoire.
3. **Acquérir la dernière image.** [Windows Graphics Capture](https://learn.microsoft.com/en-us/windows/apps/develop/media-authoring-processing/screen-capture) fournit une surface D3D11 empruntée. Copier le rectangle utile, limité par `ContentSize` et les dimensions réelles, dans une texture possédée par l’application avant de restituer l’image. Recréer le pool si nécessaire. Désactiver la capture du curseur lorsque le curseur système reste visible.
4. **Partager sur la même carte.** Vérifier le même identifiant d’adaptateur DXGI (LUID). Prévoir deux ou trois textures partagées et [deux fences](https://learn.microsoft.com/en-us/windows/win32/api/d3d11_4/nf-d3d11_4-id3d11device5-opensharedfence) avec valeurs monotones. D3D11 signale la fin de copie, D3D12 attend, lit puis signale la libération. Protéger chaque emplacement jusqu’à ce dernier signal. Si tous sont occupés, abandonner la prise en direct et compter l’abandon.
5. **Traiter.** Préserver la capture brute. Convertir le BGRA8 SDR vers le format accepté par la DLL, à confirmer au banc. Documenter fonction de transfert, plage de valeurs et ordre des canaux. Pour le mélange et le gain, viser un espace linéaire en RGBA16F. Reconvertir explicitement à la frontière du modèle. Comparer d’abord sans redimensionnement.
6. **Présenter.** Utiliser une chaîne de présentation DXGI à basculement avec DirectComposition. Limiter les images en attente. L’export lit les textures finales de manière différée, car l’exclusion de capture peut aussi cacher la lentille à des outils externes.

**Cycle de vie.** Après une coupe, une reprise, un déplacement de la zone ou une discontinuité de source, repartir d’un historique propre. Si la géométrie change, attendre la fin d’utilisation des anciennes ressources avant leur remplacement. Pendant un glissement continu, autoriser un aperçu sans effet. En cas de perte du périphérique, masquer immédiatement la lentille, interrompre la série et proposer une réinitialisation contrôlée.

<a id="modele"></a>

## 5. Contrat de traitement neuronal

Le premier banc doit pouvoir fonctionner sans capture Windows. Il reçoit une image, une description des réglages et une politique d’historique. Il fournit une sortie, un état explicite et des mesures. Trois chemins sont distingués dans chaque résultat.

- **Copie brute** — Valider l’entrée, les transferts et l’export avec une mire connue.
- **Conversion seule** — Passer par les mêmes conversions que le modèle pour isoler quantification, gamma, orientation et écrêtage.
- **DLSS-NR** — Vérifier l’initialisation, la création, l’évaluation et la fin du travail GPU avant de déclarer une sortie valide. Si la fonctionnalité est indisponible, lever une erreur visible. Aucun filtre de substitution comptabilisé comme NR.

Tester en premier l’interface D3D12 de la fonctionnalité 18 avec une source de paramètres NGX compatible. Avant d’appeler le candidat, documenter l’interface binaire, la propriété des objets et les formats d’entrée/sortie à partir des en-têtes et références d’intégration disponibles. Distinguer les paramètres de création de ceux d’évaluation. Recréer l’instance si une option exige une nouvelle initialisation.

### Guidage disponible

| Donnée | Premier test | Extension à comparer |
|---|---|---|
| Couleur | PNG SDR, puis capture de même taille | Résolution interne réduite avec filtre de remise à l’échelle documenté |
| Mouvement | Vecteurs nuls pour l’image figée | Estimation sur deux captures brutes consécutives par HLSL, puis NVIDIA Optical Flow si pertinent |
| Profondeur | Plan constant conforme au format requis | Profondeur monoculaire estimée, uniquement si le gain visuel justifie son coût |
| Interface et masque | Texte et HUD déjà intégrés aux pixels | Masque manuel de protection, comparaison avec le masque automatique |

Avant d’utiliser les vecteurs estimés, vérifier leur sens, leur échelle et leurs unités sur une translation connue. Prévoir ensuite des tests volontaires avec signe inversé, multiplicateur variable ou vecteurs nuls. Une estimation 2D ne donne pas accès aux mouvements exacts ni aux objets cachés du moteur.

### Paramètres repérés dans le candidat

Ces noms ont été lus dans les chaînes de la DLL. L’effet réel, le type, les valeurs par défaut et le moment de prise en compte restent à vérifier pour chacun.

| Suffixe de `DLSSNR.` | Test initial |
|---|---|
| `Intensity` | 0, 0,5 et 1, comparer à la conversion seule |
| `LocalStructureStrength`, `LocalToneStrength`, `SkinStructureStrength` | Faire varier une seule force de 0 à 1, répéter avec masque automatique actif puis inactif |
| `Style` | Comparer 0, 1 et 2 à entrée et état identiques |
| `UseAutoMask`, `ControlMask` | Vérifier activation et influence spatiale sur deux zones connues, après confirmation du format du masque |
| `Reset` | Comparer le premier résultat après remise à zéro avec celui d’une instance neuve |

N’exposer comme fonctionnel qu’un contrôle dont l’effet a été observé. Signaler séparément un réglage accepté sans effet mesurable sur le corpus. Un plateau de sortie peut également venir de la saturation de l’image.

<a id="experiences"></a>

## 6. Quatre mécanismes à isoler

On note `S` la source, `F` une évaluation neuronale, `X` la sortie d’une étape et `H` l’historique temporel interne. Tous les réglages, y compris les conversions, restent constants pendant une série de référence.

### A. Forces internes hors plage

Après validation de l’intervalle usuel 0–1, tester séparément des valeurs telles que 1,25, 1,5, 2 puis 5 et 10. Réserver les valeurs négatives à une série distincte. [Le précédent sur 310.8](https://github.com/ThioJoe/Full-Screen-DLSS5-Wrapper/blob/main/Readme_Advanced.md#what-the-model-does-with-these-values) motive cet essai. Il n’établit aucun maximum universel pour notre variante.

Commencer par une passe, sans gain externe. Pour chaque valeur, noter la demande, le résultat de l’appel et la différence avec la valeur précédente. Stopper la série sur erreur, sortie non finie ou dépassement du budget configuré. Ne jamais présenter un coefficient demandé de 5 comme la preuve d’un effet visuel cinq fois supérieur.

### B. Passes récursives sur une image

```text
X₀ = S
Xₖ = F(Xₖ₋₁)       pour k allant de 1 à N
```

Deux textures de travail A et B alternent en lecture et en écriture. L’original reste conservé séparément. Éviter de réencoder les images entre les passes. Pour la série de référence, remettre l’état temporel à zéro à chaque évaluation. Pour les essais à 10, 20, 50 ou 100 passes, soumettre le travail par petites unités afin de pouvoir arrêter entre deux passes.

En direct, le fil GPU conserve le même recadrage pendant les N évaluations. La première convertit la source à la résolution de calcul. À partir de la deuxième, `Engine::step` échange les rôles des deux textures FP16 sans copie intermédiaire. Le gain, la comparaison et le compteur temporaire de passes s’appliquent après la dernière évaluation. Le nombre de textures de travail reste fixe. Le fil vérifie entre les passes les demandes d’arrêt et les modifications qui invalident le résultat. Il abandonne alors la série en cours sans présenter ses étapes intermédiaires.

À une passe, l’option temporelle peut conserver l’historique d’une capture à la suivante. À partir de deux passes, chaque capture commence avec un historique vierge. L’option **Historique entre les passes** autorise la continuité uniquement au sein de cette capture, comme dans T4. Sinon chaque évaluation recommence avec un état vierge, comme dans T2. Un historique temporel indépendant par étage entre captures demanderait de conserver l’état de chaque étage sur plusieurs images. Cette variante reste à explorer.

### C. Boucle temporelle réglable

```text
X₀ = S₀
Bₜ = (1 − β) × Sₜ + β × Xₜ₋₁
Xₜ = F(Bₜ)         avec 0 ≤ β ≤ 1
```

- À **0**, seule la capture courante entre dans le mélange. L’historique interne peut encore agir s’il est activé.
- À **0,5**, l’entrée combine à parts égales la capture et la sortie précédente.
- À **1**, la première image amorce la boucle. Une horloge propre au traitement continue à avancer même si Windows ne fournit plus de nouvelle image.

Le mode continu vise une évaluation par étape. À 1, sur une source figée et avec la même politique d’historique, les N premières étapes doivent reproduire la série récursive à la tolérance numérique près. Fournir pause, pas suivant, reprise, remise à zéro et arrêt immédiat des nouvelles soumissions.

### D. Gain externe du shader

```text
Y = entrée + g × (sortie_NR − entrée)
```

En espace linéaire, `g = 0` restitue l’entrée et `g = 1` restitue la sortie du modèle. Tester `g = 2` pour amplifier le changement. Par défaut, le gain ne modifie que l’affichage. Une expérience qui réinjecte aussi le gain doit être nommée et journalisée séparément. Mesurer les dépassements de plage avant conversion vers l’écran.

<a id="protocole"></a>

## 7. Protocole expérimental reproductible

**Question principale** — À quelle passe apparaît le premier changement de contenu perceptible, et ce seuil dépend-il du réglage, de l’historique ou de la scène ?

Constituer un petit corpus local avec une mire géométrique et du texte, une texture répétitive, une photo riche en détails, un visage, une scène de jeu ancien avec interface, puis un clip avec mouvement et coupe franche. Documenter la taille et l’empreinte de chaque entrée. Partir de 512 × 512 si cette taille est acceptée, sinon conserver la première taille valide et son motif de sélection.

### Expérience minimale sur chaque image

Fixer les dimensions, le guidage, le style, les forces et le masque. Désactiver le gain supplémentaire. Démarrer chaque ligne depuis le même original avec une instance propre ou une réinitialisation déjà vérifiée.

| Série | Entrée de chaque évaluation | Historique | Ce que la comparaison isole |
|---|---|---|---|
| T0 | Même original, copie puis conversion sans NR | Aucun | Erreurs du chemin couleur et de l’export |
| T1 | Dix fois l’original | Remis à zéro à chaque fois | Variabilité de dix évaluations identiques |
| T2 | Sortie précédente, dix fois | Remis à zéro à chaque fois | Dérive due à la réinjection, par rapport à T1 |
| T3 | Dix fois l’original | Conservé entre évaluations | Influence de l’historique seul |
| T4 | Sortie précédente, dix fois | Conservé entre évaluations | Interaction entre réinjection et historique |

Conserver la passe 0 et les sorties 1 à 10 de chaque série neuronale. La première passe des quatre séries doit concorder dans la marge de répétabilité. Si elle diverge, examiner l’initialisation avant d’interpréter la suite. Poursuivre T2 et T4 jusqu’à 100 étapes après validation de l’arrêt et de la mémoire.

### Lecture des résultats

Pour chaque sortie, mesurer dans le même espace couleur l’écart absolu moyen à l’original, l’écart à la passe précédente, la fraction de pixels saturés et le nombre de valeurs non finies. Établir la tolérance sur les témoins T0 et T1 avant de conclure à un effet. Rechercher la stabilité, les oscillations et la dérive. Si deux étapes alternent, comparer aussi avec la passe k−2.

Une variation de luminance peut produire un écart important sans invention de contenu. Examiner à zoom identique le premier détail ajouté, perdu ou déformé, comme une lettre devenue illisible, un motif inventé ou un trait du visage déplacé. Consigner la passe, la zone, la catégorie et le degré de certitude. Si rien n’apparaît avant la fin, écrire « aucun changement de contenu observé jusqu’à N ». Éviter un seuil unique généralisé à toutes les images.

### Contrat d’export proposé

```text
runs/<identifiant-local>/
├── manifest.json        versions, machine, source, paramètres et politiques
├── source.png           image de départ SDR
├── T2/
│   ├── pass-000.png
│   ├── pass-001.png
│   └── …
├── mesures.csv          une ligne par étape et par série
└── observations.md      annotations visuelles et anomalies
```

Le manifeste précise la révision Git, l’empreinte de la DLL, l’état de signature, le pilote, les dimensions, les formats, les valeurs demandées, le nombre d’évaluations accomplies, le guidage, les remises à zéro, le gain, β et le motif d’arrêt. Les PNG servent à l’inspection. Calculer les mesures avant leur quantification. Pour une reprise exacte en cours de chaîne, rejouer depuis la source avec les mêmes paramètres et vérifier la concordance.

Le direct n’écrit aucune image par défaut. L’export est volontaire. Borner la file d’écriture, ralentir le laboratoire si nécessaire et marquer toute série interrompue ou incomplète. Ne jamais écraser une série existante.

<a id="mesures"></a>

## 8. Performances et budgets

**Objectif de départ à mesurer** — Une passe à 1280 × 720 et 30 images traitées par seconde sur une source animée suffisamment rapide. Le budget moyen est alors de 33,3 ms par image pour l’ensemble du traitement. À 60 i/s, il descend à 16,7 ms. Ces repères ne prédisent pas le débit de la 4090.

Après 10 s de chauffe, effectuer trois relevés de 60 s sur le même clip local avec les mêmes réglages d’affichage. Commencer par la capture seule, puis une passe à 720p et 1080p. Tester deux et trois passes si la mémoire le permet. Comparer ensuite vecteurs nuls et mouvement estimé. Garder les exports d’images désactivés pendant les mesures de débit.

| Mesure | Méthode et interprétation |
|---|---|
| Temps de chaque passe et du traitement GPU | [Timestamps D3D12](https://learn.microsoft.com/en-us/windows/win32/direct3d12/timing) sur la même file directe, conversion par sa fréquence, lecture différée. Rapporter médiane et p95 en ms. Séparer création et préchauffage. |
| Débit utile | Compter les identifiants de capture distincts traités et présentés par seconde. Distinguer abandons, répétitions et itérations autonomes. |
| Âge de l’image | Temps entre `SystemRelativeTime` de la capture et l’appel à `Present`, après conversion dans la même base de temps QPC. Il exclut l’attente ultérieure et le balayage de l’écran. |
| Mémoire | Échantillonner [l’usage et le budget DXGI du processus](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgiadapter3-queryvideomemoryinfo) avant création, après chaque ajout de passe et après libération. Rapporter le pic observé et la tendance. |

En cas de surcharge en direct, conserver la capture la plus récente, puis proposer de réduire la taille de calcul ou le nombre de passes. Afficher la configuration réellement appliquée. En laboratoire, garder les paramètres demandés et ralentir la série. Ne pas changer la résolution au milieu d’une comparaison.

<a id="risques"></a>

## 9. Décisions en cas d’échec

| Risque ou signal | Décision |
|---|---|
| Le candidat est refusé ou la fonctionnalité 18 ne se crée pas | Isoler la première erreur entre chargement, interface, paramètres, prise en charge et allocation. Conserver les preuves, bloquer les jalons NR et poursuivre la capture seule. |
| Évaluation réussie mais image inchangée ou aberrante | Vérifier que la sortie a été écrite, contrôler formats, masque, réglages et témoins sur plusieurs scènes. Laisser le jalon ouvert. |
| Contenu protégé, capture refusée ou plein écran exclusif incompatible | Signaler l’indisponibilité, masquer la lentille et proposer une source capturable. Ne pas conserver une dernière image trompeuse. |
| Rémanence sur les éléments mobiles ou le HUD | Comparer au témoin à mouvement nul, réinitialiser après coupe, essayer un masque local. |
| Mémoire insuffisante, longue commande GPU ou modèle instable | Arrêter les nouvelles soumissions, sauvegarder le diagnostic et reprendre sur une série plus courte ou plus petite. Ne pas désactiver le mécanisme de surveillance GPU de Windows. |
| HDR, écrans multiples ou adaptateurs différents | Première version SDR sur un seul adaptateur. Signaler les configurations non validées. Prévoir ensuite un chemin HDR de bout en bout avec une référence colorimétrique. |

L’application restera extérieure aux processus des jeux. Cela ne garantit pas la compatibilité avec leurs règles de capture ou systèmes anti-triche. Commencer les essais sur des applications locales et des jeux hors ligne. Les archives, DLL, données personnelles et résultats bruts restent en dehors de Git. Toute diffusion éventuelle nécessitera un examen distinct des licences et des dépendances.

**Suite** — [Jalons, critères d’acceptation et premier lot](../ROADMAP.md).
