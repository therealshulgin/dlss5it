#pragma once

#include "game_bridge.hpp"
#include <vulkan/vulkan.h>
#include <bit>
#include <vector>
#include <cstring>

namespace lens::vkgame {
using feed::detail::require;
using feed::detail::check;
using Microsoft::WRL::ComPtr;

inline void verify(VkResult r,const char* operation) {
    if (r!=VK_SUCCESS) throw std::runtime_error(std::format("DLSS5IT Vulkan {} failed ({})",operation,int(r)));
}

// Resolve Vulkan only in a Vulkan host. The add-on remains loadable on
// Direct3D systems without the Vulkan loader.
struct Dispatch {
    HMODULE loader=GetModuleHandleW(L"vulkan-1.dll");
    VkDevice device;
    template<class T> T entry(const char* name) {
        const auto fn=loader ? GetProcAddress(loader,name) : nullptr;
        require(fn!=nullptr,"Missing Vulkan loader entry point");
        return std::bit_cast<T>(fn);
    }
    PFN_vkGetDeviceProcAddr get=entry<PFN_vkGetDeviceProcAddr>("vkGetDeviceProcAddr");
    template<class T> T function(const char* name) {
        const auto fn=get(device,name);
        if (!fn) throw std::runtime_error(std::format("DLSS5IT Vulkan device lacks {}",name));
        return std::bit_cast<T>(fn);
    }
    explicit Dispatch(VkDevice d) : device(d) {}
    PFN_vkCreateImage createImage=function<PFN_vkCreateImage>("vkCreateImage");
    PFN_vkDestroyImage destroyImage=function<PFN_vkDestroyImage>("vkDestroyImage");
    PFN_vkGetImageMemoryRequirements requirements=function<PFN_vkGetImageMemoryRequirements>("vkGetImageMemoryRequirements");
    PFN_vkGetMemoryWin32HandlePropertiesKHR properties=function<PFN_vkGetMemoryWin32HandlePropertiesKHR>("vkGetMemoryWin32HandlePropertiesKHR");
    PFN_vkAllocateMemory allocateMemory=function<PFN_vkAllocateMemory>("vkAllocateMemory");
    PFN_vkFreeMemory freeMemory=function<PFN_vkFreeMemory>("vkFreeMemory");
    PFN_vkBindImageMemory bindImage=function<PFN_vkBindImageMemory>("vkBindImageMemory");
    PFN_vkCmdPipelineBarrier barrier=function<PFN_vkCmdPipelineBarrier>("vkCmdPipelineBarrier");
    PFN_vkCmdCopyImage copyImage=function<PFN_vkCmdCopyImage>("vkCmdCopyImage");
    // ReShade exposes the adapter LUID, but not the graphics queue family.
    // Query a short-lived instance and accept only an unambiguous family.
    uint32_t graphicsFamily(LUID luid,VkFormat format) {
        const auto create=entry<PFN_vkCreateInstance>("vkCreateInstance");
        const auto enumerate=entry<PFN_vkEnumeratePhysicalDevices>("vkEnumeratePhysicalDevices");
        const auto identify=entry<PFN_vkGetPhysicalDeviceProperties2>("vkGetPhysicalDeviceProperties2");
        const auto families=entry<PFN_vkGetPhysicalDeviceQueueFamilyProperties>("vkGetPhysicalDeviceQueueFamilyProperties");
        const auto formats=entry<PFN_vkGetPhysicalDeviceImageFormatProperties2>("vkGetPhysicalDeviceImageFormatProperties2");
        struct Instance {
            PFN_vkDestroyInstance destroy;
            VkInstance value{};
            ~Instance() { if (value) destroy(value,nullptr); }
        } instance{entry<PFN_vkDestroyInstance>("vkDestroyInstance")};
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.apiVersion=VK_API_VERSION_1_1;
        VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        info.pApplicationInfo=&app;
        verify(create(&info,nullptr,&instance.value),"adapter query");
        uint32_t count=0;
        verify(enumerate(instance.value,&count,nullptr),"adapter count");
        std::vector<VkPhysicalDevice> adapters(count);
        verify(enumerate(instance.value,&count,adapters.data()),"adapter list");
        for (auto gpu:adapters) {
            VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
            VkPhysicalDeviceProperties2 desc{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,&id};
            identify(gpu,&desc);
            if (!id.deviceLUIDValid || std::memcmp(&luid,id.deviceLUID,sizeof(luid))) continue;
            VkPhysicalDeviceExternalImageFormatInfo ext{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO};
            ext.handleType=VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT;
            VkPhysicalDeviceImageFormatInfo2 requested{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2,&ext};
            requested.type=VK_IMAGE_TYPE_2D;
            requested.format=format;
            requested.tiling=VK_IMAGE_TILING_OPTIMAL;
            requested.usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            VkExternalImageFormatProperties props{VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
            VkImageFormatProperties2 supported{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2,&props};
            verify(formats(gpu,&requested,&supported),"Win32 import format");
            require((props.externalMemoryProperties.externalMemoryFeatures&VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT)!=0,
                    "D3D12 image import unavailable");
            uint32_t n=0,family=VK_QUEUE_FAMILY_IGNORED;
            families(gpu,&n,nullptr);
            std::vector<VkQueueFamilyProperties> types(n);
            families(gpu,&n,types.data());
            for (uint32_t i=0;i<n;++i) {
                if (!(types[i].queueFlags&VK_QUEUE_GRAPHICS_BIT)) continue;
                require(family==VK_QUEUE_FAMILY_IGNORED,"Ambiguous Vulkan graphics queue");
                family=i;
            }
            require(family!=VK_QUEUE_FAMILY_IGNORED,"Vulkan graphics queue unavailable");
            return family;
        }
        throw std::runtime_error("Vulkan adapter LUID mismatch");
    }
};

struct Image {
    const Dispatch* vk=nullptr;
    VkImage image{};
    VkDeviceMemory memory{};
    ComPtr<ID3D11Texture2D> input;
    ComPtr<ID3D12Resource> resource;
    int64_t stamp=0;

    ~Image() {
        if (image) vk->destroyImage(vk->device,image,nullptr);
        if (memory) vk->freeMemory(vk->device,memory,nullptr);
    }
    void create(Dispatch& dispatch,GameBridge& bridge,ID3D12Device* owner,
                UINT w,UINT h,VkFormat format) {
        vk=&dispatch;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type=D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask=heap.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=w;
        desc.Height=h;
        desc.DepthOrArraySize=desc.MipLevels=1;
        desc.SampleDesc.Count=1;
        desc.Format=format==VK_FORMAT_B8G8R8A8_UNORM ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        check(owner->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_SHARED,&desc,D3D12_RESOURCE_STATE_COMMON,
                                            nullptr,IID_PPV_ARGS(&resource)),"Vulkan exchange surface");
        feed::detail::Handle handle;
        check(owner->CreateSharedHandle(resource.Get(),nullptr,GENERIC_ALL,nullptr,&handle.value),"Vulkan exchange handle");
        check(bridge.device->OpenSharedResource1(handle.value,IID_PPV_ARGS(&input)),"Vulkan exchange texture");
        constexpr auto type=VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT;
        VkExternalMemoryImageCreateInfo external{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO};
        external.handleTypes=type;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,&external};
        ci.imageType=VK_IMAGE_TYPE_2D;
        ci.format=format;
        ci.extent={w,h,1};
        ci.mipLevels=ci.arrayLayers=1;
        ci.samples=VK_SAMPLE_COUNT_1_BIT;
        ci.tiling=VK_IMAGE_TILING_OPTIMAL;
        ci.usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ci.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
        verify(vk->createImage(vk->device,&ci,nullptr,&image),"exchange image");
        VkMemoryRequirements req{};
        vk->requirements(vk->device,image,&req);
        VkMemoryWin32HandlePropertiesKHR props{VK_STRUCTURE_TYPE_MEMORY_WIN32_HANDLE_PROPERTIES_KHR};
        verify(vk->properties(vk->device,type,handle.value,&props),"Win32 image properties");
        const auto compatible=props.memoryTypeBits&req.memoryTypeBits;
        require(compatible!=0,"Incompatible Vulkan memory type");
        VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
        dedicated.image=image;
        VkImportMemoryWin32HandleInfoKHR importInfo{VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR,&dedicated};
        importInfo.handleType=type;
        importInfo.handle=handle.value;
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,&importInfo};
        alloc.allocationSize=req.size;
        alloc.memoryTypeIndex=std::countr_zero(compatible);
        verify(vk->allocateMemory(vk->device,&alloc,nullptr,&memory),"dedicated D3D12 import");
        verify(vk->bindImage(vk->device,image,memory,0),"bind exchange image");
    }
};
} // namespace lens::vkgame
