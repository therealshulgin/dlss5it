#pragma once
#include "gpu.hpp"
#include <dwmapi.h>
#include <array>
#include <string>
#include <vector>

namespace lens {
enum class WindowState { Ready, Minimized, Background, Hidden, TooSmall, Closed };

// A title is only a display label. Games often change it with each scene or
// FPS update, and two windows can have exactly the same title.
struct WindowSource {
    HWND handle = nullptr;
    DWORD process = 0, thread = 0;
    ULONG_PTR windowClass = 0;
    std::string label;

    bool exists() const {
        DWORD pid = 0;
        return handle && IsWindow(handle) && GetWindowThreadProcessId(handle,&pid)==thread
            && pid==process && GetClassLongPtrW(handle,GCW_ATOM)==windowClass;
    }
    static bool cloaked(HWND win) {
        DWORD flags = 0;
        return SUCCEEDED(DwmGetWindowAttribute(win,DWMWA_CLOAKED,&flags,sizeof(flags))) && flags!=0;
    }
    static WindowSource describe(HWND win) {
        WindowSource result;
        if (!win || win==GetShellWindow() || !IsWindowVisible(win) || cloaked(win)
            || GetAncestor(win,GA_ROOT)!=win) return result;
        const auto ex=GetWindowLongPtrW(win,GWL_EXSTYLE);
        if (ex & (WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE)) return result;
        wchar_t kind[256]{};
        if (!GetClassNameW(win,kind,int(std::size(kind)))) return result;
        for (auto ignored : {L"DLSS5IT.Studio",L"DLSS5IT.Lens",L"Progman",L"WorkerW",
                            L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd"})
            if (wcscmp(kind,ignored)==0) return result;
        result.thread=GetWindowThreadProcessId(win,&result.process);
        if (!result.thread) return {};
        result.handle=win;
        result.windowClass=GetClassLongPtrW(win,GCW_ATOM);
        wchar_t text[512]{};
        GetWindowTextW(win,text,int(std::size(text)));
        if (!text[0]) {
            // Some borderless games do not set a caption. Keep the executable
            // name as the label, and skip small unnamed helper windows.
            RECT area{};
            if (GetWindow(win,GW_OWNER) || !GetClientRect(win,&area) ||
                area.right<160 || area.bottom<90) return {};
        }
        std::wstring name;
        // An elevated application can deny access. Its title is sufficient.
        if (auto proc=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,result.process)) {
            wchar_t path[1024]{};
            DWORD length=DWORD(std::size(path));
            const BOOL ok=QueryFullProcessImageNameW(proc,0,path,&length);
            CloseHandle(proc);
            if (ok) {
                const auto* slash=wcsrchr(path,L'\\');
                name=slash ? slash+1 : path;
            }
        }
        if (text[0]) {
            if (!name.empty()) name+=L"   ·   ";
            name+=text;
        }
        if (name.empty()) return {};
        // ImGui uses double hashes for hidden IDs. Keep them out of external captions.
        for (auto& c:name) if (c<L' ' || c==L'#') c=L' ';
        const int bytes=WideCharToMultiByte(CP_UTF8,0,name.data(),int(name.size()),nullptr,0,nullptr,nullptr);
        result.label.resize(bytes);
        WideCharToMultiByte(CP_UTF8,0,name.data(),int(name.size()),result.label.data(),bytes,nullptr,nullptr);
        return result;
    }

    static std::vector<WindowSource> list() {
        std::vector<WindowSource> windows;
        EnumWindows([](HWND win, LPARAM param) -> BOOL {
            auto& out=*reinterpret_cast<std::vector<WindowSource>*>(param);
            auto choice=describe(win);
            if (choice.handle) out.push_back(std::move(choice));
            return TRUE;
        },reinterpret_cast<LPARAM>(&windows));
        return windows;
    }

    WindowState locate(HWND panel, RECT& box) const {
        if (!exists()) return WindowState::Closed;
        if (IsIconic(handle)) return WindowState::Minimized;
        if (!IsWindowVisible(handle) || cloaked(handle)) return WindowState::Hidden;
        HWND active=GetForegroundWindow();
        if (active!=handle && active!=panel) return WindowState::Background;
        if (!GetClientRect(handle,&box)) return WindowState::Hidden;
        if (box.right<64 || box.bottom<64) return WindowState::TooSmall;
        SetLastError(ERROR_SUCCESS);
        if (!MapWindowPoints(handle,nullptr,reinterpret_cast<POINT*>(&box),2) && GetLastError()!=ERROR_SUCCESS)
            return WindowState::Hidden;
        if (!MonitorFromRect(&box,MONITOR_DEFAULTTONULL)) return WindowState::Hidden;
        return WindowState::Ready;
    }
};
} // namespace lens
