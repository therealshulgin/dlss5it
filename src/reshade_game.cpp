// ReShade 6.8 add-on. The host calls us on the presentation thread and owns
// the lifetime of each runtime. Nothing is installed or loaded into a target
// by the DLSS5IT application.
#include "game_frame.hpp"
#include "game_request.hpp"
#include <reshade.hpp>
#include "game_dx12.hpp"
#ifdef LENS_VULKAN
#include "game_vulkan.hpp"
#endif

namespace {
using Runtime = reshade::api::effect_runtime;
using Event = reshade::addon_event;
using Level = reshade::log::level;

struct Capture {
    lens::GameFrame frame;
    lens::feed::Producer producer;
    Microsoft::WRL::ComPtr<IDXGIDevice1> limited;
    UINT original=0;
    Capture(HWND window, ID3D11Device* device) : frame(device), producer(window,device) {}

    // Per-game opt-in. The device may be shared by multiple swap chains.
    // Change it only after publishing, and respect later changes by the game.
    void limitQueue(ID3D11Texture2D* texture) noexcept {
        Microsoft::WRL::ComPtr<ID3D11Device> device;
        texture->GetDevice(&device);
        Microsoft::WRL::ComPtr<IDXGIDevice1> dxgi;
        if (FAILED(device.As(&dxgi)) || FAILED(dxgi->GetMaximumFrameLatency(&original)) ||
            original<=1 || FAILED(dxgi->SetMaximumFrameLatency(1))) return;
        limited=std::move(dxgi);
        reshade::log::message(Level::info,"DLSS5IT limited the DXGI frame queue to one.");
    }

    ~Capture() {
        if (!limited) return;
        UINT current=0;
        if (SUCCEEDED(limited->GetMaximumFrameLatency(&current)) && current==1) {
            if (SUCCEEDED(limited->SetMaximumFrameLatency(original)))
                reshade::log::message(Level::info,"DLSS5IT restored the DXGI frame queue.");
            else reshade::log::message(Level::warning,"DLSS5IT could not restore the DXGI frame queue.");
        }
    }
};

struct __declspec(uuid("8306afa6-8240-40be-829e-424ac35ec52b")) SharedGame {
    std::unique_ptr<Capture> capture;
    std::unique_ptr<lens::GameDx12> dx12;
    ULONGLONG nextCheck=0;
    LUID gpu{};
    bool identified=false, announced=false, failed=false;

    void stop() {
        capture.reset();
        dx12.reset();
        if (announced) reshade::log::message(Level::info,"DLSS5IT stopped sharing.");
        announced=false;
    }

    void present(Runtime* runtime) {
        const auto now=GetTickCount64();
        if (!capture && !dx12 && now<nextCheck) return;
        const auto start=lens::feed::detail::now();
        const auto window=static_cast<HWND>(runtime->get_hwnd());
        if (!window) { stop(); return; }
        const auto handle=runtime->get_current_back_buffer().handle;
        if (!handle) { stop(); return; }
        if (runtime->get_device()->get_api()==reshade::api::device_api::d3d12) {
            if (now>=nextCheck) {
                nextCheck=now+150;
                auto* dev=runtime->get_device();
                if (!dev->get_property(reshade::api::device_properties::adapter_luid,&gpu))
                    throw std::runtime_error("Missing D3D12 adapter LUID");
                const auto d=dev->get_resource_desc({handle});
                if (!lens::feed::requested(window,gpu,d.texture.width,d.texture.height)) {
                    stop();
                    failed=false;
                    return;
                }
                if (!dx12) dx12=std::make_unique<lens::GameDx12>(window,gpu,runtime);
            }
            if (dx12->present(runtime,start) && !announced) {
                reshade::log::message(Level::info,"DLSS5IT sharing D3D12 frames on demand.");
                announced=true;
                failed=false;
            }
            return;
        }
        // D3D11 native resources are COM interfaces. Borrow only for this
        // callback so a resize can release the original swap-chain buffers.
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        auto* resource=reinterpret_cast<ID3D11Resource*>(handle);
        if (FAILED(resource->QueryInterface(IID_PPV_ARGS(&texture)))) { stop(); return; }
        if (now>=nextCheck) {
            nextCheck=now+150;
            Microsoft::WRL::ComPtr<ID3D11Device> device;
            if (!capture) texture->GetDevice(&device);
            if (!identified) {
                gpu=lens::feed::detail::adapter(device.Get());
                identified=true;
            }
            D3D11_TEXTURE2D_DESC desc{};
            texture->GetDesc(&desc);
            if (!lens::feed::requested(window,gpu,desc.Width,desc.Height)) {
                stop();
                failed=false;
                return;
            }
            if (!capture) capture=std::make_unique<Capture>(window,device.Get());
        }
        auto* output=capture->frame.prepare(texture.Get());
        if (!output) throw std::runtime_error("DLSS5IT unsupported D3D11 back buffer. Use SDR RGBA8 or BGRA8 without MSAA.");
        if (capture->producer.publish(output,start) && !announced) {
            int limit=0;
            if (reshade::get_config_value(runtime,"DLSS5IT","LimitFrameQueue",limit) && limit==1)
                capture->limitQueue(texture.Get());
            reshade::log::message(Level::info,"DLSS5IT sharing D3D11 frames on demand.");
            announced=true;
            failed=false;
        }
    }
};

void start(Runtime* runtime) noexcept {
    const auto api=runtime->get_device()->get_api();
    if (api!=reshade::api::device_api::d3d11 && api!=reshade::api::device_api::d3d12) return;
    try { runtime->create_private_data<SharedGame>(); }
    catch (...) { reshade::log::message(Level::warning,"DLSS5IT initialization failed."); }
}

void render(Runtime* runtime) noexcept {
    auto* game=runtime->get_private_data<SharedGame>();
    if (!game) return;
    try { game->present(runtime); }
    catch (const std::exception& e) {
        game->stop();
        if (!game->failed) reshade::log::message(Level::warning,e.what());
        game->failed=true;
        game->nextCheck=GetTickCount64()+2000;
    } catch (...) {
        game->stop();
        game->nextCheck=GetTickCount64()+2000;
    }
}

void stop(Runtime* runtime) noexcept {
    if (auto* game=runtime->get_private_data<SharedGame>()) {
        game->stop();
        runtime->destroy_private_data<SharedGame>();
    }
}
} // namespace

extern "C" {
__declspec(dllexport) const char* NAME="DLSS5IT";
__declspec(dllexport) const char* DESCRIPTION="Share SDR frames while DLSS5IT is capturing this window.";

__declspec(dllexport) bool AddonInit(HMODULE addon, HMODULE host) {
    if (!reshade::register_addon(addon,host)) return false;
#ifdef LENS_VULKAN
    reshade::register_event<Event::create_swapchain>(lens::vkgame::creating);
    reshade::register_event<Event::init_swapchain>(lens::vkgame::init);
    reshade::register_event<Event::destroy_swapchain>(lens::vkgame::destroy);
    reshade::register_event<Event::present>(lens::vkgame::present);
    reshade::register_event<Event::finish_present>(lens::vkgame::finish);
#endif
    reshade::register_event<Event::init_effect_runtime>(start);
    reshade::register_event<Event::reshade_present>(render);
    reshade::register_event<Event::destroy_effect_runtime>(stop);
    return true;
}

__declspec(dllexport) void AddonUninit(HMODULE addon, HMODULE host) {
#ifdef LENS_VULKAN
    reshade::unregister_event<Event::finish_present>(lens::vkgame::finish);
    reshade::unregister_event<Event::present>(lens::vkgame::present);
    reshade::unregister_event<Event::destroy_swapchain>(lens::vkgame::destroy);
    reshade::unregister_event<Event::init_swapchain>(lens::vkgame::init);
    reshade::unregister_event<Event::create_swapchain>(lens::vkgame::creating);
#endif
    reshade::unregister_event<Event::destroy_effect_runtime>(stop);
    reshade::unregister_event<Event::reshade_present>(render);
    reshade::unregister_event<Event::init_effect_runtime>(start);
    reshade::unregister_addon(addon,host);
}
}
