#include "overlay.hpp"
#include "effect_badge.hpp"
#include <type_traits>
#include "preferences.hpp"
#include "app_profiles.hpp"
#include "live_controls.hpp"
#include "diagnostics.hpp"
#include "nr_size.hpp"
#include "ui_messages.hpp"
#include "window_source.hpp"
#ifdef LENS_UI_TEST
#include "gpu_feed.hpp"
#include "presenter.hpp"
#include "capture.hpp"
#include <roapi.h>
#include <future>
#include <psapi.h>
#endif
#include <d3d11.h>
#include <dwmapi.h>
#include <commdlg.h>
#include <delayimp.h>
#include <shellapi.h>
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <chrono>
#include <objbase.h>
#include <cmath>
#include <format>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string_view>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
namespace {
using namespace lens;
using Microsoft::WRL::ComPtr;
namespace ui = ImGui;
constexpr ImVec4 ink{.975f,.972f,.996f,1}, muted{.671f,.683f,.753f,1};
constexpr ImVec4 accent{.977f,.60f,.965f,1}, violet{.613f,.602f,1,1}, cyan{.65f,.92f,1,1};
constexpr ImVec4 dark{.043f,.055f,.063f,1}, surface{.066f,.077f,.093f,1};
constexpr ImVec4 grey{.127f,.134f,.163f,1}, hot{.213f,.220f,.297f,1}, selected{.227f,.196f,.355f,1};
constexpr ImVec4 rail{.27f,.28f,.33f,1}, border{.202f,.208f,.251f,1};
constexpr ImVec4 warn{1.f,.738f,.59f,1};

float scale = 1.f;
float u(float units) { return std::round(scale*units); }
float panelScale(HWND hwnd) {
    MONITORINFO m{sizeof(MONITORINFO)};
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&m)) return scale;
    const auto& r=m.rcWork;
    return std::max(1.f,std::min({GetDpiForWindow(hwnd)/96.f,(r.right-r.left)/1450.f,(r.bottom-r.top)/895.f,2.5f}));
}

void check(HRESULT hr) {
    if (FAILED(hr)) throw std::runtime_error(std::format("Direct3D 11 0x{:08X}",unsigned(hr)));
}

constexpr auto modelPath = L"local\\model\\nvngx_dlssnr.dll";

fs::path executableDirectory() {
    wchar_t file[32768]{};
    const auto length=GetModuleFileNameW(nullptr,file,DWORD(std::size(file)));
    if (!length || length>=std::size(file)) throw std::runtime_error("Cannot locate DLSS5IT.exe");
    return fs::path(file).parent_path();
}

fs::path projectRoot(const fs::path& here=executableDirectory()) {
    // Portable installs only use their own local/ folder. A model in an
    // unrelated parent directory must never become the selected runtime.
    std::error_code ec;
    if (fs::is_directory(here/"local",ec)) return here;
    if (!fs::is_regular_file(here/"CMakeCache.txt",ec) &&
        !fs::is_regular_file(here.parent_path()/"CMakeCache.txt",ec)) return here;
    for (auto p = here.parent_path(); p != p.root_path(); p = p.parent_path()) {
        if (fs::is_regular_file(p/"tools/lab.ps1",ec) &&
            fs::is_regular_file(p/"CMakeLists.txt",ec)) return p;
    }
    return here;
}

struct PanelRenderer {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11RenderTargetView> target;
    unsigned width = 0, height = 0;

    explicit PanelRenderer(HWND win) {
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferCount = 2;
        desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.OutputWindow = win;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        check(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,
              D3D11_SDK_VERSION,&desc,&swap,&device,nullptr,&context));
        ComPtr<IDXGIFactory> factory;
        check(swap->GetParent(IID_PPV_ARGS(&factory)));
        factory->MakeWindowAssociation(win,DXGI_MWA_NO_ALT_ENTER);
    }
    void render(HWND win) {
        RECT r{};
        GetClientRect(win,&r);
        if (!r.right || !r.bottom) return;
        if (width != UINT(r.right) || height != UINT(r.bottom)) {
            width = r.right; height = r.bottom;
            context->OMSetRenderTargets(0,nullptr,nullptr);
            target.Reset();
            check(swap->ResizeBuffers(0,width,height,DXGI_FORMAT_UNKNOWN,0));
            ComPtr<ID3D11Texture2D> back;
            check(swap->GetBuffer(0,IID_PPV_ARGS(&back)));
            check(device->CreateRenderTargetView(back.Get(),nullptr,&target));
        }
        context->OMSetRenderTargets(1,target.GetAddressOf(),nullptr);
        context->ClearRenderTargetView(target.Get(),&dark.x);
        ImGui_ImplDX11_RenderDrawData(ui::GetDrawData());
    }
    // The UI test only reads the panel's own render target.
    void screenshot(const fs::path& path) {
        ComPtr<ID3D11Texture2D> back, staging;
        check(swap->GetBuffer(0,IID_PPV_ARGS(&back)));
        D3D11_TEXTURE2D_DESC desc{};
        back->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.BindFlags = desc.MiscFlags = 0;
        check(device->CreateTexture2D(&desc,nullptr,&staging));
        context->CopyResource(staging.Get(),back.Get());
        Image img{width,height,std::vector<uint8_t>(size_t(width)*height*4)};
        D3D11_MAPPED_SUBRESOURCE map{};
        check(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&map));
        for (size_t j=0; j<height; ++j)
            std::memcpy(&img.rgba[j*width*4],static_cast<const uint8_t*>(map.pData)+j*map.RowPitch,width*4);
        context->Unmap(staging.Get(),0);
        savePng(img,path);
    }
};


void dashes(ImDrawList* draw, float x, float right, float y, ImVec4 color) {
    const auto tint=ui::GetColorU32(color);
    for (;x<right;x+=u(5))
        draw->AddRectFilled({x,y},{std::min(right,x+u(3)),y+u(1)},tint);
}

bool button(const char* label, float width, int tone=0, float height=34) {
    const bool lit = tone == 1, active = tone == 2;
    ui::PushStyleColor(ImGuiCol_Button,lit ? accent : active ? violet : grey);
    ui::PushStyleColor(ImGuiCol_ButtonHovered,lit ? ImVec4(1,.74f,.99f,1) : active ? ImVec4(.74f,.73f,1,1) : hot);
    ui::PushStyleColor(ImGuiCol_ButtonActive,lit || active ? cyan : selected);
    ui::PushStyleColor(ImGuiCol_Text,lit || active ? dark : ink);
    ui::PushStyleVar(ImGuiStyleVar_FramePadding,{u(4),u(5)});
    bool pressed = ui::Button(label,{width>0 ? u(width) : width,u(height)});
    if (ui::IsItemHovered()) ui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ui::PopStyleVar();
    ui::PopStyleColor(4);
    return pressed;
}

void caption(const char* text) { ui::TextColored(muted,"%s",text); }
void space(float h=4) { ui::Dummy({0,u(h)}); }
float avail() { return ui::GetContentRegionAvail().x/scale; }

fs::path settingsFile(const fs::path& root,int version=Preferences::formatVersion) {
    return root/"local"/std::format("preferences-v{}.txt",version);
}

fs::path savedSettings(const fs::path& root) {
    for (int version=Preferences::formatVersion;version>=1;--version) {
        const auto path=settingsFile(root,version);
        if (fs::exists(path)) return path;
    }
    return settingsFile(root);
}

bool startupEnglish() {
    try { return Preferences::load(savedSettings(projectRoot())).english; }
    catch (const std::exception&) { return true; }
}

// MSVC raises a structured exception for an adapter from an incompatible
// build. Resolve all delayed imports before the render thread can use them.
HRESULT resolveAdapterImports() {
    __try {
        return __HrLoadAllImportsForDll("lens-nvngx.dll");
    } __except(GetExceptionCode()==VcppException(ERROR_SEVERITY_ERROR,ERROR_PROC_NOT_FOUND) ||
               GetExceptionCode()==VcppException(ERROR_SEVERITY_ERROR,ERROR_MOD_NOT_FOUND)
               ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return HRESULT_FROM_WIN32(HRESULT_CODE(GetExceptionCode()));
    }
}

HRESULT loadAdapter(const fs::path& path) {
    // Let our combined report handle bad images instead of a separate loader dialog.
    const DWORD previous=GetThreadErrorMode();
    SetThreadErrorMode(previous|SEM_FAILCRITICALERRORS,nullptr);
    const auto module=LoadLibraryExW(path.c_str(),nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    const HRESULT result=module ? resolveAdapterImports() : HRESULT_FROM_WIN32(GetLastError());
    if (module) FreeLibrary(module); // The delay loader holds its own reference.
    SetThreadErrorMode(previous,nullptr);
    return result;
}

bool checkStartupDlls(const fs::path& here, const fs::path& root, bool interactive) {
    const auto adapter=here/"lens-nvngx.dll";
    const auto model=root/modelPath;
    for (;;) {
        std::error_code ec;
        const bool missingAdapter=!fs::is_regular_file(adapter,ec);
        // Check presence only. Validate the PE and resolve the NGX API on
        // the first inference request, never load the model as a startup probe.
        const bool missingModel=interactive && !fs::is_regular_file(model,ec);
        const HRESULT result=missingAdapter ? S_OK : loadAdapter(adapter);
        if (!missingAdapter && SUCCEEDED(result) && !missingModel) return true;
        if (!interactive) throw std::runtime_error("Missing or incompatible lens-nvngx.dll");

        const bool en=startupEnglish();
        std::wstring message;
        if (missingAdapter || FAILED(result)) {
            message=missingAdapter ? (en ? L"Missing adapter" : L"Adaptateur manquant")
                                   : (en ? L"Cannot load the adapter" : L"Chargement de l’adaptateur impossible");
            if (FAILED(result)) message+=std::format(L" (0x{:08X})",unsigned(result));
            message+=L"\n"+adapter.wstring()+L"\n";
            message+=en ? L"Restore this file from the same ZIP as DLSS5IT.exe."
                        : L"Restaurez ce fichier depuis la même archive que DLSS5IT.exe.";
        }
        if (missingModel) {
            if (!message.empty()) message+=L"\n\n";
            message+=en ? L"Missing model\n" : L"Modèle manquant\n";
            message+=model.wstring()+L"\n";
            message+=en ? L"Place your own compatible model here to use neural rendering."
                        : L"Placez ici votre modèle compatible pour utiliser le rendu neuronal.";
        }
        if (FAILED(result)) {
            // A mismatched DLL may already be mapped. Exit to allow replacement.
            MessageBoxW(nullptr,message.c_str(),L"DLSS5IT",MB_OK|MB_ICONERROR);
            return false;
        }
        if (!missingAdapter) {
            message+=en ? L"\n\nYou can open the panel and add the model later."
                        : L"\n\nVous pouvez ouvrir le panneau et ajouter le modèle plus tard.";
            MessageBoxW(nullptr,message.c_str(),L"DLSS5IT",MB_OK|MB_ICONWARNING);
            return true;
        }
        if (MessageBoxW(nullptr,message.c_str(),L"DLSS5IT",MB_RETRYCANCEL|MB_ICONERROR)!=IDRETRY)
            return false;
    }
}

struct Panel {
    HWND window;
    fs::path root;
    PanelRenderer renderer;
    Overlay lens;
    EffectBadge badge;
    Studio studio;
    Settings settings=Profile{}.settings;
    Status state;
    Preferences prefs;
    ViewMode mode=ViewMode::Free;
    int opacity=100;
    bool persistence=false, autoSave=false, showStats=true;
    bool resizeUi=false;
    bool streaming=true;
    enum class KeyProblem { None, Invalid, Taken };
    KeyProblem keyProblem=KeyProblem::None;
    ULONGLONG listeningUntil=0;
    std::string lastSaved, preferenceNotice;
    ULONGLONG noticeUntil=0, nextAffinityCheck=0;
    WindowSource selectedWindow;
    AppWindow profileWindow;
    AppProfiles appProfiles;
    std::vector<WindowSource> choices;
    WindowState location = WindowState::Ready;
    bool modelPage=false, editHud=false, drawing=false;
    unsigned hudIndex=0;
    ImVec2 dragOrigin{};
    ImFont* captionFont=nullptr;
    bool waiting=false, finishing=false, close=false, extreme=false;
    ImFont *bold = nullptr, *title = nullptr;
    std::string warning;
    ULONGLONG launched = 0, actionsAfter = 0;
    Panel(HWND panel, const fs::path& directory, const fs::path& model) : window(panel), root(directory), renderer(panel),
        lens(panel), studio(root,model.empty() ? root/modelPath : model) {}

#ifdef LENS_UI_TEST
    fs::path testPreferencePath;
    ImVec2 featureToggles[3]{}, autoHudPoint{}, editorTop{}, editorBottom{};
    bool testReadback=false;
    ImVec2 rateToggles[2]{},targetPoint{},localPoint{},offPoint{},fsrPoint{},sixPoint{},autoPoint{};
    ImVec2 nativeTwoPoint{},halfScalePoint{},fullScalePoint{};
    ImVec2 srPoint{},detailPoint{},qualityPoint{},balancedPoint{},ultraPoint{};
    ImVec2 duplicationPoint{},cadencePoint{},priorityPoint{},calibrationPoint{};
#ifdef LENS_DLSSG
    ImVec2 nativePoint{},nativeAdaptivePoint{},nativeParallelPoint{};
#endif
    ImVec2 decouplePoint{},budgetPoint{};
    enum class Reveal { None, Top, Advanced, Calibration, Hud } reveal=Reveal::None;
    ImVec2 openPoint{},freezePoint{},languagePoints[2]{},resetPoint{},bindingPoint{};
    static ImVec2 itemCenter() {
        const auto min=ui::GetItemRectMin(),max=ui::GetItemRectMax();
        return {(min.x+max.x)*.5f,(min.y+max.y)*.5f};
    }
#endif
    const char* tr(const char* english,const char* french) const {
        return prefs.english ? english : french;
    }

    fs::path preferencePath() const {
#ifdef LENS_UI_TEST
        if (!testPreferencePath.empty()) return testPreferencePath;
#endif
        return settingsFile(root);
    }

    void restorePreferences() {
        appProfiles={};
        profileWindow={};
        persistence=true;
        autoSave=false;
        try {
            auto path=preferencePath();
            if (path==settingsFile(root)) path=savedSettings(root);
            prefs=Preferences::load(path);
            lastSaved=prefs.encode();
            autoSave=true;
        } catch (const std::exception&) {
            warning="Préférences illisibles. Enregistrer un profil pour remplacer le fichier.";
        }
        settings=prefs.current.settings;
        extreme=prefs.current.extended;
        mode=prefs.mode;
        showStats=prefs.stats;
        lens.restoreManual(prefs.manual);
    }

    void savePreferences(bool explicitSave=false) {
        if (!persistence || (!autoSave && !explicitSave)) return;
        try {
            auto next=prefs;
            next.current={settings,extreme};
#ifdef LENS_DLSSG
            next.current.settings.nativeMultiplier=1;
            next.current.settings.nativeAdaptive=next.current.settings.nativeParallel=false;
#endif
            if (explicitSave) next.profiles[next.slot]=next.current;
            next.mode=mode;
            next.direct=true;
            next.stats=showStats;
            next.manual=lens.manualRect();
            const auto global=appProfiles.forDisk(next);
            const auto encoded=global.encode();
            if (explicitSave || encoded!=lastSaved) global.save(preferencePath());
            prefs=next;
            lastSaved=encoded;
            autoSave=true;
            if (explicitSave) {
                warning.clear();
                preferenceNotice="Profil enregistré";
                noticeUntil=GetTickCount64()+2200;
            }
        } catch (const std::exception&) {
            warning="Enregistrement impossible. Vérifier les droits sur le dossier local.";
        }
    }

    void theme() {
        auto& io=ui::GetIO();
        io.IniFilename=nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        static const ImWchar chars[]{0x20,0xff,0x150,0x153,0x2000,0x206f,0x2190,0x21ff,0};
        wchar_t win[MAX_PATH]{};
        GetWindowsDirectoryW(win,MAX_PATH);
        const auto directory=fs::path(win)/"Fonts";
        auto font=[&](const char* face,const char* fallback,float size) {
            ImFontConfig cfg;
            cfg.OversampleH=2; cfg.OversampleV=2;
            for (const char* name : {face,fallback}) {
                const auto path=directory/name;
                if (!fs::is_regular_file(path)) continue;
                if (auto* f=io.Fonts->AddFontFromFileTTF(path.string().c_str(),u(size),&cfg,chars)) return f;
            }
            cfg.SizePixels=u(size);
            return io.Fonts->AddFontDefault(&cfg);
        };
        font("CascadiaMono.ttf","consola.ttf",16);
        bold=font("consolab.ttf","seguisb.ttf",17);
        title=font("consolab.ttf","seguisb.ttf",22);
        captionFont=font("CascadiaMono.ttf","consola.ttf",14);
        auto& st=ui::GetStyle();
        st=ImGuiStyle{};
        st.WindowPadding={22,14};
        st.ItemSpacing={8,7};
        st.FramePadding={10,6};
        st.FrameRounding=st.PopupRounding=st.ScrollbarRounding=st.GrabRounding=st.ChildRounding=0;
        st.ScrollbarSize=7;
        st.WindowBorderSize=0; st.ChildBorderSize=1;
        st.GrabMinSize=12;
        st.ScaleAllSizes(scale);
        auto& c=st.Colors;
        c[ImGuiCol_WindowBg]=dark; c[ImGuiCol_ChildBg]=surface;
        c[ImGuiCol_FrameBg]=grey; c[ImGuiCol_FrameBgHovered]=hot;
        c[ImGuiCol_FrameBgActive]=hot; c[ImGuiCol_CheckMark]=accent;
        c[ImGuiCol_Text]=ink; c[ImGuiCol_TextDisabled]=muted;
        c[ImGuiCol_SliderGrab]=violet; c[ImGuiCol_SliderGrabActive]=accent;
        c[ImGuiCol_PopupBg]=surface; c[ImGuiCol_Separator]=grey;
        c[ImGuiCol_Header]=selected; c[ImGuiCol_HeaderHovered]=hot;
        c[ImGuiCol_NavCursor]=accent;
        c[ImGuiCol_Button]=grey; c[ImGuiCol_ButtonHovered]=hot; c[ImGuiCol_ButtonActive]=selected;
        c[ImGuiCol_Border]=border; c[ImGuiCol_Separator]=border; c[ImGuiCol_HeaderActive]=selected;
        c[ImGuiCol_ScrollbarBg]=surface; c[ImGuiCol_ScrollbarGrab]=rail;
        c[ImGuiCol_TextSelectedBg]={violet.x,violet.y,violet.z,.4f};
    }

    void init() {
        scale=panelScale(window);
        theme();
        if (!ImGui_ImplWin32_Init(window) || !ImGui_ImplDX11_Init(renderer.device.Get(),renderer.context.Get()))
            throw std::runtime_error("Dear ImGui initialization");
    }

    bool editingHud() const { return settings.effect && settings.protectHud && editHud && !modelPage; }
    bool automaticRendering() const { return settings.adaptiveCadence || settings.autoCalibrate; }
    bool decoupling() const {
        return settings.effect && (settings.decoupled || automaticRendering()) &&
            !settings.liveLoop && !(state.live && state.frozen)
            && (!settings.compareLive || editingHud());
    }
    const char* captureName(bool direct,bool duplication) const {
        return direct ? tr("Direct GPU","GPU direct") :
               duplication ? tr("DXGI desktop","Bureau DXGI") : tr("Windows capture","Capture Windows");
    }
    void updateWorker() {
        auto active=settings;
        if (editingHud()) active.compareLive=false;
        applyGeneratorSelection(active,state.fsrAvailable);
        auto viewport=lens.view();
#ifdef LENS_UI_TEST
        viewport.testReadback=testReadback;
#endif
        studio.update(active,viewport);
    }

    void request(Request req) {
        warning.clear();
        updateWorker();
        studio.send(std::move(req));
    }
    bool selectWindow(HWND win) {
        if (lens.active() || finishing) return false;
        auto candidate=win ? WindowSource::describe(win) : WindowSource{};
        if (win && !candidate.handle) {
            warning="Fenêtre indisponible. Rouvrir la liste des sources.";
            return false;
        }
        selectedWindow=std::move(candidate);
        mode=win ? ViewMode::Track : ViewMode::Free;
        location=WindowState::Ready;
        warning.clear();
        syncAppProfile();
        return true;
    }

    void follow() {
        RECT box{};
        location=selectedWindow.locate(window,box);
        lens.track(box,location==WindowState::Ready);
        if (lens.suspended()) launched=GetTickCount64();
    }

    void startLens() {
        if (lens.active() || finishing || state.deviceLost) return;
        try {
            if (mode==ViewMode::Track && !selectedWindow.exists())
                throw std::runtime_error("Choisir une fenêtre disponible dans Source.");
            listeningUntil=0;
            keyProblem=KeyProblem::None;
            lens.open(mode==ViewMode::Track ? selectedWindow.handle : nullptr,mode==ViewMode::Free,streaming,prefs.shortcut);
            if (!appProfiles.retryKey(prefs,[&](Shortcut key){return lens.bindEffect(key);}))
                keyProblem=KeyProblem::Taken;
            if (lens.following()) follow();
            if (mode==ViewMode::Monitor) lens.fullscreen();
            lens.syncUnderlay();
            syncAppProfile();
            waiting=true;
            launched=GetTickCount64();
            nextAffinityCheck=launched+1000;
            request(Task::Live);
        } catch (const std::exception& e) { warning=e.what(); }
    }
    void stopLens(bool activate=true) {
        if (!lens.active()) return;
        mode=lens.full() ? ViewMode::Monitor : lens.following() ? ViewMode::Track : ViewMode::Free;
        // Notify the worker before hide() removes display affinity.
        request(Task::CloseLive);
        listeningUntil=0;
        badge.hide();
        lens.hide();
        syncAppProfile();
        finishing = true;
        waiting=false;
        if (activate) {
            ShowWindow(window,SW_RESTORE);
            SetForegroundWindow(window);
        } else if (IsIconic(window)) ShowWindow(window,SW_SHOWNOACTIVATE);
    }
    void chooseShortcut(Shortcut choice) {
        listeningUntil=0;
        if (!choice.valid()) { keyProblem=KeyProblem::Invalid; return; }
        if (!lens.bindEffect(choice)) { keyProblem=KeyProblem::Taken; return; }
        keyProblem=KeyProblem::None;
        appProfiles.chooseKey(prefs,choice);
        savePreferences();
    }
    bool captureKey(UINT message,WPARAM key,LPARAM flags) {
        if (!listeningUntil) return false;
        if (message==WM_KILLFOCUS || GetTickCount64()>=listeningUntil) {
            listeningUntil=0;
            return false;
        }
        if (message==WM_HOTKEY) {
            const auto action=lens.action(key);
            if (action==0) return false; // Never swallow the emergency stop.
            if (action<0) return false;
            listeningUntil=0;
            keyProblem=action==6 ? KeyProblem::None : KeyProblem::Invalid;
            return true;
        }
        if (message!=WM_KEYDOWN && message!=WM_SYSKEYDOWN) return false;
        if (flags&(LPARAM(1)<<30)) return true;
        if (key==VK_ESCAPE) { listeningUntil=0; return true; }
        if (key==VK_CONTROL || key==VK_SHIFT || key==VK_MENU) return true;
        const auto held=[](int vk) { return GetKeyState(vk)<0; };
        const unsigned mods=(held(VK_CONTROL) ? MOD_CONTROL : 0) | (held(VK_MENU) ? MOD_ALT : 0)
            | (held(VK_SHIFT) ? MOD_SHIFT : 0) | (held(VK_LWIN) || held(VK_RWIN) ? MOD_WIN : 0);
        chooseShortcut({UINT(key),mods});
        return true;
    }
    void shortcut(WPARAM key) {
        if (!lens.active()) return;
        switch (lens.action(key)) {
        case 0: stopLens(); break;
        case 1: lens.lock(!lens.locked() && !IsIconic(window)); break;
        case 2:
            if (lens.fromWindow() && !selectedWindow.exists()) {
                stopLens();
                mode=ViewMode::Track;
                warning="Fenêtre fermée. Suivi arrêté. Choisir une nouvelle source.";
                break;
            }
            lens.fullscreen();
            if (lens.following()) follow();
            mode=lens.full() ? ViewMode::Monitor : lens.following() ? ViewMode::Track : ViewMode::Free;
            updateWorker();
            break;
        case 3: if (lens.current(state)) request(Task::Freeze); break;
        case 4:
        case 5:
            if (settings.effect && lens.passKeys()) {
                const int delta = lens.action(key)==4 ? 1 : -1;
                settings.livePasses=std::clamp(settings.livePasses+delta,1,maxLivePasses);
                updateWorker();
            }
            break;
        case 6:
            if (lens.effectKey()) {
                settings.effect=!settings.effect;
                updateWorker();
            }
            break;
        }
    }
    void tick() {
        if (listeningUntil && (modelPage || GetTickCount64()>=listeningUntil)) listeningUntil=0;
        if (resizeUi && !IsIconic(window)) {
            resizeUi=false;
            const auto nextScale=panelScale(window);
            if (nextScale!=scale) {
                scale=nextScale;
                ImGui_ImplDX11_InvalidateDeviceObjects();
                ui::GetIO().Fonts->Clear();
                theme();
                if (!ImGui_ImplDX11_CreateDeviceObjects())
                    throw std::runtime_error("Impossible de redimensionner les polices.");
            }
        }
        state = studio.state();
        if (finishing && !state.live) finishing = false;
        if (lens.active()) {
            if (lens.locked() && !IsIconic(window)) lens.lock(false);
            mode=lens.full() ? ViewMode::Monitor : lens.following() ? ViewMode::Track : ViewMode::Free;
            lens.setOpacity(mode==ViewMode::Free ? (settings.effect ? opacity : 0) : 100);
            if (GetTickCount64()>=nextAffinityCheck) {
                if (!lens.captureSafe()) {
                    stopLens();
                    warning="Le mode de capture a changé. Capture arrêtée.";
                    return;
                }
                nextAffinityCheck=GetTickCount64()+1000;
            }
            if (state.live && !state.firstFrame && IsWindowVisible(lens.handle()))
                ShowWindow(lens.handle(),SW_HIDE);
            if (lens.following()) {
                follow();
                if (location==WindowState::Closed) {
                    stopLens(false);
                    warning="Fenêtre fermée. Suivi arrêté. Choisir une nouvelle source.";
                    return;
                }
            } else lens.syncUnderlay();
            if (state.live) waiting=false;
            if (lens.suspended() || state.passesDone || lens.current(state)) launched=GetTickCount64();
            if (lens.current(state) && !IsWindowVisible(lens.handle())) {
                lens.show();
                request(Task::Refresh);
            }
            const bool timeout=!lens.suspended() && !lens.current(state) && GetTickCount64()-launched>20000;
            if (timeout && state.live && streaming && mode==ViewMode::Free) {
                lens.pauseCrop();
            } else if ((!state.live && (!waiting || !state.error.empty())) || timeout) {
                const auto msg = state.error;
                stopLens();
                warning = msg.empty() ? "Aucune image reçue. Vérifier la source et relancer." : msg;
            }
        }
        syncAppProfile();
        const bool on=prefs.showEffect && effectIndicator(mode,settings,state);
        if ((on || prefs.metrics) && lens.active() && showIndicators(state,lens.current(state),
            IsWindowVisible(lens.handle())!=FALSE,lens.view().dragging)) {
            badge.sync(lens.handle(),prefs.indicator,streaming,on,prefs.metrics,
                       state.frozen || state.loopPaused ? 0. : state.fps,state.gpuMs);
        } else badge.hide();
        updateWorker();
    }

    void saveFrame() {
        wchar_t path[32768]{};
        swprintf_s(path,L"DLSS5IT-%ls-%03d-%llu.png",prefs.english ? L"pass" : L"passe",
                   state.livePasses,GetTickCount64());
        const auto folder=root/"runs";
        OPENFILENAMEW dialog{};
        dialog.lStructSize=sizeof(dialog);
        dialog.hwndOwner=window;
        dialog.lpstrInitialDir=folder.c_str();
        dialog.lpstrFilter=L"PNG\0*.png\0\0";
        dialog.lpstrTitle=prefs.english ? L"Save PNG" : L"Enregistrer PNG";
        dialog.lpstrDefExt=L"png";
        dialog.lpstrFile=path;
        dialog.nMaxFile=DWORD(std::size(path));
        dialog.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST;
        if (!GetSaveFileNameW(&dialog)) return;
        if (GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES) {
            warning="Le fichier existe déjà. Choisir un autre nom.";
            return;
        }
        request({Task::SaveLive,0,path});
    }

    // Native ImGui controls retain keyboard focus and keyboard operation.
    // Custom drawing keeps the track, handle and numerical field separate.
    void heading(const char* label) {
        ui::PushFont(bold);
        ui::TextColored(ink,"%s",label);
        ui::PopFont();
    }

    bool toggle(const char* label,bool& on,const char* help=nullptr,float width=0) {
        ui::PushID(label);
        const float span=width>0 ? u(width) : ui::GetContentRegionAvail().x;
        const auto p=ui::GetCursorScreenPos();
        auto* d=ui::GetWindowDrawList();
        ui::PushStyleVar(ImGuiStyleVar_FramePadding,{0,0});
        const bool pressed=ui::InvisibleButton("##switch",{span,u(27)},ImGuiButtonFlags_EnableNav);
#ifdef LENS_UI_TEST
        const ImVec2 center{p.x+span*.5f,p.y+u(13.5f)};
        if (&on==&settings.optical) featureToggles[0]=center;
        if (&on==&settings.stabilize) featureToggles[1]=center;
        if (&on==&settings.protectHud) featureToggles[2]=center;
        if (&on==&settings.autoScale) rateToggles[0]=center;
        if (&on==&settings.halfRate) rateToggles[1]=center;
#endif
        if (pressed) on=!on;
        const bool hover=ui::IsItemHovered();
        if (hover) ui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float x=p.x+span-u(34),y=p.y+u(5);
        d->AddText({p.x,p.y+(u(27)-ui::GetFontSize())*.5f},ui::GetColorU32(hover ? accent : ink),label);
        d->AddRectFilled({x,y},{x+u(34),y+u(17)},ui::GetColorU32(on ? hover ? accent : violet : hover ? hot : rail));
        const float knob=x+u(on ? 20.f : 3.f);
        d->AddRectFilled({knob,y+u(3)},{knob+u(11),y+u(14)},ui::GetColorU32(on ? dark : ink));
        if (help && ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ui::SetTooltip("%s",help);
        ui::PopStyleVar();
        ui::PopID();
        return pressed;
    }

    template<typename T>
    void level(const char* label,T& val,T lo,T hi,const char* format,float indent=95.f,float speed=.005f) {
        const auto start=ui::GetCursorScreenPos();
        const auto span=ui::GetContentRegionAvail().x;
        const float numeric=u(76);
        indent=std::max(indent,ui::CalcTextSize(label).x/scale+7);
        const auto width=span-u(indent+10)-numeric;
        const auto h=ui::GetFrameHeight();
        const bool integral=std::is_integral_v<T>;
        const auto type=integral ? ImGuiDataType_S32 : ImGuiDataType_Float;
        ui::PushID(label);
        auto* d=ui::GetWindowDrawList();
        d->AddText({start.x,start.y+(h-ui::GetFontSize())*.5f},ui::GetColorU32(ink),label);
        ui::SetCursorScreenPos({start.x+u(indent),start.y});
        ui::SetNextItemWidth(width);
        for (auto col : {ImGuiCol_FrameBg,ImGuiCol_FrameBgHovered,ImGuiCol_FrameBgActive,
                         ImGuiCol_SliderGrab,ImGuiCol_SliderGrabActive,ImGuiCol_Text})
            ui::PushStyleColor(col,IM_COL32(0,0,0,0));
        ui::SliderScalar("##track",type,&val,&lo,&hi,format,ImGuiSliderFlags_NoInput|ImGuiSliderFlags_NoRoundToFormat);
        ui::PopStyleColor(6);
        const bool focus=ui::IsItemActive() || ui::IsItemHovered();
        const float y=start.y+h*.5f, x=start.x+u(indent+6), end=start.x+u(indent)+width-u(6);
        const float pos=x+(end-x)*std::clamp(float(val-lo)/float(hi-lo),0.f,1.f);
        d->AddRectFilled({x,y-u(1)},{end,y+u(1)},ui::GetColorU32(rail));
        if (pos>x) d->AddRectFilled({x,y-u(1)},{pos,y+u(1)},ui::GetColorU32(violet));
        d->AddRectFilled({pos-u(4),y-u(8)},{pos+u(4),y+u(8)},ui::GetColorU32(focus ? accent : violet));
        ui::SameLine(0,u(10));
        ui::SetNextItemWidth(-1);
        ui::DragScalar("##entry",type,&val,integral ? .3f : speed,&lo,&hi,format,ImGuiSliderFlags_AlwaysClamp);
        if (ui::IsItemHovered()) ui::SetTooltip("%s",tr("Drag or double-click to enter a value.",
                                                        "Glisser ou double-cliquer pour saisir la valeur."));
        ui::PopID();
    }
    void slider(const char* label,float& v,float min,float max, const char* fmt="%.2f") {
        level(label,v,min,max,fmt);
    }

    void glyph(ImVec2 c,int id,ImU32 color,float r=9) {
        auto* d=ui::GetWindowDrawList();
        auto point=[&](float x,float y){return ImVec2{c.x+u(r*x),c.y+u(r*y)};};
        auto line=[&](float x,float y,float a,float b){d->AddLine(point(x,y),point(a,b),color,u(1.6f));};
        if (id==1) {
            d->AddRect(point(-1,-.8f),point(1,.8f),color,0,0,u(1.5f));
            line(-1,-.25f,1,-.25f);
            d->AddCircleFilled(point(-.62f,-.5f),u(1),color);
        } else {
            for (float i : {-1.f,1.f}) for (float j : {-1.f,1.f}) {
                line(i,j*.84f,.47f*i,j*.84f);
                line(i,j*.84f,i,.33f*j);
            }
            if (id==0) d->AddRect(point(-.54f,-.39f),point(.54f,.39f),color,0,0,u(1.3f));
        }
    }

    bool tab(const char* label,int id,bool active,float width,float height=39) {
        const auto s=ui::GetCursorScreenPos();
        ImVec2 size{width<0 ? ui::GetContentRegionAvail().x : u(width),u(height)};
        const bool pressed=ui::InvisibleButton(label,size,ImGuiButtonFlags_EnableNav);
        const bool hover=ui::IsItemHovered();
        if (hover) ui::SetMouseCursor(ImGuiMouseCursor_Hand);
        auto* d=ui::GetWindowDrawList();
        const ImVec2 end{s.x+size.x,s.y+size.y};
        const auto col=ui::GetColorU32(active ? dark : hover ? accent : ink);
        if (active || hover) d->AddRectFilled(s,end,ui::GetColorU32(active ? violet : grey));
        const float text=ui::CalcTextSize(label).x;
        const bool compact=size.x<u(191);
        const float icon=u(compact ? 21.f : 28.f);
        const float left=s.x+(size.x-text-icon)*.5f;
        const float y=s.y+(size.y-ui::GetFontSize())*.5f;
        const float radius=compact ? 7.f : 9.f;
        glyph({left+u(radius),s.y+size.y*.5f},id,col,radius);
        d->AddText({left+icon,y},col,label);
        if (!active) dashes(d,left+icon,left+icon+text,y+ui::GetFontSize()+u(2),hover ? accent : muted);
        return pressed;
    }

    void languageSwitch() {
        ui::PushFont(bold);
        auto* draw=ui::GetWindowDrawList();
        const auto start=ui::GetCursorScreenPos();
        const float width=u(42),height=u(30);
        draw->AddRectFilled(start,{start.x+2*width,start.y+height},ui::GetColorU32(grey));
        for (int i=0;i<2;++i) {
            if (i) ui::SetCursorScreenPos({start.x+width,start.y});
            const char* label=i ? "FR" : "EN";
            const auto pos=ui::GetCursorScreenPos();
            if (ui::InvisibleButton(label,{width,height},ImGuiButtonFlags_EnableNav) && prefs.english!=(i==0)) {
                prefs.english=(i==0);
                savePreferences();
            }
            const bool active=prefs.english==(i==0);
            const bool hover=ui::IsItemHovered();
            if (hover) {
                ui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ui::SetTooltip("%s",i ? "Français" : "English");
            }
            if (active || hover)
                draw->AddRectFilled(pos,{pos.x+width,pos.y+height},ui::GetColorU32(active ? cyan : hot));
            const auto size=ui::CalcTextSize(label);
            draw->AddText({pos.x+(width-size.x)*.5f,pos.y+(height-size.y)*.5f},
                          ui::GetColorU32(active ? dark : hover ? ink : muted),label);
#ifdef LENS_UI_TEST
            languagePoints[i]={pos.x+width*.5f,pos.y+height*.5f};
#endif
        }
        ui::PopFont();
    }

    void header() {
        ui::PushFont(title);
        ui::AlignTextToFramePadding();
        ui::TextColored(accent,"%s",tr("Live","Direct"));
        ui::PopFont();
        ui::SameLine(0,u(12));
        if (settings.effect && !state.sizeBlocked)
            ui::TextColored(muted,"{%d %s}",settings.livePasses,
                            settings.livePasses==1 ? tr("pass","passe") : "passes");
        else ui::TextColored(muted,"{original}");
        if (lens.current(state)) {
            ui::SameLine(0,u(14));
            ui::BeginDisabled(state.presentRejected);
            if (button(tr("Save PNG","Enregistrer PNG"),prefs.english ? 104.f : 154.f,0,30)) saveFrame();
            ui::EndDisabled();
            if (ui::IsItemHovered() && !state.exportError.empty())
                ui::SetTooltip("%s",uiMessage(state.exportError,prefs.english).c_str());
            else if (ui::IsItemHovered())
                ui::SetTooltip("%s",tr("Save the displayed view. Freeze first for a specific frame.",
                                       "Enregistrer la vue affichée. Figer pour choisir une image précise."));
        }
        const float right=ui::GetWindowWidth()-u(124);
        const bool compact=ui::GetWindowWidth()<u(1080);
        const auto& m=settings.model;
        if (std::max({m.intensity,m.tone,m.structure})>1 && (!lens.current(state) || ui::GetWindowWidth()>=u(1010))) {
            ui::SameLine(0,u(14));
            ui::AlignTextToFramePadding();
            ui::TextColored(warn,"%s",compact ? "> 1" : tr("Strength > 1","Forces > 1"));
            if (ui::IsItemHovered())
                ui::SetTooltip(tr("Intensity %.2f   ·   Tone %.2f   ·   Structure %.2f\nColors may clip.",
                                  "Intensité %.2f   ·   Tonalité %.2f   ·   Structure %.2f\nRisque de saturation."),
                    m.intensity,m.tone,m.structure);
        }
        ui::SameLine(right-u(459));
        toggle(tr("Statistics","Statistiques"),showStats,nullptr,152);
        ui::SameLine(right-u(282));
        ui::AlignTextToFramePadding();
        ui::TextColored(muted,"%s",tr("Emergency stop","Arrêt d’urgence")); ui::SameLine(0,u(14));
        ui::TextColored(warn,"Ctrl + Alt + X");
        ui::SameLine(ui::GetWindowWidth()-u(106));
        languageSwitch();
        space(3);
        ui::Separator();
        space(2);
    }

    void hudEditor(ImDrawList* d,ImVec2 a,ImVec2 b) {
#ifdef LENS_UI_TEST
        editorTop=a;
        editorBottom=b;
#endif
        const auto mouse=ui::GetIO().MousePos;
        hudIndex=std::min(hudIndex,settings.hudCount-1);
        auto position=[&](float x,float y){return ImVec2{a.x+x*(b.x-a.x),a.y+y*(b.y-a.y)};};
        const auto cursor=ImVec2{std::clamp((mouse.x-a.x)/(b.x-a.x),0.f,1.f),
                                 std::clamp((mouse.y-a.y)/(b.y-a.y),0.f,1.f)};
        const bool inside=mouse.x>=a.x && mouse.y>=a.y && mouse.x<b.x && mouse.y<b.y;
        if (inside && ui::IsItemActivated()) {
            dragOrigin=cursor;
            drawing=true;
        }
        if (drawing) {
            if (ui::IsMouseDragging(ImGuiMouseButton_Left,2.f) && ui::IsItemActive()) {
                const HudRegion box{std::min(dragOrigin.x,cursor.x),std::min(dragOrigin.y,cursor.y),
                                    std::max(dragOrigin.x,cursor.x),std::max(dragOrigin.y,cursor.y)};
                if (box.valid()) settings.hud[hudIndex]=box;
            }
            if (!ui::IsMouseDown(ImGuiMouseButton_Left) || !ui::IsItemActive()) drawing=false;
        }
        for (unsigned i=0;i<settings.hudCount;++i) {
            const auto& box=settings.hud[i];
            const auto from=position(box.x0,box.y0), to=position(box.x1,box.y1);
            const auto color=i==hudIndex ? accent : ink;
            d->AddRectFilled(from,to,ui::GetColorU32(ImVec4(color.x,color.y,color.z,.11f)));
            d->AddRect(from,to,ui::GetColorU32(color),0,0,u(i==hudIndex?2.f:1.f));
            const auto text=std::to_string(i+1);
            const float dx=std::clamp(from.x+u(4),a.x,std::max(a.x,b.x-u(21)));
            const float dy=std::clamp(from.y+u(4),a.y,std::max(a.y,b.y-u(21)));
            d->AddRectFilled({dx,dy},{dx+u(19),dy+u(19)},ui::GetColorU32(color));
            d->AddText({dx+u(5),dy+u(1)},ui::GetColorU32(dark),text.c_str());
        }
    }

    void hudControls() {
        toggle(tr("Auto HUD protection","Protection auto du HUD"),settings.autoHud,
            tr("Experimental. Keep fixed HUD details sharp over moving backgrounds.\n"
               "Works with or without manual regions.",
               "Expérimental. Préserver les détails fixes du HUD sur un fond en mouvement.\n"
               "Fonctionne avec ou sans zones manuelles."));
#ifdef LENS_UI_TEST
        autoHudPoint=itemCenter();
        if (reveal==Reveal::Hud) ui::SetScrollHereY(.5f);
#endif
        if (toggle(tr("Manual HUD regions","Zones HUD manuelles"),settings.protectHud,
            tr("Keep the original pixels in selected areas.\nThe top strip is protected by default.",
               "Restituer les pixels de la source dans les zones choisies.\nPar défaut, le bandeau supérieur est protégé.")))
            editHud=settings.protectHud;
        if (!settings.protectHud) { editHud=drawing=false; return; }
        if (!editHud && button(std::format("{}  ·  {}",tr("Edit regions","Modifier les zones"),
                                           settings.hudCount).c_str(),-1,0,30))
            editHud=true;
    }

    void hudRegionControls() {
        hudIndex=std::min(hudIndex,settings.hudCount-1);
        ui::PushID("hud");
        for (unsigned i=0;i<settings.hudCount;++i) {
            if (i) ui::SameLine();
            if (button(std::to_string(i+1).c_str(),33,hudIndex==i?2:0,29)) hudIndex=i;
        }
        ui::SameLine();
        ui::BeginDisabled(settings.hudCount>=maxHudRegions);
        if (button("+",33,0,29)) {
            hudIndex=settings.hudCount++;
            const float y=.15f+.18f*hudIndex;
            settings.hud[hudIndex]={.1f,y,.45f,y+.13f};
        }
        ui::EndDisabled();
        ui::SameLine();
        ui::BeginDisabled(settings.hudCount<=1);
        if (button(tr("Remove","Retirer"),97,0,29)) {
            for (unsigned i=hudIndex+1;i<settings.hudCount;++i) settings.hud[i-1]=settings.hud[i];
            settings.hud[--settings.hudCount]={};
            hudIndex=std::min(hudIndex,settings.hudCount-1);
        }
        ui::EndDisabled();
        ui::SameLine();
        if (button(tr("Done editing","Terminer le tracé"),-1,2,29)) editHud=drawing=false;
        auto& box=settings.hud[hudIndex];
        const float width=(avail()-24)/4;
        if (button(tr("Top","Haut"),width,0,27)) box={0,0,1,.12f};
        ui::SameLine();
        if (button(tr("Bottom","Bas"),width,0,27)) box={0,.83f,1,1};
        ui::SameLine();
        if (button(tr("Left","Gauche"),width,0,27)) box={0,0,.2f,1};
        ui::SameLine();
        if (button(tr("Right","Droite"),-1,0,27)) box={.8f,0,1,1};
        ui::PopID();
    }

    void chooseSource() {
        ui::AlignTextToFramePadding();
        ui::TextUnformatted("Source");
        ui::SameLine(u(75));
        ui::SetNextItemWidth(-1);
        ui::BeginDisabled(lens.active() || finishing);
        const char* label=selectedWindow.exists() ? selectedWindow.label.c_str() :
                                                  tr("Choose a window…","Choisir une fenêtre…");
        if (ui::BeginCombo("##source",label,ImGuiComboFlags_HeightLarge)) {
            if (ui::IsWindowAppearing()) choices=WindowSource::list();
            if (button(tr("Refresh list","Actualiser la liste"),-1,0,29)) choices=WindowSource::list();
            ui::Separator();
            if (choices.empty()) caption(tr("No windows available","Aucune fenêtre disponible"));
            for (const auto& choice : choices) {
                ui::PushID(choice.handle);
                const bool current=choice.handle==selectedWindow.handle;
                const auto entry=IsIconic(choice.handle) ?
                    tr("Minimized   ·   ","Réduite   ·   ")+choice.label : choice.label;
                if (ui::Selectable(entry.c_str(),current)) {
                    if (choice.exists()) selectWindow(choice.handle);
                    else warning="La fenêtre a été fermée. Rouvrir la liste des sources.";
                }
                if (ui::IsItemHovered())
                    ui::SetTooltip("%s\nPID %lu",choice.label.c_str(),choice.process);
                if (current) ui::SetItemDefaultFocus();
                ui::PopID();
            }
            ui::EndCombo();
        }
        ui::EndDisabled();
        if (ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ui::SetTooltip("%s",lens.active() ?
                tr("Stop capture to switch sources.","Arrêter la lentille pour changer de source.") :
                tr("The list refreshes each time you open it.","La liste s’actualise à chaque ouverture."));
    }

    const char* followStatus() const {
        switch (location) {
        case WindowState::Minimized:
            return tr("Window minimized. Restore the game to resume.","Fenêtre réduite. Restaurer le jeu pour reprendre.");
        case WindowState::Hidden:
            return tr("Window hidden. Tracking paused.","Fenêtre masquée. Suivi en pause.");
        case WindowState::TooSmall:
            return tr("Enlarge the window to resume.","Agrandir la fenêtre pour reprendre.");
        case WindowState::Background:
            return tr("Tracking paused. Return to the game to resume.","Suivi en pause. Revenir au jeu pour reprendre.");
        case WindowState::Closed:
            return tr("Window closed. Choose a new source.","Fenêtre fermée. Choisir une nouvelle source.");
        default: return tr("Matching the window size…","Ajustement à la fenêtre…");
        }
    }

    void displayModes() {
        const float third=(avail()-16)/3;
        // Keep all three mode icons even in the smallest French layout.
        // Measure the longest label so that the Consolas fallback also fits.
        const auto* floating=tr("Floating window","Fenêtre flottante");
        const bool narrow=ui::CalcTextSize(floating).x+u(37)>u(third);
        if (narrow) ui::PushFont(captionFont);
        ui::BeginDisabled(lens.active() || finishing);
        ui::PushID("view-modes");
        auto choose=[&](ViewMode value,const char* label) {
            if (value!=ViewMode::Free) ui::SameLine();
            if (tab(label,int(value),mode==value,value==ViewMode::Monitor ? -1.f : third,43)
                && mode!=value) {
                selectWindow(nullptr);
                mode=value;
            }
            if (ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && lens.active() && mode!=value)
                ui::SetTooltip(tr("Stop capture to switch modes.","Arrêter la capture pour choisir un autre mode."));
        };
        choose(ViewMode::Free,floating);
        choose(ViewMode::Track,tr("Track window","Fenêtre suivie"));
        choose(ViewMode::Monitor,tr("Full screen","Plein écran"));
        ui::PopID();
        ui::EndDisabled();
        if (narrow) ui::PopFont();
        if (mode==ViewMode::Track) chooseSource();
        else {
            auto r=lens.manualRect();
            const bool monitor=mode==ViewMode::Monitor;
            MONITORINFO info{};
            info.cbSize=sizeof(info);
            if (monitor && GetMonitorInfoW(MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST),&info)) r=info.rcMonitor;
            ui::AlignTextToFramePadding();
            const bool compact=avail()<660;
            ui::TextColored(muted,"%s  ·  %ld × %ld px",
                            monitor ? tr("Screen","Écran") : compact ? tr("Size","Taille") : tr("Window size","Dimensions"),
                            r.right-r.left,r.bottom-r.top);
            if (!monitor) {
                ui::SameLine(ui::GetWindowWidth()-u(compact ? 254.f : 300.f));
                level(tr("Opacity","Opacité"),opacity,0,100,tr("%d%%","%d %%"),75);
                if (ui::IsItemHovered())
                    ui::SetTooltip(tr("0%% shows the desktop. 100%% shows the processed image.",
                                      "0 %% laisse voir le bureau. 100 %% affiche tout le traitement."));
            }
        }
    }


    void statistics() {
        ui::PushFont(captionFont);
        const bool compact=avail()<600;
        if (state.frozen)
            ui::Text(tr("Frozen input  ·  GPU %.2f ms  ·  p95 %.2f ms",
                        "Source figée  ·  GPU %.2f ms  ·  p95 %.2f ms"),state.gpuMs,state.p95);
        else if (compact)
            ui::Text(tr("%.1f fps · GPU %.1f ms · p95 %.1f ms · After capture %.1f ms",
                        "%.1f i/s · GPU %.1f ms · p95 %.1f ms · Après capture %.1f ms"),
                     state.fps,state.gpuMs,state.p95,state.postAcquireMs);
        else ui::Text(tr("%.1f fps  ·  GPU %.2f ms  ·  p95 %.2f ms  ·  After capture %.2f ms",
                    "%.1f i/s  ·  GPU %.2f ms  ·  p95 %.2f ms  ·  Après capture %.2f ms"),
                 state.fps,state.gpuMs,state.p95,state.postAcquireMs);
        if (!state.frozen && ui::IsItemHovered())
            ui::SetTooltip(tr("Time from frame acquisition to the presentation call.\n"
                              "Excludes source, compositor and display latency. Frame age %+.1f ms.",
                              "Après capture : de l’acquisition à l’appel de présentation.\n"
                              "Hors délai de la source, du compositeur et de l’écran. Âge de l’image %+.1f ms."),state.age);
#ifdef LENS_DLSSG
        const bool nvidia=settings.nativeMultiplier>1;
#else
        constexpr bool nvidia=false;
#endif
        const bool rates=settings.effect && !state.sizeBlocked && !state.frozen && !settings.liveLoop &&
                         (!settings.compareLive || editingHud()) &&
                         (state.decoupled || settings.halfRate || selectedGenerator(settings,state.fsrAvailable)!=FrameGenerator::Off);
        if (rates) {
            if (state.decoupled || nvidia) {
                ui::TextColored(cyan,tr("Neural %.1f/s · Sent %.1f/s","Modèle %.1f/s · Envoi %.1f/s"),
                                state.neuralFps,state.presentedFps);
            } else if (compact)
                ui::TextColored(cyan,tr("Neural %.1f/s · Sent %.1f/s · %llu generated",
                                        "Modèle %.1f/s · Envoi %.1f/s · %llu générées"),
                                state.neuralFps,state.presentedFps,state.generated);
            else
                ui::TextColored(cyan,tr("Neural %.1f/s  ·  Sent %.1f/s  ·  %llu generated  ·  %llu dropped",
                                        "Modèle %.1f/s  ·  Envoi %.1f/s  ·  %llu générées  ·  %llu écartées"),
                                state.neuralFps,state.presentedFps,state.generated,state.dropped);
#ifdef LENS_DLSSG
            if (nvidia && ui::IsItemHovered())
                ui::SetTooltip(tr("DXGI accepted %llu submissions for %llu DLSS-G inputs. Your display may show fewer.",
                                  "DXGI a accepté %llu envois pour %llu entrées DLSS-G. L’écran peut en afficher moins."),
                               state.nativePresented,state.nativeFrames);
            else
#endif
            if (ui::IsItemHovered())
                ui::SetTooltip(tr("FPS counts distinct source images. Neural counts images processed by the model.\n"
                                  "Sent includes generated frames submitted to DXGI. Your screen may display fewer.\n"
                                  "%llu generated · %llu cancelled before submission\n"
                                  "%llu sources · %llu dropped · %llu model calls · %u MiB VRAM · %u MiB RAM",
                                  "Les i/s comptent les sources distinctes. Modèle compte les images traitées par le réseau.\n"
                                  "Les envois à DXGI incluent les images générées. L’écran peut en afficher moins.\n"
                                  "%llu générées · %llu annulées avant envoi\n"
                                  "%llu sources · %llu écartées · %llu appels du modèle · %u Mio VRAM · %u Mio RAM"),
                               state.generated,state.cancelledGenerated,state.distinct,state.dropped,
                               state.inferences,state.vram,state.ram);
            if (state.decoupled) {
                ui::SameLine();
                if (state.corrected)
                    ui::TextColored(cyan,tr("· Correction age %.1f ms","· Âge correction %.1f ms"),
                                    state.correctionAgeMs);
                else ui::TextColored(warn,"%s",tr("· Raw source","· Source brute"));
                if (ui::IsItemHovered())
                    ui::SetTooltip("%s",tr("Age of the neural correction applied to the latest source.\n"
                                          "The raw source is shown until a usable correction is ready.",
                                          "Âge de la correction neuronale appliquée à la dernière source.\n"
                                          "La source brute reste visible en attendant une correction utilisable."));
            }
        } else {
            ui::TextColored(muted,tr("%llu unique  ·  %llu dropped  ·  %u MiB VRAM  ·  %u MiB RAM",
                                     "%llu distinctes  ·  %llu écartées  ·  %u Mio VRAM  ·  %u Mio RAM"),
                            state.distinct,state.dropped,state.vram,state.ram);
        }
        if (!rates && ui::IsItemHovered())
            ui::SetTooltip(tr("%llu frames presented   ·   %llu iterations   ·   %llu scene cuts\n"
                              "%s %.2f ms   ·   Stabilization %.2f ms   ·   Frame %.2f ms\n"
                              "Dropped frames are discarded when reading the capture queue.",
                              "%llu présentations   ·   %llu itérations   ·   %llu coupes\n"
                              "%s %.2f ms   ·   Stabilisation %.2f ms   ·   Image %.2f ms\n"
                              "Images écartées à la lecture de la capture."),
                           state.frames,state.iterations,state.cuts,
                           state.optical ? tr("Optical Flow (total)","Optical Flow (durée totale)") :
                                           tr("Motion","Mouvement"),
                           state.motionMs,state.stabilityMs,state.frameMs);
        ui::PopFont();
    }

    void shortcuts() {
        const bool compact=avail()<640;
        const char* prefix=compact ? "Ctrl+Alt+" : "Ctrl + Alt + ";
        const char* pages=compact ? "Pg↑/Pg↓" : "Pg↑ / Pg↓";
        const float half=ui::GetWindowWidth()*.5f;
        auto key=[&](const char* chord,const char* action,bool available=true,bool custom=false) {
            const float x=ui::GetCursorPosX();
            const float width=ui::CalcTextSize(prefix).x+ui::CalcTextSize(x>half-1 ? pages : "L").x;
            const auto label=available ? action : tr("Unavailable","Indisponible");
            auto text=std::string(custom ? "" : prefix)+chord;
            if (custom && (compact || ui::CalcTextSize(text.c_str()).x>width)) std::erase(text,' ');
            ui::TextColored(available ? ink : warn,"%s",text.c_str());
            ui::SameLine(x+std::max(width,ui::CalcTextSize(text.c_str()).x)+u(12));
            if (ui::CalcTextSize(label).x<=ui::GetContentRegionAvail().x) ui::TextColored(muted,"%s",label);
            else ui::TextColored(warn,"!");
        };
        const bool tracking=mode==ViewMode::Track;
        key("L",tracking || mode==ViewMode::Monitor ? tr("Panel","Panneau") : tr("Lock","Verrouiller"));
        ui::SameLine(half);
        key(pages,"Passes",!lens.active() || lens.passKeys());
        key("C",state.frozen ? tr("Resume","Reprendre") : tr("Freeze","Figer"));
        ui::SameLine(half);
        key(prefs.shortcut.label(prefs.english).c_str(),tr("Effect","Effet"),!lens.active() || lens.effectKey(),true);
        key("F",lens.full() ? tr("Back","Retour") : tr("Full screen","Plein écran"));
        ui::SameLine(half);
        key("X",tr("Stop","Arrêter"));
    }

    void live() {
        displayModes();
        space(1);
        const bool active=lens.active(), ready=lens.current(state);
        const bool tracking=mode==ViewMode::Track, full=mode==ViewMode::Monitor;
        const bool stats=ready && showStats;
        ui::BeginDisabled(finishing);
        if (!active) {
            ui::BeginDisabled(tracking && !selectedWindow.exists());
            if (button(tracking ? tr("Start tracking →","Suivre la fenêtre →") :
                       full ? tr("Go full screen →","Activer le plein écran →") :
                       tr("Open window →","Ouvrir la fenêtre →"),-1,1,42)) {
                startLens();
                // A second click must not land on Lock or Full screen when
                // the row of buttons replaces the Open button.
                actionsAfter=GetTickCount64()+GetDoubleClickTime();
            }
#ifdef LENS_UI_TEST
            const auto corner=ui::GetItemRectMin(),extent=ui::GetItemRectSize();
            openPoint={corner.x+.15f*extent.x,corner.y+.5f*extent.y};
#endif
            ui::EndDisabled();
        } else {
            const float size=(avail()-24)/4;
            const LiveControls controls(mode,ready);
            ui::BeginDisabled(GetTickCount64()<actionsAfter);
            ui::BeginDisabled(!controls.lockOrHide);
            if (button(tracking || full ? tr("Hide panel","Masquer") :
                       tr("Lock","Verrouiller"),size,1,39)) lens.lock(true);
            ui::EndDisabled();
            ui::SameLine();
            ui::BeginDisabled(!controls.switchFullscreen);
            if (button(full ? tr("Back","Retour") : tr("Full screen","Plein écran"),size,0,39)) shortcut(712);
            ui::EndDisabled();
            ui::SameLine();
            ui::BeginDisabled(!controls.freeze);
            if (button(state.frozen ? tr("Resume","Reprendre") : tr("Freeze frame","Figer l’image"),size,0,39))
                request(Task::Freeze);
#ifdef LENS_UI_TEST
            const auto corner=ui::GetItemRectMin(),extent=ui::GetItemRectSize();
            freezePoint={corner.x+.5f*extent.x,corner.y+.5f*extent.y};
#endif
            ui::EndDisabled();
            ui::SameLine();
            if (button(tr("Stop","Arrêter"),-1,0,39)) stopLens();
            ui::EndDisabled();
        }
        ui::EndDisabled();
        const float freeHeight=ui::GetContentRegionAvail().y;
        const bool roomy=freeHeight>=u(stats ? 505.f : 452.f);
        if (active && !ready) {
            ui::PushFont(captionFont);
            if (streaming && !tracking && lens.suspended()) {
                const auto hint=full
                    ? tr("Show a game, photo or video on this display, or choose Back.",
                         "Afficher un jeu, une photo ou une vidéo sur cet écran, ou choisir Retour.")
                    : tr("Place the transparent window over a game, photo or video to start.",
                         "Placer la fenêtre transparente sur un jeu, une photo ou une vidéo pour démarrer.");
                ui::TextWrapped("%s",hint);
            } else ui::TextWrapped("%s",tracking ? followStatus() : uiMessage(state.message,prefs.english).c_str());
            ui::PopFont();
        } else if (roomy && !active && !editingHud() && !finishing) {
            ui::PushFont(captionFont);
            ui::PushStyleColor(ImGuiCol_Text,muted);
            ui::TextWrapped("%s",full ?
                tr("Settings stay open. Press Ctrl + Alt + L to hide or show the panel.",
                   "Le panneau reste ouvert. Ctrl + Alt + L permet de le masquer ou de le rappeler.") : tracking ?
                tr("The output follows the selected window and pauses when it moves to the background.",
                   "La sortie suit la fenêtre sélectionnée et se met en pause si elle passe au second plan.") :
                tr("Move the window over a game, photo or video. Drag its edges to resize it.",
                   "Déplacer la fenêtre sur un jeu, une photo ou une vidéo. Tirer sur les bords pour la redimensionner."));
            ui::PopStyleColor();
            ui::PopFont();
        }
        if (stats) statistics();
        if (roomy) space(14);
        ui::BeginDisabled(finishing);
        if (editingHud()) {
            const float height=std::max(u(265),ui::GetContentRegionAvail().y-u(83));
            ui::BeginChild("##hud-map",{0,height},0,ImGuiWindowFlags_NoBackground);
            hudGrid(ready);
            ui::EndChild();
        } else {
            ui::BeginDisabled(!settings.effect);
            if (!roomy) ui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{ui::GetStyle().ItemSpacing.x,u(4)});
            generationSelection(ready);
            space(roomy ? 25.f : 1.f);
            resolution(ready);
            if (!roomy) ui::PopStyleVar();
            ui::EndDisabled();
        }
        ui::EndDisabled();
        const auto room=ui::GetContentRegionAvail().y;
        if (room>u(85)) ui::Dummy({0,room-u(85)});
        ui::Separator();
        ui::PushFont(captionFont);
        shortcuts();
        ui::PopFont();
    }

    void resetSettings() {
        settings=Profile{}.settings;
        extreme=editHud=drawing=false;
        hudIndex=0;
        opacity=100;
        showStats=true;
        lens.preferDirect=true;
        prefs.showEffect=prefs.metrics=false;
        prefs.indicator=Indicator::Right;
        listeningUntil=0;
        keyProblem=KeyProblem::None;
        if (!lens.active() || lens.bindEffect({})) appProfiles.chooseKey(prefs,{});
        else keyProblem=KeyProblem::Taken;
        updateWorker();
        savePreferences(); // Current session only, never overwrite a named profile.
        preferenceNotice="Réglages réinitialisés";
        noticeUntil=GetTickCount64()+2200;
    }

    void loadProfile() {
        const auto& profile=prefs.profiles[prefs.slot];
        settings=profile.settings;
        drawing=editHud=false; hudIndex=0;
        extreme=profile.extended;
        warning.clear();
        preferenceNotice="Profil chargé";
        noticeUntil=GetTickCount64()+2200;
    }
#include "profile_controls.hpp"
#include "diagnostic_controls.hpp"
    void profileControls() {
        const char* names[]{tr("Live","Direct"),tr("Still image","Image fixe"),tr("Experimental","Expérimental")};
        ui::SetNextItemWidth(u(avail()-161));
        ui::Combo("##profil",&prefs.slot,names,int(std::size(names)));
        if (ui::IsItemHovered())
            ui::SetTooltip(tr("Choose a profile to load or save.","Choisir un profil à charger ou à enregistrer."));
        ui::SameLine();
        if (button(tr("Load","Charger"),76,0,28)) loadProfile();
        if (ui::IsItemHovered())
            ui::SetTooltip(tr("Apply settings from the %s profile.",
                              "Appliquer les réglages du profil %s."),names[prefs.slot]);
        ui::SameLine();
        ui::BeginDisabled(!persistence);
        if (button(tr("Save","Sauver"),-1,0,28)) savePreferences(true);
        if (ui::IsItemHovered())
            ui::SetTooltip(tr("Overwrite the %s profile with the current settings.",
                              "Remplacer le profil %s par les réglages actuels."),names[prefs.slot]);
        ui::EndDisabled();
    }

    void bindingControl() {
        auto key=prefs.shortcut.label(prefs.english);
        const auto titleText=tr("Effect key","Raccourci");
        const float spaceForKey=avail()-ui::CalcTextSize(titleText).x/scale-12;
        ui::AlignTextToFramePadding();
        ui::TextColored(muted,"%s",titleText);
        ui::SameLine();
        ui::PushFont(captionFont);
        if (listeningUntil) key=tr("Press a key...","Appuyer sur une touche");
        else if (ui::CalcTextSize(key.c_str()).x>u(spaceForKey-12)) std::erase(key,' ');
        const auto text=key+"###effectKey";
        if (button(text.c_str(),-1,listeningUntil ? 2 : 0,28)) {
            listeningUntil=listeningUntil ? 0 : GetTickCount64()+12000;
            keyProblem=KeyProblem::None;
        }
#ifdef LENS_UI_TEST
        const auto a=ui::GetItemRectMin(),b=ui::GetItemRectMax();
        bindingPoint={(a.x+b.x)/2,(a.y+b.y)/2};
#endif
        if (ui::IsItemHovered())
            ui::SetTooltip("%s",tr("Press a key, optionally with Ctrl, Alt or Shift. Esc cancels.\n"
                                   "While capturing, Windows reserves this key for DLSS5IT.",
                                   "Appuyer sur une touche, seule ou avec Ctrl, Alt ou Maj. Échap annule.\n"
                                   "Pendant la capture, Windows réserve cette touche à DLSS5IT."));
        else if (ui::IsMouseClicked(ImGuiMouseButton_Left)) listeningUntil=0;
        const char* message=nullptr;
        if (listeningUntil) message=tr("Esc to cancel","Échap pour annuler");
        else if (keyProblem==KeyProblem::Invalid) message=tr("Reserved or unsupported key.","Touche réservée ou non prise en charge.");
        else if (keyProblem==KeyProblem::Taken) message=tr("Key in use. Previous key kept.","Touche occupée. Raccourci conservé.");
        else if (lens.active() && !lens.effectKey()) message=tr("Key unavailable. Choose another.","Touche indisponible. En choisir une autre.");
        if (message) {
            ui::PushStyleColor(ImGuiCol_Text,listeningUntil ? cyan : warn);
            ui::TextWrapped("%s",message);
            ui::PopStyleColor();
        }
        ui::PopFont();
    }

    void overlayControls() {
        const auto old=prefs.indicator;
        bool changed=toggle(tr("DLSS5 ON indicator","Témoin DLSS5 ON"),prefs.showEffect,
                   tr("Show only during active rendering in Track window and Full screen.",
                      "Visible pendant le traitement en fenêtre suivie et en plein écran."));
        changed|=toggle(tr("FPS and GPU time","FPS et temps GPU"),prefs.metrics,
                   tr("Distinct frames per second and GPU processing time per frame.\n"
                      "Excludes capture and display latency. Available in all three modes.",
                      "Images distinctes par seconde et temps GPU par image.\n"
                      "Hors capture et affichage. Disponible dans les trois modes."));
        if (prefs.showEffect || prefs.metrics) {
            if (button(tr("Top left","En haut à gauche"),(avail()-8)/2,prefs.indicator==Indicator::Left ? 2 : 0,28))
                prefs.indicator=Indicator::Left;
            ui::SameLine();
            if (button(tr("Top right","En haut à droite"),-1,prefs.indicator==Indicator::Right ? 2 : 0,28))
                prefs.indicator=Indicator::Right;
        }
        if (changed || prefs.indicator!=old) savePreferences();
    }

    const char* generatorName(FrameGenerator engine) const {
        if (engine==FrameGenerator::Local) return tr("Local GPU","GPU local");
        if (engine==FrameGenerator::Off) return tr("Off","Désactivée");
        if (engine==FrameGenerator::Fsr) return "AMD FSR 3.1";
#ifdef LENS_DLSSG
        if (state.nativeCommunity) return "DLSS-G · SM86";
#endif
        return "NVIDIA DLSS-G";
    }

    void section(const char* label) {
        ui::PushFont(bold);
        ui::TextColored(cyan,"%s",label);
        const auto corner=ui::GetItemRectMax();
        dashes(ui::GetWindowDrawList(),corner.x+u(10),
               ui::GetCursorScreenPos().x+ui::GetContentRegionAvail().x,
               corner.y-ui::GetFontSize()*.5f,rail);
        ui::PopFont();
    }

    void generationSelection(bool ready) {
        section(tr("FRAME GENERATION","GÉNÉRATION D’IMAGES"));
        constexpr FrameGenerator engines[]{
            FrameGenerator::Off,
#ifdef LENS_LOCAL_FG
            FrameGenerator::Local,
#endif
            FrameGenerator::Fsr,FrameGenerator::Nvidia
        };
        constexpr int options=int(std::size(engines));
        const float width=(avail()-8*(options-1))/options;
        const auto chosen=selectedGenerator(settings,state.fsrAvailable);
#ifdef LENS_DLSSG
        const unsigned limit=state.nativeReady ? std::min(state.nativeMax,6u) : 1;
        const auto reason=!state.nativeReady ? tr("Checking NVIDIA DLSS-G…","Vérification de NVIDIA DLSS-G…") :
            state.nativeIssue!=fg::Issue::none ? fg::explanation(state.nativeIssue,prefs.english) :
            tr("NVIDIA DLSS-G unavailable on this setup.","NVIDIA DLSS-G indisponible sur cette configuration.");
#else
        constexpr unsigned limit=1;
        const auto reason=tr("This build does not include NVIDIA DLSS-G.","Cette version ne contient pas NVIDIA DLSS-G.");
#endif
        const bool compact=ui::CalcTextSize(generatorName(FrameGenerator::Nvidia)).x+u(8)>u(width);
        const auto fsrInfo=[&] {
            if (!state.fsrAvailable)
                ui::SetTooltip("%s\nlocal/fsr/amd_fidelityfx_dx12.dll\n%s",
                    tr("FSR 3.1 FG unavailable. Check the runtime and GPU, then restart.",
                       "FSR 3.1 FG indisponible. Vérifier la DLL et le GPU puis redémarrer."),
                    state.fsrError.c_str());
            else if (!state.fsrError.empty())
                ui::SetTooltip("%s",state.fsrError.c_str());
            else ui::SetTooltip("%s",tr(
                "AMD FSR 3.1 Frame Generation · Experimental\n"
                "Up to one intermediate frame per pair. Uses estimated motion and depth.\n"
                "Saved with the profile. Independent of the selected upscaler.",
                "Génération d’images AMD FSR 3.1 · Expérimental\n"
                "Une intermédiaire au maximum par paire. Mouvement et profondeur estimés.\n"
                "Enregistré dans le profil, indépendamment du filtre de résolution."));
        };
        if (compact) ui::PushFont(captionFont);
        for (auto engine:engines) {
            if (engine!=FrameGenerator::Off) ui::SameLine();
            const bool nvidia=engine==FrameGenerator::Nvidia;
            const bool amd=engine==FrameGenerator::Fsr;
            ui::BeginDisabled((nvidia && limit<2) || (amd && !state.fsrAvailable));
            if (button(generatorName(engine),nvidia ? -1.f : width,chosen==engine ? 2 : 0,34))
                selectGenerator(settings,engine,limit,state.fsrAvailable);
            ui::EndDisabled();
#ifdef LENS_UI_TEST
            if (engine==FrameGenerator::Off) offPoint=itemCenter();
            if (engine==FrameGenerator::Local) localPoint=itemCenter();
            if (amd) fsrPoint=itemCenter();
#ifdef LENS_DLSSG
            if (nvidia) nativePoint=itemCenter();
#endif
#endif
            if (ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                if (amd) fsrInfo();
                else if (nvidia && limit<2) {
#ifdef LENS_DLSSG
                    if (!state.nativeError.empty())
                        ui::SetTooltip("%s\n%s",reason,state.nativeError.c_str());
                    else
#endif
                        ui::SetTooltip("%s",reason);
                } else if (nvidia)
                    ui::SetTooltip("%s",tr("Experimental. Uses estimated motion and depth. HUD artifacts are possible.\n"
                                          "Session only. Your profile keeps its previous generator.",
                                          "Expérimental. Mouvement et profondeur estimés. Le HUD peut se déformer.\n"
                                          "Pour cette session. Le profil conserve son choix de génération."));
                else if (engine==FrameGenerator::Local)
                    ui::SetTooltip("%s",tr("DLSS5IT interpolation on the GPU. No additional DLL required.\n"
                                           "Auto targets display refresh. Frame generation can add latency.",
                                           "Interpolation de DLSS5IT sur le GPU, sans DLL supplémentaire.\n"
                                           "Auto vise la fréquence de l’écran. La génération peut ajouter du retard."));
            }
        }
        if (compact) ui::PopFont();
        const auto engine=selectedGenerator(settings,state.fsrAvailable);
        const bool local=engine==FrameGenerator::Local;
        const bool native=engine==FrameGenerator::Nvidia;
        const bool fsr=engine==FrameGenerator::Fsr;
        int factor=settings.mfg;
        bool adaptive=false;
#ifdef LENS_DLSSG
        if (native) {
            factor=int(settings.nativeMultiplier);
            adaptive=settings.nativeAdaptive;
        }
#endif
        if (fsr) {
            ui::AlignTextToFramePadding();
            ui::TextUnformatted(tr("Factor","Facteur"));
            ui::SameLine(u(96));
            ui::TextColored(cyan,"%s",tr("2× · Fixed","2× · Fixe"));
        } else if (local || (native && limit>=2)) {
            ui::AlignTextToFramePadding();
            ui::TextUnformatted(adaptive ? tr("Maximum","Plafond") : tr("Factor","Facteur"));
            ui::SameLine(u(96));
            const int last=local ? 6 : int(limit);
            const int count=last-(local ? 0 : 1);
            const float factorWidth=(avail()-8*(count-1))/count;
            for (int i=local ? 0 : 2;i<=last;++i) {
                if (i==1) continue;
                if (i!=(local ? 0 : 2)) ui::SameLine();
                const auto label=i ? std::format("{}×",i) : "Auto";
                if (button(label.c_str(),i==last ? -1.f : factorWidth,i==factor ? 2 : 0,29)) {
                    if (local) settings.mfg=i;
#ifdef LENS_DLSSG
                    else settings.nativeMultiplier=unsigned(i);
#endif
                }
#ifdef LENS_UI_TEST
                if (local && i==6) sixPoint=itemCenter();
                if (local && !i) autoPoint=itemCenter();
                if (native && i==2) nativeTwoPoint=itemCenter();
#endif
            }
        }
        ui::PushFont(captionFont);
        const bool on=settings.effect && engine!=FrameGenerator::Off;
        const auto suspended=settings.liveLoop || (settings.compareLive && !editingHud()) ||
                            (state.live && (state.frozen || state.paused));
        if (!settings.effect)
            caption(tr("Neural rendering is off.","Traitement neuronal désactivé."));
        else if (native && unsigned(factor)>limit)
            ui::TextColored(warn,"%s",reason);
        else if (selectedGenerator(settings)==FrameGenerator::Fsr && !state.fsrAvailable) {
            if (state.fsrError.empty())
                caption(tr("Checking AMD FSR 3.1…","Vérification de FSR 3.1…"));
            else ui::TextColored(warn,"%s",tr("FSR unavailable · Real frames only · Hover for details",
                                               "FSR indisponible · Images réelles seules · Survoler pour le détail"));
            if (ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) fsrInfo();
        }
        else if (fsr && !state.fsrError.empty()) {
            ui::TextColored(warn,"%s",tr("FSR 3.1 inactive · Hover for details.",
                                          "FSR 3.1 inactif · Survoler pour le détail."));
            if (ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) fsrInfo();
        }
        else if (on && suspended)
            caption(tr("Paused during comparison, freeze, loop or capture pause.",
                       "En pause pendant la comparaison, le gel, la boucle ou la pause de capture."));
        else if (ready && state.presentRejected)
            caption(tr("Waiting for display","En attente d’affichage"));
        else if (ready && state.sizeBlocked)
            caption(tr("Original only at 64 × 64","Original seul à 64 × 64"));
#ifdef LENS_DLSSG
        else if (native && ready && std::min(state.width,state.height)<state.nativeMinSize)
            ui::TextColored(warn,tr("DLSS-G needs at least %u × %u px","DLSS-G demande au moins %u × %u px"),
                            state.nativeMinSize,state.nativeMinSize);
#endif
        else if (ready) {
            if (state.activeGenerator==FrameGenerator::Off)
                caption(tr("Last submission · 1× · real frame only","Dernier envoi · 1× · image réelle seule"));
            else ui::TextColored(cyan,tr("Last submission · %s · %d×","Dernier envoi · %s · %d×"),
                                 generatorName(state.activeGenerator),state.activeMultiplier);
            if (ui::IsItemHovered())
                ui::SetTooltip("%s",tr("Includes intermediate frames accepted by DXGI. Your screen may display fewer.",
                                       "Inclut les intermédiaires acceptées par DXGI. L’écran peut en afficher moins."));
        } else if (native)
            caption(tr("Session only · Adjust adaptive MFG in Rendering.","Session uniquement · MFG adaptatif dans Rendu."));
        else if (fsr)
            caption(tr("Estimated motion and depth · Saved with the profile",
                       "Mouvement et profondeur estimés · Enregistré dans le profil"));
        else if (local)
            caption(tr("GPU interpolation · Limited by refresh rate and time budget.",
                       "Interpolation GPU · Limitée par la fréquence et le budget de temps."));
        else
            caption(tr("Real frames only · No interpolation.","Images réelles seules · Sans interpolation."));
        if (limit<2 && !native) {
            ui::PushStyleColor(ImGuiCol_Text,muted);
            ui::TextWrapped("DLSS-G · %s",reason);
            ui::PopStyleColor();
        }
        ui::PopFont();
    }

    // An idle panel can estimate the processing size. Live dimensions come
    // from the renderer, including calibration, crop and memory constraints.
    NrSize displaySize(bool ready) const {
        if (ready) return {state.presentedWidth,state.presentedHeight};
        RECT box=lens.manualRect();
        if (mode==ViewMode::Monitor) {
            MONITORINFO info{sizeof(MONITORINFO)};
            if (!GetMonitorInfoW(MonitorFromRect(&box,MONITOR_DEFAULTTONEAREST),&info)) return {};
            box=info.rcMonitor;
        } else if (mode==ViewMode::Track) {
            if (!selectedWindow.exists() || !GetClientRect(selectedWindow.handle,&box)) return {};
        }
        if (IsRectEmpty(&box)) return {};
        return {unsigned(box.right-box.left),unsigned(box.bottom-box.top)};
    }

    void upscalerChoice() {
        if (button(tr("Original detail","Détail d’origine"),(avail()-8)*.5f,settings.superResolution ? 0 : 2,32))
            settings.superResolution=false;
#ifdef LENS_UI_TEST
        detailPoint=itemCenter();
#endif
        if (ui::IsItemHovered())
            ui::SetTooltip("%s",tr("Keep the full-resolution capture and add only what the model changed.\nNo additional DLL.",
                                   "Garder la capture en pleine résolution et y ajouter seulement ce que le modèle a changé.\n"
                                   "Aucune DLL supplémentaire."));
        ui::SameLine();
        // A saved request stays visible on a different PC. Switching back must
        // still work when the optional runtime is unavailable.
        ui::BeginDisabled(!state.srAvailable);
        if (button("DLSS Super Resolution",-1,settings.superResolution ? 2 : 0,32) &&
            !settings.superResolution) {
            settings.superResolution=true;
            if (settings.scale==1.f) settings.scale=2.f/3;
        }
        ui::EndDisabled();
#ifdef LENS_UI_TEST
        srPoint=itemCenter();
#endif
        if (ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            if (!state.srAvailable)
                ui::SetTooltip("%s\nlocal/streamline-2.14.16/bin/x64/nvngx_dlss.dll\n%s",
                    tr("DLSS SR unavailable. Check GPU support and the signed DLL, then restart.",
                       "DLSS SR indisponible. Vérifier le GPU et la DLL signée puis redémarrer."),
                    state.srError.c_str());
            else ui::SetTooltip("%s",tr("Experimental. Reconstruct the output after DLSS NR using estimated depth and motion.\n"
                                       "Selecting DLSS SR at 100% starts in Quality. Native bypasses reconstruction.",
                                       "Expérimental. Reconstruire la sortie après DLSS NR avec profondeur et mouvement estimés.\n"
                                       "À 100 %, sélectionner DLSS SR active Qualité. Natif suspend la reconstruction."));
        }
    }

    void networkControls() {
        auto& fast=settings.model.fast;
        ui::AlignTextToFramePadding();
        ui::TextUnformatted(tr("Network","Réseau"));
        ui::SameLine(u(115));
        // "Original" already means the unprocessed picture in this panel.
        if (button(tr("Full","Complet"),(avail()-8)*.5f,fast ? 0 : 2,28)) fast=false;
        ui::SameLine();
        // Keep a saved choice visible with an older model file. The engine
        // then runs the full network.
        ui::BeginDisabled(!state.fastAvailable);
        if (button(tr("Fast","Rapide"),-1,fast ? 2 : 0,28)) fast=true;
        ui::EndDisabled();
        if (ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ui::SetTooltip("%s",state.fastAvailable ?
                tr("Smaller network. 41 to 46% less GPU time per pass on an RTX 4090.\nThe picture changes, usually with a lighter effect at one pass.",
                   "Réseau plus petit. 41 à 46 % de temps GPU en moins par passe sur RTX 4090.\nL’image change, avec un effet souvent plus léger à une passe.") :
                tr("No usable fast network in this model file.\nVersion 310.9.16.0 includes one.",
                   "Aucun réseau rapide utilisable dans ce fichier de modèle.\nLa version 310.9.16.0 en contient un."));
        // The first status arrives later than the panel. Live implies it.
        if (fast && state.live && !state.fastAvailable)
            ui::TextColored(warn,"%s",tr("Unavailable · Full network in use.",
                                         "Indisponible · Réseau complet utilisé."));
    }

    void upscalerStatus(bool ready,bool native,bool sourceOnly) {
        const auto note=[&](const char* text) {
            ui::TextColored(warn,"%s",text);
            if (!state.srError.empty() && ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ui::SetTooltip("%s",state.srError.c_str());
        };
        if (!state.srAvailable) {
            const auto reason=tr("DLSS SR unavailable · Check nvngx_dlss.dll and GPU support.",
                                 "DLSS SR indisponible · Vérifier nvngx_dlss.dll et le GPU.");
            if (settings.superResolution) note(reason);
            else caption(reason);
        } else if (settings.superResolution && settings.effect) {
            if (sourceOnly) caption(tr("Original only · DLSS SR idle.","Original seul · DLSS SR en attente."));
            else if (native) caption(tr("Choose a lower scale to use DLSS SR.","Réduire l’échelle pour utiliser DLSS SR."));
            else if (ready && state.srMode==SrMode::Failed)
                note(tr("DLSS SR failed · Using original detail.","Échec de DLSS SR · Détail d’origine utilisé."));
            else if (ready && state.srMode==SrMode::Unsupported)
                note(tr("DLSS SR cannot use this size. Try Quality or a larger output.",
                        "Taille refusée par DLSS SR. Essayer Qualité ou agrandir la sortie."));
            else if (settings.liveLoop || settings.compareLive || (ready && state.srMode==SrMode::Paused))
                caption(tr("DLSS SR paused during comparison or loop.","DLSS SR en pause en comparaison ou en boucle."));
            else caption(tr("Experimental · Estimated motion and depth.","Expérimental · Mouvement et profondeur estimés."));
        }
    }

    void resolution(bool ready) {
        const bool ceiling=settings.autoScale || settings.autoCalibrate;
        const auto display=displaySize(ready);
        section(tr("PROCESSING RESOLUTION","RÉSOLUTION DE CALCUL"));
        upscalerChoice();
        float percent=settings.scale*100.f;
        const float initial=percent;
        level(ceiling ? tr("Max scale","Éch. max.") : tr("Scale","Échelle"),percent,12.5f,100.f,
              tr("%.1f%%","%.1f %%"),95.f,.5f);
        if (percent!=initial) settings.scale=percent*.01f;
        const bool sr=settings.superResolution;
        const float width=sr ? (avail()-32)/5 : (avail()-24)/4;
        const bool compactPresets=sr && ui::CalcTextSize("Performance").x+u(8)>u(width);
        if (compactPresets) ui::PushFont(captionFont);
        auto preset=[&](float value,const char* label) {
            if (value>1.f/3) ui::SameLine();
            if (button(label,value==1 ? -1.f : width,std::abs(settings.scale-value)<.00001f ? 2 : 0,29))
                settings.scale=value;
#ifdef LENS_UI_TEST
            if (value==.5f) halfScalePoint=itemCenter();
            if (value==1.f) fullScalePoint=itemCenter();
            if (value==2.f/3) qualityPoint=itemCenter();
            if (value==.58f) balancedPoint=itemCenter();
            if (value==1.f/3) ultraPoint=itemCenter();
#endif
            if (ui::IsItemHovered() && display.width && display.height) {
                const auto size=workingSize(display.width,display.height,value);
                if (size.blocked()) ui::SetTooltip("%s",tr("Original only at 64 × 64","Original seul à 64 × 64"));
                else ui::SetTooltip(ceiling ? tr("Up to %u × %u px","Jusqu’à %u × %u px")
                                              : tr("Processing at %u × %u px","Calcul en %u × %u px"),
                                    size.width,size.height);
            }
        };
        if (sr) {
            preset(1.f/3,"Ultra perf.");
            preset(.5f,"Performance");
            preset(.58f,tr("Balanced","Équilibré"));
            preset(2.f/3,tr("Quality","Qualité"));
            preset(1,tr("Native","Natif"));
        } else {
            preset(1.f/3,tr("33%","33 %")); preset(.5f,tr("50%","50 %"));
            preset(2.f/3,tr("67%","67 %")); preset(1,tr("100%","100 %"));
        }
        if (compactPresets) ui::PopFont();
        const auto size=ready ? NrSize{state.width,state.height} :
                                workingSize(display.width,display.height,settings.scale);
        const bool sourceOnly=!settings.effect || (ready && (!state.livePasses || state.sizeBlocked ||
                                             (state.decoupled && !state.corrected)));
        const bool native=size.width==display.width && size.height==display.height;
        const bool wide=avail()>=725 && ui::GetContentRegionAvail().y>u(169);
        if (wide) space(4);
        ui::PushFont(captionFont);
        if (!display.width || !display.height) caption(tr("Select a source to see its resolution.",
                                                         "Choisir une source pour voir sa résolution."));
        else if (sourceOnly || size.blocked())
            ui::TextColored(muted,tr("Original · Output %u × %u","Original · Sortie %u × %u"),display.width,display.height);
        else {
            const char* label=ready ? tr("Current","Actuel") : ceiling ? "Maximum" : tr("Estimated","Estimation");
            if (wide) ui::PushFont(bold);
            ui::TextColored(cyan,"%s · DLSS NR %u × %u → %s %u × %u",label,
                            size.width,size.height,tr("Output","Sortie"),display.width,display.height);
            if (wide) ui::PopFont();
            if (wide) ui::SameLine(0,u(14));
            const bool requested=!ready && sr && state.srAvailable && !settings.compareLive && !settings.liveLoop;
            const auto method=native ? tr("Native 1:1","Natif 1:1") :
                ready && state.srActive ? "DLSS Super Resolution" :
                requested ? tr("DLSS SR requested","DLSS SR demandé") :
                settings.liveLoop ? tr("Bilinear","Bilinéaire") : tr("Original detail","Détail d’origine");
            ui::TextColored(ready && state.srActive ? accent : ink,"%s",method);
        }
        if (display.width && display.height) upscalerStatus(ready,native,sourceOnly || size.blocked());
        ui::PopFont();
    }

    void hudGrid(bool ready) {
        section(tr("PROTECTED AREAS","ZONES PROTÉGÉES"));
        ui::PushFont(captionFont);
        caption(tr("Drag on the grid to protect an area. Check it in the output window.",
                   "Tracer une zone sur la grille et vérifier le résultat en sortie."));
        ui::PopFont();
        const auto display=displaySize(ready);
        const float aspect=display.width && display.height ? float(display.width)/display.height : 16.f/9;
        const auto room=ui::GetContentRegionAvail();
        const float w=std::min(room.x,std::max(u(114),room.y-u(99))*aspect);
        const ImVec2 size{w,w/aspect};
        ui::SetCursorPosX(ui::GetCursorPosX()+(room.x-w)*.5f);
        const auto a=ui::GetCursorScreenPos();
        const ImVec2 b{a.x+size.x,a.y+size.y};
        auto* d=ui::GetWindowDrawList();
        d->AddRectFilled(a,b,ui::GetColorU32(surface));
        for (int i=1;i<10;++i) {
            const float x=a.x+i*size.x/10, y=a.y+i*size.y/10;
            const auto color=ui::GetColorU32(i==5 ? rail : grey);
            d->AddLine({x,a.y},{x,b.y},color);
            d->AddLine({a.x,y},{b.x,y},color);
        }
        d->AddRect(a,b,ui::GetColorU32(muted));
        ui::InvisibleButton("##hud-grid",size);
        hudEditor(d,a,b);
        ui::PushFont(captionFont);
        const auto& box=settings.hud[std::min(hudIndex,settings.hudCount-1)];
        ui::TextColored(muted,tr("Region %u · %.1f%%, %.1f%% → %.1f%%, %.1f%%",
                                "Zone %u · %.1f %%, %.1f %% → %.1f %%, %.1f %%"),
                        hudIndex+1,100*box.x0,100*box.y0,100*box.x1,100*box.y1);
        ui::PopFont();
        hudRegionControls();
    }

    void generationBudgetControl(bool adaptive) {
        bool limited=settings.generationBudgetMs!=0;
        const auto help=adaptive ?
            tr("Off lets DLSS5IT choose the time budget. Set a limit to favor the latest real frame.\n"
               "The limit starts at capture and excludes display time.",
               "Désactiver pour laisser le budget en automatique. Une limite favorise la dernière image réelle.\n"
               "Le délai commence à la capture et exclut le temps d’affichage.") :
            tr("Skip intermediate frames that would exceed the time budget after capture.\n"
               "This does not guarantee display latency. Off keeps the original pacing.",
               "Écarter les images intermédiaires qui dépasseraient le budget après capture.\n"
               "La latence à l’écran reste variable. Désactiver pour garder la cadence initiale.");
        if (toggle(tr("MFG budget","Budget MFG"),limited,help))
            settings.generationBudgetMs=limited ? 20 : 0;
#ifdef LENS_UI_TEST
        budgetPoint=itemCenter();
#endif
        if (limited)
            level(tr("Limit","Limite"),settings.generationBudgetMs,8,100,"%d ms");
    }


    void frameRateControls() {
        const bool compare=settings.compareLive && !editingHud();
        const bool hold=settings.liveLoop || (state.live && state.frozen);
        const bool running=lens.current(state) && settings.effect && !state.sizeBlocked && !hold;
        // The automatic modes temporarily own the effective choices. Never
        // overwrite the manual values the user will return to.
        bool forcedScale=true;
        ui::BeginDisabled(settings.autoCalibrate);
        toggle(tr("Auto scale","Échelle auto"),settings.autoCalibrate ? forcedScale : settings.autoScale,
               settings.autoCalibrate ?
               tr("Hardware calibration manages the scale up to your limit.",
                  "La calibration matérielle ajuste l’échelle jusqu’au plafond choisi.") :
               tr("Lower the processing scale to fit the GPU budget, then raise it when there is room.\n"
                  "The slider sets the ceiling. At 50% or less, the scale stays fixed.",
                  "Adapter l’échelle de calcul au temps GPU disponible.\n"
                  "Le curseur fixe le plafond. À 50 % ou moins, l’échelle reste fixe."),(avail()-16)*.5f);
        ui::EndDisabled();
        ui::SameLine(0,u(16));
        ui::BeginDisabled(decoupling());
        toggle(tr("Half Rate","Demi-cadence"),settings.halfRate,
               decoupling() ? tr("Half Rate pauses during decoupled rendering.",
                                 "Demi-cadence en pause pendant le rendu découplé.") :
               tr("Run the model on alternate captures. Motion guides reuse of the previous effect.\n"
                  "Scene changes trigger a fresh pass.",
                  "Traiter une capture sur deux. Le mouvement guide la réutilisation de l’effet précédent.\n"
                  "Un changement de scène relance le calcul."));
        ui::EndDisabled();
        if (!settings.autoCalibrate && (settings.autoScale || settings.adaptiveCadence)) {
            ui::AlignTextToFramePadding();
            ui::TextColored(muted,"%s",tr("Target FPS","Cible i/s"));
            if (ui::IsItemHovered())
                ui::SetTooltip("%s",tr("GPU time budget per source frame. Generated frames do not count toward this target.",
                                       "Budget GPU par image source. Les images générées sont exclues de la cible."));
            ui::SameLine(u(115));
            const auto width=(avail()-16)/3;
            for (const int target : {30,60,120}) {
                if (target!=30) ui::SameLine();
                if (button(std::to_string(target).c_str(),target==120 ? -1.f : width,settings.targetFps==target ? 2 : 0,28))
                    settings.targetFps=target;
#ifdef LENS_UI_TEST
                if (target==120) targetPoint=itemCenter();
#endif
            }
        }
        if (settings.autoScale || settings.autoCalibrate) {
            ui::PushFont(captionFont);
            if (!settings.autoCalibrate && settings.scale<=.5f)
                ui::TextColored(warn,"%s",tr("Set max scale above 50% for Auto.","Auto demande plus de 50 % d’échelle."));
            else if (running && (!settings.autoCalibrate || (!compare && state.decoupled))) {
                ui::TextColored(state.scaleLimited ? warn : cyan,tr("Now %.1f%%  ·  %s","Calcul %.1f %%  ·  %s"),
                                100*state.effectiveScale,state.scaleLimited ? tr("GPU over budget","Cible hors budget GPU") :
                                std::format("{} × {} px",state.width,state.height).c_str());
            }
            ui::PopFont();
        }
        const auto engine=selectedGenerator(settings,state.fsrAvailable);
        if (engine!=FrameGenerator::Off) {
            space(2);
            section(generatorName(engine));
        }
#ifdef LENS_DLSSG
        if (engine==FrameGenerator::Nvidia) {
            ui::BeginDisabled(state.nativeMax<settings.nativeMultiplier);
            toggle(tr("Adaptive MFG","MFG adaptatif"),settings.nativeAdaptive,
                   tr("The selected factor sets the ceiling. At 1× only real frames are sent.",
                      "Le facteur choisi fixe le plafond. À 1×, seules les images réelles sont envoyées."));
#ifdef LENS_UI_TEST
            nativeAdaptivePoint=itemCenter();
#endif
            toggle(tr("Decoupled generation","Génération découplée"),settings.nativeParallel,
                   tr("Generate and send frames while processing the next capture. Independent of decoupled rendering.",
                      "Générer et envoyer les images pendant le traitement de la capture suivante.\n"
                      "Cette option fonctionne indépendamment du rendu découplé."));
#ifdef LENS_UI_TEST
            nativeParallelPoint=itemCenter();
#endif
            if (settings.nativeAdaptive) generationBudgetControl(true);
            ui::EndDisabled();
        }
#endif
        if (engine==FrameGenerator::Fsr || engine==FrameGenerator::Local) {
            generationBudgetControl(false);
            if (running && !compare) {
                ui::PushFont(captionFont);
                ui::TextColored(muted,tr("%llu sent · %llu cancelled","%llu envoyées · %llu annulées"),
                                state.generated,state.cancelledGenerated);
                ui::PopFont();
            }
        }
#ifdef LENS_DLSSG
        if (engine==FrameGenerator::Nvidia) {
            ui::PushFont(captionFont);
            caption(tr("Experimental · Session only","Expérimental · Session uniquement"));
            const auto saved=profileGenerator(settings);
            auto label=std::string(generatorName(saved));
            if (saved==FrameGenerator::Local)
                label+=settings.mfg ? std::format(" {}×",settings.mfg) : " Auto";
            ui::TextColored(muted,tr("Profile · %s","Profil · %s"),label.c_str());
            if (running && !compare && state.nativeFrames)
                ui::TextColored(muted,tr("%llu sent / %llu inputs","%llu envois / %llu entrées"),
                                state.nativePresented,state.nativeFrames);
            ui::PopFont();
        }
#endif
        if (engine!=FrameGenerator::Off) {
            space(2);
            section(tr("NEURAL CADENCE","CADENCE NEURONALE"));
        }
        bool forcedRendering=true;
        ui::BeginDisabled(automaticRendering());
        toggle(tr("Decoupled rendering","Rendu découplé"),automaticRendering() ? forcedRendering : settings.decoupled,
               automaticRendering() ?
               tr("Adaptive cadence and hardware calibration use decoupled rendering.\n"
                  "Disable both to restore your manual choice.",
                  "La cadence adaptative et la calibration utilisent le rendu découplé.\n"
                  "Désactiver les deux pour retrouver le réglage manuel.") :
               tr("Show the newest source while the model works on one frame at a time.\n"
                  "Start with raw frames, then reproject the latest correction using motion.\n"
                  "Half Rate and neural history across frames pause. Stabilization remains available.",
                  "Afficher la dernière source pendant que le modèle traite une seule image à la fois.\n"
                  "Après la source brute, le mouvement guide la reprojection de la dernière correction.\n"
                  "Demi-cadence et historique inter-images en pause. Stabilisation disponible."));
        ui::EndDisabled();
#ifdef LENS_UI_TEST
        decouplePoint=itemCenter();
        if (reveal==Reveal::Advanced) ui::SetScrollHereY(.5f);
        if (reveal==Reveal::Top) ui::SetScrollY(0.f);
#endif
        if (decoupling() && settings.halfRate) {
            ui::PushFont(captionFont);
            caption(tr("Half Rate paused","Demi-cadence en pause"));
            ui::PopFont();
        }
        adaptiveControls(running && !compare && !state.paused);
        if (running && !compare && !state.paused && state.decoupled && state.suggestedPasses>0 &&
            state.livePasses==settings.livePasses && decoupling() && settings.effect) {
            ui::PushFont(captionFont);
            ui::PushStyleColor(ImGuiCol_Text,warn);
            ui::TextWrapped("%s",tr("Three corrections arrived too late.","Trois corrections sont arrivées trop tard."));
            if (state.livePasses<=1)
                ui::TextWrapped("%s",tr("Try a lower render scale.","Essayez une échelle de rendu plus basse."));
            else if (state.suggestedPasses==1)
                ui::TextWrapped("%s",tr("Try a single pass.","Essayez une seule passe."));
            else
                ui::TextWrapped(tr("Try %d passes.","Essayez %d passes."),state.suggestedPasses);
            ui::PopStyleColor();
            ui::PopFont();
        }
    }

    void adaptiveControls(bool running) {
        toggle(tr("Adaptive neural cadence","Cadence neuronale adaptative"),settings.adaptiveCadence,
               tr("Run the model every 1 to 4 distinct inputs according to load.\n"
                  "Use Target FPS or let hardware calibration choose the target.\n"
                  "Uses decoupled rendering and pauses Half Rate.",
                  "Traiter une image distincte sur 1 à 4 selon la charge.\n"
                  "Choisir la cible i/s ou activer la calibration pour la régler automatiquement.\n"
                  "Utilise le rendu découplé et suspend la demi-cadence."));
#ifdef LENS_UI_TEST
        cadencePoint=itemCenter();
        if (reveal==Reveal::Calibration) ui::SetScrollHereY(.5f);
#endif
        if (settings.adaptiveCadence) {
            toggle(tr("Motion priority","Priorité au mouvement"),settings.motionPriority,
                   tr("Use fewer passes during fast motion or when processing falls behind.\n"
                      "Still images get the full pass count. Your limit stays unchanged.",
                      "Réduire les passes pendant les mouvements rapides ou si le calcul prend du retard.\n"
                      "Les images fixes gardent toutes les passes. La limite reste inchangée."));
#ifdef LENS_UI_TEST
            priorityPoint=itemCenter();
#endif
        }
        toggle(tr("Hardware calibration","Calibration matérielle"),settings.autoCalibrate,
               tr("Set the target from display refresh, up to 120 fps.\n"
                  "Adjust scale to GPU time and available VRAM within your maximum.\n"
                  "Uses decoupled rendering. Adaptive cadence remains optional.",
                  "Adapter la cible à la fréquence de l’écran, jusqu’à 120 i/s.\n"
                  "Ajuster l’échelle selon le temps GPU, la VRAM et le plafond choisi.\n"
                  "Utilise le rendu découplé. La cadence adaptative reste facultative."));
#ifdef LENS_UI_TEST
        calibrationPoint=itemCenter();
#endif
        if (!automaticRendering() || !settings.effect) return;
        ui::PushFont(captionFont);
        if (!decoupling() || (state.live && state.paused))
            caption(tr("Automatic controls paused","Réglages auto en pause"));
        else if (!running || !state.decoupled || (settings.autoCalibrate && state.calibratedFps<=0))
            caption(tr("Waiting for live frames","En attente d’images en direct"));
        else {
            const int fps=settings.autoCalibrate ? state.calibratedFps : settings.targetFps;
            ui::TextColored(cyan,tr("Target %d fps","Cible %d i/s"),fps);
            if (settings.adaptiveCadence) {
                ui::SameLine();
                ui::TextColored(cyan,tr("· Model 1/%d","· Modèle 1/%d"),state.neuralStride);
                if (ui::IsItemHovered())
                    ui::SetTooltip("%s",tr("Requested model cadence. See Statistics for completed jobs per second.",
                                           "Cadence demandée. Les statistiques indiquent les calculs terminés par seconde."));
                if (settings.motionPriority && state.corrected && state.correctionPasses>0) {
                    ui::TextColored(cyan,tr("Correction %d/%d passes","Correction %d/%d"),
                                    state.correctionPasses,state.livePasses);
                    if (ui::IsItemHovered())
                        ui::SetTooltip("%s",tr("Passes in the current correction out of the selected maximum.",
                                               "Passes de la correction actuelle sur le maximum choisi."));
                }
            }
            if (settings.autoCalibrate) {
                ui::TextColored(state.memoryLimited ? warn : muted,"%s · %u %s",
                    state.memoryLimited ? tr("VRAM limited","VRAM limitée") :
                    state.calibrating ? tr("Calibrating","Calibration") : tr("Calibrated","Calibré"),
                    state.vram,tr("MiB VRAM","Mio VRAM"));
            }
        }
        ui::PopFont();
    }

    void constrainZoom() {
        auto& view=settings.comparison;
        const float edge=.5f/view.zoom;
        view.centerX=std::clamp(view.centerX,edge,1-edge);
        view.centerY=std::clamp(view.centerY,edge,1-edge);
    }

    void compareControls() {
        toggle(tr("Compare","Comparer"),settings.compareLive,
               tr("Compare the original or an earlier pass with the final result.",
                  "Comparer l’original ou une passe précédente au résultat final."));
        if (!settings.compareLive) return;
        if (editingHud()) {
            caption(tr("Finish editing HUD areas to compare.","Terminer le tracé du HUD pour comparer."));
            return;
        }
        auto& view=settings.comparison;
        int choice=int(view.view);
        ui::SetNextItemWidth(-1);
        if (ui::Combo("##view",&choice,tr("Wipe\0Side by side\0Difference\0","Rideau\0Côte à côte\0Écarts\0")))
            view.view=CompareView(choice);
        if (settings.livePasses>1) {
            settings.referencePass=std::min(settings.referencePass,settings.livePasses-1);
            level(tr("Reference","Référence"),settings.referencePass,0,settings.livePasses-1,"%d");
            ui::PushFont(captionFont);
            caption(tr("0 = original   ·   1+ = earlier pass","0 = original   ·   1+ = passe précédente"));
            ui::PopFont();
        }
        if (view.view==CompareView::Wipe) slider(tr("Split","Séparation"),settings.split,0,1);
        if (view.view==CompareView::Difference)
            slider(tr("Amplify","Amplifier"),view.amplify,1,16,"%.1f ×");
        slider("Zoom",view.zoom,1,16,"%.1f ×");
        constrainZoom();
        if (view.zoom>1) {
            const float edge=.5f/view.zoom;
            slider(tr("Center X","Centre X"),view.centerX,edge,1-edge,"%.3f");
            slider(tr("Center Y","Centre Y"),view.centerY,edge,1-edge,"%.3f");
            if (button(tr("Fit image","Image entière"),-1,0,28)) {
                view.zoom=1;
                view.centerX=view.centerY=.5f;
            }
        }
    }

    void controls() {
        auto& m=settings.model;
        const float half=(avail()-8)*.5f;
        ui::PushFont(bold);
        const auto* mainLabel=tr("Rendering","Rendu");
        if (button(mainLabel,half,modelPage ? 0 : 2,35)) modelPage=false;
        ui::SameLine();
        if (button(tr("Model","Modèle"),-1,modelPage ? 2 : 0,35)) modelPage=true;
        ui::PopFont();
        auto group=[&](const char* label) {
            space(4);
            section(label);
        };
        auto presets=[&](int& count) {
            const float size=(avail()-32.f)/5.f;
            for (const int n : {1,3,5,10,20}) {
                if (n!=1) ui::SameLine();
                if (button(std::to_string(n).c_str(),n==20 ? -1.f : size,count==n ? 2 : 0,29)) count=n;
            }
        };
        space(1);
        if (!modelPage) {
            ui::BeginDisabled(lens.active() || finishing);
            toggle(tr("Remote desktop","Bureau à distance"),streaming,
                   tr("Keep DLSS5IT visible in Moonlight, Parsec and screen sharing.\n"
                      "Processes one app at a time. Turn off to capture the local desktop with WGC or DXGI.",
                      "Garder DLSS5IT visible dans Moonlight, Parsec et les partages d’écran.\n"
                      "Une application à la fois. Désactiver pour capturer le bureau local via WGC ou DXGI."));
            ui::EndDisabled();
            if (!streaming && mode!=ViewMode::Track) {
                const bool held=state.live && (state.frozen || state.loopPaused);
                ui::BeginDisabled(held);
                toggle(tr("Prefer DXGI capture","Priorité à la capture DXGI"),settings.preferDuplication,
                       held ? tr("Resume capture before switching sources.",
                                 "Reprendre la capture pour changer de source.") :
                       tr("Use DXGI Desktop Duplication for local monitor capture.\n"
                          "Falls back to Windows capture (WGC) when unavailable.\n"
                          "The status bar shows the active source.",
                          "Utiliser DXGI Desktop Duplication pour le moniteur local.\n"
                          "Repli sur la capture Windows (WGC) en cas d’indisponibilité.\n"
                          "La barre d’état indique la source active."));
                ui::EndDisabled();
#ifdef LENS_UI_TEST
                duplicationPoint=itemCenter();
#endif
            } else {
                toggle(tr("Prefer direct GPU input","Priorité au GPU direct"),lens.preferDirect,
                       tr("Read a shared texture from compatible apps. Other sources use Windows capture.",
                          "Lire la texture partagée des applications compatibles. Les autres utilisent la capture Windows."));
            }
            toggle(tr("Neural rendering · DLSS NR","Rendu neuronal · DLSS NR"),settings.effect,
                   tr("Turn off to see the original source.","Désactiver pour afficher la source brute."));
            bindingControl();
            ui::BeginDisabled(!settings.effect);
            level("Passes",settings.livePasses,1,maxLivePasses,"%d");
            presets(settings.livePasses);
            if (settings.livePasses>1)
                slider(tr("Pass feedback","Réinjection"),settings.feedback,0.f,1.f);
            if (settings.livePasses>=10) {
                ui::PushFont(captionFont);
                ui::TextColored(warn,tr("Frame rate may drop significantly.","Le débit peut fortement baisser."));
                ui::PopFont();
            }
            frameRateControls();
            group(tr("MOTION AND HUD","MOUVEMENT ET INTERFACE"));
#ifndef LENS_OPTICAL
            ui::BeginDisabled(!settings.optical);
#endif
            toggle("NVIDIA Optical Flow",settings.optical,
#ifdef LENS_OPTICAL
                   decoupling() ?
                   tr("Guide correction reprojection with NVIDIA Optical Flow.\n"
                      "When off, the GPU estimates motion between frames.",
                      "Guider la reprojection avec NVIDIA Optical Flow.\n"
                      "Sinon, le GPU estime le mouvement entre les images.") :
                   tr("Use hardware motion estimates to guide the first pass.\nHistory turns on automatically for this pass.",
                      "Guide la première passe par le mouvement matériel.\nL’historique de cette passe est activé automatiquement.")
#else
                   tr("Optical Flow is unavailable in this build.","Cette compilation ne contient pas Optical Flow.")
#endif
            );
#ifndef LENS_OPTICAL
            ui::EndDisabled();
#endif
            if (settings.optical) {
                if (button(tr("Balanced","Équilibré"),half,settings.opticalQuality?0:2,28)) settings.opticalQuality=false;
                ui::SameLine();
                if (button(tr("Detailed","Détaillé"),-1,settings.opticalQuality?2:0,28)) settings.opticalQuality=true;
                if (ui::IsItemHovered())
                    ui::SetTooltip(tr("Uses a 1 px grid. Slower at high resolutions.",
                                      "Grille de 1 px, coût élevé en haute résolution."));
            }
            toggle(tr("Temporal stabilization","Stabilisation temporelle"),settings.stabilize,
                   tr("Reduce flicker between frames after the final pass.\nAlso works without Optical Flow.",
                      "Atténuer les variations entre captures, après la dernière passe.\nFonctionne aussi sans Optical Flow."));
            if (settings.stabilize) slider(tr("Stability","Stabilité"),settings.stability,0.f,1.f);
            hudControls();
            ui::EndDisabled();
            group(tr("ON-SCREEN INDICATORS","INDICATEURS À L’ÉCRAN"));
            overlayControls();
            ui::BeginDisabled(!settings.effect);
            group(tr("DISPLAY AND LOOP","AFFICHAGE ET BOUCLE"));
            compareControls();
            toggle(tr("Live loop","Boucle en direct"),settings.liveLoop,
                   tr("Feed the previous output back into the current frame.\nRate also limits capture, initially to 5 FPS.",
                      "Réinjecter la sortie précédente dans la capture en cours.\nLa cadence limite aussi la capture à 5 i/s par défaut."));
            if (settings.liveLoop) {
                slider("Feedback",settings.liveBeta,0,1);
                level(tr("Rate","Cadence"),settings.hz,1,60,tr("%d/s","%d / s"));
                ui::BeginDisabled(!lens.current(state) || state.sizeBlocked);
                const float third=(avail()-16)/3;
                if (button(state.loopPaused ? tr("Resume","Reprendre") : "Pause",third,0,30)) request(Task::PauseLive);
                ui::SameLine();
                ui::BeginDisabled(!state.loopPaused);
                if (button(tr("+ 1 step","+ 1 étape"),third,0,30)) request(Task::StepLive);
                ui::EndDisabled();
                ui::SameLine();
                if (button(tr("Reset loop","Réinit."),-1,0,30)) request(Task::ResetLive);
                if (ui::IsItemHovered()) ui::SetTooltip("%s",tr("Restart the loop from the source frame.",
                                                                "Relancer la boucle depuis l’image source."));
                ui::EndDisabled();
            }
            ui::EndDisabled();
            group(tr("PERFORMANCE","PERFORMANCES"));
            diagnosticControls();
        } else {
            ui::BeginDisabled(!settings.effect);
            const float high=extreme ? 10.f : 1.f;
            slider(tr("Intensity","Intensité"),m.intensity,0,high);
            slider(tr("Tone","Tonalité"),m.tone,0,high);
            slider("Structure",m.structure,0,high);
            ui::AlignTextToFramePadding();
            ui::TextUnformatted("Style");
            ui::SameLine(u(115));
            ui::SetNextItemWidth(-1);
            ui::Combo("##style",&m.style,"Style 0\0Style 1\0Style 2\0");
            networkControls();
            bool mask=m.mask!=0;
            if (toggle(tr("Automatic mask","Masque automatique"),mask,
                       tr("Use the model’s own mask independently of HUD areas.",
                          "Masque interne du modèle, indépendant des zones HUD."))) m.mask=mask;
            if (toggle(tr("Extend range to 10","Étendre les forces à 10"),extreme) && !extreme) {
                m.intensity=std::min(m.intensity,1.f);
                m.tone=std::min(m.tone,1.f);
                m.structure=std::min(m.structure,1.f);
            }
            if (extreme) {
                ui::PushFont(captionFont);
                ui::TextColored(warn,tr("Experimental   ·   May cause saturation",
                                        "Expérimental   ·   Saturation possible"));
                ui::PopFont();
            }
            group(tr("HISTORY","HISTORIQUE"));
            const bool multi=settings.livePasses>1 && !settings.liveLoop;
            const bool pausedHistory=decoupling() && !multi;
            ui::BeginDisabled(pausedHistory);
            toggle(multi ? tr("History between passes","Historique entre les passes") :
                           tr("Temporal history","Historique temporel"),settings.temporal,
                   pausedHistory ? tr("Frame history pauses during decoupled rendering.",
                                      "Historique inter-images en pause pendant le rendu découplé.") :
                   settings.optical && !decoupling() ?
                   tr("Optical Flow retains history for the first pass.",
                      "Le guidage optique conserve son historique sur la première passe.") :
                   tr("Preserve the model’s internal state between evaluations.",
                      "Garder l’état interne du modèle entre les évaluations."));
            ui::EndDisabled();
            ui::BeginDisabled(!settings.temporal || multi || settings.optical || pausedHistory);
            toggle(tr("Standard motion estimation","Estimation standard"),settings.motion,
                   tr("Use 16 px blocks to estimate motion. Enable history with\na single pass or a live loop. Optical Flow takes priority.",
                      "Guidage par blocs de 16 px. Activer l’historique à une passe\nou en boucle. Optical Flow est prioritaire."));
            ui::EndDisabled();
            if (decoupling()) {
                ui::PushFont(captionFont);
                caption(tr("No neural history across frames.","Historique inter-images en pause."));
                ui::PopFont();
            } else if (settings.optical)
                caption(tr("Optical Flow guides the first pass.","Optical Flow guide la première passe."));
            group(tr("OUTPUT","SORTIE"));
            slider(tr("Output gain","Gain externe"),settings.gain,0.f,4.f,"%.2f ×");
            ui::PushFont(captionFont);
            caption(tr("Gain applies after the final pass.","Le gain agit après la dernière passe."));
            ui::PopFont();
            ui::EndDisabled();
        }
        group(tr("LOCAL PROFILES","PROFILS LOCAUX"));
        profileControls();
        if (persistence) {
            group(tr("APPLICATION PROFILE","PROFIL PAR APPLICATION"));
            appProfileControls();
        }
    }

    void draw() {
        ui::SetNextWindowPos({0,0});
        ui::SetNextWindowSize(ui::GetIO().DisplaySize);
        ui::Begin("DLSS5IT",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
            ImGuiWindowFlags_NoBringToFrontOnFocus|ImGuiWindowFlags_NoSavedSettings);
        if (state.deviceLost) {
            heading(tr("Graphics engine stopped","Moteur graphique arrêté"));
            ui::SameLine(ui::GetWindowWidth()-u(106));
            languageSwitch();
            ui::TextWrapped("%s",uiMessage(state.error,prefs.english).c_str());
            ui::TextWrapped("%s",tr("Check that the NVIDIA GPU is available. Resetting keeps the source image and clears the pass history.",
                                   "Vérifier la disponibilité de la carte NVIDIA. La reprise conserve l’image source et efface les passes."));
            if (button(tr("Reset engine","Réinitialiser le moteur"),240,1)) request(Task::Reinitialize);
            ui::End();
            return;
        }
        header();
        const auto available=ui::GetContentRegionAvail();
        const float h=available.y-u(40);
        ui::BeginChild("##work",{available.x-u(385),h},0,ImGuiWindowFlags_NoBackground);
        live();
        ui::EndChild();
        ui::SameLine(0,u(18));
        ui::BeginChild("##settings",{0,h},ImGuiChildFlags_AlwaysUseWindowPadding|ImGuiChildFlags_Borders);
        ui::BeginDisabled(finishing);
        // Keep reset reachable even when all live options are expanded.
        // Place the scroll track in the gutter, away from the toggles.
        const float inset=u(8),optionsWidth=ui::GetContentRegionAvail().x+2*inset;
        ui::SetCursorPosX(ui::GetCursorPosX()-inset);
        ui::PushStyleVar(ImGuiStyleVar_WindowPadding,{inset,0});
        ui::BeginChild("##options",{optionsWidth,-u(46)},ImGuiChildFlags_AlwaysUseWindowPadding,ImGuiWindowFlags_NoBackground);
        ui::PopStyleVar();
        controls();
        ui::EndChild();
        ui::Separator();
        if (button(tr("Reset settings","Réinitialiser les réglages"),-1,0,32)) resetSettings();
#ifdef LENS_UI_TEST
        const auto resetStart=ui::GetItemRectMin(),resetSize=ui::GetItemRectSize();
        resetPoint={resetStart.x+resetSize.x*.5f,resetStart.y+resetSize.y*.5f};
#endif
        if (ui::IsItemHovered())
            ui::SetTooltip("%s",tr("Restore rendering, model and display defaults.\n"
                                   "Keeps your capture mode, language and saved profiles.",
                                   "Rétablir les réglages de rendu, du modèle et de l’affichage.\n"
                                   "Le mode de capture, la langue et les profils sont conservés."));
        ui::EndDisabled();
        ui::EndChild();
        ui::Separator();
        const auto& err=!warning.empty() ? warning : state.error;
        if (!err.empty() || state.showExportError(GetTickCount64())) {
            const auto message=uiMessage(err.empty() ? state.exportError : err,prefs.english);
            ui::TextColored(warn,"%s",message.c_str());
            if (ui::IsItemHovered()) ui::SetTooltip("%s",message.c_str());
        } else if (state.sizeBlocked && lens.current(state)) {
            ui::TextColored(warn,"%s",tr("64 × 64 processing paused. Increase the scale or enlarge the source.",
                                        "Calcul 64 × 64 suspendu. Augmente l’échelle ou agrandis la source."));
        } else {
            if (state.savedAt && GetTickCount64()-state.savedAt<2200)
                ui::TextColored(cyan,"%s",tr("PNG saved","PNG enregistré"));
            else if (GetTickCount64()<noticeUntil) ui::TextColored(cyan,"%s",uiMessage(preferenceNotice,prefs.english).c_str());
            else if (state.live && state.passesDone)
                ui::TextColored(accent,"%s  %d / %d",tr("Processing","Calcul"),state.passesDone,state.passesTarget);
            else if (state.live && state.presentRejected)
                ui::TextColored(warn,"%s",tr("Waiting for display","En attente d’affichage"));
            else if (state.live && state.firstFrame && state.decoupled && !state.corrected)
                ui::TextColored(warn,"%s",tr("Live · Raw source","Direct · Source brute"));
            else if (state.live && state.firstFrame && state.livePasses)
                ui::TextColored(cyan,"%s  ·  %d %s",state.frozen ? tr("Frozen","Image figée") : tr("Live","Direct"),state.livePasses,
                                state.livePasses==1 ? tr("pass","passe") : "passes");
            else ui::TextColored(cyan,"%s",!state.live ? tr("Ready","En attente")
                                                               : uiMessage(state.message,prefs.english).c_str());
            ui::SameLine(0,u(22));
            if (!state.live) {
                caption(tr("SDR    ·    Capture on demand","SDR    ·    Capture à l’ouverture"));
            } else if (state.live && state.firstFrame) {
                ui::TextColored(state.directGpu || state.desktopDuplication ? accent : muted,"%s",
                                captureName(state.directGpu,state.desktopDuplication));
                if (!streaming && mode!=ViewMode::Track && settings.preferDuplication &&
                    !state.desktopDuplication && !state.directGpu && ui::IsItemHovered())
                    ui::SetTooltip("%s",tr("DXGI unavailable. Windows capture (WGC) is active.",
                                           "DXGI indisponible. Capture Windows (WGC) active."));
                ui::SameLine(0,u(18));
                ui::Text("%s  %u × %u    ·    %s  %u × %u",tr("Render","Calcul"),state.width,state.height,
                         tr("Display","Affichage"),state.presentedWidth,state.presentedHeight);
                if (showStats) {
                    ui::SameLine(0,u(24));
                    ui::TextColored(muted,"%s %.2f ms",tr("Total NR","NR total"),state.ms);
                }
            } else {
                caption(tr("Waiting for a frame","En attente d’image"));
            }
        }
        ui::End();
    }
};

LRESULT CALLBACK events(HWND window, UINT msg, WPARAM w, LPARAM l) {
    auto* p=reinterpret_cast<Panel*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if (p && p->captureKey(msg,w,l)) return 0;
    if (p && ImGui_ImplWin32_WndProcHandler(window,msg,w,l)) return 1;
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_GETMINMAXINFO: {
        auto* info=reinterpret_cast<MINMAXINFO*>(l);
        info->ptMinTrackSize={LONG(u(965)),LONG(u(685))};
        return 0;
    }
    case WM_CLOSE:
        if (p) p->close=true;
        return 0;
    case WM_HOTKEY:
        if (p) p->shortcut(w);
        return 0;
    case Overlay::geometryChanged:
        if (p) p->updateWorker();
        return 0;
    case WM_DPICHANGED:
        setAppIcons(window,LOWORD(w));
        if (p && !IsIconic(window) && !IsZoomed(window)) {
            const auto& box=*reinterpret_cast<const RECT*>(l);
            SetWindowPos(window,nullptr,box.left,box.top,box.right-box.left,box.bottom-box.top,
                         SWP_NOZORDER|SWP_NOACTIVATE);
        }
        [[fallthrough]];
    case WM_DISPLAYCHANGE:
        if (p) {
            p->resizeUi=true;
            p->lens.displayChanged();
            p->updateWorker();
        }
        return 0;
    }
    return DefWindowProcW(window,msg,w,l);
}

HWND createPanel(HINSTANCE instance) {
    WNDCLASSEXW c{};
    c.cbSize=sizeof(c);
    c.hInstance=instance;
    c.lpfnWndProc=events;
    c.lpszClassName=L"DLSS5IT.Studio";
    c.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    RegisterClassExW(&c);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    const int width=work.right-work.left, height=work.bottom-work.top;
    scale=std::max(1.f,std::min({GetDpiForSystem()/96.f,width/1450.f,height/895.f,2.5f}));
    const int w=std::min(int(u(1230)),width), h=std::min(int(u(851)),height);
    const auto hwnd=CreateWindowExW(WS_EX_LAYERED,c.lpszClassName,L"DLSS5IT",
        WS_OVERLAPPEDWINDOW,work.right-w-std::min(40,width-w),work.top+(height-h)/2,
        w,h,nullptr,nullptr,instance,nullptr);
    if (!hwnd) throw std::runtime_error("Fenêtre indisponible");
    setAppIcons(hwnd,GetDpiForWindow(hwnd));
    SetLayeredWindowAttributes(hwnd,0,255,LWA_ALPHA);
    const BOOL useDark=TRUE;
    const COLORREF captionColor=RGB(11,14,16);
    DwmSetWindowAttribute(hwnd,DWMWA_USE_IMMERSIVE_DARK_MODE,&useDark,sizeof(useDark));
    DwmSetWindowAttribute(hwnd,DWMWA_CAPTION_COLOR,&captionColor,sizeof(captionColor));
    return hwnd;
}

#ifdef LENS_UI_TEST
#include "ui_smoke.hpp"
#include "window_smoke.hpp"
#include "free_visibility.hpp"
#include "peer_smoke.hpp"
#include "peer_fixture.hpp"
#include "controlled_source.hpp"
#include "game_capture_test.hpp"
#include "game_benchmark.hpp"
#include "real_game.hpp"
#include "gpu_source_test.hpp"
#include "rate_smoke.hpp"
#include "orbit_latency.hpp"
#include "stream_test.hpp"
#include "benchmark.hpp"
#include "features_test.hpp"
#include "design_test.hpp"
#include "source_test.hpp"
#include "interaction_test.hpp"
#include "failure_smoke.hpp"
#include "profile_smoke.hpp"
#include "soak.hpp"
#endif

bool interactiveLaunch(std::wstring_view mode) {
#ifdef LENS_UI_TEST
    return !mode.starts_with(L"--") || mode==L"--direct";
#else
    (void)mode;
    return true;
#endif
}

int run(HINSTANCE instance, std::wstring_view mode) {
#ifdef LENS_UI_TEST
    if (mode==L"--peer-fixture" || mode==L"--peer-abort") return runPeerFixture(instance);
#endif
    const auto here=executableDirectory();
    const auto root=projectRoot(here);
    if (!checkStartupDlls(here,root,interactiveLaunch(mode))) return 1;
    auto hwnd=createPanel(instance);
    IMGUI_CHECKVERSION();
    ui::CreateContext();
    std::string error;
    {
        fs::path testModel;
#ifdef LENS_UI_TEST
        if (mode==L"--missing-test" || mode==L"--variant-test")
            testModel=here/(mode==L"--missing-test" ? "missing-model" : "test-model")/"nvngx_dlssnr.dll";
#endif
        Panel p(hwnd,root,testModel);
        p.init();
        if (mode.empty() || mode==L"--direct") p.restorePreferences();
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(&p));
        ShowWindow(hwnd,SW_SHOWNORMAL);
        ShowWindow(hwnd,SW_SHOW);
#ifdef LENS_UI_TEST
        // Existing capture benchmarks explicitly exercise local monitor capture.
        const bool compareTest=mode==L"--floating-compare-test";
        if (mode.starts_with(L"--") && mode!=L"--direct" && mode!=L"--stream-test" &&
            !compareTest && mode!=L"--design-test")
            p.streaming=false;
        std::unique_ptr<StreamTest> streamTest;
        std::unique_ptr<GpuSourceTest> gpuTest;
        std::unique_ptr<RateSmoke> rateTest;
        std::unique_ptr<OrbitLatency> orbitTest;
        if (mode==L"--orbit-latency-test") orbitTest=std::make_unique<OrbitLatency>(p);
        std::unique_ptr<GameCaptureTest> gameTest;
        std::unique_ptr<GameBenchmark> gameBenchmark;
        std::unique_ptr<RealGame> realGame;
        if (mode==L"--wgc-game-test") realGame=std::make_unique<RealGame>(p);
        if (mode==L"--game-benchmark") gameBenchmark=std::make_unique<GameBenchmark>(p);
        if (mode==L"--game-capture-test") gameTest=std::make_unique<GameCaptureTest>(p);
        if (mode==L"--gpu-source-test") gpuTest=std::make_unique<GpuSourceTest>(p);
        if (mode==L"--rate-test" || mode==L"--pipeline-test")
            rateTest=std::make_unique<RateSmoke>(p,mode==L"--pipeline-test");
        if (mode==L"--stream-test" || compareTest) streamTest=std::make_unique<StreamTest>(p,compareTest);
        std::unique_ptr<Smoke> test;
        std::unique_ptr<WindowSmoke> windowTest;
        std::unique_ptr<FreeVisibility> freeVisibility;
        if (mode==L"--free-visibility-test") freeVisibility=std::make_unique<FreeVisibility>(p);
        std::unique_ptr<PeerSmoke> peerTest;
        std::unique_ptr<Benchmark> bench;
        std::unique_ptr<FeaturesTest> features;
        std::unique_ptr<DesignTest> design;
        if (mode==L"--design-test") design=std::make_unique<DesignTest>(p);
        if (mode==L"--features-test") features=std::make_unique<FeaturesTest>(p);
        std::unique_ptr<Soak> soak;
        if (mode==L"--soak" || mode==L"--soak-quick") soak=std::make_unique<Soak>(p,mode==L"--soak-quick");
        std::unique_ptr<SourceTest> sourceTest;
        std::unique_ptr<InteractionTest> interaction;
        if (mode==L"--interaction-test") interaction=std::make_unique<InteractionTest>(p);
        std::unique_ptr<FailureSmoke> failureTest;
        std::unique_ptr<ProfileSmoke> profileTest;
        if (mode==L"--profile-test") profileTest=std::make_unique<ProfileSmoke>(p);
        if (!testModel.empty()) failureTest=std::make_unique<FailureSmoke>(p,mode==L"--variant-test");
        if (mode==L"--source-test") sourceTest=std::make_unique<SourceTest>(p);
        if (mode==L"--desktop-test") sourceTest=std::make_unique<SourceTest>(p,true);
        if (mode.starts_with(L"--benchmark")) bench=std::make_unique<Benchmark>(p,mode);
        if (mode==L"--peer-test") peerTest=std::make_unique<PeerSmoke>(p);
        if (mode==L"--window-test") windowTest=std::make_unique<WindowSmoke>(p);
        if (mode==L"--smoke" || mode==L"--preview-test") test=std::make_unique<Smoke>(p,mode==L"--smoke");
        p.testReadback=bool(test || peerTest || windowTest);
#else
        (void)mode;
#endif
        while (!p.close) {
            MSG msg{};
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
                if (msg.message==WM_QUIT) p.close=true;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (p.close) break;
            try {
#ifdef LENS_UI_TEST
                if (rateTest || orbitTest) {
                    p.state=p.studio.state();
                    if (orbitTest) orbitTest->poll(p);
                    else rateTest->poll(p);
                    MsgWaitForMultipleObjectsEx(0,nullptr,4,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
                    continue;
                }
#endif
                p.tick();
                const bool visible=!IsIconic(hwnd);
                if (visible) {
                    ImGui_ImplDX11_NewFrame();
                    ImGui_ImplWin32_NewFrame();
#ifdef LENS_UI_TEST
                    if (design) design->input(p);
                    if (freeVisibility) freeVisibility->input(p);
                    if (streamTest) streamTest->input(p);
#endif
                    ui::NewFrame();
                    p.draw();
                    ui::Render();
                    p.renderer.render(hwnd);
#ifdef LENS_UI_TEST
                    if (design) design->check(p);
#endif
                }
#ifdef LENS_UI_TEST
                if (test) test->poll(p);
                if (windowTest) windowTest->poll(p);
                if (freeVisibility) freeVisibility->poll(p);
                if (streamTest) streamTest->poll(p);
                if (gpuTest) gpuTest->poll(p);
                if (gameTest) gameTest->poll(p);
                if (gameBenchmark) gameBenchmark->poll(p);
                if (realGame) realGame->poll(p);
                if (peerTest) peerTest->poll(p);
                if (bench) bench->poll(p);
                if (features) features->poll(p);
                if (soak) soak->poll(p);
                if (sourceTest) sourceTest->poll(p);
                if (interaction) interaction->poll(p);
                if (failureTest) failureTest->poll(p);
                if (profileTest) profileTest->poll(p);
#endif
                if (visible) {
                    const auto hr=p.renderer.swap->Present(1,0);
                    check(hr);
                    if (hr==DXGI_STATUS_OCCLUDED) Sleep(20);
                } else MsgWaitForMultipleObjectsEx(0,nullptr,15,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            } catch (const std::exception& e) { error=e.what(); break; }
        }
        // DXGI can synchronously message its HWND when presenting or releasing
        // a swap chain. Keep servicing those messages until the worker exits.
        p.savePreferences();
        p.badge.hide();
        p.lens.hide();
        p.studio.shutdown();
        ShowWindow(hwnd,SW_HIDE);
        while (!p.studio.done()) {
            MSG msg{};
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            MsgWaitForMultipleObjectsEx(0,nullptr,10,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        }
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
    }
    ui::DestroyContext();
    DestroyWindow(hwnd);
    if (!error.empty()) throw std::runtime_error(error);
    return 0;
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR args,int) {
    HRESULT init=E_FAIL;
    int result=1;
    try {
        if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) &&
            !AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(),DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
            throw std::runtime_error("Coordonnées physiques indisponibles. Vérifier les réglages DPI de compatibilité.");
        init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        check(init);
        result=run(instance,args);
    } catch (const std::exception& e) {
        if (!interactiveLaunch(args)) {
            std::ofstream(projectRoot()/"local/ui-test.log",std::ios::app)<<"FAIL "<<e.what()<<'\n';
        } else {
            wchar_t message[2048]{};
            const auto error=uiMessage(e.what(),startupEnglish());
            MultiByteToWideChar(CP_UTF8,0,error.c_str(),-1,message,int(std::size(message)));
            MessageBoxW(nullptr,message,L"DLSS5IT",MB_OK|MB_ICONERROR);
        }
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return result;
}
