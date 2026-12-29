#pragma once
#include "gpu.hpp"
#include "fg_compat.hpp"
#include <filesystem>
#include <memory>
#include <stdexcept>

namespace lens {

// One Streamline runtime per process. Only the output swap chain uses a proxy.
class NativeFg {
    struct Impl;
    std::unique_ptr<Impl> p_;
public:
    struct Error : std::runtime_error {
        fg::Issue issue;
        explicit Error(const std::string& message,fg::Issue why=fg::Issue::other)
            : std::runtime_error(message),issue(why) {}
    };
    static std::filesystem::path directory();
    static bool communityLoaded();
    // Textures pass the selected DXGI adapter. Streamline must start before DXGI.
    static fg::Community prepareRuntime(const std::filesystem::path& path,
                                        const DXGI_ADAPTER_DESC1* adapter=nullptr);
    explicit NativeFg(const std::filesystem::path& plugins);
    ~NativeFg();
    ID3D12Device* attach(ID3D12Device* device);
    unsigned reportedExtraLimit() const;
    fg::Community communitySettings() const;
    unsigned maximum() const;
    bool dynamic() const;
    std::string diagnostics() const;
    unsigned minimumDimension() const;
    void upgrade(IDXGIFactory4** factory);
    void enable(unsigned multiplier,bool autoScale=false);
    void disable();
    void begin();
    void tag(ID3D12GraphicsCommandList*, ID3D12Resource* color,
             ID3D12Resource* motion, ID3D12Resource* depth, bool reset);
    void beforePresent();
    struct State { unsigned presented, status; };
    State afterPresent();
};
}
