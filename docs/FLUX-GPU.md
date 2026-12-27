# Capture GPU directe sous Windows

DLSS5IT peut lire une texture D3D11 partagée avant la composition du bureau Windows. La [source autonome](#essayer-la-source-autonome) permet de découvrir ce mode sans modifier un jeu. Pour les jeux qui l’autorisent, une [extension ReShade facultative](#jeux) partage l’image finale sur demande. Le traitement neuronal reste dans DLSS5IT. La capture Windows reste disponible sans extension.

<a id="jeux"></a>

## Jeux DirectX 11 avec ReShade

Utilisez cette intégration locale avec un jeu **Windows x64, DirectX 11, SDR**, en fenêtre ou en plein écran sans bordure. Le jeu doit autoriser ReShade et les extensions tierces. Ce guide suppose que **ReShade 6.8.0 avec prise en charge complète des extensions** (*full add-on support*) est déjà installé pour ce jeu. Si le jeu utilise un système anti-triche ou si les règles sont incertaines, gardez la capture Windows sans ajouter de fichiers au jeu.

### Compiler et activer

1. Depuis la racine du dépôt, après avoir installé les [outils de compilation](../README.md#build), préparez le SDK NGX puis compilez l’application et l’extension ensemble.

   ```powershell
   .\tools\get-ngx.ps1
   .\tools\build.ps1 -Studio -ReShade -Config Release
   ```

   Le [script du SDK ReShade](../tools/get-reshade-sdk.ps1) vérifie les empreintes SHA-256 de huit en-têtes et de la licence de la version 6.8.0. Il récupère les fichiers manquants dans `local\reshade-6.8.0\`. L’option `-Offline` de ce script permet de contrôler le dossier sans téléchargement. La compilation n’installe ni ReShade ni l’extension.
2. Fermez le jeu. Depuis `build\Release-ON\Release\`, copiez uniquement **`DLSS5IT-Game.addon64`** et **`LICENSE-ReShade.txt`** à côté du module ReShade de ce jeu. N’écrasez aucun fichier d’une autre extension. Conservez `lens-nvngx.dll` à côté de `DLSS5IT.exe` et le [modèle NVIDIA personnel](../README.md#add-your-own-dll) dans `local\model\nvngx_dlssnr.dll` du dépôt. Ne copiez aucune de ces deux DLL dans le jeu.
3. Lancez le jeu en DirectX 11. Vérifiez que **DLSS5IT** figure dans la liste des extensions actives de ReShade. Fermez le menu ReShade, qui peut apparaître dans l’image partagée.
4. Lancez `build\Release-ON\Release\DLSS5IT.exe` dans la même session Windows, sous le même compte et sur le même GPU que le jeu. Dans **Direct → Fenêtre suivie**, choisissez la fenêtre qui affiche la partie. Activez **Rendu → Priorité au GPU direct** et cliquez sur **Suivre la fenêtre**.
5. Laissez le jeu afficher plusieurs images. Rappelez le panneau avec **Ctrl + Alt + L**. La barre d’état indique **GPU direct** si DLSS5IT reçoit la texture ou **Capture Windows** si Windows fournit l’image.

Pour forcer Windows Graphics Capture (WGC), désactivez **Priorité au GPU direct**. Pour arrêter la capture, utilisez **Ctrl + Alt + X**. Pour retirer l’extension, fermez le jeu et retirez uniquement les deux fichiers ajoutés à l’étape 2. Les autres extensions et réglages de ReShade restent en place.

### Si la barre indique « Capture Windows »

| Point à contrôler | Vérification |
|---|---|
| Jeu et matériel | Vérifiez le moteur graphique réellement utilisé. L’extension gère Direct3D 11. Direct3D 12, Vulkan, OpenGL et les jeux 32 bits restent hors de ce chemin. Sur un portable, vérifiez que les deux applications utilisent la même carte graphique. |
| Taille et format | Le tampon présenté doit correspondre à la zone cliente en pixels physiques. L’extension accepte RGBA8 et BGRA8 UNORM, y compris leurs variantes sRGB, sans multisampling sur le tampon final. Les formats HDR, les surfaces protégées et les tailles dépassant 8 192 pixels par axe ou 16 777 216 pixels au total sont exclus. |
| Zone capturée | Préférez **Fenêtre suivie**. Avec **Fenêtre flottante** ou **Plein écran**, laissez **Bureau à distance** activé pour cibler une seule fenêtre. La zone doit tenir dans le contenu du jeu, sans bordure ni barre de titre. Une capture du moniteur entier passe par Windows. |
| Démarrage ou reprise | Revenez au jeu s’il est réduit ou en arrière-plan. Laissez la scène avancer. Après une erreur, l’extension attend deux secondes avant un nouvel essai. Le journal de ReShade indique le début du partage par `DLSS5IT sharing D3D11 frames on demand.` |

<a id="file-dxgi"></a>

### Limiter la file de rendu du jeu

Cette option expérimentale est désactivée par défaut. Elle agit sur la [file DXGI du périphérique D3D11](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgidevice1-setmaximumframelatency) du jeu. Elle peut donc aussi affecter les autres fenêtres qui utilisent ce périphérique. Essayez-la sur un jeu à fenêtre unique si le débit chute ou si des images s’accumulent en GPU direct. Mesurez les deux configurations avec la même scène.

Jeu fermé, ajoutez ces lignes dans son fichier de configuration ReShade, en général `ReShade.ini`. Si la section existe déjà, modifiez seulement la clé.

```ini
[DLSS5IT]
LimitFrameQueue=1
```

Au premier partage réussi, l’extension demande une file d’une image si la valeur actuelle dépasse un. À l’arrêt du partage ou à la fermeture du contexte, elle rétablit la valeur lue au départ si celle-ci a été changée par DLSS5IT et que le jeu a gardé la limite à un. Le journal de ReShade signale les deux opérations. Un jeu en pause sans appels à `Present` peut différer cette restauration. Pour désactiver l’option, fermez le jeu et remplacez `1` par `0`. Aucun réglage global du pilote ne change.

### Ce que partage le jeu

L’[extension](../src/reshade_game.cpp) reçoit l’événement `reshade_present` après le dessin du menu ReShade. L’image peut donc contenir les effets, l’interface et les messages affichés en jeu. DLSS5IT ne reçoit ni la profondeur de la scène ni les vecteurs de mouvement du moteur.

Le [lecteur](../src/capture.cpp) garde WGC disponible jusqu’à la première image partagée valide. Il revient à WGC si le flux disparaît ou devient incompatible. L’extension vérifie la [demande de capture](../src/game_request.hpp) environ toutes les 150 ms pendant les présentations. Elle ne commence à convertir les images que si la fenêtre, l’adaptateur et les dimensions correspondent. Elle cesse de publier quand elle constate la disparition de la demande. Si le jeu ne présente plus d’images, cette vérification attend la reprise. Les précautions de [partage entre processus](#fonctionnement-du-transport) restent applicables.

L’[adaptateur D3D11](../src/game_frame.hpp) fournit directement le tampon BGRA8 UNORM au producteur. Pour BGRA8 sRGB, il copie les valeurs déjà codées. Pour RGBA8, il utilise une copie et un shader qui réordonne les canaux sans seconde correction gamma. Ce chemin nécessite le niveau de fonctionnalités 10.0 ou supérieur et un périphérique autorisant les contextes différés. La publication et la lecture utilisent toujours des copies GPU.

### Essai avec Gate Run

[Gate Run](../tests/sources/game.cpp) est un petit jeu D3D11 du dépôt. Une compilation avec `BUILD_TESTING=ON` produit `GateRun.exe`. Pour isoler l’essai, placez une copie du jeu dans un dossier dédié, par exemple `local\GateRun\`, avec sa propre installation de ReShade compatible et les deux fichiers de l’étape 2. Sélectionnez **Gate Run** dans **Fenêtre suivie**. Utilisez **↑ / ↓** pour piloter, **Espace** pour la pause, **R** pour recommencer et **F11** pour basculer entre fenêtre et plein écran sans bordure.

Pour reproduire le [parcours automatisé](../tests/game_capture_test.hpp) sur un bureau disponible, fermez les instances manuelles du jeu et de DLSS5IT, puis lancez cette commande depuis la racine avec PowerShell 7.4 ou supérieur.

```powershell
.\tools\sources.ps1 -App .\build\Release-ON\Release\DLSS5IT.exe -Source game -GameDirectory .\local\GateRun -Argument '--game-capture-test'
```

Le script vérifie que le jeu et l’extension proviennent de la compilation indiquée. Il lance le vol automatique et consigne les observations dans `local\ui-test.log`. Pour chronométrer le suivi 1080p et le plein écran sans bordure, remplacez `--game-capture-test` par `--game-benchmark`. Voir le [rapport de validation](VALIDATION.md#jeu-d3d11) et les [mesures entre présentations](LATENCE.md#gate-run). La compatibilité d’un autre jeu demande un essai sur sa propre fenêtre.

## Essayer la source autonome

1. Lancez **DLSS5IT-Source.exe**. Une planète animée apparaît. Le titre indique **G  Share on**.
2. Dans DLSS5IT, ouvrez **Fenêtre suivie** (*Track window*), choisissez **DLSS5IT Source** et activez **Priorité au GPU direct** (*Prefer direct GPU input*).
3. Cliquez sur **Suivre la fenêtre** (*Start tracking*). Le panneau doit indiquer **GPU direct** (*Direct GPU*).
4. Donnez le focus à la source. Appuyez sur **G** pour couper le partage. Le panneau doit passer à **Capture Windows**. Appuyez de nouveau sur **G** pour rétablir le flux. La détection peut prendre quelques dixièmes de seconde.
5. Avec **Espace**, figez la planète. Déplacez ou redimensionnez sa fenêtre. Pour comparer une image personnelle, déposez un PNG sur la source. Elle conserve les proportions de l’image et affiche les zones transparentes sur fond noir. **R** relance l’animation.

La source peut aussi afficher un PNG dès son ouverture, par glisser-déposer. Les raccourcis sont locaux à sa fenêtre. Pendant la pause ou l’affichage d’une photo, le rendu s’arrête jusqu’à une interaction. Un lecteur qui arrive pendant la pause peut toujours lire la dernière image.

Si le volet flottant utilise une fenêtre comme source, le rectangle demandé doit tenir entièrement dans la zone cliente de cette fenêtre. Les bordures, le titre et les autres fenêtres du bureau ne font pas partie de la texture partagée. Une capture du moniteur utilise la voie Windows.

### Construire uniquement la démo

Sur Windows x64, avec Visual Studio 2022 et le SDK Windows indiqués dans le [README](../README.md#build), exécutez ces commandes depuis la racine du dépôt. La démo fonctionne sans SDK NGX et sans DLL de modèle.

```powershell
cmake -S . -B build/source -G "Visual Studio 17 2022" -A x64 -DLENS_NGX=OFF
cmake --build build/source --config Release --target DLSS5IT-Source
.\build\source\Release\DLSS5IT-Source.exe
```

Pour appliquer le rendu neuronal, il faut aussi l’application et [votre propre DLL](../README.md#add-your-own-dll). Le [code de la source](../examples/gpu_source.cpp) montre les appels de partage dans `Source::draw`.

## Intégrer le producteur à une application

Ajoutez [gpu_feed.hpp](../src/gpu_feed.hpp) au projet. Le fichier est autonome pour MSVC x64 en C++20. Utilisez `NOMINMAX`, `WIN32_LEAN_AND_MEAN` et `_WIN32_WINNT=0x0A00`. Le producteur doit appartenir au processus qui possède la fenêtre. Il faut une seule instance par fenêtre, avec le périphérique D3D11 qui a rendu la texture.

- Créez le périphérique sur le même adaptateur que DLSS5IT avec `D3D11_CREATE_DEVICE_BGRA_SUPPORT`. Les deux processus doivent fonctionner sous le même compte, dans la même session Windows.
- Fournissez une image SDR opaque, au format `DXGI_FORMAT_B8G8R8A8_UNORM`, mono-échantillon, une seule couche, un seul niveau de mipmap, `D3D11_USAGE_DEFAULT`. La taille doit correspondre à la zone cliente en pixels physiques. Le protocole limite chaque axe à 8 192 pixels et la surface à 16 777 216 pixels.
- Pour une source RGBA8 SDR, vous pouvez utiliser [GameFrame](../src/game_frame.hpp) avec `d3dcompiler` comme dans [l’extension](../src/reshade_game.cpp). Pour une autre représentation, notamment HDR ou MSAA, préparez en amont une cible BGRA8 SDR avec la conversion de couleur ou la résolution multisample appropriée. Publiez uniquement la scène que vous souhaitez partager.
- Appelez `publish` sur le thread du contexte immédiat après le rendu, avant `Present`. Pour une chaîne de présentation, le tampon est celui obtenu avec `GetBuffer(0)`. Libérez vos références au tampon avant `ResizeBuffers`.

```cpp
#include "gpu_feed.hpp"
#include <optional>

struct Output {
    std::optional<lens::feed::Producer> feed;

    void enable(HWND window, ID3D11Device* device) {
        feed.emplace(window, device);
    }

    // Appelé après le dessin du dernier pixel de la scène.
    HRESULT present(IDXGISwapChain* swap, ID3D11Texture2D* backBuffer) {
        if (feed) {
            try {
                const bool sent = feed->publish(backBuffer);
                // Si sent vaut false, réessayer au prochain rendu.
                // Pour une image fixe, programmer une nouvelle tentative.
                (void)sent;
            } catch (const std::exception&) {
                feed.reset(); // L’application peut continuer sans le partage.
            }
        }
        return swap->Present(1, 0);
    }

    void disable() { feed.reset(); }
};
```

`enable` peut lever une exception si la fenêtre ou le périphérique est invalide. Appelez `disable` avant la destruction de la fenêtre, à la perte du périphérique ou pour couper le partage. Le redimensionnement normal utilise le même producteur. La première publication à la nouvelle taille renouvelle les textures et le lecteur se reconnecte.

Par défaut, le producteur horodate l’image au moment de la copie. Pour mesurer un autre point précis, passez en second argument un `int64_t` strictement croissant, exprimé en intervalles de 100 ns depuis l’origine de `QueryPerformanceCounter`. Les ticks bruts du compteur, les dates UTC et le temps de lecture d’une vidéo ont des unités ou des origines différentes. L’âge mesuré depuis ce repère exclut le travail antérieur du jeu et le délai physique de l’écran.

## Fonctionnement du transport

Une génération comprend deux textures D3D11, un bloc de 64 octets et un événement. Le producteur crée des [handles NT nommés](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/nf-dxgi1_2-idxgiresource1-createsharedhandle) avec les droits de lecture DXGI dans l’espace local de session. Les objets utilisent les autorisations Windows par défaut du créateur. La propriété de fenêtre `DLSS5IT.GpuFeed.1` contient uniquement le numéro aléatoire de génération. Le lecteur reconstruit localement les noms à partir de la fenêtre, du PID et de ce numéro.

Le lecteur vérifie l’identité du processus et du compte, la génération, le format, la taille et le LUID de l’adaptateur. Il ouvre les métadonnées en lecture et les textures par [OpenSharedResourceByName](https://learn.microsoft.com/en-us/windows/win32/api/d3d11_1/nf-d3d11_1-id3d11device1-opensharedresourcebyname). Il contrôle les descripteurs réels avant la première copie. Une propriété seule ne suffit pas à valider le flux. Un autre programme du même compte peut découvrir ces objets. Réservez ce partage à des applications de confiance.

À chaque publication, le producteur tente d’acquérir la texture opposée à la dernière image en [interrogeant le mutex DXGI](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgikeyedmutex-acquiresync) avec un délai nul. Si elle est occupée, la présentation de l’application peut continuer. Sinon, le producteur soumet une copie GPU, libère le mutex, publie le numéro de séquence et signale l’événement. La démo autonome publie même sans lecteur pour permettre une connexion en pause. L’extension ReShade attend une demande et une nouvelle présentation.

Le lecteur vise la séquence la plus récente. Il consacre au plus 1 ms à chaque tentative d’acquisition et abandonne la connexion si le mutex reste bloqué pendant 250 ms. Sa fonction de rappel doit soumettre une copie sur le contexte immédiat avant de rendre la main. Aucun pointeur de texture partagée ne doit être conservé après ce rappel. La dernière image reste lisible tant que la génération reste ouverte. La disparition du processus ou de la propriété invalide immédiatement la connexion au contrôle suivant.

Le compteur `dropped()` mesure les publications intermédiaires sautées entre deux lectures réussies. Les images antérieures à la première lecture et les tentatives de publication rejetées avant la copie sont exclues. Une copie GPU côté producteur et au moins une autre côté lecteur subsistent. Le gain éventuel vient du point de prélèvement avant la composition Windows. Voir le [protocole de mesure de latence](LATENCE.md).
