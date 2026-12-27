#pragma once
#include <string>
#include <string_view>

namespace lens {
// Translate at display time so changing languages also updates an active
// warning or a paused job. Keep worker diagnostics and log files unchanged.
inline std::string uiMessage(std::string_view text, bool english) {
    if (text.empty()) return {};
    struct Message { std::string_view fr, en; };
    static constexpr Message messages[]{
        {"En attente","Ready"},
        {"Initialisation du modèle…","Initializing model…"},
        {"Boucle","Looping"},
        {"Calcul","Processing"},
        {"Terminé","Done"},
        {"Reconnexion à la source…","Reconnecting to source…"},
        {"En attente d’une fenêtre","Waiting for a window"},
        {"Suivi en pause","Tracking paused"},
        {"Direct · DLSS 5","Live · DLSS 5"},
        {"Direct · Témoin","Live · Original"},
        {"Inspection","Review"},
        {"En pause","Paused"},
        {"PNG et réglages enregistrés","PNG and settings saved"},
        {"Planche et recette enregistrées","Sheet and recipe saved"},
        {"Jalons invalides.","Invalid checkpoints."},
        {"Série incomplète.","Incomplete series."},
        {"Recette ou image source invalide.","Invalid explorer recipe or source image."},
        {"Fichier JSON invalide.","Invalid explorer JSON."},
        {"Des fichiers existent déjà. Choisir un autre nom.","Explorer files already exist. Choose a new name."},
        {"Création du dossier d’export impossible.","Could not stage explorer export."},
        {"Échec de l’export. Choisir un autre nom.","Could not save explorer files. Choose a new name."},
        {"Connexion à l’écran…","Connecting to display…"},
        {"Arrêt","Stopped"},
        {"Réinitialisation du moteur…","Resetting engine…"},
        {"Profil enregistré","Profile saved"},
        {"Profil chargé","Profile loaded"},
        {"Réglages réinitialisés","Settings reset"},
        {"Préférences illisibles. Enregistrer un profil pour remplacer le fichier.",
         "Could not read preferences. Save a profile to replace the file."},
        {"Enregistrement impossible. Vérifier les droits sur le dossier local.",
         "Could not save settings. Check write permissions for the local folder."},
        {"Fenêtre indisponible. Rouvrir la liste des sources.","Window unavailable. Reopen the source list."},
        {"Choisir une fenêtre disponible dans Source.","Choose an available window under Source."},
        {"Fenêtre fermée. Suivi arrêté. Choisir une nouvelle source.",
         "The window closed and tracking stopped. Choose a new source."},
        {"La fenêtre a été fermée. Rouvrir la liste des sources.","The window closed. Reopen the source list."},
        {"Aucune image reçue. Vérifier la source et relancer.","No frames received. Check the source and try again."},
        {"Le mode de capture a changé. Capture arrêtée.","Capture stopped because the capture mode changed."},
        {"Windows n’a pas confirmé le mode de capture.","Windows could not confirm the capture mode."},
        {"Aucune capture disponible.","No captured frame available."},
        {"Le fichier existe déjà. Choisir un autre nom.","The file already exists. Choose a different name."},
        {"Choisir une image de 64 à 8192 px par côté et de 16 mégapixels maximum.",
         "Choose an image from 64 to 8192 pixels per side, up to 16 megapixels."},
        {"Pas d’image à exporter.","No image to export."},
        {"Fichier de réglages déjà présent.","The settings file already exists."},
        {"PNG enregistré, création du JSON impossible.","PNG saved. Could not create the JSON file."},
        {"PNG enregistré, JSON incomplet.","PNG saved. The JSON file is incomplete."},
        {"Impossible de redimensionner les polices.","Could not resize the fonts."},
        {"Fenêtre indisponible","Main window unavailable"},
        {"Fenêtre de lentille indisponible","Overlay unavailable"},
        {"Fenêtre flottante indisponible","Floating window unavailable"},
        {"Coordonnées physiques indisponibles. Vérifier les réglages DPI de compatibilité.",
         "Physical coordinates unavailable. Check the DPI compatibility settings."},
        {"Historique séparé indisponible.","Separate frame history unavailable."},
        {"Optical Flow indisponible dans cette compilation. Désactiver l’option.",
         "This build does not support Optical Flow. Turn it off to continue."},
        {"Optical Flow · pilote NVIDIA CUDA ou NVOF indisponible.","Optical Flow · NVIDIA CUDA or NVOF driver unavailable."},
        {"Optical Flow · adaptateur CUDA différent de D3D12.","Optical Flow · CUDA and D3D12 are using different GPUs."},
        {"Optical Flow · pilote NVIDIA trop ancien.","Optical Flow · Update your NVIDIA driver."},
        {"Optical Flow · pas de ligne incorrect.","Optical Flow · Invalid row stride."},
        {"Optical Flow · dimensions invalides.","Optical Flow · Invalid dimensions."},
        {"Optical Flow · image SDR RGBA8 ou BGRA8 requise.","Optical Flow · An SDR RGBA8 or BGRA8 image is required."},
        {"DXGI ne détecte aucune GeForce RTX série 30 ou plus récente.",
         "DXGI could not find a GeForce RTX 30 Series or newer GPU."},
        {"Moniteur de capture indisponible.","Capture monitor unavailable"},
        {"Windows Graphics Capture est indisponible.","Windows Graphics Capture unavailable"},
        {"Cible de capture invalide.","Invalid capture target"},
        {"Les dimensions du moniteur et du bureau diffèrent.","Capture monitor and physical desktop have different dimensions"},
        {"La zone de capture est vide.","Capture target is empty"},
        {"La surface de capture a changé. Relancer la capture.","Capture surface changed, restart the capture session"},
        {"Coordonnées physiques de capture indisponibles.","Physical capture coordinates unavailable"},
        {"Les marges de la fenêtre ont changé.","Window frame insets changed"},
        {"Format de pixels inattendu pour la fenêtre capturée.","Unexpected WGC window pixel format"},
        {"La fenêtre capturée a été fermée.","Capture target closed"},
        {"Capture terminée ou disposition des écrans modifiée.","Capture ended or monitor layout changed"},
        {"La zone de capture doit tenir sur un seul écran.","Capture rectangle must be inside one monitor"},
        {"La surface de capture a changé.","Capture surface changed"},
        {"Chaque côté de l’image doit mesurer entre 1 et 16 384 pixels.","Image dimensions must be in [1, 16384]"},
        {"Dimensions de calcul invalides.","Invalid working dimensions"},
        {"Coordonnées de zone HUD invalides.","Invalid HUD coordinates"},
        {"Trop de zones HUD.","Too many HUD regions"},
        {"Impossible de lire l’en-tête PE du modèle.","Cannot read PE header of model file"},
        {"En-tête DOS du modèle invalide.","Invalid model file DOS header"},
        {"Le modèle doit être une DLL PE x64.","Expected an x64 PE DLL as model file"},
        {"Le fichier du modèle doit s’appeler nvngx_dlssnr.dll.","Expected model file named nvngx_dlssnr.dll"},
        {"NGX n’a fourni aucun paramètre.","NGX returned no parameters"},
        {"Fonction NR indisponible.","Missing NR feature handle"}
    };
    // The model path is a separate hint followed by the loader's diagnostic.
    constexpr std::string_view hint="Vérifier local/model/nvngx_dlssnr.dll. ";
    std::string result;
    if (text.starts_with(hint)) {
        result=english ? "Check local/model/nvngx_dlssnr.dll. " : hint;
        text.remove_prefix(hint.size());
    }
    for (const auto& m : messages)
        if (text==(english ? m.fr : m.en)) return result.append(english ? m.en : m.fr);

    // Retain original dimensions, shortcuts, API names and error codes.
    static constexpr Message prefixes[]{
        {"Raccourci déjà utilisé. Libérer Ctrl + Alt + ","Shortcut in use. Free up Ctrl + Alt + "},
        {"Périphérique graphique indisponible (","Graphics device unavailable ("},
        {"Création de la lentille (","Could not create the overlay ("},
        {"Taille de la lentille (","Could not resize the overlay ("},
        {"Association DXGI (","DXGI window association failed ("},
        {"Présentation (","Could not present the frame ("},
        {"Stabilisation descripteurs (","Stabilization descriptors ("},
        {"Stabilisation racine (","Stabilization root signature ("},
        {"Stabilisation ","Stabilization "},
        {"Impossible d’ouvrir le fichier PNG (","Open input PNG failed ("},
        {"Impossible de décoder le fichier PNG (","Decode PNG failed ("},
        {"Impossible de lire les dimensions du PNG (","Read PNG dimensions failed ("},
        {"Impossible de lire les pixels du PNG (","Read PNG pixels failed ("},
        {"Impossible de créer le fichier PNG (","Create new PNG failed ("},
        {"Impossible d’écrire le fichier PNG (","Write PNG row failed ("},
        {"Impossible de finaliser le PNG (","Commit PNG failed ("},
        {"Impossible d’enregistrer le PNG (","Flush output PNG failed ("},
        {"Impossible de lire le modèle (","Cannot read model file ("},
        {"Impossible de trouver le modèle (erreur ","Cannot resolve model file (error "},
        {"Impossible d’ouvrir le modèle (","Cannot open model file ("},
        {"Empreinte SHA-256 du modèle inattendue · ","Unexpected model file SHA-256: "},
        {"Fonction exportée manquante · ","Missing export: "}
    };
    for (const auto& m : prefixes) {
        const auto from=english ? m.fr : m.en;
        if (text.starts_with(from)) return result.append(english ? m.en : m.fr).append(text.substr(from.size()));
    }
    if (english && text.starts_with("Optical Flow · ")) {
        constexpr std::string_view reduce="Réduire l’échelle.", unavailable=" indisponible.";
        if (text.ends_with(reduce)) return result.append(text.substr(0,text.size()-reduce.size())).append("Reduce the scale.");
        if (text.ends_with(unavailable)) return result.append(text.substr(0,text.size()-unavailable.size())).append(" unavailable.");
    }
    if (!english) {
        constexpr std::string_view suffix=" failed (";
        const auto failed=text.find(suffix);
        if (failed!=std::string_view::npos)
            return result.append("Échec · ").append(text.substr(0,failed)).append(" (").append(text.substr(failed+suffix.size()));
    }
    return result.append(text);
}
} // namespace lens
