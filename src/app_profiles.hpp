#pragma once
#include "preferences.hpp"
#include <bcrypt.h>
#include <format>
#include <optional>
#include <utility>

namespace lens {
// The executable, not the current caption or PID, identifies a saved profile.
// Never persist the display label or an installation path in the profile.
class ApplicationId {
    std::string key_, name_;
public:
    static ApplicationId fromPath(std::wstring path) {
        if (path.empty() || path.size()>32768 || path.find(L'\0')!=path.npos) return {};
        std::replace(path.begin(),path.end(),L'/',L'\\');
        const auto name=path.substr(path.find_last_of(L'\\')+1);
        if (name.empty()) return {};
        const auto n=LCMapStringEx(LOCALE_NAME_INVARIANT,LCMAP_UPPERCASE,path.data(),int(path.size()),
                                   nullptr,0,nullptr,nullptr,0);
        if (!n) return {};
        std::wstring folded(n,L'\0');
        if (LCMapStringEx(LOCALE_NAME_INVARIANT,LCMAP_UPPERCASE,path.data(),int(path.size()),
                          folded.data(),n,nullptr,nullptr,0)!=n) return {};
        std::array<BYTE,32> bytes{};
        if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,reinterpret_cast<PUCHAR>(folded.data()),
                       ULONG(folded.size()*sizeof(wchar_t)),bytes.data(),ULONG(bytes.size()))<0) return {};
        ApplicationId result;
        const auto size=WideCharToMultiByte(CP_UTF8,0,name.data(),int(name.size()),nullptr,0,nullptr,nullptr);
        if (!size) return {};
        result.name_.resize(size);
        if (!WideCharToMultiByte(CP_UTF8,0,name.data(),int(name.size()),result.name_.data(),size,nullptr,nullptr))
            return {};
        for (auto& ch:result.name_) if (static_cast<unsigned char>(ch)<32 || ch=='#') ch=' ';
        for (const auto b:bytes) result.key_+=std::format("{:02x}",b);
        return result;
    }

    explicit operator bool() const { return !key_.empty(); }
    bool operator==(const ApplicationId& other) const { return key_==other.key_; }
    const std::string& name() const { return name_; }
    fs::path file(const fs::path& local) const {
        if (!*this) throw std::runtime_error("Application unavailable");
        return local/"app-profiles"/(key_+".txt");
    }
};

// Cached only in memory. A move, a resize and a new DWM frame do not
// require a process query or a disk read.
struct AppWindow {
    HWND window{};
    DWORD pid{},thread{};
    bool operator==(const AppWindow&) const = default;
    static AppWindow inspect(HWND w) {
        if (!w) return {};
        AppWindow info{w};
        info.thread=GetWindowThreadProcessId(w,&info.pid);
        return info.thread && info.pid ? info : AppWindow{};
    }
    ApplicationId identify() const {
        if (!window) return {};
        std::wstring path(32768,L'\0');
        DWORD length=DWORD(path.size());
        const auto process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        if (!process) return {};
        const auto ok=QueryFullProcessImageNameW(process,0,path.data(),&length);
        CloseHandle(process);
        if (!ok || inspect(window)!=*this) return {};
        path.resize(length);
        return ApplicationId::fromPath(std::move(path));
    }
};

// Reuse the versioned preferences codec and its atomic writer. Only these
// fields cross the boundary between the app profile and the live panel.
struct AppProfile {
    Profile current;
    Shortcut shortcut;
    Indicator indicator;
    bool showEffect,metrics;

    static AppProfile from(const Preferences& p) {
        return {p.current,p.shortcut,p.indicator,p.showEffect,p.metrics};
    }
    void apply(Preferences& p) const {
        p.current=current;
        p.shortcut=shortcut;
        p.indicator=indicator;
        p.showEffect=showEffect;
        p.metrics=metrics;
    }
};

class AppProfiles {
    ApplicationId target_;
    std::optional<AppProfile> onEntry_;
    std::optional<AppProfile> baseline_;
    // prefs.shortcut is the usable key shown by the panel. Keep a refused
    // preference separate so the temporary fallback never becomes a default.
    std::optional<Shortcut> deferredKey_;
    bool unreadable_=false;
public:
    const ApplicationId& target() const { return target_; }
    bool linked() const { return baseline_.has_value(); }
    bool unreadable() const { return unreadable_; }

    template<class Bind>
    bool apply(AppProfile profile,Preferences& prefs,Bind bind) {
        if (bind(profile.shortcut)) deferredKey_.reset();
        else {
            deferredKey_=profile.shortcut;
            profile.shortcut=prefs.shortcut;
        }
        profile.apply(prefs);
        return !deferredKey_;
    }

    void chooseKey(Preferences& prefs,Shortcut choice) {
        prefs.shortcut=choice;
        deferredKey_.reset();
    }

    template<class Bind>
    bool retryKey(Preferences& prefs,Bind bind) {
        if (!deferredKey_) return true;
        if (!bind(*deferredKey_)) return false;
        chooseKey(prefs,*deferredKey_);
        return true;
    }

    // Apply once on each change of executable. Switching directly from A to B
    // retains the global baseline, never A's transient values.
    std::optional<AppProfile> select(const fs::path& local,ApplicationId id,const AppProfile& current) {
        if (id==target_) return {};
        target_=std::move(id);
        unreadable_=false;
        const auto previous=std::exchange(baseline_,std::nullopt);
        onEntry_=previous.value_or(current);
        if (!previous && deferredKey_) onEntry_->shortcut=*deferredKey_;
        if (!target_) return previous;
        try {
            const auto path=target_.file(local);
            if (!fs::exists(path)) return previous;
            const auto found=AppProfile::from(Preferences::load(path));
            baseline_=onEntry_;
            return found;
        } catch (const std::exception&) {
            unreadable_=true;
            return previous;
        }
    }
    void link(const fs::path& local,const AppProfile& current) {
        Preferences file;
        current.apply(file);
        if (deferredKey_) file.shortcut=*deferredKey_;
        file.save(target_.file(local));
        // The user may already have tuned an unlinked game before pressing
        // Link. Those edits should not become the next application's defaults.
        if (!baseline_) baseline_=onEntry_;
        unreadable_=false;
    }
    AppProfile reload(const fs::path& local) const {
        const auto path=target_.file(local);
        if (!linked() || !fs::is_regular_file(path)) throw std::runtime_error("Profile unavailable");
        return AppProfile::from(Preferences::load(path));
    }
    std::optional<AppProfile> unlink(const fs::path& local) {
        const auto path=target_.file(local);
        if (fs::exists(path) && (!fs::is_regular_file(path) || !fs::remove(path)))
            throw std::runtime_error("Profile could not be removed");
        unreadable_=false;
        return std::exchange(baseline_,std::nullopt);
    }
    Preferences forDisk(Preferences next) const {
        if (baseline_) baseline_->apply(next);
        else if (deferredKey_) next.shortcut=*deferredKey_;
        return next;
    }
};
} // namespace lens
