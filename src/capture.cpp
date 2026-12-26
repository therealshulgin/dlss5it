#include "capture.hpp"

#include <d3d11_4.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <atomic>
#include <format>
#include <stdexcept>

namespace lens {
namespace {
using Microsoft::WRL::ComPtr;
namespace wgc = winrt::Windows::Graphics::Capture;
namespace dx = winrt::Windows::Graphics::DirectX;
using SurfaceAccess = ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;
constexpr int poolSize = 3;
constexpr auto format = DXGI_FORMAT_B8G8R8A8_UNORM;

RECT bounds(HMONITOR monitor) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) throw std::runtime_error("Capture monitor unavailable");
    return info.rcMonitor;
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
} // namespace

struct Capture::Impl {
    Gpu& gpu;
    const HMONITOR monitor;
    const RECT desktop;
    ComPtr<ID3D11Device5> device;
    ComPtr<ID3D11DeviceContext4> context;
    ComPtr<ID3D11Texture2D> cached, crop11;
    Texture crop12;
    ComPtr<ID3D11Fence> sync11;
    ComPtr<ID3D12Fence> sync12;
    uint64_t serial = 0;
    int64_t timestamp = 0;
    RECT last{};

    dx::Direct3D11::IDirect3DDevice captureDevice{nullptr};
    wgc::GraphicsCaptureItem item{nullptr};
    wgc::Direct3D11CaptureFramePool pool{nullptr};
    wgc::GraphicsCaptureSession session{nullptr};
    std::shared_ptr<std::atomic_bool> closed = std::make_shared<std::atomic_bool>(false);
    winrt::event_token closedToken{};

    winrt::handle share(ID3D12DeviceChild* object) const {
        winrt::handle handle;
        check(gpu.device()->CreateSharedHandle(object, nullptr, GENERIC_ALL, nullptr, handle.put()),
              "CreateSharedHandle");
        return handle;
    }

    void createDevice() {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> adapter;
        check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "DXGI factory");
        check(factory->EnumAdapterByLuid(gpu.device()->GetAdapterLuid(), IID_PPV_ARGS(&adapter)),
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
        ComPtr<IDXGIDevice> dxgi;
        check(base.As(&dxgi), "IDXGIDevice");
        winrt::com_ptr<::IInspectable> inspectable;
        check(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(), inspectable.put()), "WinRT D3D11 device");
        captureDevice = inspectable.as<dx::Direct3D11::IDirect3DDevice>();
    }

    Impl(Gpu& owner, HMONITOR screen) : gpu(owner), monitor(screen), desktop(bounds(screen)) {
        if (!wgc::GraphicsCaptureSession::IsSupported())
            throw std::runtime_error("Windows Graphics Capture unavailable");
        createDevice();
        auto factory = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        check(factory->CreateForMonitor(monitor, winrt::guid_of<wgc::IGraphicsCaptureItem>(),
              winrt::put_abi(item)), "CreateForMonitor");
        const auto size = item.Size();
        if (size.Width != desktop.right - desktop.left || size.Height != desktop.bottom - desktop.top)
            throw std::runtime_error("Capture monitor and physical desktop have different dimensions");
        pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(
            captureDevice, dx::DirectXPixelFormat::B8G8R8A8UIntNormalized, poolSize, size);
        session = pool.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(false);
        // Do not request new permissions. Windows may retain the capture indicator.
        if (auto border = session.try_as<wgc::IGraphicsCaptureSession3>()) {
            try { border.IsBorderRequired(false); } catch (const winrt::hresult_error&) {}
        }
        closedToken = item.Closed([flag = closed](auto&&, auto&&) { flag->store(true); });
        session.StartCapture();
    }

    ~Impl() {
        item.Closed(closedToken);
        try { session.Close(); } catch (const winrt::hresult_error&) {}
        try { pool.Close(); } catch (const winrt::hresult_error&) {}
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
        auto shared = share(texture.Get());
        ComPtr<ID3D11Texture2D> view;
        check(device->OpenSharedResource1(shared.get(), IID_PPV_ARGS(&view)), "OpenSharedResource1");
        crop11 = std::move(view);
        crop12 = std::move(texture);
    }

    void cache(const wgc::Direct3D11CaptureFrame& frame) {
        auto surface = frame.Surface().as<SurfaceAccess>();
        ComPtr<ID3D11Texture2D> src;
        check(surface->GetInterface(IID_PPV_ARGS(&src)), "capture surface");
        D3D11_TEXTURE2D_DESC desc{};
        src->GetDesc(&desc);
        const auto size = frame.ContentSize();
        if (size.Width != desktop.right - desktop.left || size.Height != desktop.bottom - desktop.top ||
            UINT(size.Width) > desc.Width || UINT(size.Height) > desc.Height || desc.Format != format)
            throw std::runtime_error("Capture surface changed, restart the monitor session");
        // WGC stops delivering frames on an idle desktop. Keep an owned GPU
        // snapshot so moving the lens can still update the crop immediately.
        if (!cached) {
            desc.Width = UINT(size.Width);
            desc.Height = UINT(size.Height);
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = desc.CPUAccessFlags = desc.MiscFlags = 0;
            check(device->CreateTexture2D(&desc, nullptr, &cached), "monitor snapshot");
        }
        const D3D11_BOX valid{0, 0, 0, UINT(size.Width), UINT(size.Height), 1};
        context->CopySubresourceRegion(cached.Get(), 0, 0, 0, 0, src.Get(), 0, &valid);
        timestamp = frame.SystemRelativeTime().count();
    }

    bool poll(RECT rect) {
        const auto current = bounds(monitor);
        if (closed->load() || !EqualRect(&current, &desktop))
            throw std::runtime_error("Capture ended or monitor layout changed");
        RECT clipped{};
        if (!IntersectRect(&clipped, &rect, &desktop) || !EqualRect(&rect, &clipped))
            throw std::invalid_argument("Capture rectangle must be inside one monitor");
        check(device->GetDeviceRemovedReason(), "D3D11 device status");

        // Drop queued older frames. Bound the drain even when the monitor
        // produces frames faster than the consumer.
        wgc::Direct3D11CaptureFrame latest{nullptr};
        for (int i = 0; i < poolSize; ++i) {
            auto next = pool.TryGetNextFrame();
            if (!next) break;
            if (latest) latest.Close();
            latest = std::move(next);
        }
        if (!latest && (!cached || EqualRect(&rect, &last))) return false;
        const UINT w = UINT(rect.right - rect.left), h = UINT(rect.bottom - rect.top);
        if (!crop12 || crop12->GetDesc().Width != w || crop12->GetDesc().Height != h) resize(w, h);
        if (latest) cache(latest);
        const UINT x = UINT(rect.left - desktop.left), y = UINT(rect.top - desktop.top);
        const D3D11_BOX box{x, y, 0, x + w, y + h, 1};

        // One monotonically ordered GPU timeline: D3D12 has finished reading
        // the old crop, D3D11 writes the new one, then D3D12 can sample it.
        check(gpu.queue()->Signal(sync12.Get(), ++serial), "release crop");
        check(context->Wait(sync11.Get(), serial), "wait for release");
        context->CopySubresourceRegion(crop11.Get(), 0, 0, 0, 0, cached.Get(), 0, &box);
        check(context->Signal(sync11.Get(), ++serial), "publish crop");
        context->Flush();
        if (latest) latest.Close();
        check(gpu.queue()->Wait(sync12.Get(), serial), "wait for crop");
        last = rect;
        return true;
    }
};

Capture::Capture(Gpu& gpu, HMONITOR monitor) try : impl_(std::make_unique<Impl>(gpu, monitor)) {}
catch (const winrt::hresult_error& e) {
    throw captureError(e);
}

Capture::~Capture() = default;

bool Capture::poll(RECT screenRect) try {
    return impl_->poll(screenRect);
} catch (const winrt::hresult_error& e) {
    throw captureError(e);
}

ID3D12Resource* Capture::texture() const { return impl_->crop12.Get(); }
int64_t Capture::time100ns() const { return impl_->timestamp; }

} // namespace lens
