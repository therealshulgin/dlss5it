#include "capture.hpp"
#include "desktop_damage.hpp"
#include "gpu_feed.hpp"
#include "game_request.hpp"

#include <d3d11_4.h>
#include <dwmapi.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <optional>
#include <stdexcept>
#include <utility>

namespace lens {
namespace {
using Microsoft::WRL::ComPtr;
using winrt::Windows::Graphics::SizeInt32;
namespace wgc = winrt::Windows::Graphics::Capture;
namespace dx = winrt::Windows::Graphics::DirectX;
using SurfaceAccess = ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;
// refreshPending may hold one surface across calls while the live loop is
// paused. Leave at least one other slot for WGC to publish a new image.
int framePoolSize() {
#ifdef LENS_STUDIO_PROBES
    wchar_t value[2]{};
    if (GetEnvironmentVariableW(L"DLSS5IT_TEST_WGC_BUFFERS",value,2)==1 &&
        (value[0]==L'2' || value[0]==L'3')) return value[0]-L'0';
#endif
    return 2;
}

bool resyncEnabled() {
#ifdef LENS_STUDIO_PROBES
    wchar_t value[2]{};
    if (GetEnvironmentVariableW(L"DLSS5IT_TEST_RESYNC",value,2)==1 && value[0]==L'0') return false;
#endif
    return true;
}

int64_t steadyUs() {
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

struct Arrival {
    winrt::handle event{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
    std::atomic<int64_t> us{0};
};

// A back-buffer wait can lock the worker into taking each frame just
// before its successor arrives. Check the actual callback age, not WGC's
// predicted presentation time. Work in microseconds except the return value.
struct Resync {
    int64_t nextUs=0, lastUs=0;
    unsigned stale=0;
    constexpr DWORD waitMs(int64_t now,int64_t period,int64_t delay,bool single) {
        const auto elapsed=now-lastUs;
        lastUs=now;
        // Never delay an already slow consumer or wait after a backlog.
        if (!single || period<4000 || period>20000 || elapsed>period+period/8 ||
            delay<period/2 || delay>period+1000 || now<nextUs) {
            stale=0;
            return 0;
        }
        // Four consecutive late frames, at most one attempt per second.
        if (++stale<4) return 0;
        stale=0;
        nextUs=now+1000000;
        return DWORD(std::min<int64_t>(8,(period-delay+3999)/1000));
    }
};

static_assert([] {
    Resync r;
    int64_t t=0;
    // Slow consumer, slow source, backlogged/paused, on time, then late.
    for (int i=0;i<10;++i) if (r.waitMs(t+=28000,16667,13000,true)) return false;
    for (int i=0;i<10;++i) if (r.waitMs(t+=33333,33333,24000,true)) return false;
    for (int i=0;i<10;++i) if (r.waitMs(t+=16667,16667,13000,false)) return false;
    for (int i=0;i<10;++i) if (r.waitMs(t+=16667,16667,1000,true)) return false;
    for (int i=0;i<3;++i) if (r.waitMs(t+=16667,16667,13000,true)) return false;
    if (r.waitMs(t+=16667,16667,13000,true)!=7) return false;
    for (int i=0;i<59;++i) if (r.waitMs(t+=16667,16667,13000,true)) return false;
    return true;
}());

constexpr auto format = DXGI_FORMAT_B8G8R8A8_UNORM;
constexpr auto pixelFormat = dx::DirectXPixelFormat::B8G8R8A8UIntNormalized;

RECT bounds(HMONITOR monitor) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) throw std::runtime_error("Capture monitor unavailable");
    return info.rcMonitor;
}

bool fits(RECT rect, SizeInt32 size) {
    return rect.right - rect.left == size.Width && rect.bottom - rect.top == size.Height;
}

// DWM reports physical pixels. Read both User32 rectangles in the same units,
// including when the game itself runs in a DPI-virtualized process.
struct PhysicalPixels {
    DPI_AWARENESS_CONTEXT previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ~PhysicalPixels() { if (previous) SetThreadDpiAwarenessContext(previous); }
};

bool clientRect(HWND target, RECT& rect) {
    if (IsIconic(target) || !IsWindowVisible(target) || !GetClientRect(target, &rect) || IsRectEmpty(&rect))
        return false;
    SetLastError(ERROR_SUCCESS);
    return MapWindowPoints(target, nullptr, reinterpret_cast<POINT*>(&rect), 2) ||
           GetLastError() == ERROR_SUCCESS;
}

// WGC normally excludes the invisible resize margins, but some windows
// deliver their entire User32 frame. Accept only an exact size match on
// both axes. Never estimate an inset from the DPI or clip to a monitor.
bool windowBox(HWND target, SizeInt32 size, RECT rect, RECT& box, bool cropFrame) {
    RECT frame{};
    const bool visibleBounds = SUCCEEDED(DwmGetWindowAttribute(
        target, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame)));
    if (cropFrame) {
        RECT clipped{};
        if (!visibleBounds || IsIconic(target) || !IsWindowVisible(target) ||
            !IntersectRect(&clipped, &rect, &frame) || !EqualRect(&rect, &clipped)) return false;
    }
    if (!visibleBounds || !fits(frame, size)) {
        if (!GetWindowRect(target, &frame) || !fits(frame, size)) return false;
    }
    RECT checked{};
    if (!cropFrame && (!clientRect(target, checked) || !EqualRect(&rect, &checked))) return false;
    if (rect.left < frame.left || rect.top < frame.top ||
        rect.right > frame.right || rect.bottom > frame.bottom) return false;
    box = rect;
    OffsetRect(&box, -frame.left, -frame.top);
    return true;
}

void check(HRESULT hr, const char* stage) {
    if (FAILED(hr)) {
        throw std::runtime_error(std::format("Capture {} failed (0x{:08X})", stage, unsigned(hr)));
    }
}

std::runtime_error captureError(const winrt::hresult_error& e) {
    return std::runtime_error(std::format("Windows Graphics Capture (0x{:08X}): {}",
        static_cast<unsigned>(e.code().value), winrt::to_string(e.message())));
}

// LastPresentTime uses QPC ticks. Convert to the 100 ns units of WGC
// without multiplying the entire machine uptime by ten million.
constexpr int64_t qpc100ns(int64_t ticks,int64_t frequency) {
    return ticks/frequency*10000000 + (ticks%frequency)*10000000/frequency;
}
static_assert(qpc100ns(12345678901234LL,10000000)==12345678901234LL);
static_assert(qpc100ns(4500000,3000000)==15000000);

// One duplication per selected output. Leave the last frame acquired
// until just before the next request, so DXGI can coalesce desktop changes
// while the model is busy. No published texture aliases this DXGI surface.
struct DesktopStream {
    ComPtr<IDXGIOutputDuplication> source;
    ComPtr<ID3D11Texture2D> pending;
    DXGI_OUTDUPL_FRAME_INFO info{};
    DesktopDamage damage;
    int64_t frequency=0, stamp=0, receivedUs=0, openedUs=0;
    bool owned=false, lost=false, inspected=false;
    UINT width=0, height=0;

    bool open(ID3D11Device* device,HMONITOR wanted,RECT bounds) {
        LARGE_INTEGER hz{};
        if (!QueryPerformanceFrequency(&hz) || hz.QuadPart<=0) return false;
        frequency=hz.QuadPart;
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        if (FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgi))) ||
            FAILED(dxgi->GetAdapter(&adapter))) return false;
        // Never silently duplicate another output, including an internal
        // panel wired to a laptop's integrated GPU.
        for (UINT i=0;;++i) {
            ComPtr<IDXGIOutput> output;
            if (FAILED(adapter->EnumOutputs(i,&output))) return false;
            DXGI_OUTPUT_DESC desc{};
            if (FAILED(output->GetDesc(&desc)) || desc.Monitor!=wanted) continue;
            if (!desc.AttachedToDesktop || !EqualRect(&desc.DesktopCoordinates,&bounds) ||
                desc.Rotation!=DXGI_MODE_ROTATION_IDENTITY) return false;
            ComPtr<IDXGIOutput6> advanced;
            DXGI_OUTPUT_DESC1 color{};
            if (SUCCEEDED(output.As(&advanced)) &&
                (FAILED(advanced->GetDesc1(&color)) ||
                 color.ColorSpace!=DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709)) return false;
            ComPtr<IDXGIOutput1> capable;
            if (FAILED(output.As(&capable)) ||
                FAILED(capable->DuplicateOutput(device,&source))) return false;
            DXGI_OUTDUPL_DESC mode{};
            source->GetDesc(&mode);
            width=UINT(bounds.right-bounds.left);
            height=UINT(bounds.bottom-bounds.top);
            openedUs=steadyUs();
            return mode.Rotation==DXGI_MODE_ROTATION_IDENTITY && mode.ModeDesc.Format==format &&
                   mode.ModeDesc.Width==width && mode.ModeDesc.Height==height;
        }
    }

    void release() {
        pending.Reset();
        if (std::exchange(owned,false) && FAILED(source->ReleaseFrame())) lost=true;
    }
    ~DesktopStream() { release(); }

    // Both the scheduling probes and the worker wait can acquire a frame.
    // Only poll() publishes, switches capture method or changes the crop.
    bool receive(DWORD timeout,uint64_t& discarded) {
        if (pending || lost) return true;
        release();
        if (lost) return true;
        info={};
        inspected=false;
        ComPtr<IDXGIResource> frame;
        const HRESULT hr=source->AcquireNextFrame(std::min<DWORD>(timeout,8),&info,&frame);
        if (FAILED(hr) && hr!=DXGI_ERROR_WAIT_TIMEOUT) {
            lost=true;
            return true;
        }
        owned=SUCCEEDED(hr);
        // Hardware cursor updates alone carry neither a desktop timestamp
        // nor new pixels. An idle desktop after the first image is valid.
        if (!owned || !info.LastPresentTime.QuadPart) {
            lost=!stamp && steadyUs()-openedUs>1500000;
            return lost;
        }
        if (!frame || FAILED(frame.As(&pending))) {
            lost=true;
            return true;
        }
        D3D11_TEXTURE2D_DESC desc{};
        pending->GetDesc(&desc);
        lost=desc.Width!=width || desc.Height!=height || desc.Format!=format;
        if (lost) return true;
        if (info.AccumulatedFrames>1) discarded+=info.AccumulatedFrames-1;
        stamp=qpc100ns(info.LastPresentTime.QuadPart,frequency);
        receivedUs=steadyUs();
        return true;
    }
};
} // namespace

// Restrict the lifetime of WinRT factories to the worker's MTA. Reopening
// a lens leases this bridge, but never an old frame or capture session.
struct CaptureContext::Shared {
    Gpu& gpu;
    ComPtr<ID3D11Device5> device;
    ComPtr<ID3D11DeviceContext4> context;
    ComPtr<ID3D11Fence> sync11;
    ComPtr<ID3D12Fence> sync12;
    uint64_t serial = 0;
    dx::Direct3D11::IDirect3DDevice captureDevice{nullptr};
    winrt::com_ptr<IGraphicsCaptureItemInterop> factory;
    wgc::IDirect3D11CaptureFramePoolStatics2 creator{nullptr};
    // Keep only the descriptor of this monitor while the worker is alive.
    // It holds no images. CreateForMonitor on every reopen was associated
    // with an extra process handle each time, even without creating a pool.
    HMONITOR display=nullptr;
    wgc::GraphicsCaptureItem screenItem{nullptr};
    std::shared_ptr<std::atomic_bool> invalid;
    winrt::event_token monitorToken{};

    void clearScreen() noexcept {
        if (screenItem && monitorToken.value)
            try { screenItem.Closed(monitorToken); } catch (const winrt::hresult_error&) {}
        screenItem=nullptr;
        display=nullptr;
        monitorToken={};
    }
    wgc::GraphicsCaptureItem screen(HMONITOR wanted) {
        if (display!=wanted || !screenItem || invalid->load()) {
            clearScreen();
            invalid=std::make_shared<std::atomic_bool>(false);
            check(factory->CreateForMonitor(wanted,winrt::guid_of<wgc::IGraphicsCaptureItem>(),
                winrt::put_abi(screenItem)), "CreateForMonitor");
            monitorToken=screenItem.Closed([flag=invalid](auto&&,auto&&) { flag->store(true); });
            display=wanted;
        }
        return screenItem;
    }

    winrt::handle share(ID3D12DeviceChild* object) const {
        winrt::handle handle;
        check(gpu.device()->CreateSharedHandle(object, nullptr, GENERIC_ALL, nullptr, handle.put()),
              "CreateSharedHandle");
        return handle;
    }

    void createDevice() {
        ComPtr<IDXGIFactory4> dxgiFactory;
        ComPtr<IDXGIAdapter> adapter;
        check(CreateDXGIFactory2(0, IID_PPV_ARGS(&dxgiFactory)), "DXGI factory");
        check(dxgiFactory->EnumAdapterByLuid(gpu.device()->GetAdapterLuid(), IID_PPV_ARGS(&adapter)),
              "matching D3D11 adapter");
        ComPtr<ID3D11Device> base;
        ComPtr<ID3D11DeviceContext> immediate;
        check(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
              D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
              &base, nullptr, &immediate), "D3D11 device");
        check(base.As(&device), "ID3D11Device5");
        check(immediate.As(&context), "ID3D11DeviceContext4");
        ComPtr<ID3D11Multithread> threading;
        check(immediate.As(&threading), "ID3D11Multithread");
        threading->SetMultithreadProtected(TRUE);

        check(gpu.device()->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&sync12)),
              "shared fence");
        auto fenceHandle = share(sync12.Get());
        check(device->OpenSharedFence(fenceHandle.get(), IID_PPV_ARGS(&sync11)), "OpenSharedFence");
    }

    explicit Shared(Gpu& owner) : gpu(owner) { createDevice(); }

    void ensureWindows() {
        if (creator) return;
        if (!wgc::GraphicsCaptureSession::IsSupported())
            throw std::runtime_error("Windows Graphics Capture unavailable");
        ComPtr<IDXGIDevice> dxgi;
        check(device.As(&dxgi), "IDXGIDevice");
        winrt::com_ptr<::IInspectable> inspectable;
        check(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(), inspectable.put()), "WinRT D3D11 device");
        captureDevice = inspectable.as<dx::Direct3D11::IDirect3DDevice>();
        factory=winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        creator=winrt::get_activation_factory<wgc::Direct3D11CaptureFramePool,wgc::IDirect3D11CaptureFramePoolStatics2>();
    }
    ~Shared() {
        clearScreen();
        if (captureDevice) try { captureDevice.Close(); } catch (const winrt::hresult_error&) {}
    }
};

std::shared_ptr<CaptureContext::Shared> CaptureContext::acquire() {
    if (!device_) device_=std::make_shared<Shared>(gpu_);
    if (device_.use_count()!=1) throw std::logic_error("Overlapping captures");
    return device_;
}

struct Capture::Impl {
    std::shared_ptr<CaptureContext::Shared> link;
    Gpu& gpu;
    const bool managedReads;
    const HMONITOR monitor;
    const HWND target;
    const bool cropFrame;
    const RECT desktop;
    // A movable crop of a streamed HWND can be re-cut even if the app
    // stops drawing. Lease one additional WGC surface for that snapshot
    // instead of copying the whole window before copying its visible crop.
    const int poolSize = framePoolSize() + int(cropFrame);
    SizeInt32 extent{};
    ComPtr<ID3D11Device5>& device=link->device;
    ComPtr<ID3D11DeviceContext4>& context=link->context;
    ComPtr<ID3D11Texture2D> cached, crop11;
    Texture crop12;
    uint64_t discarded = 0;
    uint64_t contentSerial = 0;
    int64_t timestamp = 0;
    RECT last{}, lastBox{};
    bool available = false;
    unsigned mismatches = 0;

    wgc::GraphicsCaptureItem item{nullptr};
    wgc::Direct3D11CaptureFramePool pool{nullptr};
    wgc::Direct3D11CaptureFrame pending{nullptr};
    wgc::Direct3D11CaptureFrame snapshot{nullptr};
    wgc::GraphicsCaptureSession session{nullptr};
    std::shared_ptr<std::atomic_bool> closed = std::make_shared<std::atomic_bool>(false);
    winrt::event_token closedToken{};
    std::shared_ptr<Arrival> wake = std::make_shared<Arrival>();
    const bool catchUp=resyncEnabled();
    Resync cadence;
    winrt::event_token readyToken{};
    std::unique_ptr<feed::Consumer> reader;
    std::unique_ptr<DesktopStream> duplication;
#ifdef LENS_STUDIO_PROBES
    DesktopStats desktopStats{};
#endif
    feed::GameRequest gameRequest;
    bool preferDirect = false;
    int64_t nextProbe = 0;

    Impl(CaptureContext& owner, HMONITOR screen, HWND window, bool crop)
        : link(owner.acquire()), gpu(link->gpu), managedReads(owner.managedReads_),
          monitor(screen), target(window), cropFrame(crop),
          desktop(screen ? bounds(screen) : RECT{}) {
        if (!monitor && !IsWindow(target)) throw std::invalid_argument("Invalid capture target");
    }
    void start(bool preferDuplication=false) {
        if (preferDuplication && monitor) {
            duplication=std::make_unique<DesktopStream>();
            if (duplication->open(device.Get(),monitor,desktop)) return;
            duplication.reset();
        }
        if (preferDirect && feed::available(target)) return; // Verify crop before opening either source.
        startWindows();
    }

    void startWindows() {
        link->ensureWindows();
        closed=std::make_shared<std::atomic_bool>(false);
        wake=std::make_shared<Arrival>();
        cadence={};
        auto& factory=link->factory;
        const auto iid = winrt::guid_of<wgc::IGraphicsCaptureItem>();
        if (target)
            check(factory->CreateForWindow(target, iid, winrt::put_abi(item)), "CreateForWindow");
        else item=link->screen(monitor);
        extent = item.Size();
        if (monitor && !fits(desktop, extent))
            throw std::runtime_error("Capture monitor and physical desktop have different dimensions");
        if (extent.Width <= 0 || extent.Height <= 0)
            throw std::runtime_error("Capture target is empty");
        pool=link->creator.CreateFreeThreaded(link->captureDevice,pixelFormat,poolSize,extent);
        session = pool.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(false);
        if (auto pacing=session.try_as<wgc::IGraphicsCaptureSession5>()) {
            // Some 24H2 builds ignore zero as the first requested interval.
            // Explicitly request 1 ms, well below a desktop refresh period.
            try { pacing.MinUpdateInterval(std::chrono::milliseconds(1)); }
            catch (const winrt::hresult_error&) {} // Older runtimes use their own cadence.
        }
        // Do not request new permissions. Windows may retain the capture indicator.
        if (auto border = session.try_as<wgc::IGraphicsCaptureSession3>()) {
            try { border.IsBorderRequired(false); } catch (const winrt::hresult_error&) {}
        }
        closedToken = item.Closed([flag = closed](auto&&, auto&&) { flag->store(true); });
        if (!wake->event) throw std::runtime_error("WGC event allocation failed");
        readyToken=pool.FrameArrived([signal=wake](auto&&,auto&&) {
            signal->us.store(steadyUs());
            SetEvent(signal->event.get());
        });
        session.StartCapture();
    }

    void stopWindows() noexcept {
        if (pool && readyToken.value) try { pool.FrameArrived(readyToken); } catch (const winrt::hresult_error&) {}
        if (item && closedToken.value) try { item.Closed(closedToken); } catch (const winrt::hresult_error&) {}
        if (session) try { session.Close(); } catch (const winrt::hresult_error&) {}
        session=nullptr;
        if (pending) try { pending.Close(); } catch (const winrt::hresult_error&) {}
        if (snapshot) try { snapshot.Close(); } catch (const winrt::hresult_error&) {}
        if (pool) try { pool.Close(); } catch (const winrt::hresult_error&) {}
        closedToken=readyToken={};
        pending=snapshot=nullptr;
        pool=nullptr;
        item=nullptr;
    }

    ~Impl() {
        stopWindows();
        crop11.Reset();
        cached.Reset();
        context->Flush();
    }

    void resize(UINT w, UINT h) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = w;
        desc.Height = h;
        desc.DepthOrArraySize = desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
        Texture texture;
        check(gpu.device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_SHARED, &desc,
              D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&texture)), "shared crop");
        auto shared = link->share(texture.Get());
        ComPtr<ID3D11Texture2D> view;
        check(device->OpenSharedResource1(shared.get(), IID_PPV_ARGS(&view)), "OpenSharedResource1");
        crop11 = std::move(view);
        crop12 = std::move(texture);
    }

    static ComPtr<ID3D11Texture2D> source(const wgc::Direct3D11CaptureFrame& frame) {
        auto surface = frame.Surface().as<SurfaceAccess>();
        ComPtr<ID3D11Texture2D> src;
        check(surface->GetInterface(IID_PPV_ARGS(&src)), "capture surface");
        return src;
    }

    void cacheDesktop(ID3D11Texture2D* src,const DesktopDamage* changes=nullptr) {
        // Both backends can stop producing frames on an idle desktop. Keep an owned GPU
        // snapshot so moving the lens can still update the crop immediately.
        const UINT w=UINT(desktop.right-desktop.left), h=UINT(desktop.bottom-desktop.top);
        if (cached && changes && changes->count && changes->pixels<uint64_t(w)*h/2) {
            for (const auto& r : changes->regions()) {
                const D3D11_BOX box{UINT(r.left),UINT(r.top),0,UINT(r.right),UINT(r.bottom),1};
                context->CopySubresourceRegion(cached.Get(),0,box.left,box.top,0,src,0,&box);
            }
#ifdef LENS_STUDIO_PROBES
            ++desktopStats.partialCopies;
            desktopStats.partialPixels+=changes->pixels;
#endif
            return;
        }
        if (!cached) {
            D3D11_TEXTURE2D_DESC desc{};
            src->GetDesc(&desc);
            desc.Width = w;
            desc.Height = h;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = desc.CPUAccessFlags = desc.MiscFlags = 0;
            check(device->CreateTexture2D(&desc, nullptr, &cached), "capture snapshot");
        }
        const D3D11_BOX valid{0, 0, 0, w, h, 1};
        context->CopySubresourceRegion(cached.Get(), 0, 0, 0, 0, src, 0, &valid);
#ifdef LENS_STUDIO_PROBES
        if (duplication) ++desktopStats.fullCopies;
#endif
    }

    // Called after acquisition by both the generation preemption probe
    // and poll(). Never change the published texture, timestamp or serial
    // here. After an off-crop edit a later recrop still needs its pixels,
    // even if this was the last frame before the desktop went idle.
    bool consumeOutside(RECT rect,const DesktopDamage*& changes) {
        auto& stream=*duplication;
        if (!stream.pending || stream.lost || !available || !cached || cached.Get()==crop11.Get() ||
            !EqualRect(&rect,&last) || EqualRect(&rect,&desktop)) return false;
        if (!stream.inspected) {
            stream.inspected=true;
            stream.lost=!stream.damage.read(*stream.source.Get(),stream.info,LONG(stream.width),LONG(stream.height));
        }
        if (stream.lost || !stream.damage.count) return false;
        changes=&stream.damage;
        if (changes->touches(lastBox)) return false;
        cacheDesktop(stream.pending.Get(),changes);
        context->Flush();
        stream.pending.Reset();
#ifdef LENS_STUDIO_PROBES
        ++desktopStats.outside;
#endif
        return true;
    }

    wgc::Direct3D11CaptureFrame nextFrame(bool live=true) {
        // Bound the drain even when the source outruns the consumer.
        auto latest=std::exchange(pending,nullptr);
        const auto droppedBefore=discarded;
        const bool held=bool(latest);
        for (int i = 0; i < poolSize; ++i) {
            auto next = pool.TryGetNextFrame();
            if (!next) break;
            if (latest) { latest.Close(); ++discarded; }
            latest = std::move(next);
        }
        if (!catchUp || !latest) return latest;
        const auto now=steadyUs();
        const auto period=(latest.SystemRelativeTime().count()-timestamp)/10;
        const bool single=live && !held && timestamp && discarded==droppedBefore;
        if (const auto ms=cadence.waitMs(now,period,now-wake->us.load(),single)) {
            // Hold the original until a replacement is actually available.
            // A pause or a still source must never lose its last update.
            // A nonblocking poll may have consumed the frame without
            // consuming its auto-reset signal. Recheck after clearing it
            // so that a racing arrival cannot be lost.
            ResetEvent(wake->event.get());
            auto newer=pool.TryGetNextFrame();
            if (!newer) {
                WaitForSingleObject(wake->event.get(),ms);
                newer=pool.TryGetNextFrame();
            }
            if (newer) {
                latest.Close();
                ++discarded;
                latest=std::move(newer);
            }
        }
        return latest;
    }

    void publish(ID3D11Texture2D* src, RECT region) {
        const UINT w = UINT(region.right - region.left), h = UINT(region.bottom - region.top);
        if (!crop12 || crop12->GetDesc().Width != w || crop12->GetDesc().Height != h) resize(w, h);
        const D3D11_BOX box{UINT(region.left), UINT(region.top), 0, UINT(region.right), UINT(region.bottom), 1};

        // Live has already waited for every submitted D3D12 read at the
        // previous Present. Avoid sending a second release across APIs.
        // Other callers can use a raw D3D12 queue and need the handshake.
        if (!managedReads || !gpu.retired()) {
            check(gpu.queue()->Signal(link->sync12.Get(), ++link->serial), "release crop");
            check(context->Wait(link->sync11.Get(), link->serial), "wait for release");
        }
        // All writes share this immediate context. Always keep the forward
        // signal and wait: a newly acquired producer texture can still be busy.
        context->CopySubresourceRegion(crop11.Get(), 0, 0, 0, 0, src, 0, &box);
        check(context->Signal(link->sync11.Get(), ++link->serial), "publish crop");
        context->Flush();
        check(gpu.queue()->Wait(link->sync12.Get(), link->serial), "wait for crop");
        ++contentSerial;
        available = true;
    }

    // The source and lens can move together. Report a placement change
    // without copying the same local box or advancing contentSerial.
    bool placeUnchanged(RECT rect) {
        if (EqualRect(&rect,&last)) return false;
        last=rect;
        return true;
    }

    bool windowSizeReady(wgc::Direct3D11CaptureFrame& frame) {
        if (!frame) return true;
        const auto size = frame.ContentSize();
        if (size.Width == extent.Width && size.Height == extent.Height) return true;
        // This surface can still have the old allocation. Discard it,
        // release all borrowed frames and wait for a complete one.
        frame.Close();
        frame = nullptr;
        if (snapshot) { snapshot.Close(); snapshot=nullptr; }
        cached.Reset();
        lastBox = {};
        available = false;
        if (size.Width > 0 && size.Height > 0) {
            pool.Recreate(link->captureDevice, pixelFormat, poolSize, size);
            extent = size;
        }
        return false;
    }

    bool pollFrameCrop(RECT rect) {
        const bool held=bool(pending);
        auto frame = nextFrame();
        if (!windowSizeReady(frame)) return false;
        const bool fresh = bool(frame);
        if (frame) {
            // Some windowed renderers deliver two updates for one DWM
            // timestamp. Give a replacement one poll to arrive. If the
            // source goes idle, the next poll still publishes this frame.
            if (!held && available && EqualRect(&rect,&last) &&
                timestamp==frame.SystemRelativeTime().count()) {
                pending=std::move(frame);
                return false;
            }
            // Retain the complete HWND even while a move makes the requested
            // screen rectangle temporarily invalid. WGC can then go idle.
            if (snapshot) snapshot.Close();
            snapshot=std::move(frame);
            timestamp=snapshot.SystemRelativeTime().count();
        }
        RECT box{};
        if (!snapshot || !windowBox(target, extent, rect, box, true)) {
            available = false;
            return false;
        }
        // Moving the source can change the texture offset without changing
        // the screen rectangle. Reuse pixels only for the same local box.
        if (!fresh && available && EqualRect(&box,&lastBox)) return placeUnchanged(rect);
        auto src=source(snapshot);
        D3D11_TEXTURE2D_DESC desc{};
        src->GetDesc(&desc);
        if (desc.Format!=format || desc.Width<UINT(extent.Width) || desc.Height<UINT(extent.Height))
            throw std::runtime_error("Capture surface changed, restart the capture session");
        publish(src.Get(), box);
        lastBox = box;
        last = rect;
        return true;
    }

    void invalidate() {
        cached.Reset();
        timestamp=0;
        mismatches=0;
        last=lastBox={};
        available=false;
    }

    // The producer shares the client only. A streaming crop which includes
    // the title bar must stay on the ordinary HWND capture for exact coverage.
    std::optional<bool> pollDirect(RECT rect) {
        const auto now=steadyUs();
        if (!reader) {
            if (now<nextProbe) return {};
            nextProbe=now+250000;
        }
        RECT client{}, clipped{};
        if (!clientRect(target,client) || !IntersectRect(&clipped,&client,&rect) ||
            !EqualRect(&clipped,&rect) || (!cropFrame && !EqualRect(&client,&rect))) {
            gameRequest.clear();
            return {};
        }
        gameRequest.update(target,device.Get(),UINT(client.right-client.left),UINT(client.bottom-client.top));
        if (!reader && !feed::available(target)) return {};
        if (!reader) reader=std::make_unique<feed::Consumer>(device.Get(),target);
        if (reader->width()!=UINT(client.right-client.left) ||
            reader->height()!=UINT(client.bottom-client.top)) return {};
        RECT box=rect;
        OffsetRect(&box,-client.left,-client.top);
        const bool fresh=reader->poll([&](ID3D11Texture2D* frame,int64_t stamp) {
            // Keep a working Windows session until a first validated
            // publication arrives. A stale advertisement is not a frame.
            if (session) invalidate();
            // Only a movable subregion needs a separate full-size snapshot
            // for recropping when the producer is paused or showing a photo.
            if (cropFrame && !EqualRect(&rect,&client)) {
                if (!cached) {
                    D3D11_TEXTURE2D_DESC desc{};
                    frame->GetDesc(&desc);
                    desc.BindFlags=desc.MiscFlags=0;
                    check(device->CreateTexture2D(&desc,nullptr,&cached),"GPU snapshot");
                }
                context->CopyResource(cached.Get(),frame);
                context->Flush();
            } else {
                cached.Reset();
                publish(frame,box);
            }
            timestamp=stamp;
        });
        if (!fresh && (session || !available)) return {};
        if (session) stopWindows();
        if (!fresh && EqualRect(&lastBox,&box)) return placeUnchanged(rect);
        if (!fresh && !cached) {
            // Last frame was the whole client. Keep its GPU texture while
            // publish() allocates a different-sized crop.
            cached=crop11;
        }
        if (cached) publish(cached.Get(),box);
        last=rect;
        lastBox=box;
        return true;
    }

    bool pollWindow(RECT rect) {
        PhysicalPixels dpi;
        if (!dpi.previous) throw std::runtime_error("Physical capture coordinates unavailable");
        if (preferDirect) {
            try {
                if (auto result=pollDirect(rect)) return *result;
            } catch (const std::runtime_error& e) {
                OutputDebugStringA(e.what());
                check(device->GetDeviceRemovedReason(),"D3D11 GPU input");
            }
            if (reader) {
                discarded+=reader->dropped();
                reader.reset();
                if (!session) invalidate();
                nextProbe=steadyUs()+250000;
            }
            if (!session) startWindows();
        }
        if (cropFrame) return pollFrameCrop(rect);
        RECT current{};
        const bool visible = clientRect(target, current);
        // Preserve a stationary game's texture across a pure translation,
        // but never make it available for a changed client size.
        if (!visible || current.right - current.left != last.right - last.left ||
            current.bottom - current.top != last.bottom - last.top) lastBox = {};
        if (!visible || !EqualRect(&current, &rect)) {
            available = false;
            return false;
        }

        auto frame = nextFrame();
        if (!frame && available && EqualRect(&last, &rect)) return false;
        available = false;
        if (!frame && IsRectEmpty(&lastBox)) return false;
        if (!windowSizeReady(frame)) return false;

        RECT box{};
        // During a move DWM can still report the old frame origin. A pure
        // translation cannot change the client inset within that frame.
        if (!windowBox(target, extent, rect, box, false) ||
            (!IsRectEmpty(&lastBox) && !EqualRect(&rect, &last) && !EqualRect(&box, &lastBox))) {
            if (frame) frame.Close();
            if (frame && ++mismatches>=6)
                throw std::runtime_error("Window frame insets changed");
            return false;
        }
        mismatches=0;
        if (!frame) {
            // WGC need not emit a new frame when just the HWND position changes.
            if (!EqualRect(&lastBox, &box)) return false;
            available = true;
        } else {
            auto src = source(frame);
            D3D11_TEXTURE2D_DESC desc{};
            src->GetDesc(&desc);
            if (desc.Format != format) throw std::runtime_error("Unexpected WGC window pixel format");
            if (desc.Width < UINT(extent.Width) || desc.Height < UINT(extent.Height)) {
                src.Reset();
                frame.Close();
                lastBox = {};
                return false;
            }
            // Unlike monitor mode, no separate desktop snapshot is needed.
            publish(src.Get(), box);
            src.Reset();
            timestamp = frame.SystemRelativeTime().count();
            frame.Close();
        }
        lastBox = box;
        last = rect;
        return true;
    }

    bool poll(RECT rect) {
        if ((session && closed->load()) || (target && !IsWindow(target)))
            throw std::runtime_error("Capture target closed");
        check(device->GetDeviceRemovedReason(), "D3D11 device status");
        if (target) return pollWindow(rect);

        const auto current = bounds(monitor);
        if (!EqualRect(&current, &desktop))
            throw std::runtime_error("Capture ended or monitor layout changed");
        RECT clipped{};
        if (!IntersectRect(&clipped, &rect, &desktop) || !EqualRect(&rect, &clipped))
            throw std::invalid_argument("Capture rectangle must be inside one monitor");
        ComPtr<ID3D11Texture2D> pixels;
        const DesktopDamage* changes=nullptr;
        wgc::Direct3D11CaptureFrame frame{nullptr};
        if (duplication) {
            // A wait may have acquired a frame before a pause or a long
            // presentation. Release it to catch up, preserving a snapshot
            // in case this was the last frame before the desktop went idle.
            if (!duplication->lost && duplication->pending && steadyUs()-duplication->receivedUs>4000) {
                cacheDesktop(duplication->pending.Get());
                context->Flush();
                pixels=cached;
                duplication->release();
            }
            duplication->receive(0,discarded);
            // A held frame may have changed the crop. Never suppress its
            // publication based solely on a replacement's metadata.
            if (!pixels && consumeOutside(rect,changes)) return false;
            if (duplication->lost) {
                // Discard all stale pixels. Use WGC for the remainder of
                // this session, avoiding repeated attempts on a busy output.
                duplication.reset();
                invalidate();
                startWindows();
                return false;
            }
            if (duplication->pending) {
                if (pixels) ++discarded;
                pixels=std::move(duplication->pending);
            }
        } else {
            frame=nextFrame();
            if (frame) {
                pixels=source(frame);
                D3D11_TEXTURE2D_DESC desc{};
                pixels->GetDesc(&desc);
                if (!fits(desktop,frame.ContentSize()) || UINT(extent.Width)>desc.Width ||
                    UINT(extent.Height)>desc.Height || desc.Format!=format)
                    throw std::runtime_error("Capture surface changed");
                timestamp=frame.SystemRelativeTime().count();
            }
        }
        if (!pixels && !cached && crop11 && EqualRect(&last,&desktop) && !EqualRect(&last,&rect)) {
            // The previous full-monitor crop is a complete snapshot. Retain
            // it until resize() gives us a separate destination, even when
            // there is no new frame on an idle desktop.
            cached=crop11;
        }
        if (!pixels && (!cached || EqualRect(&rect, &last))) return false;
        OffsetRect(&clipped, -desktop.left, -desktop.top);
        // A full-monitor crop is already a persistent snapshot. Avoid the
        // separate 4K copy while preserving re-cropping on a static desktop.
        if (pixels && EqualRect(&rect,&desktop)) {
            publish(pixels.Get(),clipped);
            cached.Reset();
        } else {
            if (pixels && pixels.Get()!=cached.Get()) cacheDesktop(pixels.Get(),changes);
            publish(cached.Get(), clipped);
        }
        pixels.Reset();
        if (frame) frame.Close();
        if (duplication) timestamp=duplication->stamp;
        lastBox=clipped;
        last = rect;
        return true;
    }
};

Capture::Capture(CaptureContext& gpu, HMONITOR monitor, bool preferDuplication) try
    : impl_(std::make_unique<Impl>(gpu, monitor, nullptr, false)) {
    impl_->start(preferDuplication);
}
catch (const winrt::hresult_error& e) {
    throw captureError(e);
}

Capture::Capture(CaptureContext& gpu, HWND target, bool cropFrame, bool preferDirect) try : impl_(std::make_unique<Impl>(gpu, nullptr, target, cropFrame)) {
    impl_->preferDirect=preferDirect;
    impl_->start();
}
catch (const winrt::hresult_error& e) {
    throw captureError(e);
}

Capture::~Capture() = default;

bool Capture::framePending() try {
    if (impl_->reader) return impl_->reader->framePending();
    if (impl_->duplication) {
        const DesktopDamage* changes=nullptr;
        return impl_->duplication->receive(0,impl_->discarded) && !impl_->consumeOutside(impl_->last,changes);
    }
    if (impl_->closed->load()) return true;
    if (!impl_->pending && impl_->pool) impl_->pending=impl_->pool.TryGetNextFrame();
    return bool(impl_->pending);
} catch (const winrt::hresult_error&) {
    // Yield to poll(), which handles capture loss on the normal retry path.
    return true;
}

void Capture::refreshPending() try {
    if (!impl_->pool) return; // The producer already retains the latest frame.
    if (impl_->closed->load()) throw std::runtime_error("Capture target closed");
    impl_->pending=impl_->nextFrame(false);
} catch (const winrt::hresult_error& e) {
    throw captureError(e);
}

bool Capture::poll(RECT screenRect) try {
    return impl_->poll(screenRect);
} catch (const winrt::hresult_error& e) {
    throw captureError(e);
}

ID3D12Resource* Capture::texture() const { return impl_->available ? impl_->crop12.Get() : nullptr; }
int64_t Capture::time100ns() const { return impl_->available ? impl_->timestamp : 0; }
uint64_t Capture::contentSerial() const { return impl_->contentSerial; }
uint64_t Capture::dropped() const { return impl_->discarded+(impl_->reader ? impl_->reader->dropped() : 0); }
bool Capture::directGpu() const { return bool(impl_->reader); }
bool Capture::desktopDuplication() const { return bool(impl_->duplication); }
#ifdef LENS_STUDIO_PROBES
Capture::DesktopStats Capture::desktopStats() const { return impl_->desktopStats; }
void Capture::simulateDuplicationLoss() {
    if (!impl_->duplication) throw std::logic_error("No desktop duplication session");
    impl_->duplication->lost=true;
}
#endif
void Capture::waitForFrame(DWORD ms) const {
    if (impl_->pending) return; // A frame was already drained during the GPU submission.
    if (impl_->reader) impl_->reader->waitForFrame(ms);
    else if (impl_->duplication) impl_->duplication->receive(ms,impl_->discarded);
    else WaitForSingleObject(impl_->wake->event.get(),ms);
}

} // namespace lens
