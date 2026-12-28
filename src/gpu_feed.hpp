#pragma once

// Cooperative BGRA8 capture, Windows x64, C++20. See docs/FLUX-GPU.md.
// Both ends use their own immediate D3D11 context on the render thread.
#include <windows.h>
#include <bcrypt.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>
#include <format>
#include <memory>
#include <stdexcept>
#include <utility>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "user32.lib")

namespace lens::feed {
namespace detail {
using Microsoft::WRL::ComPtr;

inline constexpr wchar_t property[] = L"DLSS5IT.GpuFeed.1";
inline constexpr uint32_t version = 0x31465047; // GPF1
inline constexpr auto format = DXGI_FORMAT_B8G8R8A8_UNORM;

inline void require(bool test, const char* message) {
    if (!test) throw std::runtime_error(message);
}
inline void check(HRESULT result, const char* stage) {
    if (result != S_OK)
        throw std::runtime_error(std::format("GPU feed {} failed (0x{:08X})",stage,unsigned(result)));
}

struct Handle {
    HANDLE value = nullptr;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { if (value) CloseHandle(value); }
};

inline DWORD owner(HWND window) noexcept {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    return pid;
}

// A PID alone can be reused. Keep a handle to the original process, without
// rights to access its memory or duplicate handles, and compare user SIDs.
struct User {
    alignas(TOKEN_USER) BYTE buffer[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE]{};
    explicit User(HANDLE process) {
        Handle token;
        DWORD bytes = 0;
        require(OpenProcessToken(process, TOKEN_QUERY, &token.value) &&
                GetTokenInformation(token.value, TokenUser, buffer, sizeof(buffer), &bytes),
                "GPU feed cannot identify user");
    }
    PSID sid() { return reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid; }
};

inline LUID adapter(ID3D11Device* device) {
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> gpu;
    DXGI_ADAPTER_DESC desc{};
    check(device->QueryInterface(IID_PPV_ARGS(&dxgi)), "DXGI device");
    check(dxgi->GetAdapter(&gpu), "adapter");
    check(gpu->GetDesc(&desc), "description");
    return desc.AdapterLuid;
}

inline int64_t now() noexcept {
    LARGE_INTEGER tick{}, freq{};
    QueryPerformanceCounter(&tick);
    QueryPerformanceFrequency(&freq);
    return tick.QuadPart / freq.QuadPart * 10000000 +
           tick.QuadPart % freq.QuadPart * 10000000 / freq.QuadPart;
}

inline void dimensions(UINT w, UINT h) {
    require(w && h && w<=8192 && h<=8192 && w*h<=16777216, "Unsupported GPU feed dimensions");
}

inline D3D11_TEXTURE2D_DESC describe(ID3D11Texture2D* texture) {
    require(texture != nullptr, "Missing GPU feed texture");
    D3D11_TEXTURE2D_DESC d{};
    texture->GetDesc(&d);
    dimensions(d.Width, d.Height);
    require(d.Format==format && d.MipLevels==1 && d.ArraySize==1 && d.SampleDesc.Count==1 &&
            d.SampleDesc.Quality==0 && d.Usage==D3D11_USAGE_DEFAULT && !d.CPUAccessFlags,
            "GPU feed requires single-sample BGRA8");
    return d;
}

// The window property carries only a generation number. Every object name
// is derived locally. No address or kernel handle crosses the process boundary.
struct Identity {
    HWND window;
    DWORD pid;
    uint32_t generation;

    HANDLE tag() const noexcept { return reinterpret_cast<HANDLE>(uintptr_t(generation)); }
    bool current() const noexcept {
        return generation && owner(window)==pid && GetPropW(window,property)==tag();
    }
    std::wstring name(unsigned object) const {
        return std::format(L"Local\\DLSS5IT.GpuFeed.1.{}.{}.{}.{}",pid,uintptr_t(window),generation,object);
    }
};

inline uint32_t generation() {
    uint32_t n = 0;
    require(BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&n),sizeof(n),
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG)==0 && n, "GPU feed generation unavailable");
    return n;
}

struct Header {
    uint32_t magic, pid;
    uint64_t window;
    uint32_t generation, width, height, pixelFormat;
    LUID luid;
};
struct Metadata {
    Header header;
    alignas(8) uint64_t sequence;
    int64_t stamp[2];
};
static_assert(sizeof(void*)==8 && sizeof(Metadata)==64);
static_assert(std::atomic_ref<uint64_t>::is_always_lock_free);

struct View {
    Metadata* data = nullptr;
    View() = default;
    View(const View&) = delete;
    View& operator=(const View&) = delete;
    ~View() { if (data) UnmapViewOfFile(data); }
    void map(HANDLE mapping, DWORD access) {
        data = static_cast<Metadata*>(MapViewOfFile(mapping,access,0,0,sizeof(Metadata)));
        require(data != nullptr, "Cannot map GPU feed metadata");
    }
    std::atomic_ref<uint64_t> sequence() const noexcept { return std::atomic_ref(data->sequence); }
};

struct Slot {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<IDXGIKeyedMutex> mutex;
    Handle handle;
};

// Key zero is always released back to zero. A paused producer never has
// to run again for a new reader to acquire the last published image.
struct Lock {
    IDXGIKeyedMutex* held = nullptr;
    explicit Lock(Slot& slot, DWORD timeout) {
        const HRESULT result = slot.mutex->AcquireSync(0,timeout);
        if (result == WAIT_TIMEOUT) return;
        check(result,"acquire"); // WAIT_ABANDONED is a positive HRESULT
        held = slot.mutex.Get();
    }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
    ~Lock() { if (held) held->ReleaseSync(0); }
    void release() { check(std::exchange(held,nullptr)->ReleaseSync(0),"release"); }
};

struct Publication {
    Identity id;
    Handle mapping, ready;
    View view;
    Slot slots[2];
    UINT width, height;
    uint64_t serial = 0;

    Publication(HWND window, ID3D11Device* device, D3D11_TEXTURE2D_DESC desc)
        : id{window, GetCurrentProcessId(), generation()}, width(desc.Width), height(desc.Height) {
        const auto mappingName = id.name(2), eventName = id.name(3);
        SetLastError(ERROR_SUCCESS);
        mapping.value = CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Metadata),
                                           mappingName.c_str());
        require(mapping.value && GetLastError()!=ERROR_ALREADY_EXISTS,"Cannot create GPU feed metadata");
        SetLastError(ERROR_SUCCESS);
        ready.value = CreateEventW(nullptr,FALSE,FALSE,eventName.c_str());
        require(ready.value && GetLastError()!=ERROR_ALREADY_EXISTS,"Cannot create GPU feed event");
        view.map(mapping.value,FILE_MAP_WRITE);
        *view.data = {{version,id.pid,uintptr_t(window),id.generation,width,height,format,adapter(device)},0,{}};
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
        for (unsigned i=0; i<2; ++i) {
            auto& slot = slots[i];
            check(device->CreateTexture2D(&desc,nullptr,&slot.texture),"texture");
            check(slot.texture.As(&slot.mutex),"producer mutex");
            ComPtr<IDXGIResource1> resource;
            check(slot.texture.As(&resource),"shared texture");
            check(resource->CreateSharedHandle(nullptr,DXGI_SHARED_RESOURCE_READ,id.name(i).c_str(),
                                               &slot.handle.value),"share");
        }
    }
    ~Publication() {
        if (id.current()) RemovePropW(id.window,property);
    }
};
} // namespace detail

// A discovery hint only. The consumer verifies the identity and resources.
inline bool available(HWND window) noexcept {
    return window && GetPropW(window,detail::property)!=nullptr;
}

class Producer {
    HWND window_;
    detail::ComPtr<ID3D11Device> device_;
    detail::ComPtr<ID3D11DeviceContext> context_;
    std::unique_ptr<detail::Publication> feed_;
public:
    Producer(HWND window, ID3D11Device* device) : window_(window), device_(device) {
        detail::require(device && detail::owner(window)==GetCurrentProcessId() && !available(window),
                        "Invalid or occupied GPU feed window");
        device->GetImmediateContext(&context_);
    }

    // Call before Present. A busy second slot drops this update instead of
    // waiting for the reader, without invalidating the previous publication.
    bool publish(ID3D11Texture2D* input, int64_t stamp100ns = 0) {
        using namespace detail;
        const auto desc = describe(input);
        ComPtr<ID3D11Device> source;
        input->GetDevice(&source);
        require(source.Get()==device_.Get(), "GPU feed source device mismatch");
        require(feed_ && feed_->serial ? feed_->id.current() :
                owner(window_)==GetCurrentProcessId() && !available(window_),
                "GPU feed window changed");
        if (!feed_ || feed_->width!=desc.Width || feed_->height!=desc.Height)
            feed_ = std::make_unique<Publication>(window_,device_.Get(),desc);
        auto& f = *feed_;
        const unsigned i = unsigned((f.serial+1)&1);
        Lock lock(f.slots[i],0);
        if (!lock.held) return false;
        const auto stamp = stamp100ns ? stamp100ns : now();
        context_->CopyResource(f.slots[i].texture.Get(),input);
        context_->Flush();
        f.view.data->stamp[i] = stamp;
        lock.release();
        f.view.sequence().store(++f.serial,std::memory_order_release);
        if (f.serial==1)
            require(SetPropW(window_,property,f.id.tag())!=FALSE,"Cannot advertise GPU feed");
        SetEvent(f.ready.value);
        return true;
    }
};

class Consumer {
    detail::Identity id_;
    detail::Handle process_, mapping_, ready_;
    detail::View view_;
    detail::Slot slots_[2];
    UINT width_ = 0, height_ = 0;
    uint64_t seen_ = 0, dropped_ = 0;
    int64_t lastStamp_ = 0;
    ULONGLONG blockedSince_ = 0;

public:
    Consumer(ID3D11Device* device, HWND window)
        : id_{window,detail::owner(window),uint32_t(uintptr_t(GetPropW(window,detail::property)))} {
        using namespace detail;
        require(device && id_.pid && id_.current(),"Missing GPU feed");
        process_.value = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE,FALSE,id_.pid);
        require(process_.value != nullptr,"Cannot identify GPU feed process");
        User local(GetCurrentProcess()), remote(process_.value);
        require(EqualSid(local.sid(),remote.sid())!=FALSE,"GPU feed account mismatch");
        mapping_.value = OpenFileMappingW(FILE_MAP_READ,FALSE,id_.name(2).c_str());
        ready_.value = OpenEventW(SYNCHRONIZE,FALSE,id_.name(3).c_str());
        require(mapping_.value && ready_.value,"Cannot open GPU feed objects");
        view_.map(mapping_.value,FILE_MAP_READ);
        require(view_.sequence().load(std::memory_order_acquire)!=0,"Empty GPU feed");
        const Header h = view_.data->header;
        const auto luid = adapter(device);
        require(h.magic==version && h.pid==id_.pid && h.window==uintptr_t(window) &&
                h.generation==id_.generation && h.pixelFormat==format &&
                h.luid.LowPart==luid.LowPart && h.luid.HighPart==luid.HighPart,"Incompatible GPU feed");
        dimensions(h.width,h.height);
        width_ = h.width;
        height_ = h.height;
        ComPtr<ID3D11Device1> d;
        check(device->QueryInterface(IID_PPV_ARGS(&d)),"reader device");
        for (unsigned i=0; i<2; ++i) {
            auto& slot = slots_[i];
            check(d->OpenSharedResourceByName(id_.name(i).c_str(),DXGI_SHARED_RESOURCE_READ,
                                              IID_PPV_ARGS(&slot.texture)),"open shared texture");
            const auto desc = describe(slot.texture.Get());
            require(desc.Width==width_ && desc.Height==height_,"GPU feed extent mismatch");
            check(slot.texture.As(&slot.mutex),"reader mutex");
        }
        require(valid(),"GPU feed changed during connection");
    }

    bool valid() const noexcept {
        return id_.current() && WaitForSingleObject(process_.value,0)==WAIT_TIMEOUT;
    }
    UINT width() const noexcept { return width_; }
    UINT height() const noexcept { return height_; }
    uint64_t dropped() const noexcept { return dropped_; }

    bool framePending() const noexcept {
        return !valid() || view_.sequence().load(std::memory_order_acquire)!=seen_;
    }
    void waitForFrame(DWORD ms) const noexcept {
        if (!framePending())
            WaitForSingleObject(ready_.value,ms<16 ? ms : 16);
    }

    // The texture is borrowed only for this call. Submit a copy to a private
    // texture on the immediate context before returning from the callback.
    template<class Copy>
    bool poll(Copy&& copy) {
        using namespace detail;
        require(valid(),"GPU feed disconnected");
        const uint64_t seq = view_.sequence().load(std::memory_order_acquire);
        if (seq==seen_) return false;
        require(seq>seen_,"Invalid GPU feed sequence");
        const unsigned i = unsigned(seq&1);
        Lock lock(slots_[i],1);
        if (!lock.held) {
            const auto time = GetTickCount64();
            if (!blockedSince_) blockedSince_ = time;
            require(time-blockedSince_<250, "GPU feed mutex stalled");
            return false;
        }
        blockedSince_ = 0;
        // The producer may have wrapped around to this slot while acquiring.
        if (view_.sequence().load(std::memory_order_acquire)!=seq || !valid()) return false;
        const int64_t stamp = view_.data->stamp[i];
        require(stamp>lastStamp_ && stamp<=now()+10000,"Invalid GPU feed timestamp");
        std::forward<Copy>(copy)(slots_[i].texture.Get(),stamp);
        lock.release();
        if (seen_) dropped_ += seq-seen_-1;
        seen_ = seq;
        lastStamp_ = stamp;
        return true;
    }
};
} // namespace lens::feed
