#pragma once
#include "studio.hpp"
#include "shortcut.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace lens {
enum class ViewMode { Free, Track, Monitor };

struct Profile {
    // Default only the interactive profiles to AMD. Low-level workers and
    // isolated render tests must still opt in to an interpolation engine.
    Settings settings = [] { Settings s; s.fsr=true; return s; }();
    bool extended = false;

    bool valid() const {
        const auto& s = settings;
        const auto& m = s.model;
        const auto& c = s.comparison;
        const auto in = [](float x,float lo,float hi) { return std::isfinite(x) && x>=lo && x<=hi; };
        const float high = extended ? 10.f : 1.f;
        if (!in(s.stability,0,1) || !s.hudCount || s.hudCount>s.hud.size()) return false;
        for (unsigned i=0; i<s.hudCount; ++i) if (!s.hud[i].valid()) return false;
        return in(m.intensity,0,high) && in(m.structure,0,high) && in(m.tone,0,high)
            && m.style>=0 && m.style<=2 && (m.mask==0 || m.mask==1)
            && in(s.feedback,0,1) && in(s.gain,0,4) && in(s.split,0,1)
            && c.view<=CompareView::Difference && in(c.amplify,1,16) && in(c.zoom,1,16)
            && in(c.centerX,0,1) && in(c.centerY,0,1)
            && s.referencePass>=0 && s.referencePass<maxLivePasses
            && in(s.scale,.125f,1) && in(s.liveBeta,0,1)
            && (s.targetFps==30 || s.targetFps==60 || s.targetFps==120)
            && s.mfg>=0 && s.mfg<=6
            && (s.generationBudgetMs==0 || (s.generationBudgetMs>=8 && s.generationBudgetMs<=100))
            && s.count>=1 && s.count<=100 && s.livePasses>=1 && s.livePasses<=maxLivePasses
            && s.hz>=1 && s.hz<=60;
    }
};

// Only numerical settings are persisted. In particular there is no HWND,
// application title, file path, capture, or flag that starts live processing.
struct Preferences {
    static constexpr int formatVersion = 14;
    Profile current;
    std::array<Profile,3> profiles{};
    int slot = 0;
    ViewMode mode = ViewMode::Free;
    bool direct = true, stats = true, english = true;
    int comparison = 1;
    RECT manual{};
    Shortcut shortcut{};
    Indicator indicator = Indicator::Right;
    bool showEffect=false, metrics=false;

    Preferences() {
        profiles[1].settings.livePasses = 10;
        auto& experiment = profiles[2];
        experiment.extended = true;
        experiment.settings.count = experiment.settings.livePasses = 20;
        experiment.settings.scale = .5f;
    }

    bool valid() const {
        const auto& r = manual;
        const auto w = int64_t(r.right)-r.left, h = int64_t(r.bottom)-r.top;
        const bool positioned = r.left>=-262144 && r.left<=262144 && r.top>=-262144 && r.top<=262144
            && w>=192 && h>=144 && w<=16384 && h<=16384;
        return (positioned || (!r.left && !r.top && !r.right && !r.bottom))
            && slot>=0 && slot<int(profiles.size()) && mode>=ViewMode::Free && mode<=ViewMode::Monitor
            && shortcut.valid() && (indicator==Indicator::Left || indicator==Indicator::Right)
            && comparison>=0 && comparison<=2 && current.valid()
            && std::all_of(profiles.begin(),profiles.end(),[](auto& p) { return p.valid(); });
    }

    std::string encode() const {
        if (!valid()) throw std::runtime_error("Réglages hors limites.");
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::setprecision(std::numeric_limits<float>::max_digits10);
        out << "DLSS5IT " << formatVersion << '\n' << slot << ' ' << int(mode) << ' ' << direct << ' ' << stats
            << ' ' << comparison << ' ' << english << '\n'
            << manual.left << ' ' << manual.top << ' ' << manual.right << ' ' << manual.bottom << '\n'
            << shortcut.key << ' ' << shortcut.mods << ' ' << int(indicator) << ' '
            << showEffect << ' ' << metrics << '\n';
        const auto write = [&](const Profile& p) {
            const auto& s = p.settings;
            const auto& m = s.model;
            out << p.extended << ' ' << m.intensity << ' ' << m.tone << ' ' << m.structure
                << ' ' << m.style << ' ' << m.mask << ' ' << s.feedback << ' ' << s.gain
                << ' ' << s.split << ' ' << s.scale << ' ' << s.count << ' ' << s.livePasses
                << ' ' << s.hz << ' ' << s.temporal << ' ' << s.compareLive << ' ' << s.effect
                << ' ' << s.motion << ' ' << s.liveLoop << ' ' << s.liveBeta
                << ' ' << s.optical << ' ' << s.stabilize << ' ' << s.protectHud
                << ' ' << s.stability << ' ' << s.opticalQuality << ' ' << s.hudCount;
            for (unsigned i=0; i<s.hudCount; ++i) {
                const auto& box=s.hud[i];
                out << ' ' << box.x0 << ' ' << box.y0 << ' ' << box.x1 << ' ' << box.y1;
            }
            const auto& c=s.comparison;
            out << ' ' << int(c.view) << ' ' << c.amplify << ' ' << c.zoom
                << ' ' << c.centerX << ' ' << c.centerY << ' ' << s.referencePass
                << ' ' << s.autoScale << ' ' << s.targetFps << ' ' << s.halfRate << ' ' << s.mfg
                << ' ' << s.asyncGpu << ' ' << s.estimatedDepth
                << ' ' << s.decoupled << ' ' << s.generationBudgetMs
                << ' ' << s.preferDuplication << ' ' << s.adaptiveCadence << ' ' << s.autoCalibrate
                << ' ' << s.motionPriority << ' ' << s.superResolution << ' ' << s.fsr
                << ' ' << s.autoHud << ' ' << m.fast << '\n';
        };
        write(current);
        for (const auto& p : profiles) write(p);
        out << "end\n";
        return out.str();
    }

    static Preferences decode(const std::string& data) {
        std::istringstream input(data);
        input.imbue(std::locale::classic());
        Preferences result;
        std::string signature, end;
        int version = 0, modeNumber = 0;
        auto& r = result.manual;
        if (!(input >> signature >> version) || signature!="DLSS5IT" || version<1 || version>formatVersion)
            throw std::runtime_error("Préférences invalides.");
        input >> result.slot >> modeNumber >> result.direct >> result.stats >> result.comparison;
        if (version>=3) input >> result.english;
        input >> r.left >> r.top >> r.right >> r.bottom;
        result.mode = ViewMode(modeNumber);
        if (version>=5) {
            int key=0, mods=0, corner=0;
            if (!(input >> key >> mods >> corner >> result.showEffect >> result.metrics) || key<0 || mods<0)
                throw std::runtime_error("Préférences invalides.");
            result.shortcut={unsigned(key),unsigned(mods)};
            result.indicator=Indicator(corner);
        }
        const auto read = [&](Profile& p) {
            auto& s = p.settings;
            auto& m = s.model;
            input >> p.extended >> m.intensity >> m.tone >> m.structure >> m.style >> m.mask
                  >> s.feedback >> s.gain >> s.split >> s.scale >> s.count >> s.livePasses
                  >> s.hz >> s.temporal >> s.compareLive >> s.effect >> s.motion >> s.liveLoop >> s.liveBeta;
            if (version>=2) {
                input >> s.optical >> s.stabilize >> s.protectHud >> s.stability >> s.opticalQuality >> s.hudCount;
                if (!s.hudCount || s.hudCount>s.hud.size()) throw std::runtime_error("Nombre de zones invalide.");
                for (unsigned i=0; i<s.hudCount; ++i) {
                    auto& box=s.hud[i];
                    input >> box.x0 >> box.y0 >> box.x1 >> box.y1;
                }
            }
            if (version>=4) {
                auto& c=s.comparison;
                int view=0;
                input >> view >> c.amplify >> c.zoom >> c.centerX >> c.centerY >> s.referencePass;
                c.view=CompareView(view);
            }
            if (version>=6) input >> s.autoScale >> s.targetFps >> s.halfRate >> s.mfg;
            if (version>=7) input >> s.asyncGpu >> s.estimatedDepth;
            if (version>=8) input >> s.decoupled >> s.generationBudgetMs;
            if (version>=9) input >> s.preferDuplication >> s.adaptiveCadence >> s.autoCalibrate;
            if (version>=10) input >> s.motionPriority;
            if (version>=11) input >> s.superResolution;
            // v1–5 had no FG preference. Keep an explicit Off from v6–11,
            // migrate Auto and 2–6x to FSR and retain the old factor as data.
            if (version>=12) input >> s.fsr;
            else if (version>=6) s.fsr=s.mfg!=1;
            if (version>=13) input >> s.autoHud;
            if (version>=14) input >> m.fast;
        };
        read(result.current);
        for (auto& p : result.profiles) read(p);
        if (!(input >> end) || end!="end" || !(input >> std::ws).eof() || !result.valid())
            throw std::runtime_error("Préférences invalides.");
        if (version<4) {
            // Older feedback values only affected offline processing.
            // Live always fed the full previous output to each later pass.
            result.current.settings.feedback=1.f;
            for (auto& profile : result.profiles) profile.settings.feedback=1.f;
        }
        return result;
    }

    static Preferences load(const fs::path& path) {
        if (!fs::exists(path)) return {};
        std::ifstream input(path,std::ios::binary);
        std::array<char,8193> data{};
        input.read(data.data(),data.size());
        if (!input.eof() || input.bad()) throw std::runtime_error("Préférences illisibles.");
        return decode({data.data(),size_t(input.gcount())});
    }

    // Write to a new file next to the destination and atomically replace it
    // only after flushing. A short write or a sharing violation leaves the
    // previous version intact.
    void save(const fs::path& path) const {
        const auto data = encode();
        if (!path.parent_path().empty()) fs::create_directories(path.parent_path());
        auto tmp = path;
        tmp += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount64()) + L".tmp";
        const auto f = CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (f==INVALID_HANDLE_VALUE) throw std::runtime_error("Création des préférences impossible.");
        DWORD written = 0;
        const bool ok = WriteFile(f,data.data(),DWORD(data.size()),&written,nullptr)
                     && written==data.size() && FlushFileBuffers(f);
        const bool closed = CloseHandle(f)!=FALSE;
        if (!ok || !closed || !MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(tmp.c_str());
            throw std::runtime_error("Enregistrement des préférences impossible.");
        }
    }
};
} // namespace lens
