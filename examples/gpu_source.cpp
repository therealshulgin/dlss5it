// Standalone opt-in producer. Does not load the neural rendering DLL.
#include "adapter_selection.hpp"
#include "gpu_feed.hpp"
#include "image.hpp"
#include "resource.h"
#include "../tests/sources/orbit.hpp"

#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <objbase.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <string_view>
#include <thread>
#ifdef LENS_SOURCE_TEST
#include <vector>
#endif

namespace {
using Microsoft::WRL::ComPtr;

void check(HRESULT hr) {
    if (FAILED(hr)) throw std::runtime_error(std::format("Source error 0x{:08X}",unsigned(hr)));
}

// Match the application's choice on systems with two adapters.
ComPtr<IDXGIAdapter1> chooseAdapter(IDXGIFactory6* factory) {
    ComPtr<IDXGIAdapter1> fallback;
    for (UINT i=0;; ++i) {
        ComPtr<IDXGIAdapter1> gpu;
        const auto hr = factory->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                            IID_PPV_ARGS(&gpu));
        if (hr==DXGI_ERROR_NOT_FOUND) return fallback;
        check(hr);
        DXGI_ADAPTER_DESC1 desc{};
        check(gpu->GetDesc1(&desc));
        const auto rank = lens::adapterPreference(desc.VendorId,(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)!=0,
                                                  desc.Description);
        if (rank==lens::AdapterPreference::preferred) return gpu;
        if (rank==lens::AdapterPreference::fallback && !fallback) fallback = gpu;
    }
}

ComPtr<ID3DBlob> compile(std::string_view source, const char* entry, const char* profile) {
    ComPtr<ID3DBlob> code, errors;
    const auto hr = D3DCompile(source.data(),source.size(),nullptr,nullptr,nullptr,entry,profile,
                               D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&errors);
    if (FAILED(hr) && errors)
        throw std::runtime_error(static_cast<const char*>(errors->GetBufferPointer()));
    check(hr);
    return code;
}

constexpr char photoShader[] = R"(
    cbuffer Scene : register(b0) { float2 dimensions; float2 extent; };
    Texture2D image : register(t0);
    SamplerState linearClamp : register(s0);
    float4 ps(float4 pos : SV_Position) : SV_Target {
        float2 uv = (pos.xy - 0.5 * dimensions) / extent + 0.5;
        float4 color = image.Sample(linearClamp, uv);
        if (any(uv < 0) || any(uv > 1)) return float4(0,0,0,1);
        return float4(color.rgb * color.a,1);
    }
)";

struct Source {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap;
    UINT swapFlags=0;
    HANDLE canDraw=nullptr;
    ~Source() { if (canDraw) CloseHandle(canDraw); }
    ComPtr<ID3D11Texture2D> back;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11PixelShader> orbitPs, photoPs;
    ComPtr<ID3D11ShaderResourceView> photo;
    std::unique_ptr<lens::feed::Producer> producer;
    UINT width = 0, height = 0;
    float photoWidth = 0, photoHeight = 0;
    bool sharing = true, paused = false, redraw = true, reset = false;
    UINT fpsCap=0;
#ifdef LENS_SOURCE_TEST
    UINT sampleEvery=1, phase=0;
    UINT syncInterval=1;
    std::vector<LONGLONG> markers;
    UINT code=0;
    UINT timeouts=0;
#endif
    std::array<wchar_t,32768> path{};

    void start(HWND window) {
        ComPtr<IDXGIFactory6> factory;
        check(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)));
        const auto gpu = chooseAdapter(factory.Get());
        const auto driver = gpu ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;
        const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        check(D3D11CreateDevice(gpu.Get(),driver,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,&level,1,
                                D3D11_SDK_VERSION,&device,nullptr,&context));
        ComPtr<IDXGIDevice1> dxgi;
        check(device.As(&dxgi));
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.OutputWindow = window;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        // Wait for DXGI *before* drawing, so a busy back buffer cannot
        // hold up the shared copy after we have announced its timestamp.
        bool paced=true;
#ifdef LENS_SOURCE_TEST
        wchar_t legacy[2]{};
        paced=!(GetEnvironmentVariableW(L"DLSS5IT_TEST_ORBIT_LEGACY",legacy,2)==1 && legacy[0]==L'1');
#endif
        if (paced) {
            desc.Flags=DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
            ComPtr<IDXGISwapChain2> chain;
            if (SUCCEEDED(factory->CreateSwapChain(device.Get(),&desc,&swap)) &&
                SUCCEEDED(swap.As(&chain)) && SUCCEEDED(chain->SetMaximumFrameLatency(1)))
                canDraw=chain->GetFrameLatencyWaitableObject();
            if (canDraw) swapFlags=desc.Flags;
            else {
                chain.Reset();
                swap.Reset();
                context->Flush();
            }
        }
        if (!canDraw) {
            desc.Flags=0;
            check(dxgi->SetMaximumFrameLatency(1));
            check(factory->CreateSwapChain(device.Get(),&desc,&swap));
        }
        check(factory->MakeWindowAssociation(window,DXGI_MWA_NO_ALT_ENTER));

        const auto vs = compile(orbit::shader,"vs","vs_5_0");
        const auto ps = compile(orbit::shader,"ps","ps_5_0");
        const auto still = compile(photoShader,"ps","ps_5_0");
        ComPtr<ID3D11VertexShader> vertex;
        check(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&vertex));
        check(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&orbitPs));
        check(device->CreatePixelShader(still->GetBufferPointer(),still->GetBufferSize(),nullptr,&photoPs));
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertex.Get(),nullptr,0);
        D3D11_BUFFER_DESC b{};
        b.ByteWidth = 16;
        b.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        check(device->CreateBuffer(&b,nullptr,&constants));
        context->PSSetConstantBuffers(0,1,constants.GetAddressOf());
        D3D11_SAMPLER_DESC s{};
        s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        s.ComparisonFunc = D3D11_COMPARISON_NEVER;
        ComPtr<ID3D11SamplerState> sampler;
        check(device->CreateSamplerState(&s,&sampler));
        context->PSSetSamplers(0,1,sampler.GetAddressOf());
    }

    void loadPhoto() {
        const auto image = lens::loadPng(path.data());
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = image.width;
        desc.Height = image.height;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{image.rgba.data(),image.width*4,0};
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> view;
        check(device->CreateTexture2D(&desc,&data,&texture));
        check(device->CreateShaderResourceView(texture.Get(),nullptr,&view));
        photo = std::move(view);
        photoWidth = float(image.width);
        photoHeight = float(image.height);
    }

    void update(HWND window) {
        if (reset) {
            photo.Reset();
            reset = paused = false;
        }
        if (path[0]) {
            try { loadPhoto(); }
            catch (const std::exception&) {
                MessageBoxW(window,L"Could not open this image. Drop a PNG file.",L"DLSS5IT Source",MB_ICONWARNING);
            }
            path[0] = 0;
        }
        if (!sharing) producer.reset();
        const auto title = std::format(L"DLSS5IT Source   ·   G  Share {}   ·   {}",
            sharing ? L"on" : L"off", photo ? L"R  Orbit" :
            paused ? L"Space  Resume   ·   Drop PNG" : L"Space  Pause   ·   Drop PNG");
        SetWindowTextW(window,title.c_str());
    }

    void draw(HWND window, RECT area, float seconds) {
        if (width!=UINT(area.right) || height!=UINT(area.bottom)) {
            context->OMSetRenderTargets(0,nullptr,nullptr);
            target.Reset();
            back.Reset();
            width = UINT(area.right);
            height = UINT(area.bottom);
            check(swap->ResizeBuffers(0,width,height,DXGI_FORMAT_UNKNOWN,swapFlags));
            check(swap->GetBuffer(0,IID_PPV_ARGS(&back)));
            check(device->CreateRenderTargetView(back.Get(),nullptr,&target));
            const D3D11_VIEWPORT viewport{0,0,float(width),float(height),0,1};
            context->RSSetViewports(1,&viewport);
        }
        float values[]{float(width),float(height),seconds,0.f};
#ifdef LENS_SOURCE_TEST
        if (!markers.empty() && !photo) {
            code=code%65535+1;
            values[3]=float(code);
        }
#endif
        if (photo) {
            const float scale = std::min(values[0]/photoWidth,values[1]/photoHeight);
            values[2] = photoWidth*scale;
            values[3] = photoHeight*scale;
        }
        context->UpdateSubresource(constants.Get(),0,nullptr,values,0,0);
        context->PSSetShader(photo ? photoPs.Get() : orbitPs.Get(),nullptr,0);
        context->PSSetShaderResources(0,1,photo.GetAddressOf());
        context->OMSetRenderTargets(1,target.GetAddressOf(),nullptr);
        context->Draw(3,0);

        // All the producer needs is the window, the device and the final
        // BGRA8 render target before Present. No data comes back to the CPU.
        redraw = false;
        bool publish=sharing;
#ifdef LENS_SOURCE_TEST
        // A slower cooperative feed leaves real refresh slots for interpolation.
        if (publish && !photo) publish=(phase++ % sampleEvery)==0;
#endif
        if (publish) {
            try {
                if (!producer) producer = std::make_unique<lens::feed::Producer>(window,device.Get());
                redraw = !producer->publish(back.Get());
            } catch (const std::exception& e) {
                producer.reset();
                sharing = false;
                update(window);
                MessageBoxA(window,e.what(),"GPU sharing disabled",MB_ICONWARNING);
            }
        }
#ifdef LENS_SOURCE_TEST
        if (!markers.empty() && !photo) {
            LARGE_INTEGER tick{};
            QueryPerformanceCounter(&tick);
            markers[code]=tick.QuadPart;
        }
        const HRESULT result = swap->Present(syncInterval,0);
#else
        const HRESULT result = swap->Present(1,0);
#endif
        check(result);
        if (result==DXGI_STATUS_OCCLUDED)
            MsgWaitForMultipleObjectsEx(0,nullptr,100,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
};

LRESULT CALLBACK procedure(HWND window, UINT msg, WPARAM w, LPARAM l) {
    if (msg==WM_NCCREATE) {
        const auto param = reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams;
        SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(param));
    }
    auto* source = reinterpret_cast<Source*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if (!source) return DefWindowProcW(window,msg,w,l);
    switch (msg) {
#ifdef LENS_SOURCE_TEST
    case WM_APP+136:
        if ((w!=1 && w!=2) || (l!=0 && l!=30)) return 0;
        source->syncInterval=UINT(w);
        source->fpsCap=UINT(l);
        if (source->markers.empty()) source->markers.resize(65536);
        return (source->canDraw ? 2 : 1) + 10*source->syncInterval + 100*source->fpsCap;
    case WM_APP+137:
        return w<source->markers.size() ? LRESULT(source->markers[w]) : 0;
    case WM_APP+138:
        return source->timeouts;
    case WM_APP+135:
        if (w<1 || w>6) return 0;
        source->sampleEvery=UINT(w);
        source->phase=0;
        return 1;
#endif
    case WM_KEYDOWN:
        if (l & (1L<<30)) return 0;
        if (w=='G') source->sharing = !source->sharing;
        else if (w==VK_SPACE && !source->photo) source->paused = !source->paused;
        else if (w=='R') { source->reset = true; source->path[0] = 0; }
        else return DefWindowProcW(window,msg,w,l);
        source->redraw = true;
        return 0;
    case WM_DROPFILES: {
        const auto drop = reinterpret_cast<HDROP>(w);
        DragQueryFileW(drop,0,source->path.data(),UINT(source->path.size()));
        DragFinish(drop);
        source->redraw = true;
        return 0;
    }
    case WM_SIZE:
        source->redraw = true;
        return 0;
    case WM_DPICHANGED: {
        const auto& r = *reinterpret_cast<RECT*>(l);
        SetWindowPos(window,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
    }
    case WM_DESTROY:
        source->producer.reset();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window,msg,w,l);
}

int run(HINSTANCE instance) {
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpfnWndProc = procedure;
    cls.lpszClassName = L"DLSS5IT.Source";
    cls.hCursor = LoadCursorW(nullptr,IDC_ARROW);
    cls.hIcon = LoadIconW(instance,MAKEINTRESOURCEW(IDI_DLSS5IT));
    if (!RegisterClassW(&cls)) throw std::runtime_error("Cannot register source window");
    Source source;
    RECT rect{0,0,960,540};
    AdjustWindowRectExForDpi(&rect,WS_OVERLAPPEDWINDOW,FALSE,WS_EX_ACCEPTFILES,GetDpiForSystem());
    const auto window = CreateWindowExW(WS_EX_ACCEPTFILES,cls.lpszClassName,L"DLSS5IT Source",
        WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,rect.right-rect.left,rect.bottom-rect.top,
        nullptr,nullptr,instance,&source);
    if (!window) throw std::runtime_error("Cannot open source window");
    // Keep the window procedure's user data valid during error unwinding.
    struct Close {
        HWND handle;
        ~Close() { if (IsWindow(handle)) DestroyWindow(handle); }
    } closeWindow{window};
    source.start(window);
    int count=0;
    if (auto* args=CommandLineToArgvW(GetCommandLineW(),&count)) {
        if (count==2 && std::wstring_view(args[1])==L"--orbit-30") source.fpsCap=30;
        else if (count==2) wcscpy_s(source.path.data(),source.path.size(),args[1]);
        LocalFree(args);
    }
    ShowWindow(window,SW_SHOWNORMAL);
    ShowWindow(window,SW_SHOW);
    using Clock = std::chrono::steady_clock;
    auto previous = Clock::now();
    Clock::time_point deadline{};
    double seconds = 0;
    for (;;) {
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if (msg.message==WM_QUIT) return 0;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        RECT area{};
        if (IsIconic(window) || !GetClientRect(window,&area) || !area.right || !area.bottom ||
            (!source.redraw && (source.paused || source.photo))) {
            WaitMessage();
            previous = Clock::now();
            continue;
        }
        if (source.redraw) source.update(window);
        // A composed swap chain can keep the same cadence at sync 1 and 2.
        // Control drawing independently of the compositor in this experiment.
        if (source.fpsCap) {
            const auto period=std::chrono::nanoseconds(1'000'000'000/source.fpsCap);
            const auto now=Clock::now();
            if (deadline+period<now) deadline=now;
            std::this_thread::sleep_until(deadline);
            deadline+=period;
        }
        if (source.canDraw) {
            // Keep dispatching resize/close requests when the window is
            // occluded. A bounded fallback gives Present a chance to resume.
            const auto wait=MsgWaitForMultipleObjectsEx(1,&source.canDraw,100,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if (wait==WAIT_OBJECT_0+1) continue;
            if (wait!=WAIT_OBJECT_0 && wait!=WAIT_TIMEOUT)
                throw std::runtime_error("Source frame latency wait failed");
#ifdef LENS_SOURCE_TEST
            if (wait==WAIT_TIMEOUT) ++source.timeouts;
#endif
        }
        const auto now = Clock::now();
        if (!source.paused && !source.photo)
            seconds += std::chrono::duration<double>(now-previous).count();
        previous = now;
        source.draw(window,area,float(seconds));
    }
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HRESULT hr = CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    int result = 1;
    try { check(hr); result = run(instance); }
    catch (const std::exception& e) { MessageBoxA(nullptr,e.what(),"DLSS5IT Source",MB_ICONERROR); }
    if (SUCCEEDED(hr)) CoUninitialize();
    return result;
}
