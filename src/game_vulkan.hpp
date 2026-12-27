#pragma once

#include "game_vk_import.hpp"
#include "game_request.hpp"
#include <reshade.hpp>
#include <thread>

namespace lens::vkgame {
namespace api=reshade::api;
using Level=reshade::log::level;

inline VkFormat unorm(api::format format) {
    // ReShade reports a mutable Vulkan swap-chain image as typeless.
    // Its actual typed format is checked at creation, before this conversion.
    switch (api::format_to_default_typed(format)) {
    case api::format::b8g8r8a8_unorm:
    case api::format::b8g8r8a8_unorm_srgb: return VK_FORMAT_B8G8R8A8_UNORM;
    case api::format::r8g8b8a8_unorm:
    case api::format::r8g8b8a8_unorm_srgb: return VK_FORMAT_R8G8B8A8_UNORM;
    default: throw std::runtime_error(std::format("DLSS5IT Vulkan requires SDR RGBA8 or BGRA8, got {}",UINT(format)));
    }
}

class Transfer {
    api::device* dev;
    api::command_queue* queue;
    Dispatch vk;
    ComPtr<ID3D12Device> owner;
    GameBridge bridge;
    ComPtr<ID3D11Fence> consumed;
    feed::detail::Handle wake,readDone;
    VkFormat format;
    uint32_t family,width,height;
    Image images[3];
    api::fence copied{};
    bool pending=false;
    std::atomic<uint64_t> issued=0,retired=0;
    std::atomic<bool> closing=false,failed=false;
    std::thread worker;

    void read() noexcept {
        try {
            bool announced=false;
            while (!closing.load()) {
                const auto seq=retired.load()+1;
                if (seq>issued.load()) { WaitForSingleObject(wake.value,100); continue; }
                require(dev->wait(copied,seq,1000000000),"Vulkan transfer timed out");
                auto& slot=images[(seq-1)%3];
                if (bridge.publish(slot.input.Get(),slot.stamp) && !announced) {
                    announced=true;
                    reshade::log::message(Level::info,"DLSS5IT sharing Vulkan frames on demand.");
                }
                // Hand ownership back only after D3D11 has consumed the image.
                check(bridge.context->Signal(consumed.Get(),seq),"Vulkan bridge signal");
                bridge.context->Flush();
                if (consumed->GetCompletedValue()<seq) {
                    check(consumed->SetEventOnCompletion(seq,readDone.value),"Vulkan bridge event");
                    require(WaitForSingleObject(readDone.value,1000)==WAIT_OBJECT_0,"Vulkan bridge timed out");
                }
                retired.store(seq);
            }
        } catch (const std::exception& e) {
            reshade::log::message(Level::warning,e.what());
            failed.store(true);
        } catch (...) { failed.store(true); }
    }

public:
    Transfer(api::command_queue* q,HWND window,LUID luid,const api::resource_desc& desc)
        : dev(q->get_device()),queue(q),vk(reinterpret_cast<VkDevice>(dev->get_native())),
          bridge(window,luid),format(unorm(desc.texture.format)),family(vk.graphicsFamily(luid,format)),
          width(desc.texture.width),height(desc.texture.height) {
        ComPtr<IDXGIDevice> base;
        ComPtr<IDXGIAdapter> adapter;
        check(bridge.device.As(&base),"Vulkan DXGI device");
        check(base->GetAdapter(&adapter),"Vulkan DXGI adapter");
        check(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&owner)),"Vulkan exchange device");
        for (auto& image:images) image.create(vk,bridge,owner.Get(),width,height,format);
        check(bridge.device->CreateFence(0,D3D11_FENCE_FLAG_NONE,IID_PPV_ARGS(&consumed)),"Vulkan bridge fence");
        wake.value=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        readDone.value=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        require(wake.value && readDone.value,"Vulkan bridge events unavailable");
        require(dev->create_fence(0,api::fence_flags::none,&copied),"Vulkan timeline semaphores unavailable");
        try { worker=std::thread(&Transfer::read,this); }
        catch (...) { dev->destroy_fence(copied); throw; }
    }
    ~Transfer() {
        closing.store(true);
        SetEvent(wake.value);
        if (worker.joinable()) worker.join();
        const auto last=issued.load();
        if (pending || (last && !dev->wait(copied,last,1000000000))) queue->wait_idle();
        dev->destroy_fence(copied);
    }

    void record(api::command_queue* q,api::resource source,int64_t stamp) {
        require(q==queue && !pending && !failed.load(),"Vulkan queue changed or transfer interrupted");
        const auto sent=issued.load();
        if (sent-retired.load()>=3) return;
        auto& dst=images[sent%3];
        auto* list=q->get_immediate_command_list();
        require(list!=nullptr,"Missing Vulkan graphics command list");
        const auto cmd=reinterpret_cast<VkCommandBuffer>(list->get_native());
        require(cmd!=nullptr,"Invalid Vulkan command buffer");
        using Usage=api::resource_usage;
        list->barrier(source,Usage::present,Usage::copy_source);
        // This is a complete overwrite. Discard the previous contents, then
        // return the imported image to external ownership in GENERAL.
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.image=dst.image;
        b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        b.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b.srcQueueFamilyIndex=VK_QUEUE_FAMILY_EXTERNAL;
        b.dstQueueFamilyIndex=family;
        b.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        vk.barrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
        VkImageCopy region{};
        region.srcSubresource=region.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        region.extent={width,height,1};
        vk.copyImage(cmd,reinterpret_cast<VkImage>(source.handle),VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                     dst.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&region);
        b.oldLayout=b.newLayout;
        b.newLayout=VK_IMAGE_LAYOUT_GENERAL;
        b.srcQueueFamilyIndex=family;
        b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_EXTERNAL;
        b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        b.dstAccessMask=0;
        vk.barrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,0,0,nullptr,0,nullptr,1,&b);
        list->barrier(source,Usage::copy_source,Usage::present);
        dst.stamp=stamp;
        pending=true;
        // ReShade must submit this command list with the game's original
        // present wait semaphores. Never flush it early from this callback.
    }
    void finish(api::command_queue* q) {
        if (!pending) return;
        const auto seq=issued.load()+1;
        require(q==queue && q->signal(copied,seq),"Vulkan queue signal failed");
        pending=false;
        issued.store(seq);
        SetEvent(wake.value);
    }
};

struct __declspec(uuid("ACB47221-2E84-4619-B36E-F495481A9790")) State {
    std::unique_ptr<Transfer> active;
    ULONGLONG next=0;
    bool warned=false;
    void stop() {
        if (active) {
            active.reset();
            reshade::log::message(Level::info,"DLSS5IT stopped sharing Vulkan.");
        }
    }
    void failure(const char* message) {
        stop();
        if (!warned) reshade::log::message(Level::warning,message);
        warned=true;
        next=GetTickCount64()+2000;
    }
    void present(api::command_queue* q,api::swapchain* chain) {
        const auto now=GetTickCount64();
        if (!active && now<next) return;
        const auto stamp=feed::detail::now();
        const auto src=chain->get_current_back_buffer();
        require(src.handle!=0,"Missing Vulkan back buffer");
        if (now>=next) {
            next=now+150;
            auto* dev=chain->get_device();
            const auto win=static_cast<HWND>(chain->get_hwnd());
            const auto desc=dev->get_resource_desc(src);
            const auto& d=desc.texture;
            LUID gpu{};
            if (!win || !dev->get_property(api::device_properties::adapter_luid,&gpu) ||
                !feed::requested(win,gpu,d.width,d.height)) {
                stop();
                warned=false;
                return;
            }
            feed::detail::dimensions(d.width,d.height);
            require(d.depth_or_layers==1 && d.samples==1 && d.levels==1 &&
                    (desc.usage&api::resource_usage::copy_source)!=0 &&
                    (q->get_type()&api::command_queue_type::graphics)!=0 &&
                    chain->get_color_space()==api::color_space::srgb,"Unsupported Vulkan presentation");
            if (!active) active=std::make_unique<Transfer>(q,win,gpu,desc);
        }
        active->record(q,src,stamp);
    }
};

// Associate creation flags with this swap chain without editing the game's
// configuration. Ignore protected swapchains and unknown creation paths.
inline thread_local void* eligible=nullptr;
inline bool creating(api::device_api type,api::swapchain_desc& desc,void* window) noexcept {
    if (type==api::device_api::vulkan) {
        const auto f=desc.back_buffer.texture.format;
        const bool sdr=f==api::format::b8g8r8a8_unorm || f==api::format::b8g8r8a8_unorm_srgb ||
                       f==api::format::r8g8b8a8_unorm || f==api::format::r8g8b8a8_unorm_srgb;
        eligible=(!sdr || (desc.present_flags&VK_SWAPCHAIN_CREATE_PROTECTED_BIT_KHR)) ? nullptr : window;
    }
    return false;
}
inline void init(api::swapchain* chain,bool) noexcept {
    if (chain->get_device()->get_api()!=api::device_api::vulkan) return;
    if (!eligible || std::exchange(eligible,nullptr)!=chain->get_hwnd()) return;
    try { chain->create_private_data<State>(); }
    catch (...) { reshade::log::message(Level::warning,"DLSS5IT Vulkan initialization failed"); }
}
inline void destroy(api::swapchain* chain,bool) noexcept {
    if (chain->get_device()->get_api()!=api::device_api::vulkan) return;
    if (chain->get_private_data<State>()) chain->destroy_private_data<State>();
}
inline void present(api::command_queue* queue,api::swapchain* chain,const api::rect*,const api::rect*,
                    uint32_t,const api::rect*) noexcept {
    if (chain->get_device()->get_api()!=api::device_api::vulkan) return;
    if (auto* state=chain->get_private_data<State>()) {
        try { state->present(queue,chain); }
        catch (const std::exception& e) { state->failure(e.what()); }
        catch (...) { state->failure("DLSS5IT Vulkan presentation failed"); }
    }
}
inline void finish(api::command_queue* queue,api::swapchain* chain) noexcept {
    if (chain->get_device()->get_api()!=api::device_api::vulkan) return;
    if (auto* state=chain->get_private_data<State>(); state && state->active) {
        try { state->active->finish(queue); }
        catch (const std::exception& e) { state->failure(e.what()); }
        catch (...) { state->failure("DLSS5IT Vulkan synchronization failed"); }
    }
}
} // namespace lens::vkgame
