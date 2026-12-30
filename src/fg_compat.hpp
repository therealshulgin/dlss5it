#pragma once
#include "adapter_selection.hpp"
#include <windows.h>
#include <cstdint>
#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>

namespace lens::fg {

enum class Issue { none, gpu, scheduler, driver, windows, runtime, configuration, other, library };

// Stock Streamline and a community installation must both pass the same
// per-device support query. A config file alone never enables a multiplier.
struct Community {
    bool configured=false;
    unsigned generatedLimit=5;
    bool valid=true;
};

constexpr bool requestsCommunity(unsigned vendor,bool software,std::wstring_view name,bool allowAda) {
    const auto rank=adapterPreference(vendor,software,name);
    return rank==AdapterPreference::fallback ||
           (rank==AdapterPreference::preferred && allowAda && name.find(L"GeForce RTX 40")!=name.npos);
}

// Streamline starts before DXGI. If the eligible cards disagree about SM86,
// no enumeration order can tell us which one DXGI will eventually choose.
struct StreamlineInventory {
    bool community=false,stock=false;
    constexpr void add(std::wstring_view name,bool allowAda) {
        if (adapterPreference(0x10de,false,name)==AdapterPreference::excluded) return;
        if (requestsCommunity(0x10de,false,name,allowAda)) community=true;
        else stock=true;
    }
    constexpr bool ambiguous() const { return community && stock; }
    constexpr bool requested() const { return community && !stock; }
};

// Consult the adapter policy only for an enabled installation. In particular,
// a stale INI must not validate, cap or prevent a stock runtime from starting.
template<class Request>
inline Community settings(const std::filesystem::path& directory,bool resident,Request request) {
    const auto file=directory/L"dlssg_sm86.ini";
    if (!std::filesystem::is_regular_file(file)) return {};
    if (GetPrivateProfileIntW(L"General",L"Enabled",1,file.c_str())==0) return {};
    if (!resident && !request()) return {};
    wchar_t engine[32]{};
    GetPrivateProfileStringW(L"FrameGeneration",L"Engine",L"DLSS",engine,32,file.c_str());
    const auto extra=GetPrivateProfileIntW(L"FrameGeneration",L"MaxGeneratedFrames",3,file.c_str());
    return {true,extra,_wcsicmp(engine,L"DLSS")==0 && extra>=1 && extra<=5};
}

// Diagnostics report a file configured on disk even when no runtime started.
inline Community settings(const std::filesystem::path& directory) {
    return settings(directory,false,[]{return true;});
}

constexpr unsigned maximum(unsigned reported,Community community) {
    if (!community.valid) return 1;
    return 1+std::min({5u,reported,community.generatedLimit});
}

constexpr bool confirmed(uint64_t sources,uint64_t reported,uint64_t exact,uint64_t errors,unsigned factor) {
    // At least 90% of the samples must reach the requested factor. A steady
    // 2x is not evidence of 6x. Count any sample outside [1, factor] as an error.
    if (factor<2 || factor>6 || sources<30 || sources>UINT64_MAX/factor || errors ||
        exact>sources || exact<sources-sources/10) return false;
    // Every remaining sample contributes between 1 and factor-1 presents.
    return reported>=sources+exact*(factor-1) && reported<=sources*(factor-1)+exact;
}

inline const char* explanation(Issue issue,bool english) {
    switch (issue) {
    case Issue::gpu: return english ? "Streamline does not offer DLSS-G on this GPU."
                                    : "Streamline ne propose pas DLSS-G sur ce GPU.";
    case Issue::scheduler: return english ? "Hardware-accelerated GPU scheduling is off in Windows."
                                          : "La planification GPU accélérée est désactivée dans Windows.";
    case Issue::driver: return english ? "Streamline requires a newer NVIDIA driver."
                                       : "Streamline demande un pilote NVIDIA plus récent.";
    case Issue::windows: return english ? "Streamline requires a newer version of Windows."
                                        : "Streamline demande une version plus récente de Windows.";
    case Issue::library: return english ? "nvngx_dlssg.dll is missing or its signature is invalid."
                                        : "nvngx_dlssg.dll absente ou signature invalide.";
    case Issue::runtime: return english ? "Check the Streamline files in the local folder."
                                        : "Vérifier les fichiers Streamline dans le dossier local.";
    case Issue::configuration: return english ? "SM86 needs Engine=DLSS and MaxGeneratedFrames from 1 to 5."
                                              : "SM86 demande Engine=DLSS et MaxGeneratedFrames entre 1 et 5.";
    case Issue::other: return english ? "NVIDIA frame generation could not start."
                                      : "La génération NVIDIA n’a pas pu démarrer.";
    default: return "";
    }
}

}
