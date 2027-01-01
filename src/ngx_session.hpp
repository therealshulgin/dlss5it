#pragma once
#include "gpu.hpp"
#include <nvsdk_ngx.h>
#include <filesystem>
#include <map>
#include <mutex>

namespace lens {
// NGX shutdown is per D3D12 device, not per feature. SR and texture FG
// own separate parameter maps and handles, but share this SDK lifetime.
// The standalone NR host links its own copy of NGX in lens-nvngx.dll.
class NgxSession {
    struct Context {
        std::filesystem::path plugins;
        unsigned users=0;
    };
    inline static std::mutex mutex;
    inline static std::map<ID3D12Device*,Context> contexts;
    ID3D12Device* device=nullptr;
public:
    // The static NGX SDK is not thread-safe. Serialize the API calls from
    // both recording queues, leaving GPU execution and fence waits outside.
    [[nodiscard]] static auto lockApi() { return std::unique_lock(mutex); }
    // For the engine and its own copy of the SDK in lens-nvngx.dll. Null
    // unless this session keeps the core alive: the engine then owns it.
    std::mutex* core() const { return device ? &mutex : nullptr; }
    NgxSession()=default;
    NgxSession(const NgxSession&)=delete;
    NgxSession& operator=(const NgxSession&)=delete;
    // Hold the session that SR or DLSS-G opened on this device, if any.
    void join(Gpu& gpu) {
        std::scoped_lock lock(mutex);
        const auto it=contexts.find(gpu.device());
        if (device || it==contexts.end()) return;
        ++it->second.users;
        device=gpu.device();
    }
    NVSDK_NGX_Result acquire(Gpu& gpu,const std::filesystem::path& plugins,
                             const std::filesystem::path& cache) {
        std::scoped_lock lock(mutex);
        if (device) return NVSDK_NGX_Result_FAIL_InvalidParameter;
        std::filesystem::create_directories(cache);
        const auto [it,first]=contexts.try_emplace(gpu.device(),Context{plugins});
        auto& current=it->second;
        if (first) {
            const wchar_t* folders[]={current.plugins.c_str()};
            NVSDK_NGX_FeatureCommonInfo info{};
            info.PathListInfo={folders,1};
            const auto result=NVSDK_NGX_D3D12_Init_with_ProjectID("6146f5c2-6180-4b79-9c46-a10897749730",
                NVSDK_NGX_ENGINE_TYPE_CUSTOM,"dlss5it-" DLSS5IT_VERSION,cache.c_str(),gpu.device(),&info);
            if (NVSDK_NGX_FAILED(result)) {
                contexts.erase(it);
                return result;
            }
        } else if (current.plugins!=plugins) {
            // An initialized instance would silently keep its first search path.
            return NVSDK_NGX_Result_FAIL_InvalidParameter;
        }
        ++current.users;
        device=gpu.device();
        return NVSDK_NGX_Result_Success;
    }
    ~NgxSession() {
        if (!device) return;
        std::scoped_lock lock(mutex);
        const auto it=contexts.find(device);
        if (--it->second.users==0) {
            NVSDK_NGX_D3D12_Shutdown1(device);
            contexts.erase(it);
        }
    }
};
} // namespace lens
