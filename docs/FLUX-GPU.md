# Capture GPU directe sous Windows

DLSS5IT peut lire l’image finale qu’une application D3D11 lui propose juste avant son appel à `Present`. La source choisit la texture qu’elle partage. Un jeu sans cette intégration reste sur la capture Windows. Aucun module ne s’installe dans un jeu.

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
- Si le rendu d’origine est en RGBA, HDR ou MSAA, préparez au préalable une cible BGRA8 avec la conversion de couleur ou la résolution multisample appropriée. Publiez uniquement la scène que vous souhaitez partager.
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

À chaque publication, le producteur tente d’acquérir la texture opposée à la dernière image en [interrogeant le mutex DXGI](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgikeyedmutex-acquiresync) avec un délai nul. Si elle est occupée, la présentation de l’application peut continuer. Sinon, le producteur soumet une copie GPU, libère le mutex, publie le numéro de séquence et signale l’événement. Même sans lecteur, cette copie reste nécessaire pour pouvoir se connecter à une source déjà en pause.

Le lecteur vise la séquence la plus récente. Il consacre au plus 1 ms à chaque tentative d’acquisition et abandonne la connexion si le mutex reste bloqué pendant 250 ms. Sa fonction de rappel doit soumettre une copie sur le contexte immédiat avant de rendre la main. Aucun pointeur de texture partagée ne doit être conservé après ce rappel. La dernière image reste lisible tant que la génération reste ouverte. La disparition du processus ou de la propriété invalide immédiatement la connexion au contrôle suivant.

Le compteur `dropped()` mesure les publications intermédiaires sautées entre deux lectures réussies. Les images antérieures à la première lecture et les tentatives de publication rejetées avant la copie sont exclues. Une copie GPU côté producteur et au moins une autre côté lecteur subsistent. Le gain éventuel vient du point de prélèvement avant la composition Windows. Voir le [protocole de mesure de latence](LATENCE.md).
