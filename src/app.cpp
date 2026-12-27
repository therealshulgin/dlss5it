#include "overlay.hpp"
#include "landscape.hpp"
#include <type_traits>
#include "preferences.hpp"
#include "explorer.hpp"
#include "ui_messages.hpp"
#include "window_source.hpp"
#ifdef LENS_UI_TEST
#include "presenter.hpp"
#include "capture.hpp"
#include <roapi.h>
#include <future>
#include <psapi.h>
#endif
#include <d3d11.h>
#include <dwmapi.h>
#include <commdlg.h>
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

fs::path projectRoot() {
    wchar_t file[32768]{};
    GetModuleFileNameW(nullptr,file,DWORD(std::size(file)));
    auto here = fs::path(file).parent_path();
    for (auto p = here; p != p.root_path(); p = p.parent_path()) {
        if (fs::exists(p / "local/model/nvngx_dlssnr.dll") || fs::exists(p / "tools/lab.ps1")) return p;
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

struct Visual {
    Picture picture;
    ComPtr<ID3D11ShaderResourceView> view;
    ImTextureID get(PanelRenderer& renderer, Picture image) {
        if (image != picture) {
            view.Reset();
            D3D11_TEXTURE2D_DESC d{};
            d.Width=image->width; d.Height=image->height;
            d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
            d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
            d.Usage=D3D11_USAGE_IMMUTABLE;
            d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA data{image->rgba.data(),image->width*4,0};
            ComPtr<ID3D11Texture2D> t;
            check(renderer.device->CreateTexture2D(&d,&data,&t));
            check(renderer.device->CreateShaderResourceView(t.Get(),nullptr,&view));
            picture = std::move(image);
        }
        return reinterpret_cast<ImTextureID>(view.Get());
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

struct Panel {
    HWND window;
    fs::path root;
    PanelRenderer renderer;
    Overlay lens;
    Studio studio;
    Settings settings;
    Status state;
    Preferences prefs;
    ViewMode mode=ViewMode::Free;
    int opacity=100;
    bool persistence=false, autoSave=false, showStats=true;
    bool canResume=false, resumeLocked=false;
    bool returnToWindow=false, returnLocked=false;
    bool resizeUi=false;
    bool streaming=true;
    std::shared_ptr<const Recipe> appliedReplay;
    std::string lastSaved, preferenceNotice;
    ULONGLONG noticeUntil=0, nextAffinityCheck=0;
    WindowSource selectedWindow;
    std::vector<WindowSource> choices;
    WindowState location = WindowState::Ready;
    Visual before, after, planTexture;
    Picture landscape;
    bool modelPage=false, editHud=false, drawing=false;
    unsigned hudIndex=0;
    ImVec2 dragOrigin{};
    ImFont* captionFont=nullptr;
    bool direct=false, waiting=false, finishing=false, close=false, extreme=false;
    int display=1;
    float zoomFactor=1;
#include "explorer_ui.hpp"
    ImVec2 offset{};
    ImFont *bold = nullptr, *title = nullptr;
    std::string warning;
    ULONGLONG launched = 0, actionsAfter = 0;
    explicit Panel(HWND panel, const fs::path& model = {}) : window(panel), root(projectRoot()), renderer(panel),
        lens(panel), studio(root,model.empty() ? root / "local/model/nvngx_dlssnr.dll" : model) {}

#ifdef LENS_UI_TEST
    fs::path testPreferencePath;
    ImVec2 featureToggles[3]{}, editorTop{}, editorBottom{};
    ImVec2 openPoint{},languagePoints[2]{},resetPoint{};
#endif
    const char* tr(const char* english,const char* french) const {
        return prefs.english ? english : french;
    }

    fs::path preferencePath() const {
#ifdef LENS_UI_TEST
        if (!testPreferencePath.empty()) return testPreferencePath;
#endif
        return root/"local/preferences-v3.txt";
    }

    void restorePreferences() {
        persistence=true;
        autoSave=false;
        try {
            auto path=preferencePath();
            if (path==root/"local/preferences-v3.txt" && !fs::exists(path)) {
                path=root/"local/preferences-v2.txt";
                if (!fs::exists(path)) path=root/"local/preferences-v1.txt";
            }
            prefs=Preferences::load(path);
            lastSaved=prefs.encode();
            autoSave=true;
        } catch (const std::exception&) {
            warning="Préférences illisibles. Enregistrer un profil pour remplacer le fichier.";
        }
        settings=prefs.current.settings;
        extreme=prefs.current.extended;
        mode=prefs.mode;
        // A frozen frame is temporary, including when reading older profiles.
        direct=true;
        showStats=prefs.stats;
        display=prefs.comparison;
        lens.restoreManual(prefs.manual);
    }

    void savePreferences(bool explicitSave=false) {
        if (!persistence || (!autoSave && !explicitSave)) return;
        try {
            auto next=prefs;
            next.current={settings,extreme};
            if (explicitSave) next.profiles[next.slot]=next.current;
            next.mode=mode;
            next.direct=true;
            next.stats=showStats;
            next.comparison=display;
            next.manual=lens.manualRect();
            const auto encoded=next.encode();
            if (explicitSave || encoded!=lastSaved) next.save(preferencePath());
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
        DragAcceptFiles(window,TRUE);
    }

    void request(Request req) {
        warning.clear();
        studio.update(settings,lens.view());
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
        canResume=false;
        location=WindowState::Ready;
        warning.clear();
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
            lens.open(mode==ViewMode::Track ? selectedWindow.handle : nullptr,mode==ViewMode::Free,streaming);
            if (lens.following()) follow();
            if (mode==ViewMode::Monitor) lens.fullscreen();
            lens.syncUnderlay();
            direct=true;
            waiting=true;
            canResume=false;
            launched=GetTickCount64();
            nextAffinityCheck=launched+1000;
            request(Task::Live);
        } catch (const std::exception& e) { warning=e.what(); }
    }
    void resumeLens() {
        if (!canResume || finishing) return;
        direct=true;
        startLens();
        if (!lens.active()) return;
        // Freezing closes the HWND capture. Keep the destination of the
        // next F shortcut even across a round trip through the laboratory.
        if (lens.full()) lens.setReturnMode(returnToWindow ? selectedWindow.handle : nullptr,returnLocked);
        if (resumeLocked!=lens.locked()) lens.lock(resumeLocked);
    }
    void stopLens(bool freeze=false,bool activate=true) {
        if (!lens.active()) return;
        mode=lens.full() ? ViewMode::Monitor : lens.following() ? ViewMode::Track : ViewMode::Free;
        canResume=freeze;
        resumeLocked=lens.locked();
        returnToWindow=lens.fromWindow();
        returnLocked=lens.wasLocked();
        // Queue the stop before hide() clears display affinity. Otherwise
        // a racing worker can discard the source of a pending freeze.
        Request action{freeze ? Task::Freeze : Task::CloseLive};
        action.previewPass=!explorer;
        request(std::move(action));
        lens.hide();
        finishing = true;
        waiting=false;
        if (freeze) { direct=false; display=1; offset={}; zoomFactor=1; }
        if (activate) {
            ShowWindow(window,SW_RESTORE);
            SetForegroundWindow(window);
        } else if (IsIconic(window)) ShowWindow(window,SW_SHOWNOACTIVATE);
    }
    void shortcut(WPARAM key) {
        if (!lens.active()) return;
        switch (Overlay::action(key)) {
        case 0: stopLens(); break;
        case 1: lens.lock(!lens.locked()); break;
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
            studio.update(settings,lens.view());
            break;
        case 3: if (lens.current(state)) stopLens(true); break;
        case 4:
        case 5:
            if (settings.effect && lens.passKeys()) {
                const int delta = Overlay::action(key)==4 ? 1 : -1;
                settings.livePasses=std::clamp(settings.livePasses+delta,1,maxLivePasses);
                studio.update(settings,lens.view());
            }
            break;
        case 6:
            if (lens.effectKey()) {
                settings.effect=!settings.effect;
                studio.update(settings,lens.view());
            }
            break;
        }
    }
    void tick() {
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
        if (state.replay!=appliedReplay) {
            appliedReplay=state.replay;
            if (explorer && appliedReplay) {
                explorerStages=appliedReplay->stages;
                settings.feedback=appliedReplay->feedback;
                settings.temporal=appliedReplay->temporal;
                settings.model=appliedReplay->model;
                const auto& m=settings.model;
                extreme=std::max({m.intensity,m.tone,m.structure})>1;
            }
        }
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
                    stopLens(false,false);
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
        studio.update(settings,lens.view());
    }

    void fileDialog(bool save) {
        wchar_t path[32768]{};
        if (save) swprintf_s(path,L"DLSS5IT-%ls-%03d-gain-%.2f.png",
                             prefs.english ? L"pass" : L"passe",state.step,settings.gain);
        OPENFILENAMEW dialog{};
        dialog.lStructSize=sizeof(dialog); dialog.hwndOwner=window;
        dialog.lpstrFilter=prefs.english ? L"PNG image\0*.png\0\0" : L"Image PNG\0*.png\0\0";
        dialog.lpstrTitle=save ? (prefs.english ? L"Export PNG" : L"Exporter un PNG")
                              : (prefs.english ? L"Open PNG" : L"Ouvrir un PNG");
        dialog.lpstrFile=path;
        dialog.nMaxFile=DWORD(std::size(path)); dialog.lpstrDefExt=L"png";
        dialog.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?0:OFN_FILEMUSTEXIST);
        const auto runs = root / "runs";
        if (save) dialog.lpstrInitialDir=runs.c_str();
        if (save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog)) {
            if (save && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
                warning="Le fichier existe déjà. Choisir un autre nom.";
                return;
            }
            request({save ? Task::Export : Task::Load,0,path});
            if (!save) { zoomFactor=1; offset={}; }
        }
    }

    void explorerDialog(bool load) {
        wchar_t path[32768]{};
        if (!load) swprintf_s(path,L"DLSS5IT-%ls-%03d.png",prefs.english ? L"sheet" : L"planche",state.latest);
        const auto folder=root/"runs";
        OPENFILENAMEW dialog{};
        dialog.lStructSize=sizeof(dialog);
        dialog.hwndOwner=window;
        dialog.lpstrInitialDir=folder.c_str();
        dialog.lpstrFilter=load ? L"DLSS5IT JSON\0*.png.json\0\0" : L"PNG\0*.png\0\0";
        dialog.lpstrTitle=load ? (prefs.english ? L"Replay recipe" : L"Rejouer la recette")
                               : (prefs.english ? L"Export sheet" : L"Exporter la planche");
        dialog.lpstrDefExt=load ? L"json" : L"png";
        dialog.lpstrFile=path;
        dialog.nMaxFile=DWORD(std::size(path));
        dialog.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(load ? OFN_FILEMUSTEXIST : 0);
        if (load ? GetOpenFileNameW(&dialog) : GetSaveFileNameW(&dialog))
            request({load ? Task::Replay : Task::ExportGallery,0,path});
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
    void level(const char* label,T& val,T lo,T hi,const char* format,float indent=95.f) {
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
        ui::DragScalar("##entry",type,&val,integral ? .3f : .005f,&lo,&hi,format,ImGuiSliderFlags_AlwaysClamp);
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
        if (direct) {
            ui::PushFont(title);
            ui::AlignTextToFramePadding();
            ui::TextColored(accent,"%s",tr("Live","Direct"));
            ui::PopFont();
            ui::SameLine(0,u(12));
            if (settings.effect)
                ui::TextColored(muted,"{%d %s}",settings.livePasses,
                                settings.livePasses==1 ? tr("pass","passe") : "passes");
            else ui::TextColored(muted,"{original}");
            ui::SameLine(0,u(14));
            ui::BeginDisabled(finishing || state.busy || state.running ||
                              (lens.active() ? !lens.current(state) : !state.original));
            if (button(tr("Explore →","Explorer →"),106,0,30)) openExplorer();
#ifdef LENS_UI_TEST
            liveExplorerPoint=explorerItemCenter();
#endif
            ui::EndDisabled();
            if (ui::IsItemHovered())
                ui::SetTooltip("%s",lens.active() ?
                    tr("Freeze this frame and compare passes.","Figer cette image et comparer les passes.") :
                    tr("Compare passes on a scene or PNG.","Comparer les passes sur une scène ou un PNG."));
        } else {
            ui::BeginDisabled(finishing || state.live || state.busy);
            if (button(tr("Back to live","Retour au direct"),158,1,39)) {
                if (state.running) request(Task::Stop);
                if (explorer) {
                    explorer=false;
                    releaseExplorer();
                }
                if (canResume) resumeLens();
                // Allow picking a new source if the tracked app closed.
                direct=true;
                if (!lens.active()) canResume=false;
            }
#ifdef LENS_UI_TEST
            backToLivePoint=explorerItemCenter();
#endif
            ui::EndDisabled();
            if (canResume && ui::IsItemHovered())
                ui::SetTooltip("%s",tr("Resume capture and clear the pass history.",
                                       "Reprendre la capture et effacer l’historique des passes."));
            if (explorer) {
                ui::SameLine(0,u(14));
                ui::PushFont(bold);
                ui::TextColored(accent,"%s",ui::GetWindowWidth()<u(1150) ? tr("Explorer","Explorateur") :
                    tr("Hallucination explorer","Explorateur d’hallucinations"));
                ui::PopFont();
            }
        }
        const float right=ui::GetWindowWidth()-u(124);
        const bool compact=ui::GetWindowWidth()<u(1080);
        const auto& m=settings.model;
        if (std::max({m.intensity,m.tone,m.structure})>1) {
            ui::SameLine(0,u(14));
            ui::AlignTextToFramePadding();
            ui::TextColored(warn,"%s",compact ? "> 1" : tr("Strength > 1","Forces > 1"));
            if (ui::IsItemHovered())
                ui::SetTooltip(tr("Intensity %.2f   ·   Tone %.2f   ·   Structure %.2f\nColors may clip.",
                                  "Intensité %.2f   ·   Tonalité %.2f   ·   Structure %.2f\nRisque de saturation."),
                    m.intensity,m.tone,m.structure);
        }
        if (!direct) {
            ui::SameLine(right-u(358));
            ui::BeginDisabled(finishing || state.running || state.live);
            ui::SetNextItemWidth(u(110));
            if (ui::BeginCombo("##sample",tr("Scenes","Scènes"))) {
                const char* demos[]{tr("Test pattern","Mire"),tr("Lake","Lac"),"Canal"};
                int i=0;
                for (auto* name : demos) {
                    if (ui::Selectable(name)) { request({Task::Demo,i}); offset={}; zoomFactor=1; }
                    ++i;
                }
                for (auto name : {"wesnoth","curiosity"}) {
                    const auto path=root/"local/corpus"/std::format("{}.png",name);
                    if (fs::exists(path) && ui::Selectable(name)) {
                        request({Task::Load,0,path}); offset={}; zoomFactor=1;
                    }
                }
                ui::EndCombo();
            }
            ui::SameLine();
            if (button(tr("Open PNG","Ouvrir PNG"),116,0,30)) fileDialog(false);
            ui::SameLine();
            if (explorer) {
                if (button(tr("← Series","← Série"),116,0,30)) {
                    if (state.exploring) request(Task::Reset);
                    explorer=modelPage=false;
                    releaseExplorer();
                }
#ifdef LENS_UI_TEST
                leaveExplorerPoint=explorerItemCenter();
#endif
            } else {
                if (button(tr("Export","Exporter"),116,0,30)) fileDialog(true);
                if (ui::IsItemHovered()) ui::SetTooltip("%s",tr("Save a PNG and its settings in a separate .png.json file.",
                                                                "Enregistrer le PNG et ses réglages dans un fichier .png.json."));
            }
            ui::EndDisabled();
        } else {
            ui::SameLine(right-u(459));
            toggle(tr("Statistics","Statistiques"),showStats,nullptr,152);
            ui::SameLine(right-u(282));
            ui::AlignTextToFramePadding();
            ui::TextColored(muted,"%s",tr("Emergency stop","Arrêt d’urgence")); ui::SameLine(0,u(14));
            ui::TextColored(warn,"Ctrl + Alt + X");
        }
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
        if (toggle(tr("HUD protection","Protection du HUD"),settings.protectHud,
            tr("Keep the original pixels in selected areas.\nThe top strip is protected by default.",
               "Restituer les pixels de la source dans les zones choisies.\nPar défaut, le bandeau supérieur est protégé.")))
            editHud=settings.protectHud;
        if (!settings.protectHud) { editHud=drawing=false; return; }
        if (button(editHud ? tr("Done editing","Terminer le tracé") :
                   std::format("{}  ·  {}",tr("Edit regions","Modifier les zones"),settings.hudCount).c_str(),
                   -1,editHud?2:0,30))
            editHud=!editHud;
        if (!editHud) return;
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
        if (button(tr("Remove","Retirer"),-1,0,29)) {
            for (unsigned i=hudIndex+1;i<settings.hudCount;++i) settings.hud[i-1]=settings.hud[i];
            settings.hud[--settings.hudCount]={};
            hudIndex=std::min(hudIndex,settings.hudCount-1);
        }
        ui::EndDisabled();
        ui::PushFont(captionFont);
        ui::TextWrapped(tr("Drag in the preview to draw region %u.","Glisser dans l’aperçu pour tracer la zone %u."),hudIndex+1);
        ui::PopFont();
        auto& box=settings.hud[hudIndex];
        if (button(tr("Top","Haut"),66,0,27)) box={0,0,1,.12f};
        ui::SameLine();
        if (button(tr("Bottom","Bas"),72,0,27)) box={0,.83f,1,1};
        ui::SameLine();
        if (button(tr("Left","Gauche"),71,0,27)) box={0,0,.2f,1};
        ui::SameLine();
        if (button(tr("Right","Droite"),-1,0,27)) box={.8f,0,1,1};
        ui::PopID();
    }

    void canvas(float height) {
        auto* d=ui::GetWindowDrawList();
        const auto start=ui::GetCursorScreenPos();
        const ImVec2 size{ui::GetContentRegionAvail().x, std::max(height,u(105))};
        const ImVec2 end{start.x+size.x, start.y+size.y};
        d->AddRectFilled(start,end,IM_COL32(6,7,9,255));
        ui::InvisibleButton("##canvas",size,ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight);
        Picture img=state.image;
        if (!img || direct != state.live) return;
        const bool compare=!direct && display==1 && state.step>0 && state.original;
        const bool original=!direct && (display==0 || !state.step);
        auto& io=ui::GetIO();
        if (!direct && ui::IsItemHovered() && io.MouseWheel) {
            const float was=zoomFactor;
            zoomFactor=std::clamp(was*std::pow(1.18f,io.MouseWheel),1.f,16.f);
            offset.x+=(io.MousePos.x-start.x-size.x*.5f-offset.x)*(1.f-zoomFactor/was);
            offset.y+=(io.MousePos.y-start.y-size.y*.5f-offset.y)*(1.f-zoomFactor/was);
        }
        if (!direct && ui::IsItemActive() && ui::IsMouseDragging(ImGuiMouseButton_Right)) {
            offset.x+=io.MouseDelta.x; offset.y+=io.MouseDelta.y;
        }
        const float ratio=std::min(size.x/img->width,size.y/img->height)*(direct ? 1.f : zoomFactor);
        const ImVec2 extent{img->width*ratio,img->height*ratio};
        const float dx=std::max(0.f,(extent.x-size.x)*.5f), dy=std::max(0.f,(extent.y-size.y)*.5f);
        if (!direct) {
            offset.x=std::clamp(offset.x,-dx,dx);
            offset.y=std::clamp(offset.y,-dy,dy);
        }
        ImVec2 a{start.x+(size.x-extent.x)*.5f,start.y+(size.y-extent.y)*.5f};
        if (!direct) { a.x+=offset.x; a.y+=offset.y; }
        const ImVec2 b{a.x+extent.x,a.y+extent.y};
        const float left=std::max(start.x,a.x), right=std::min(end.x,b.x);
        d->PushClipRect(start,end,true);
        d->AddImage(original ? before.get(renderer,state.original) : after.get(renderer,img),a,b);
        if (compare) {
            if (ui::IsItemHovered()) ui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            if (ui::IsItemActive() && ui::IsMouseDown(ImGuiMouseButton_Left))
                settings.split=std::clamp((io.MousePos.x-left)/(right-left),.01f,.99f);
            const float cut=left+(right-left)*settings.split;
            d->PushClipRect(start,{cut,end.y},true);
            d->AddImage(before.get(renderer,state.original),a,b);
            d->PopClipRect();
            const auto white=IM_COL32(255,255,255,240);
            d->AddLine({cut,std::max(start.y,a.y)},{cut,std::min(end.y,b.y)},white,u(2));
            const float cy=start.y+size.y*.5f;
            d->AddCircleFilled({cut,cy},u(15),white,32);
            for (float sign : {-1.f,1.f})
                d->AddTriangleFilled({cut+sign*u(9),cy},{cut+sign*u(3),cy-u(5)},
                                      {cut+sign*u(3),cy+u(5)},ui::GetColorU32(dark));
        }
        auto tag=[&](std::string value,bool onRight) {
            const auto w=ui::CalcTextSize(value.c_str()).x;
            const ImVec2 p{onRight ? end.x-u(29)-w : start.x+u(12),start.y+u(12)};
            d->AddRectFilled(p,{p.x+w+u(17),p.y+u(27)},IM_COL32(20,21,26,220));
            d->AddText({p.x+u(8),p.y+u(4)},ui::GetColorU32(ink),value.c_str());
        };
        if (direct && settings.effect && settings.protectHud && editHud) hudEditor(d,a,b);
        else if (direct) tag(settings.liveLoop ? state.loopPaused ? tr("Loop paused","Boucle en pause")
                                             : tr("Live loop","Boucle en direct") : tr("Preview","Aperçu"),false);
        if (compare || original) tag("Original",false);
        if (!direct && !original) tag(std::format("{} {:02}",tr("Pass","Passe"),state.step),true);
        d->PopClipRect();
    }

    void laboratory() {
        if (explorer) {
            explorerPanel();
            return;
        }
        const char* names[]{tr("Before","Avant"),tr("Compare","Comparer"),tr("After","Après")};
        int index=0;
        for (auto label : names) {
            if (button(label,index==1 ? 103.f : 78.f,display==index ? 2 : 0,30)) display=index;
            ++index;
            ui::SameLine();
        }
        ui::BeginDisabled(state.running || state.busy);
        if (button(tr("Explore →","Explorer →"),106,0,30)) openExplorer();
#ifdef LENS_UI_TEST
        explorerPoint=explorerItemCenter();
#endif
        ui::EndDisabled();
        if (ui::IsItemHovered())
            ui::SetTooltip("%s",tr("Compare five checkpoints from this source image.",
                                   "Comparer cinq jalons à partir de cette image source."));
        ui::SameLine();
        ui::SetCursorPosX(ui::GetWindowWidth()-u(93));
        if (button(std::format("{:.0f} %##zoom",zoomFactor*100).c_str(),92,0,30)) {
            offset={}; zoomFactor=1;
        }
        if (ui::IsItemHovered()) ui::SetTooltip("%s",tr("Scroll to zoom and right-drag to pan.\nClick here to fit the image.",
                                                        "Molette pour zoomer, clic droit pour déplacer.\nCliquer ici pour recadrer."));
        canvas(ui::GetContentRegionAvail().y-u(108));
        ui::AlignTextToFramePadding();
        ui::TextColored(muted,"%s  %02d / %02d",tr("Pass","Passe"),state.step,state.latest);
        ui::SameLine();
        ui::BeginDisabled(!state.latest || state.running);
        if (button("0",36,0,29)) request({Task::Review,0});
        ui::SameLine();
        int chosen=std::max(1,state.step);
        ui::SetNextItemWidth(-1);
        if (ui::SliderInt("##history",&chosen,std::max(1,state.oldest),std::max(1,state.latest),
                          state.latest ? "%d" : tr("History","Historique"),ImGuiSliderFlags_AlwaysClamp))
            request({Task::Review,chosen});
        ui::EndDisabled();
        const float unit=(avail()-32)/5;
        if (state.running) {
            if (button("Pause",unit*1.35f,1,39)) request(Task::Stop);
        } else if (button(state.latest && state.latest<settings.count ? tr("Resume","Reprendre") : tr("Run","Lancer"),unit*1.35f,1,39))
            request(Task::Run);
        ui::SameLine();
        ui::BeginDisabled(state.running);
        if (button(tr("+ 1 pass","+ 1 passe"),unit,0,39)) request(Task::Step);
        ui::SameLine();
        if (button(tr("Loop","Boucle"),unit*.87f,0,39)) request(Task::Loop);
        ui::SameLine();
        if (button(tr("Restart","Relancer"),unit,0,39)) request(Task::Restart);
        ui::EndDisabled();
        ui::SameLine();
        if (button(tr("Clear","Effacer"),-1,0,39)) request(Task::Reset);
        ui::PushFont(captionFont);
        caption(tr("Wheel to zoom  ·  Right-drag to pan  ·  Drag to compare",
                   "Zoom à la molette  ·  Déplacer au clic droit  ·  Glisser pour comparer"));
        ui::PopFont();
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

    // The preview is illustrative. Only the optional HUD editor takes input.
    void instructions() {
        auto box=lens.manualRect();
        MONITORINFO info{}; info.cbSize=sizeof(info);
        if (!GetMonitorInfoW(MonitorFromRect(&box,MONITOR_DEFAULTTONEAREST),&info)) return;
        const auto& screen=info.rcMonitor;
        const LONG width=screen.right-screen.left, height=screen.bottom-screen.top;
        const LONG w=box.right-box.left, h=box.bottom-box.top;
        if (w<=0 || h<=0 || w>width || h>height) return;
        const bool editing=settings.effect && settings.protectHud && editHud;
        const bool free=mode==ViewMode::Free;
        const auto room=ui::GetContentRegionAvail();
        const float k=std::min(room.x/width,std::max(room.y-u(69),u(115))/height);
        const ImVec2 size{width*k,height*k};
        const auto origin=ui::GetCursorScreenPos();
        const float dx=std::max(0.f,(room.x-size.x)*.5f);
        const float dy=std::max(0.f,(room.y-u(69)-size.y)*.5f);
        const ImVec2 start{origin.x+dx,origin.y+dy},end{start.x+size.x,start.y+size.y};
        auto* d=ui::GetWindowDrawList();
        if (!landscape) landscape=std::make_shared<Image>(placementLandscape());
        // Frame the placement example like a figure. The actual live canvas
        // and the HUD editing rectangle keep their full pixel area.
        d->AddRectFilled(origin,{origin.x+room.x,end.y+dy},ui::GetColorU32(dark));
        d->AddImage(planTexture.get(renderer,landscape),start,end);
        const auto frame=ui::GetColorU32(muted);
        dashes(d,origin.x,origin.x+room.x,origin.y,muted);
        dashes(d,origin.x,origin.x+room.x,end.y+dy-u(1),muted);
        for (const float x : {origin.x,origin.x+room.x-u(1)})
            for (float y=origin.y;y<end.y+dy;y+=u(5))
                d->AddRectFilled({x,y},{x+u(1),std::min(end.y+dy,y+u(3))},frame);
        ui::SetCursorScreenPos(start);
        if (editing) {
            ui::BeginDisabled(finishing);
            ui::InvisibleButton("##hud-preview",size);
            hudEditor(d,start,end);
            ui::EndDisabled();
        } else if (free || mode==ViewMode::Track) {
            const ImVec2 a{start.x+size.x*.19f,start.y+size.y*.18f};
            const ImVec2 b{end.x-size.x*.19f,end.y-size.y*.18f};
            const float bar=std::min(u(21),size.y*.085f);
            d->AddRectFilled(a,{b.x,a.y+bar},IM_COL32(11,14,16,240));
            const float pixel=std::round(bar*.25f),y=a.y+std::round((bar-pixel)*.5f);
            float x=a.x+pixel*2;
            for (const auto color : {accent,violet,cyan}) {
                d->AddRectFilled({x,y},{x+pixel,y+pixel},ui::GetColorU32(color));
                x+=pixel*2;
            }
            d->AddRect(a,b,ui::GetColorU32(accent),0,0,u(1.7f));
        }
        ui::SetCursorScreenPos({origin.x,end.y+dy+u(11)});
        ui::PushFont(bold);
        ui::TextColored(cyan,"%s",editing ? tr("PROTECTED AREAS","ZONES PROTÉGÉES") :
                            free ? tr("TRANSPARENT WINDOW","FENÊTRE TRANSPARENTE") :
                            mode==ViewMode::Track ? tr("WINDOW TRACKING","SUIVI DE FENÊTRE") :
                            tr("ENTIRE MONITOR","MONITEUR ENTIER"));
        ui::PopFont();
        ui::PushFont(captionFont);
        ui::PushStyleColor(ImGuiCol_Text,muted);
        ui::TextWrapped("%s",
            editing ? tr("Drag to draw an area. Fine-tune it in the live preview.",
                         "Glisser pour tracer une zone. Ajuster sur l’image réelle après ouverture.") :
            free ? tr("Drag the title bar to move the window over a game, photo or video. Drag its edges to resize it.",
                      "Fais glisser la barre de titre sur un jeu, une photo ou une vidéo. Tire sur les bords pour ajuster la taille.") :
            mode==ViewMode::Track ?
            tr("The overlay follows the selected window and pauses when it moves to the background.",
               "Le cadre suit la fenêtre choisie et se met en pause si elle passe au second plan.") :
            tr("The panel minimizes when you start. Press Ctrl + Alt + L to show the settings.",
               "Le panneau se réduit à l’ouverture. Ctrl + Alt + L rappelle les réglages."));
        ui::PopStyleColor();
        ui::PopFont();
    }

    void statistics() {
        ui::PushFont(captionFont);
        ui::Text(tr("%.1f fps  ·  GPU %.2f ms  ·  p95 %.2f ms  ·  After capture %.2f ms",
                    "%.1f i/s  ·  GPU %.2f ms  ·  p95 %.2f ms  ·  Après capture %.2f ms"),
                 state.fps,state.gpuMs,state.p95,state.postAcquireMs);
        if (ui::IsItemHovered())
            ui::SetTooltip(tr("Time from frame acquisition to the presentation call.\n"
                              "Excludes source, compositor and display latency. Frame age %+.1f ms.",
                              "Après capture : de l’acquisition à l’appel de présentation.\n"
                              "Hors délai de la source, du compositeur et de l’écran. Âge de l’image %+.1f ms."),state.age);
        ui::TextColored(muted,tr("%llu unique  ·  %llu dropped  ·  %u MiB VRAM  ·  %u MiB RAM",
                                 "%llu distinctes  ·  %llu écartées  ·  %u Mio VRAM  ·  %u Mio RAM"),
                        state.distinct,state.dropped,state.vram,state.ram);
        if (ui::IsItemHovered())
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
        auto key=[&](const char* chord,const char* action,bool available=true) {
            const float x=ui::GetCursorPosX();
            const float width=ui::CalcTextSize(prefix).x+ui::CalcTextSize(x>half-1 ? pages : "L").x;
            ui::TextColored(available ? ink : muted,"%s%s",prefix,chord);
            ui::SameLine(x+width+u(16));
            ui::TextColored(muted,"%s",available ? action : tr("Unavailable","Indisponible"));
        };
        const bool tracking=mode==ViewMode::Track;
        key("L",tracking || mode==ViewMode::Monitor ? tr("Panel","Panneau") : tr("Lock","Verrouiller"));
        ui::SameLine(half);
        key(pages,"Passes",!lens.active() || lens.passKeys());
        key("C",tr("Freeze","Figer"));
        ui::SameLine(half);
        key("E",tr("Effect","Effet"),!lens.active() || lens.effectKey());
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
        const float height=std::max(u(110),ui::GetContentRegionAvail().y-u(stats ? 213.f : 151.f));
        if (ready && state.image) canvas(height);
        else {
            ui::BeginChild("##how",{0,height},ImGuiChildFlags_AlwaysUseWindowPadding);
            if (active && streaming && !tracking && lens.suspended()) {
                heading(lens.view().target ? tr("No frames from source","Source sans image") :
                                             tr("Waiting for a window","En attente d’une fenêtre"));
                ui::TextWrapped("%s",
                    tr("Place the transparent window over a game, photo or video. Processing starts automatically.",
                       "Place la fenêtre transparente sur un jeu, une photo ou une vidéo. Le traitement démarre automatiquement."));
            } else if (active) {
                heading(tracking ? tr("Window tracking","Suivi de fenêtre") : tr("Capturing","Capture en cours"));
                ui::TextWrapped("%s",tracking ? followStatus() : uiMessage(state.message,prefs.english).c_str());
            } else instructions();
            ui::EndChild();
        }
        if (stats) statistics();
        space(1);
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
            ui::BeginDisabled(GetTickCount64()<actionsAfter);
            ui::BeginDisabled(!ready && !tracking);
            if (button(tracking ? tr("Play","Jouer") :
                       full ? tr("Hide","Masquer") : tr("Lock","Verrouiller"),size,1,39)) lens.lock(true);
            ui::SameLine();
            if (button(full ? tr("Back","Retour") : tr("Full screen","Plein écran"),size,0,39)) shortcut(712);
            ui::EndDisabled();
            ui::SameLine();
            ui::BeginDisabled(!ready);
            if (button(tr("Freeze frame","Figer l’image"),size,0,39)) stopLens(true);
            ui::EndDisabled();
            ui::SameLine();
            if (button(tr("Stop","Arrêter"),-1,0,39)) stopLens();
            ui::EndDisabled();
        }
        ui::EndDisabled();
        space(1);
        ui::PushFont(captionFont);
        shortcuts();
        ui::PopFont();
    }

    void resetSettings() {
        // Stop the series before changing the model. Task::Reset would also
        // discard the Lab history, which belongs to the separate Clear action.
        if (!direct && state.running) studio.send(Task::Stop);
        settings=Settings{};
        extreme=editHud=drawing=false;
        hudIndex=0;
        opacity=100;
        showStats=true;
        lens.preferDirect=true;
        display=1;
        zoomFactor=1;
        offset={};
        resetExplorer();
        studio.update(settings,lens.view());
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

    void resolution() {
        slider(tr("Scale","Échelle"),settings.scale,.125f,1.f,"%.3f ×");
        const float width=(avail()-24)/4;
        auto preset=[&](float value,const char* label) {
            if (value>1.f/3) ui::SameLine();
            if (button(label,value==1 ? -1.f : width,std::abs(settings.scale-value)<.00001f ? 2 : 0,28))
                settings.scale=value;
            if (ui::IsItemHovered()) {
                const auto axis=[&](unsigned n) { return std::clamp(std::lround(n*value),64L,8192L); };
                if (state.live && state.presentedWidth && state.presentedHeight)
                    ui::SetTooltip(tr("Processing at %ld × %ld px","Calcul en %ld × %ld px"),
                                   axis(state.presentedWidth),axis(state.presentedHeight));
                else ui::SetTooltip(tr("Processing scale %.2f%%","Échelle de calcul %.2f %%"),100*value);
            }
        };
        preset(1.f/3,tr("33%","33 %")); preset(.5f,tr("50%","50 %"));
        preset(2.f/3,tr("67%","67 %")); preset(1,tr("100%","100 %"));
    }

    void controls() {
        auto& m=settings.model;
        const float half=(avail()-8)*.5f;
        ui::PushFont(bold);
        const auto* mainLabel=direct ? tr("Rendering","Rendu") :
                              explorer ? tr("Explorer","Explorateur") : tr("Series","Série");
        if (button(mainLabel,half,modelPage ? 0 : 2,35)) modelPage=false;
        ui::SameLine();
        if (button(tr("Model","Modèle"),-1,modelPage ? 2 : 0,35)) modelPage=true;
        ui::PopFont();
        auto group=[&](const char* label) {
            space(4);
            ui::PushFont(bold);
            ui::TextColored(cyan,"%s",label);
            const auto corner=ui::GetItemRectMax();
            dashes(ui::GetWindowDrawList(),corner.x+u(10),
                   ui::GetCursorScreenPos().x+ui::GetContentRegionAvail().x,
                   corner.y-ui::GetFontSize()*.5f,rail);
            ui::PopFont();
        };
        if (!direct && explorer && !modelPage) { explorerControls(group); return; }
        auto presets=[&](int& count) {
            const float size=(avail()-32.f)/5.f;
            for (const int n : {1,3,5,10,20}) {
                if (n!=1) ui::SameLine();
                if (button(std::format("{}×",n).c_str(),n==20 ? -1.f : size,count==n ? 2 : 0,29)) count=n;
            }
        };
        space(1);
        if (!modelPage && direct) {
            ui::BeginDisabled(lens.active() || finishing);
            toggle(tr("Remote desktop","Bureau à distance"),streaming,
                   tr("Keep DLSS5IT visible in Moonlight, Parsec and screen sharing.\n"
                      "Processes one app at a time. Turn off to process the entire desktop locally.",
                      "Garder DLSS5IT visible dans Moonlight, Parsec et les partages d’écran.\n"
                      "Une application à la fois. Désactiver pour traiter le bureau complet en local."));
            ui::EndDisabled();
            ui::BeginDisabled(!streaming && mode!=ViewMode::Track);
            toggle(tr("Prefer direct GPU input","Priorité au GPU direct"),lens.preferDirect,
                   tr("Read a shared texture from compatible apps. Other sources use Windows capture.",
                      "Lire la texture partagée des applications compatibles. Les autres utilisent la capture Windows."));
            ui::EndDisabled();
            toggle(tr("Neural rendering","Traitement neuronal"),settings.effect,
                   tr("Turn off to see the original source.  Ctrl + Alt + E",
                      "Désactiver pour afficher la source brute.  Ctrl + Alt + E"));
            ui::BeginDisabled(!settings.effect);
            level("Passes",settings.livePasses,1,maxLivePasses,"%d");
            presets(settings.livePasses);
            if (settings.livePasses>=10) {
                ui::PushFont(captionFont);
                ui::TextColored(warn,tr("Frame rate may drop significantly.","Le débit peut fortement baisser."));
                ui::PopFont();
            }
            resolution();
            group(tr("MOTION AND HUD","MOUVEMENT ET INTERFACE"));
#ifndef LENS_OPTICAL
            ui::BeginDisabled(!settings.optical);
#endif
            toggle("NVIDIA Optical Flow",settings.optical,
#ifdef LENS_OPTICAL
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
            group(tr("DISPLAY AND LOOP","AFFICHAGE ET BOUCLE"));
            toggle(tr("Compare before and after","Comparaison avant / après"),settings.compareLive);
            if (settings.compareLive) slider(tr("Split","Séparation"),settings.split,0,1);
            toggle(tr("Live loop","Boucle en direct"),settings.liveLoop,
                   tr("Feed the previous output back into the current frame.",
                      "Réinjecter la sortie précédente dans la capture en cours."));
            if (settings.liveLoop) {
                slider("Feedback",settings.liveBeta,0,1);
                level(tr("Rate","Cadence"),settings.hz,1,60,tr("%d/s","%d / s"));
                ui::BeginDisabled(!lens.current(state));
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
        } else if (!modelPage) {
            level("Passes",settings.count,1,100,"%d");
            presets(settings.count);
            level(tr("Rate","Cadence"),settings.hz,1,60,tr("%d/s","%d / s"));
            slider("Feedback",settings.feedback,0,1);
            ui::PushFont(captionFont);
            caption(tr("0   Original image on every pass","0   Original à chaque passe"));
            caption(tr("1   Full output of the previous pass","1   Sortie précédente intégrale"));
            ui::PopFont();
            group(tr("HISTORY","HISTORIQUE"));
            toggle(tr("Temporal history","Historique temporel"),settings.temporal);
            slider(tr("Output gain","Gain externe"),settings.gain,0.f,4.f,"%.2f ×");
        } else {
            ui::BeginDisabled((direct && !settings.effect) || (explorer && (state.running || state.busy)));
            const float high=extreme ? 10.f : 1.f;
            slider(tr("Intensity","Intensité"),m.intensity,0,high);
            slider(tr("Tone","Tonalité"),m.tone,0,high);
            slider("Structure",m.structure,0,high);
            ui::AlignTextToFramePadding();
            ui::TextUnformatted("Style");
            ui::SameLine(u(115));
            ui::SetNextItemWidth(-1);
            ui::Combo("##style",&m.style,"Style 0\0Style 1\0Style 2\0");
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
            const bool multi=direct && settings.livePasses>1 && !settings.liveLoop;
            toggle(multi ? tr("History between passes","Historique entre les passes") :
                           tr("Temporal history","Historique temporel"),settings.temporal,
                   direct && settings.optical ?
                   tr("Optical Flow retains history for the first pass.",
                      "Le guidage optique conserve son historique sur la première passe.") :
                   tr("Preserve the model’s internal state between evaluations.",
                      "Garder l’état interne du modèle entre les évaluations."));
            if (direct) {
                ui::BeginDisabled(!settings.temporal || multi || settings.optical);
                toggle(tr("Standard motion estimation","Estimation standard"),settings.motion,
                       tr("Use 16 px blocks to estimate motion. Enable history with\na single pass or a live loop. Optical Flow takes priority.",
                          "Guidage par blocs de 16 px. Activer l’historique à une passe\nou en boucle. Optical Flow est prioritaire."));
                ui::EndDisabled();
                if (settings.optical)
                    caption(tr("Optical Flow guides the first pass.","Optical Flow guide la première passe."));
            }
            if (!direct && explorer) {
                slider("Feedback",settings.feedback,0,1);
                ui::EndDisabled();
                return;
            }
            group(tr("OUTPUT","SORTIE"));
            slider(tr("Output gain","Gain externe"),settings.gain,0.f,4.f,"%.2f ×");
            ui::PushFont(captionFont);
            caption(tr("Gain applies after the final pass.","Le gain agit après la dernière passe."));
            ui::PopFont();
            ui::EndDisabled();
        }
        group(tr("LOCAL PROFILES","PROFILS LOCAUX"));
        profileControls();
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
        if (direct) live();
        else {
            ui::BeginDisabled(state.live || finishing || !state.original);
            laboratory();
            ui::EndDisabled();
        }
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
            ui::SetTooltip("%s",tr("Restore rendering, model and display defaults. This pauses a running series.\n"
                                   "Keeps your capture mode, pass history, language and saved profiles.",
                                   "Rétablir les réglages de rendu, du modèle et de l’affichage. La série en cours se met en pause.\n"
                                   "Le mode de capture, l’historique des passes, la langue et les profils sont conservés."));
        ui::EndDisabled();
        ui::EndChild();
        ui::Separator();
        const auto& err=warning.empty()?state.error:warning;
        if (!err.empty()) {
            const auto message=uiMessage(err,prefs.english);
            ui::TextColored(warn,"%s",message.c_str());
            if (ui::IsItemHovered()) ui::SetTooltip("%s",message.c_str());
        } else {
            if (GetTickCount64()<noticeUntil) ui::TextColored(cyan,"%s",uiMessage(preferenceNotice,prefs.english).c_str());
            else if (state.live && state.passesDone)
                ui::TextColored(accent,"%s  %d / %d",tr("Processing","Calcul"),state.passesDone,state.passesTarget);
            else if (state.live && state.firstFrame && state.livePasses)
                ui::TextColored(cyan,"%s  ·  %d %s",tr("Live","Direct"),state.livePasses,
                                state.livePasses==1 ? tr("pass","passe") : "passes");
            else ui::TextColored(cyan,"%s",direct&&!state.live ? tr("Ready","En attente")
                                                               : uiMessage(state.message,prefs.english).c_str());
            ui::SameLine(0,u(22));
            if (direct && !state.live) {
                caption(tr("SDR    ·    Capture on demand","SDR    ·    Capture à l’ouverture"));
            } else if (state.live && state.firstFrame) {
                ui::TextColored(state.directGpu ? accent : muted,"%s",state.directGpu ?
                                tr("Direct GPU","GPU direct") : tr("Windows capture","Capture Windows"));
                ui::SameLine(0,u(18));
                ui::Text("%s  %u × %u    ·    %s  %u × %u",tr("Render","Calcul"),state.width,state.height,
                         tr("Display","Affichage"),state.presentedWidth,state.presentedHeight);
                if (showStats) {
                    ui::SameLine(0,u(24));
                    ui::TextColored(muted,"%s %.2f ms",tr("Total NR","NR total"),state.ms);
                }
            } else if (state.live) {
                caption(tr("Waiting for a frame","En attente d’image"));
            } else {
                const auto x=ui::GetCursorScreenPos();
                ui::PushClipRect(x,{ui::GetWindowWidth()-u(465),x.y+u(25)},true);
                const auto* name=state.source=="Mire" ? tr("Test pattern","Mire") :
                                 state.source=="Lac" ? tr("Lake","Lac") : state.source.c_str();
                ui::Text("%u × %u    ·    %s",state.width,state.height,name);
                ui::PopClipRect();
                ui::SameLine(ui::GetWindowWidth()-u(435));
                ui::TextColored(muted,"D3D12    ·    NR %.2f ms    ·    VRAM %u %s",state.ms,state.vram,tr("MiB","Mio"));
            }
        }
        ui::End();
    }
};

LRESULT CALLBACK events(HWND window, UINT msg, WPARAM w, LPARAM l) {
    auto* p=reinterpret_cast<Panel*>(GetWindowLongPtrW(window,GWLP_USERDATA));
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
        if (p) p->studio.update(p->settings,p->lens.view());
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
            p->studio.update(p->settings,p->lens.view());
        }
        return 0;
    case WM_DROPFILES: {
        auto drop=reinterpret_cast<HDROP>(w);
        wchar_t path[32768]{};
        if (p && !p->direct && !p->finishing && !p->state.running &&
            DragQueryFileW(drop,0,path,DWORD(std::size(path)))) {
            p->offset={}; p->zoomFactor=1;
            const bool recipe=p->explorer && !_wcsicmp(fs::path(path).extension().c_str(),L".json");
            p->request({recipe ? Task::Replay : Task::Load,0,path});
        }
        DragFinish(drop);
        return 0;
    }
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
#include "gpu_source_test.hpp"
#include "stream_test.hpp"
#include "benchmark.hpp"
#include "features_test.hpp"
#include "design_test.hpp"
#include "explorer_smoke.hpp"
#include "source_test.hpp"
#include "interaction_test.hpp"
#include "failure_smoke.hpp"
#include "profile_smoke.hpp"
#include "soak.hpp"
#endif

int run(HINSTANCE instance, std::wstring_view mode) {
#ifdef LENS_UI_TEST
    if (mode==L"--peer-fixture" || mode==L"--peer-abort") return runPeerFixture(instance);
#endif
    auto hwnd=createPanel(instance);
    IMGUI_CHECKVERSION();
    ui::CreateContext();
    std::string error;
    {
        fs::path testModel;
#ifdef LENS_UI_TEST
        if (mode==L"--missing-test" || mode==L"--variant-test")
            testModel=projectRoot()/"local/model-test"/(mode==L"--missing-test" ? "missing" : "variant")/"nvngx_dlssnr.dll";
#endif
        Panel p(hwnd,testModel);
        p.init();
        if (mode.empty() || mode==L"--direct") p.restorePreferences();
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(&p));
        ShowWindow(hwnd,SW_SHOWNORMAL);
        ShowWindow(hwnd,SW_SHOW);
        if (mode==L"--demo") p.request(Task::Run);
        if (mode==L"--direct") p.direct=true;
#ifdef LENS_UI_TEST
        // Existing capture benchmarks explicitly exercise local monitor capture.
        if (mode.starts_with(L"--") && mode!=L"--direct" && mode!=L"--stream-test" && mode!=L"--design-test")
            p.streaming=false;
        std::unique_ptr<StreamTest> streamTest;
        std::unique_ptr<GpuSourceTest> gpuTest;
        if (mode==L"--gpu-source-test") gpuTest=std::make_unique<GpuSourceTest>(p);
        if (mode==L"--stream-test") streamTest=std::make_unique<StreamTest>(p);
        std::unique_ptr<Smoke> test;
        std::unique_ptr<WindowSmoke> windowTest;
        std::unique_ptr<FreeVisibility> freeVisibility;
        if (mode==L"--free-visibility-test") freeVisibility=std::make_unique<FreeVisibility>(p);
        std::unique_ptr<PeerSmoke> peerTest;
        std::unique_ptr<Benchmark> bench;
        std::unique_ptr<FeaturesTest> features;
        std::unique_ptr<DesignTest> design;
        if (mode==L"--design-test") design=std::make_unique<DesignTest>(p);
        std::unique_ptr<ExplorerTest> explorerTest;
        if (mode==L"--explorer-test") explorerTest=std::make_unique<ExplorerTest>(p);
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
                p.tick();
                const bool visible=!IsIconic(hwnd);
                if (visible) {
                    ImGui_ImplDX11_NewFrame();
                    ImGui_ImplWin32_NewFrame();
#ifdef LENS_UI_TEST
                    if (design) design->input(p);
                    if (explorerTest) explorerTest->input(p);
                    if (freeVisibility) freeVisibility->input(p);
                    if (streamTest) streamTest->input(p);
#endif
                    ui::NewFrame();
                    p.draw();
                    ui::Render();
                    p.renderer.render(hwnd);
#ifdef LENS_UI_TEST
                    if (design) design->check(p);
                    if (explorerTest) explorerTest->check(p);
#endif
                }
#ifdef LENS_UI_TEST
                if (test) test->poll(p);
                if (windowTest) windowTest->poll(p);
                if (freeVisibility) freeVisibility->poll(p);
                if (streamTest) streamTest->poll(p);
                if (gpuTest) gpuTest->poll(p);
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
        if (std::wstring_view(args).starts_with(L"--")) {
            std::ofstream(projectRoot()/"local/ui-test.log",std::ios::app)<<"FAIL "<<e.what()<<'\n';
        } else {
            wchar_t message[2048]{};
            bool english=true;
            try { english=Preferences::load(projectRoot()/"local/preferences-v3.txt").english; }
            catch (const std::exception&) {} // Use English if preferences are unavailable.
            const auto error=uiMessage(e.what(),english);
            MultiByteToWideChar(CP_UTF8,0,error.c_str(),-1,message,int(std::size(message)));
            MessageBoxW(nullptr,message,L"DLSS5IT",MB_OK|MB_ICONERROR);
        }
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return result;
}
