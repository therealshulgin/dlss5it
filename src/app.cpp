#include "overlay.hpp"
#include "preferences.hpp"
#include "window_source.hpp"
#ifdef LENS_UI_TEST
#include "presenter.hpp"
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
constexpr ImVec4 ink{.945f,.95f,.97f,1}, muted{.65f,.69f,.75f,1};
constexpr ImVec4 accent{1.f,.57f,.39f,1}, dark{.066f,.074f,.09f,1};
constexpr ImVec4 surface{.113f,.124f,.146f,1}, grey{.19f,.205f,.238f,1};
constexpr ImVec4 hot{.27f,.292f,.33f,1}, selected{.28f,.18f,.155f,1};
constexpr ImVec4 green{.45f,.86f,.69f,1};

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
    // Only the laboratory's own render target is read for the UI test.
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

bool button(const char* label, float width, int tone=0, float height=34) {
    const bool lit = tone == 1, active = tone == 2;
    ui::PushStyleColor(ImGuiCol_Button,lit ? accent : active ? selected : grey);
    ui::PushStyleColor(ImGuiCol_ButtonHovered,lit ? ImVec4(1,.68f,.53f,1) : hot);
    ui::PushStyleColor(ImGuiCol_ButtonActive,lit ? ImVec4(.88f,.48f,.33f,1) : selected);
    ui::PushStyleColor(ImGuiCol_Text,lit ? dark : active ? accent : ink);
    bool pressed = ui::Button(label,{width>0 ? u(width) : width,u(height)});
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
    bool persistence=false, autoSave=false, showStats=true;
    bool canResume=false, resumeLocked=false;
    bool returnToWindow=false, returnLocked=false;
    bool resizeUi=false;
    POINT mapGrab{};
    std::string lastSaved, preferenceNotice;
    ULONGLONG noticeUntil=0, nextAffinityCheck=0;
    WindowSource selectedWindow;
    std::vector<WindowSource> choices;
    WindowState location = WindowState::Ready;
    Visual before, after;
    bool direct=false, waiting=false, finishing=false, close=false, extreme=false;
    int display=1;
    float zoomFactor=1;
    ImVec2 offset{};
    ImFont *bold = nullptr, *title = nullptr;
    std::string warning;
    ULONGLONG launched = 0;
    explicit Panel(HWND panel, const fs::path& model = {}) : window(panel), root(projectRoot()), renderer(panel),
        lens(panel), studio(root,model.empty() ? root / "local/model/nvngx_dlssnr.dll" : model) {}

#ifdef LENS_UI_TEST
    fs::path testPreferencePath;
#endif
    fs::path preferencePath() const {
#ifdef LENS_UI_TEST
        if (!testPreferencePath.empty()) return testPreferencePath;
#endif
        return root/"local/preferences-v1.txt";
    }

    void restorePreferences() {
        persistence=true;
        autoSave=false;
        try {
            prefs=Preferences::load(preferencePath());
            lastSaved=prefs.encode();
            autoSave=true;
        } catch (const std::exception&) {
            warning="Préférences illisibles. Enregistrer un profil pour remplacer le fichier.";
        }
        settings=prefs.current.settings;
        extreme=prefs.current.extended;
        mode=prefs.mode;
        direct=prefs.direct;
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
            next.direct=direct;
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
        auto font=[&](const char* path,float size) {
            ImFontConfig cfg;
            cfg.OversampleH=2; cfg.OversampleV=2;
            auto* f=io.Fonts->AddFontFromFileTTF(path,u(size),&cfg,chars);
            return f ? f : io.Fonts->AddFontDefault();
        };
        font("C:\\Windows\\Fonts\\segoeui.ttf",17);
        bold=font("C:\\Windows\\Fonts\\seguisb.ttf",17);
        title=font("C:\\Windows\\Fonts\\seguisb.ttf",22);
        auto& st=ui::GetStyle();
        st=ImGuiStyle{};
        st.WindowPadding={20,16};
        st.ItemSpacing={8,7};
        st.FramePadding={10,6};
        st.FrameRounding=6;
        st.GrabRounding=5;
        st.ChildRounding=11;
        st.ScrollbarSize=10;
        st.WindowBorderSize=st.ChildBorderSize=0;
        st.GrabMinSize=12;
        st.ScaleAllSizes(scale);
        auto& c=st.Colors;
        c[ImGuiCol_WindowBg]=dark; c[ImGuiCol_ChildBg]=surface;
        c[ImGuiCol_FrameBg]=grey; c[ImGuiCol_FrameBgHovered]=hot;
        c[ImGuiCol_FrameBgActive]=hot; c[ImGuiCol_CheckMark]=accent;
        c[ImGuiCol_Text]=ink; c[ImGuiCol_TextDisabled]=muted;
        c[ImGuiCol_SliderGrab]=c[ImGuiCol_SliderGrabActive]=accent;
        c[ImGuiCol_PopupBg]=surface; c[ImGuiCol_Separator]=grey;
        c[ImGuiCol_Header]=selected; c[ImGuiCol_HeaderHovered]=hot;
        c[ImGuiCol_NavCursor]=accent;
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
            lens.open(mode==ViewMode::Track ? selectedWindow.handle : nullptr);
            if (lens.following()) follow();
            if (mode==ViewMode::Monitor) lens.fullscreen();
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
        lens.hide();
        finishing = true;
        waiting=false;
        if (freeze) { direct=false; display=1; offset={}; zoomFactor=1; }
        if (activate) {
            ShowWindow(window,SW_RESTORE);
            SetForegroundWindow(window);
        } else if (IsIconic(window)) ShowWindow(window,SW_SHOWNOACTIVATE);
        request(freeze ? Task::Freeze : Task::CloseLive);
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
        if (finishing && !state.live) finishing = false;
        if (lens.active()) {
            if (lens.locked() && !IsIconic(window)) lens.lock(false);
            mode=lens.full() ? ViewMode::Monitor : lens.following() ? ViewMode::Track : ViewMode::Free;
            if (GetTickCount64()>=nextAffinityCheck) {
                if (!lens.excluded()) {
                    stopLens();
                    warning="Exclusion de capture perdue. Lentille arrêtée.";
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
            }
            if (state.live) waiting=false;
            if (state.passesDone || lens.current(state)) launched=GetTickCount64();
            if (lens.current(state) && !IsWindowVisible(lens.handle())) {
                lens.show();
                request(Task::Refresh);
            }
            if ((!state.live && (!waiting || !state.error.empty())) ||
                  (!lens.suspended() && !lens.current(state) && GetTickCount64() - launched > 20000)) {
                const auto msg = state.error;
                stopLens();
                warning = msg.empty() ? "Aucune image reçue. Vérifier la source et relancer." : msg;
            }
        }
        studio.update(settings,lens.view());
    }

    void fileDialog(bool save) {
        wchar_t path[32768]{};
        if (save) swprintf_s(path,L"DLSS5IT-passe-%03d-gain-%.2f.png",state.step,settings.gain);
        OPENFILENAMEW dialog{};
        dialog.lStructSize=sizeof(dialog); dialog.hwndOwner=window;
        dialog.lpstrFilter=L"Image PNG\0*.png\0\0"; dialog.lpstrFile=path;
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

    void heading(const char* name) {
        ui::PushFont(bold);
        ui::TextColored(accent,"%s",name);
        ui::PopFont();
    }

    void slider(const char* label,float& v,float min,float max, const char* fmt="%.2f") {
        ui::AlignTextToFramePadding();
        ui::TextUnformatted(label);
        ui::SameLine(u(120));
        ui::SetNextItemWidth(-1);
        ui::PushID(label);
        ui::SliderFloat("##value",&v,min,max,fmt,ImGuiSliderFlags_AlwaysClamp);
        ui::PopID();
    }

    void header() {
        if (button("Direct",100,direct?2:0,36)) {
            if (!direct && state.running) request(Task::Stop);
            direct=true;
        }
        ui::SameLine();
        if (button("Laboratoire",125,direct?0:2,36)) {
            stopLens();
            direct=false;
        }
        const float right=ui::GetWindowWidth()-u(20);
        const auto& m=settings.model;
        if (std::max({m.intensity,m.tone,m.structure})>1) {
            ui::SameLine(0,u(14));
            ui::AlignTextToFramePadding();
            ui::TextColored(accent,"Forces > 1");
            if (ui::IsItemHovered())
                ui::SetTooltip("Intensité %.2f   ·   Tonalité %.2f   ·   Structure %.2f\nRisque de saturation.",
                    m.intensity,m.tone,m.structure);
        }
        if (!direct) {
            if (canResume) {
                ui::SameLine(0,u(14));
                ui::BeginDisabled(finishing || state.live || state.busy);
                if (button("Retour au direct",158,1,36)) resumeLens();
                ui::EndDisabled();
                if (ui::IsItemHovered()) ui::SetTooltip("Reprendre la capture. L’historique du labo sera effacé.");
            }
            ui::SameLine(right-u(358));
            ui::BeginDisabled(finishing || state.running || state.live);
            ui::SetNextItemWidth(u(110));
            if (ui::BeginCombo("##sample","Scènes")) {
                const char* demos[]{"Mire","Lac","Canal"};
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
            if (button("Ouvrir PNG",116)) fileDialog(false);
            ui::SameLine();
            if (button("Exporter",116)) fileDialog(true);
            if (ui::IsItemHovered()) ui::SetTooltip("Enregistrer le PNG et ses réglages dans un fichier .png.json.");
            ui::EndDisabled();
        } else {
            ui::SameLine(right-u(404));
            ui::Checkbox("Statistiques",&showStats);
            ui::SameLine(right-u(253));
            ui::AlignTextToFramePadding();
            ui::TextColored(accent,"Arrêt d’urgence    Ctrl + Alt + X");
        }
        space(3);
        ui::Separator();
        space(2);
    }

    void canvas(float height) {
        auto* d=ui::GetWindowDrawList();
        const auto start=ui::GetCursorScreenPos();
        const ImVec2 size{ui::GetContentRegionAvail().x, std::max(height,u(105))};
        const ImVec2 end{start.x+size.x, start.y+size.y};
        d->AddRectFilled(start,end,IM_COL32(10,12,16,255),u(9));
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
            d->AddRectFilled(p,{p.x+w+u(17),p.y+u(27)},IM_COL32(20,21,26,220),u(6));
            d->AddText({p.x+u(8),p.y+u(4)},ui::GetColorU32(ink),value.c_str());
        };
        if (direct) tag(settings.liveLoop ? state.loopPaused ? "Boucle en pause" : "Boucle en direct" : "Aperçu",false);
        if (compare || original) tag("Original",false);
        if (!direct && !original) tag(std::format("Passe {:02}",state.step),true);
        d->PopClipRect();
    }

    void laboratory() {
        const char* names[]{"Avant","Comparer","Après"};
        int index=0;
        for (auto label : names) {
            if (button(label,index==1 ? 103.f : 78.f,display==index ? 2 : 0,30)) display=index;
            ++index;
            ui::SameLine();
        }
        ui::SetCursorPosX(ui::GetWindowWidth()-u(93));
        if (button(std::format("{:.0f} %##zoom",zoomFactor*100).c_str(),92,0,30)) {
            offset={}; zoomFactor=1;
        }
        if (ui::IsItemHovered()) ui::SetTooltip("Molette pour zoomer, clic droit pour déplacer.\nCliquer ici pour recadrer.");
        canvas(ui::GetContentRegionAvail().y-u(108));
        ui::AlignTextToFramePadding();
        ui::TextColored(muted,"Passe  %02d / %02d",state.step,state.latest);
        ui::SameLine();
        ui::BeginDisabled(!state.latest || state.running);
        if (button("0",36,0,29)) request({Task::Review,0});
        ui::SameLine();
        int chosen=std::max(1,state.step);
        ui::SetNextItemWidth(-1);
        if (ui::SliderInt("##history",&chosen,std::max(1,state.oldest),std::max(1,state.latest),
                          state.latest ? "%d" : "Historique",ImGuiSliderFlags_AlwaysClamp))
            request({Task::Review,chosen});
        ui::EndDisabled();
        const float unit=(avail()-32)/5;
        if (state.running) {
            if (button("Pause",unit*1.35f,1,39)) request(Task::Stop);
        } else if (button(state.latest && state.latest<settings.count ? "Reprendre" : "Lancer",unit*1.35f,1,39))
            request(Task::Run);
        ui::SameLine();
        ui::BeginDisabled(state.running);
        if (button("+ 1 passe",unit,0,39)) request(Task::Step);
        ui::SameLine();
        if (button("Boucle",unit*.87f,0,39)) request(Task::Loop);
        ui::SameLine();
        if (button("Relancer",unit,0,39)) request(Task::Restart);
        ui::EndDisabled();
        ui::SameLine();
        if (button("Effacer",-1,0,39)) request(Task::Reset);
        caption("Molette pour zoomer   ·   Clic droit pour déplacer   ·   Glisser pour comparer");
    }

    void chooseSource() {
        ui::AlignTextToFramePadding();
        ui::TextUnformatted("Source");
        ui::SameLine(u(75));
        ui::SetNextItemWidth(-1);
        ui::BeginDisabled(lens.active() || finishing);
        const char* label=selectedWindow.exists() ? selectedWindow.label.c_str() : "Choisir une fenêtre…";
        if (ui::BeginCombo("##source",label,ImGuiComboFlags_HeightLarge)) {
            if (ui::IsWindowAppearing()) choices=WindowSource::list();
            if (button("Actualiser la liste",-1,0,29)) choices=WindowSource::list();
            ui::Separator();
            if (choices.empty()) caption("Aucune fenêtre disponible");
            for (const auto& choice : choices) {
                ui::PushID(choice.handle);
                const bool current=choice.handle==selectedWindow.handle;
                const auto entry=IsIconic(choice.handle) ? "Réduite   ·   "+choice.label : choice.label;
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
            ui::SetTooltip("%s",lens.active() ? "Arrêter la lentille pour changer de source." :
                           "La liste s’actualise à chaque ouverture.");
    }

    const char* followStatus() const {
        switch (location) {
        case WindowState::Minimized: return "Fenêtre réduite. Restaurer le jeu pour reprendre.";
        case WindowState::Hidden: return "Fenêtre masquée. Suivi en pause.";
        case WindowState::TooSmall: return "Agrandir la fenêtre pour reprendre.";
        case WindowState::Background: return "Suivi en pause. Revenir au jeu pour reprendre.";
        case WindowState::Closed: return "Fenêtre fermée. Choisir une nouvelle source.";
        default: return "Ajustement à la fenêtre…";
        }
    }

    void displayModes() {
        const float third=(avail()-16)/3;
        ui::BeginDisabled(lens.active() || finishing);
        auto choose=[&](ViewMode value,const char* label) {
            if (value!=ViewMode::Free) ui::SameLine();
            if (button(label,value==ViewMode::Monitor ? -1.f : third,mode==value ? 2 : 0,38)
                && mode!=value) {
                selectWindow(nullptr);
                mode=value;
            }
            if (ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && lens.active() && mode!=value)
                ui::SetTooltip("Arrêter la capture pour choisir un autre mode.");
        };
        choose(ViewMode::Free,"Cadre libre");
        choose(ViewMode::Track,"Fenêtre suivie");
        choose(ViewMode::Monitor,"Plein écran");
        ui::EndDisabled();
        if (mode==ViewMode::Track) chooseSource();
        else {
            auto r=lens.manualRect();
            const bool monitor=mode==ViewMode::Monitor;
            MONITORINFO info{};
            info.cbSize=sizeof(info);
            if (monitor && GetMonitorInfoW(MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST),&info)) r=info.rcMonitor;
            ui::AlignTextToFramePadding();
            ui::TextColored(muted,"%s    ·    %ld × %ld px",monitor?"Moniteur entier":"Zone du bureau",
                            r.right-r.left,r.bottom-r.top);
        }
    }

    // No monitor pixels are read. Only a physical rectangle is moved on
    // the hidden HWND, with the same bounds as the live manual frame.
    void placementMap() {
        const auto room=ui::GetContentRegionAvail();
        if (room.y<u(168) || room.x<u(464)) return;
        auto box=lens.manualRect();
        MONITORINFO info{};
        info.cbSize=sizeof(info);
        if (!GetMonitorInfoW(MonitorFromRect(&box,MONITOR_DEFAULTTONEAREST),&info)) return;
        const auto& screen=info.rcMonitor;
        const LONG width=screen.right-screen.left, height=screen.bottom-screen.top;
        const LONG w=box.right-box.left, h=box.bottom-box.top;
        if (w<=0 || h<=0 || w>width || h>height) return;
        const float k=std::min((room.x-u(232))/width,(room.y-u(12))/height);
        space(2);
        auto* draw=ui::GetWindowDrawList();
        const auto origin=ui::GetCursorScreenPos();
        const ImVec2 size{width*k,height*k};
        const ImVec2 end{origin.x+size.x,origin.y+size.y};
        ui::BeginDisabled(finishing);
        ui::InvisibleButton("##placement",size);
        if (ui::IsItemHovered() || ui::IsItemActive()) ui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        if (ui::IsItemActive() && ui::IsMousePosValid()) {
            const auto mouse=ui::GetIO().MousePos;
            POINT at{screen.left+std::lround((mouse.x-origin.x)/k),
                     screen.top+std::lround((mouse.y-origin.y)/k)};
            if (ui::IsItemActivated())
                mapGrab=PtInRect(&box,at) ? POINT{at.x-box.left,at.y-box.top} : POINT{w/2,h/2};
            const auto x=std::clamp(at.x-mapGrab.x,screen.left,screen.right-w);
            const auto y=std::clamp(at.y-mapGrab.y,screen.top,screen.bottom-h);
            if (x!=box.left || y!=box.top) {
                box={x,y,x+w,y+h};
                lens.restoreManual(box);
            }
        }
        ui::EndDisabled();
        draw->AddRectFilled(origin,end,ui::GetColorU32(dark),u(5));
        draw->AddRect(origin,end,ui::GetColorU32(hot),u(5));
        for (int i=1;i<8;i++) {
            const float x=origin.x+i*size.x/8;
            const float y=origin.y+i*size.y/8;
            draw->AddLine({x,origin.y},{x,end.y},ui::GetColorU32(grey));
            draw->AddLine({origin.x,y},{end.x,y},ui::GetColorU32(grey));
        }
        const ImVec2 a{origin.x+(box.left-screen.left)*k,origin.y+(box.top-screen.top)*k};
        const ImVec2 b{a.x+w*k,a.y+h*k};
        draw->AddRectFilled(a,b,ui::GetColorU32({accent.x,accent.y,accent.z,.24f}),u(3));
        draw->AddRect(a,b,ui::GetColorU32(accent),u(3),0,u(2));
        ui::SameLine(0,u(20));
        ui::BeginGroup();
        heading("Position du cadre");
        ui::TextWrapped("Cliquer ou glisser sur le plan de l’écran pour placer le cadre.");
        space(2);
        ui::Text("X   %ld     Y   %ld",box.left,box.top);
        ui::TextColored(muted,"Écran   %ld × %ld",width,height);
        const auto axis=[&](LONG n) {
            return settings.effect ? std::clamp(std::lround(n*settings.scale),64L,8192L) : n;
        };
        ui::TextColored(muted,"Calcul   %ld × %ld",axis(w),axis(h));
        ui::EndGroup();
    }

    void instructions() {
        if (mode==ViewMode::Track) {
            heading("Suivre une application");
            ui::TextWrapped("Choisir une fenêtre dans Source. La lentille suit son contenu quand elle change de position ou de taille. Les clics atteignent l’application.");
            space();
            ui::TextWrapped("Jouer réduit le panneau. Le suivi se suspend quand une autre application passe au premier plan.");
        } else if (mode==ViewMode::Monitor) {
            heading("Traiter tout le moniteur");
            ui::TextWrapped("Le panneau disparaît à l’ouverture. Clavier et souris restent disponibles pour changer d’application, faire défiler une page ou lire une vidéo.");
            space();
            ui::TextWrapped("Ctrl + Alt + F rétablit le cadre libre et le panneau. La taille de calcul peut être inférieure à celle du moniteur.");
        } else {
            heading("Une zone fixe sur le bureau");
            ui::TextWrapped("Déplacer le cadre orange par son centre et tirer ses bords pour le redimensionner. Verrouiller le cadre pour cliquer à travers.");
            space();
            ui::TextWrapped("Faire glisser une photo, une vidéo ou un jeu sous le cadre. Seule la zone couverte est traitée.");
        }
        space();
        caption("À l’ouverture");
        ui::TextWrapped("L’historique du labo sera effacé. La capture reste en mémoire.");
        if (mode==ViewMode::Free) placementMap();
    }

    void statistics() {
        ui::Text("%.1f i/s   ·   GPU %.2f ms   ·   p95 %.2f ms   ·   WGC %+.0f ms",
                 state.fps,state.gpuMs,state.p95,state.age);
        ui::TextColored(muted,"%llu distinctes   ·   %llu écartées   ·   %u Mio VRAM   ·   %u Mio RAM",
                        state.distinct,state.dropped,state.vram,state.ram);
        if (ui::IsItemHovered())
            ui::SetTooltip("%llu présentations   ·   %llu itérations   ·   %llu coupes\n"
                           "Mouvement %.2f ms   ·   Image %.2f ms\n"
                           "Écart à l’horodatage WGC avant présentation, parfois négatif. Abandons observés à la lecture.",
                           state.frames,state.iterations,state.cuts,state.motionMs,state.frameMs);
    }

    void shortcuts() {
        auto key=[&](const char* chord,const char* action,bool available=true) {
            ui::TextColored(available ? accent : muted,"%s",chord);
            ui::SameLine();
            ui::TextUnformatted(available ? action : "Indisponible");
        };
        const float half=ui::GetWindowWidth()*.5f;
        const bool tracking=mode==ViewMode::Track;
        key("Ctrl + Alt + L",tracking || mode==ViewMode::Monitor ? "Panneau" : "Verrouiller");
        ui::SameLine(half);
        key("Ctrl + Alt + Pg↑ / Pg↓","Passes",!lens.active() || lens.passKeys());
        key("Ctrl + Alt + C","Figer");
        ui::SameLine(half);
        key("Ctrl + Alt + E","Effet",!lens.active() || lens.effectKey());
        key("Ctrl + Alt + F",lens.full() ? "Retour" : "Plein écran");
        ui::SameLine(half);
        key("Ctrl + Alt + X","Arrêter");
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
            if (active) {
                heading(tracking ? "Suivi de fenêtre" : "Capture en cours");
                ui::TextWrapped("%s",tracking ? followStatus() : state.message.c_str());
            } else instructions();
            ui::EndChild();
        }
        if (stats) statistics();
        space(1);
        ui::BeginDisabled(finishing);
        if (!active) {
            ui::BeginDisabled(tracking && !selectedWindow.exists());
            if (button(tracking ? "Suivre la fenêtre" : full ? "Activer le plein écran" : "Ouvrir la lentille",-1,1,39))
                startLens();
            ui::EndDisabled();
        } else {
            const float size=(avail()-24)/4;
            ui::BeginDisabled(!ready && !tracking);
            if (button(tracking ? "Jouer" : full ? "Masquer" : "Verrouiller",size,1,39)) lens.lock(true);
            ui::SameLine();
            if (button(full ? "Retour" : "Plein écran",size,0,39)) shortcut(712);
            ui::EndDisabled();
            ui::SameLine();
            ui::BeginDisabled(!ready);
            if (button("Figer au labo",size,0,39)) stopLens(true);
            ui::EndDisabled();
            ui::SameLine();
            if (button("Arrêter",-1,0,39)) stopLens();
        }
        ui::EndDisabled();
        space(1);
        shortcuts();
    }

    void loadProfile() {
        const auto& profile=prefs.profiles[prefs.slot];
        settings=profile.settings;
        extreme=profile.extended;
        warning.clear();
        preferenceNotice="Profil chargé";
        noticeUntil=GetTickCount64()+2200;
    }
    void profileControls() {
        static constexpr const char* names[]{"Direct","Laboratoire","Expérimental"};
        ui::SetNextItemWidth(u(avail()-161));
        ui::Combo("##profil",&prefs.slot,names,int(std::size(names)));
        if (ui::IsItemHovered()) ui::SetTooltip("Choisir un profil à charger ou à enregistrer.");
        ui::SameLine();
        if (button("Charger",76,0,30)) loadProfile();
        if (ui::IsItemHovered()) ui::SetTooltip("Appliquer les réglages du profil %s.",names[prefs.slot]);
        ui::SameLine();
        ui::BeginDisabled(!persistence);
        if (button("Sauver",-1,0,30)) savePreferences(true);
        if (ui::IsItemHovered()) ui::SetTooltip("Remplacer le profil %s par les réglages actuels.",names[prefs.slot]);
        ui::EndDisabled();
    }

    void resolution() {
        slider("Échelle",settings.scale,.125f,1.f,"%.3f ×");
        const float width=(avail()-24)/4;
        auto preset=[&](float value,const char* label) {
            if (value>1.f/3) ui::SameLine();
            if (button(label,value==1 ? -1.f : width,std::abs(settings.scale-value)<.00001f ? 2 : 0,28))
                settings.scale=value;
            if (ui::IsItemHovered()) {
                const auto axis=[&](unsigned n) { return std::clamp(std::lround(n*value),64L,8192L); };
                if (state.live && state.presentedWidth && state.presentedHeight)
                    ui::SetTooltip("Calcul en %ld × %ld px",axis(state.presentedWidth),axis(state.presentedHeight));
                else ui::SetTooltip("Échelle de calcul %.2f %%",100*value);
            }
        };
        preset(1.f/3,"33 %"); preset(.5f,"50 %"); preset(2.f/3,"67 %"); preset(1,"100 %");
    }

    void controls() {
        auto& m=settings.model;
        auto number=[](const char* name,int& n,int maximum,const char* fmt) {
            ui::PushID(name);
            ui::AlignTextToFramePadding();
            ui::TextUnformatted(name);
            ui::SameLine(u(120));
            ui::SetNextItemWidth(-1);
            ui::SliderInt("##int",&n,1,maximum,fmt,ImGuiSliderFlags_AlwaysClamp);
            ui::PopID();
        };
        auto group=[&](const char* label) {
            ui::Separator();
            heading(label);
        };
        heading("Profils locaux");
        profileControls();
        if (direct) {
            group("Direct");
            ui::Checkbox("Activer le modèle",&settings.effect);
            ui::SameLine();
            ui::BeginDisabled(!settings.effect);
            ui::Checkbox("Boucle",&settings.liveLoop);
            if (ui::IsItemHovered()) ui::SetTooltip("Réinjecter la sortie précédente dans la capture en cours.");
            number("Passes",settings.livePasses,maxLivePasses,"%d");
            const float size=(avail()-32.f)/5.f;
            for (const int n : {1,3,5,10,20}) {
                if (n!=1) ui::SameLine();
                if (button(std::format("{}×",n).c_str(),n==20 ? -1.f : size,settings.livePasses==n ? 2 : 0,29))
                    settings.livePasses=n;
            }
            if (settings.livePasses>=10) ui::TextColored(accent,"Le débit peut fortement baisser.");
            if (settings.liveLoop) {
                slider("Feedback",settings.liveBeta,0,1);
                if (ui::IsItemHovered()) ui::SetTooltip("0   Capture courante\n1   Sortie précédente intégrale");
                number("Cadence",settings.hz,60,"%d / s");
                ui::BeginDisabled(!lens.current(state));
                const float third=(avail()-16)/3;
                if (button(state.loopPaused ? "Reprendre" : "Pause",third,0,30)) request(Task::PauseLive);
                ui::SameLine();
                ui::BeginDisabled(!state.loopPaused);
                if (button("+ 1 étape",third,0,30)) request(Task::StepLive);
                ui::EndDisabled();
                ui::SameLine();
                if (button("Réinitialiser",-1,0,30)) request(Task::ResetLive);
                ui::EndDisabled();
            }
            resolution();
            ui::Checkbox("Comparer dans la lentille",&settings.compareLive);
            if (settings.compareLive) slider("Séparation",settings.split,0,1);
            ui::EndDisabled();
        } else {
            group("Série");
            number("Passes",settings.count,100,"%d");
            number("Cadence",settings.hz,60,"%d / s");
            slider("Feedback",settings.feedback,0,1);
            caption("0   Original à chaque passe");
            caption("1   Sortie précédente intégrale");
        }
        group("Réglages du modèle");
        ui::BeginDisabled(direct && !settings.effect);
        const float high=extreme ? 10.f : 1.f;
        slider("Intensité",m.intensity,0,high);
        slider("Tonalité",m.tone,0,high);
        slider("Structure",m.structure,0,high);
        ui::AlignTextToFramePadding();
        ui::TextUnformatted("Style");
        ui::SameLine(u(120));
        ui::SetNextItemWidth(-1);
        ui::Combo("##style",&m.style,"Style 0\0Style 1\0Style 2\0");
        bool mask=m.mask!=0;
        if (ui::Checkbox("Masque automatique",&mask)) m.mask=mask;
        ui::Checkbox(direct && settings.livePasses>1 && !settings.liveLoop ? "Historique entre les passes" :
                     "Garder l’historique temporel",&settings.temporal);
        if (direct) {
            const bool canEstimate=settings.temporal && (settings.livePasses==1 || settings.liveLoop);
            ui::BeginDisabled(!canEstimate);
            ui::Checkbox("Estimer le mouvement",&settings.motion);
            ui::EndDisabled();
            if (ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ui::SetTooltip("Utilise deux captures. Activer l’historique temporel\navec une passe ou en boucle.");
        }
        if (ui::Checkbox("Étendre les forces à 10",&extreme) && !extreme) {
            m.intensity=std::min(m.intensity,1.f);
            m.tone=std::min(m.tone,1.f);
            m.structure=std::min(m.structure,1.f);
        }
        if (extreme) ui::TextColored(accent,"Expérimental   ·   Saturation possible");
        ui::EndDisabled();
        group("Affichage");
        ui::BeginDisabled(direct && !settings.effect);
        slider("Gain externe",settings.gain,0.f,4.f,"%.2f ×");
        ui::TextColored(muted,"Le gain agit après la dernière passe.");
        ui::EndDisabled();
        space();
        if (button("Réglages d’origine",-1)) {
            settings={};
            extreme=false;
            if (!direct) request(Task::Reset);
        }
    }

    void draw() {
        ui::SetNextWindowPos({0,0});
        ui::SetNextWindowSize(ui::GetIO().DisplaySize);
        ui::Begin("DLSS5IT",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
            ImGuiWindowFlags_NoBringToFrontOnFocus|ImGuiWindowFlags_NoSavedSettings);
        if (state.deviceLost) {
            heading("Moteur graphique arrêté");
            ui::TextWrapped("%s",state.error.c_str());
            ui::TextWrapped("Vérifier la disponibilité de la carte NVIDIA. La reprise conserve la source du laboratoire et efface les passes.");
            if (button("Réinitialiser le moteur",240,1)) request(Task::Reinitialize);
            ui::End();
            return;
        }
        header();
        const auto available=ui::GetContentRegionAvail();
        const float h=available.y-u(40);
        ui::BeginChild("##work",{available.x-u(369),h},0,ImGuiWindowFlags_NoBackground);
        if (direct) live();
        else {
            ui::BeginDisabled(state.live || finishing || !state.original);
            laboratory();
            ui::EndDisabled();
        }
        ui::EndChild();
        ui::SameLine(0,u(18));
        ui::BeginChild("##settings",{0,h},ImGuiChildFlags_AlwaysUseWindowPadding);
        ui::BeginDisabled(finishing);
        controls();
        ui::EndDisabled();
        ui::EndChild();
        ui::Separator();
        const auto& err=warning.empty()?state.error:warning;
        if (!err.empty()) {
            ui::TextColored(accent,"%s",err.c_str());
            if (ui::IsItemHovered()) ui::SetTooltip("%s",err.c_str());
        } else {
            if (GetTickCount64()<noticeUntil) ui::TextColored(green,"%s",preferenceNotice.c_str());
            else if (state.live && state.passesDone)
                ui::TextColored(accent,"Calcul  %d / %d",state.passesDone,state.passesTarget);
            else if (state.live && state.firstFrame && state.livePasses)
                ui::TextColored(green,"Direct  ·  %d passe%s",state.livePasses,state.livePasses>1 ? "s" : "");
            else ui::TextColored(green,"%s",direct&&!state.live ? "En attente" : state.message.c_str());
            ui::SameLine(0,u(22));
            if (direct && !state.live) {
                caption("SDR    ·    Capture à l’ouverture");
            } else if (state.live && state.firstFrame) {
                ui::Text("Calcul  %u × %u    ·    Affichage  %u × %u",state.width,state.height,
                         state.presentedWidth,state.presentedHeight);
                if (showStats) {
                    ui::SameLine(0,u(24));
                    ui::TextColored(muted,"NR total %.2f ms",state.ms);
                }
            } else if (state.live) {
                caption("En attente d’image");
            } else {
                const auto x=ui::GetCursorScreenPos();
                ui::PushClipRect(x,{ui::GetWindowWidth()-u(465),x.y+u(25)},true);
                ui::Text("%u × %u    ·    %s",state.width,state.height,state.source.c_str());
                ui::PopClipRect();
                ui::SameLine(ui::GetWindowWidth()-u(435));
                ui::TextColored(muted,"D3D12    ·    NR %.2f ms    ·    VRAM %u Mio",state.ms,state.vram);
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
            p->request({Task::Load,0,path});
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
    const int w=std::min(int(u(1170)),width), h=std::min(int(u(860)),height);
    const auto hwnd=CreateWindowExW(WS_EX_LAYERED,c.lpszClassName,L"DLSS5IT",
        WS_OVERLAPPEDWINDOW,work.right-w-std::min(40,width-w),work.top+(height-h)/2,
        w,h,nullptr,nullptr,instance,nullptr);
    if (!hwnd) throw std::runtime_error("Fenêtre indisponible");
    SetLayeredWindowAttributes(hwnd,0,255,LWA_ALPHA);
    const BOOL useDark=TRUE;
    DwmSetWindowAttribute(hwnd,DWMWA_USE_IMMERSIVE_DARK_MODE,&useDark,sizeof(useDark));
    return hwnd;
}

#ifdef LENS_UI_TEST
#include "ui_smoke.hpp"
#include "window_smoke.hpp"
#include "peer_smoke.hpp"
#include "peer_fixture.hpp"
#include "controlled_source.hpp"
#include "benchmark.hpp"
#include "features_test.hpp"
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
        std::unique_ptr<Smoke> test;
        std::unique_ptr<WindowSmoke> windowTest;
        std::unique_ptr<PeerSmoke> peerTest;
        std::unique_ptr<Benchmark> bench;
        std::unique_ptr<FeaturesTest> features;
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
                    ui::NewFrame();
                    p.draw();
                    ui::Render();
                    p.renderer.render(hwnd);
                }
#ifdef LENS_UI_TEST
                if (test) test->poll(p);
                if (windowTest) windowTest->poll(p);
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
            MultiByteToWideChar(CP_UTF8,0,e.what(),-1,message,int(std::size(message)));
            MessageBoxW(nullptr,message,L"DLSS5IT",MB_OK|MB_ICONERROR);
        }
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return result;
}
