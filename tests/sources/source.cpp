// Independent Win32 targets for cross-process testing. No capture code, no model.
#include "image.hpp"
#include "gpu_feed.hpp"
#include "orbit.hpp"
#include <windows.h>
#include <shellapi.h>
#include <d3d11.h>
#include <dxgi1_5.h>
#pragma comment(lib, "dxgi.lib")
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <format>
#include <cstring>
#include <cwchar>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr UINT control = WM_APP + 123;

void check(HRESULT hr) {
    if (FAILED(hr)) throw std::runtime_error(std::format("HRESULT 0x{:08x}",unsigned(hr)));
}

// Read-only for the benchmark. The video thread never waits for a reader.
class Timecodes {
    static constexpr DWORD slots=65536;
    HANDLE mapping=nullptr;
    LONGLONG* ticks=nullptr;
public:
    Timecodes() {
        const auto name=std::format(L"Local\\DLSS5ITClip-{}",GetCurrentProcessId());
        mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,
                                   slots*sizeof(LONGLONG),name.c_str());
        if (!mapping) throw std::runtime_error("Timecode mapping creation failed");
        if (GetLastError()!=ERROR_ALREADY_EXISTS)
            ticks=static_cast<LONGLONG*>(MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,slots*sizeof(LONGLONG)));
        if (!ticks) {
            CloseHandle(mapping);
            throw std::runtime_error("Invalid or existing timecode mapping");
        }
        // Page-file backed mappings are initially zero.
    }
    Timecodes(const Timecodes&)=delete;
    Timecodes& operator=(const Timecodes&)=delete;
    ~Timecodes() { UnmapViewOfFile(ticks); CloseHandle(mapping); }
    void clear() {
        for (DWORD i=0;i<slots;++i) InterlockedExchange64(&ticks[i],0);
    }
    void put(uint16_t index,LONGLONG tick) { InterlockedExchange64(&ticks[index],tick); }
};

// Deliberately limited reader for the local YUV4MPEG2 1080p60 clip.
// A fixed-size frame and index make it possible to pause and seek exactly.
class Clip {
    static constexpr int width = 1920, height = 1080, total = 480;
    static constexpr int area = width*height, bytes = area*3/2;
    std::ifstream file;
    std::streamoff start = 0;
    std::vector<char> pixels = std::vector<char>(bytes);
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11Texture2D> planes[3];
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11Buffer> counter;
    std::unique_ptr<lens::feed::Producer> producer;
    bool cooperative=false;
    unsigned w = 0, h = 0, index = 0;
    struct Presented { uint16_t label = 0; LARGE_INTEGER tick{}; };
    std::array<Presented,256> stamps{};
    Timecodes timecodes;
    unsigned previous = 0, shown = 0, missed = 0;
    Clock::time_point next = Clock::now();
    bool paused = false;
    // Independent diagnostic only. The original source presentation
    // schedule remains the default for all baseline comparisons.
    bool paced = false;
    HANDLE canDraw = nullptr;
    UINT buffers = 2;
    UINT swapFlags = 0;
    bool tearing = false;
    bool blt = false;
    unsigned sourceHz = 60;
    std::chrono::nanoseconds step = 16666667ns;
    unsigned waitTimeouts = 0;
    // Short, marked video runs only. Keep the 16-bit timing table unchanged
    // for older consumers and defer all trace I/O until playback has stopped.
    static constexpr size_t traceLimit = 65536;
    struct PresentSample { unsigned index; LONGLONG begin, end; bool timeout; };
    std::vector<PresentSample> trace;
    bool tracing = false;

    void shaders() {
        static constexpr char shader[] = R"(
            struct V { float4 pos : SV_Position; float2 uv : TEXCOORD; };
            V vs(uint i : SV_VertexID) {
                V v;
                v.uv = float2((i<<1)&2,i&2);
                v.pos = float4(v.uv*float2(2,-2)+float2(-1,1),0,1);
                return v;
            }
            Texture2D<float> y, u, v;
            SamplerState smp;
            cbuffer Label { uint id; };
            float4 ps(V p) : SV_Target {
                // Binary label, bit 0 at (16,16), 8 physical pixels per bit.
                if (p.pos.y>=12 && p.pos.y<20 && p.pos.x>=12 && p.pos.x<140) {
                    float bit = (id >> ((uint(p.pos.x)-12)/8)) & 1;
                    return float4(bit,bit,bit,1);
                }
                float l = (255*y.Sample(smp,p.uv)-16)/219;
                float b = (255*u.Sample(smp,p.uv)-128)/224;
                float r = (255*v.Sample(smp,p.uv)-128)/224;
                return float4(l+1.402*r,l-.344136*b-.714136*r,l+1.772*b,1);
            }
        )";
        auto compile = [](const char* entry, const char* profile) {
            ComPtr<ID3DBlob> code, error;
            auto hr=D3DCompile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,entry,profile,
                               0,0,&code,&error);
            if (FAILED(hr) && error) throw std::runtime_error(static_cast<char*>(error->GetBufferPointer()));
            check(hr);
            return code;
        };
        auto vs = compile("vs","vs_5_0"), ps = compile("ps","ps_5_0");
        ComPtr<ID3D11VertexShader> vertex;
        ComPtr<ID3D11PixelShader> pixel;
        check(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&vertex));
        check(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&pixel));
        context->VSSetShader(vertex.Get(),nullptr,0);
        context->PSSetShader(pixel.Get(),nullptr,0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        D3D11_SAMPLER_DESC d{};
        d.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        d.AddressU=d.AddressV=d.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        d.MaxLOD=D3D11_FLOAT32_MAX;
        d.ComparisonFunc=D3D11_COMPARISON_NEVER;
        ComPtr<ID3D11SamplerState> sampler;
        check(device->CreateSamplerState(&d,&sampler));
        context->PSSetSamplers(0,1,sampler.GetAddressOf());
        D3D11_BUFFER_DESC b{};
        b.ByteWidth=16;
        b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        check(device->CreateBuffer(&b,nullptr,&counter));
        context->PSSetConstantBuffers(0,1,counter.GetAddressOf());
        for (int i=0; i<3; ++i) {
            D3D11_TEXTURE2D_DESC t{};
            t.Width=i ? width/2 : width;
            t.Height=i ? height/2 : height;
            t.MipLevels=t.ArraySize=t.SampleDesc.Count=1;
            t.Format=DXGI_FORMAT_R8_UNORM;
            t.BindFlags=D3D11_BIND_SHADER_RESOURCE;
            check(device->CreateTexture2D(&t,nullptr,&planes[i]));
            ComPtr<ID3D11ShaderResourceView> srv;
            check(device->CreateShaderResourceView(planes[i].Get(),nullptr,&srv));
            context->PSSetShaderResources(i,1,srv.GetAddressOf());
        }
    }

    void draw(HWND win) {
        const auto wait=canDraw ? WaitForSingleObject(canDraw,100) : WAIT_OBJECT_0;
        if (wait!=WAIT_OBJECT_0 && wait!=WAIT_TIMEOUT) throw std::runtime_error("Clip wait failed");
        RECT client{};
        GetClientRect(win,&client);
        if (!client.right || !client.bottom) return;
        if (w!=unsigned(client.right) || h!=unsigned(client.bottom)) {
            context->OMSetRenderTargets(0,nullptr,nullptr);
            target.Reset();
            w=client.right; h=client.bottom;
            check(swap->ResizeBuffers(0,w,h,DXGI_FORMAT_UNKNOWN,swapFlags));
            ComPtr<ID3D11Texture2D> back;
            check(swap->GetBuffer(0,IID_PPV_ARGS(&back)));
            check(device->CreateRenderTargetView(back.Get(),nullptr,&target));
            D3D11_VIEWPORT viewport{0,0,float(w),float(h),0,1};
            context->RSSetViewports(1,&viewport);
        }
        file.seekg(start+std::streamoff(index%total)*(bytes+6));
        char tag[6];
        if (!file.read(tag,6) || std::memcmp(tag,"FRAME\n",6) || !file.read(pixels.data(),bytes))
            throw std::runtime_error("Invalid Y4M frame");
        context->UpdateSubresource(planes[0].Get(),0,nullptr,pixels.data(),width,0);
        context->UpdateSubresource(planes[1].Get(),0,nullptr,pixels.data()+area,width/2,0);
        context->UpdateSubresource(planes[2].Get(),0,nullptr,pixels.data()+area+area/4,width/2,0);
        const unsigned label[4]{index};
        context->UpdateSubresource(counter.Get(),0,nullptr,label,0,0);
        context->OMSetRenderTargets(1,target.GetAddressOf(),nullptr);
        context->Draw(3,0);
        if (producer) {
            context->OMSetRenderTargets(0,nullptr,nullptr);
            ComPtr<ID3D11Texture2D> back;
            check(swap->GetBuffer(0,IID_PPV_ARGS(&back)));
            producer->publish(back.Get());
        }
        auto& stamp=stamps[index%stamps.size()];
        stamp.label=uint16_t(index);
        QueryPerformanceCounter(&stamp.tick);
        timecodes.put(stamp.label,stamp.tick.QuadPart);
        check(swap->Present(0,tearing ? DXGI_PRESENT_ALLOW_TEARING : 0u));
        if (tracing && trace.size()<traceLimit) {
            LARGE_INTEGER end{};
            QueryPerformanceCounter(&end);
            trace.push_back({index,stamp.tick.QuadPart,end.QuadPart,wait==WAIT_TIMEOUT});
        }
        if (wait==WAIT_TIMEOUT) ++waitTimeouts;
        if (shown && index>previous+1 && !paused) missed+=index-previous-1;
        previous=index;
        ++shown;
    }
public:
    Clip(HWND win,const wchar_t* path) : file(path,std::ios::binary) {
        std::string header;
        if (!std::getline(file,header) || !header.starts_with("YUV4MPEG2 W1920 H1080 F60:1 Ip ")
            || header.find(" C420")==std::string::npos) throw std::runtime_error("Invalid Y4M header");
        start=file.tellg();
        DXGI_SWAP_CHAIN_DESC d{};
        wchar_t value[2]{};
        const auto count=GetEnvironmentVariableW(L"DLSS5IT_TEST_SOURCE_BUFFERS",value,2);
        if (count) {
            if (count!=1 || (value[0]!=L'2' && value[0]!=L'3'))
                throw std::runtime_error("Expected 2 or 3 source buffers");
            buffers=UINT(value[0]-L'0');
        }
        tracing=GetEnvironmentVariableW(L"DLSS5IT_TEST_SOURCE_TRACE",value,2)==1 && value[0]==L'1';
        if (tracing) trace.reserve(traceLimit);
        const auto flag=GetEnvironmentVariableW(L"DLSS5IT_TEST_SOURCE_TEARING",value,2);
        if (flag && (flag!=1 || (value[0]!=L'0' && value[0]!=L'1')))
            throw std::runtime_error("Expected source tearing 0 or 1");
        tearing=flag && value[0]==L'1';
        wchar_t rate[4]{};
        const auto n=GetEnvironmentVariableW(L"DLSS5IT_TEST_SOURCE_HZ",rate,4);
        if (n==3 && !std::wcscmp(rate,L"120")) { sourceHz=120; step=8333333ns; }
        else if (n && (n!=2 || std::wcscmp(rate,L"60")))
            throw std::runtime_error("Expected source rate 60 or 120");
        // sources.ps1 only enables tracing for short floating benchmarks.
        if ((tearing || sourceHz!=60) && !tracing)
            throw std::runtime_error("Source diagnostics require a traced floating benchmark");
        if (tearing) {
            ComPtr<IDXGIFactory5> factory;
            check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
            BOOL supported=FALSE;
            check(factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,&supported,sizeof(supported)));
            if (!supported) throw std::runtime_error("Source tearing unsupported");
            swapFlags|=DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
        }
        d.BufferCount=buffers;
        cooperative=GetEnvironmentVariableW(L"DLSS5IT_TEST_SOURCE_GPU",value,2)==1 && value[0]==L'1';
        d.BufferDesc.Format=cooperative ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
        d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.OutputWindow=win;
        d.SampleDesc.Count=1;
        d.Windowed=TRUE;
        // Classic windowed renderers can use the older copy-based model.
        // Keep this diagnostic distinct from the ordinary flip test.
        const auto legacy=GetEnvironmentVariableW(L"DLSS5IT_TEST_SOURCE_BLT",value,2);
        if (legacy && (legacy!=1 || (value[0]!=L'0' && value[0]!=L'1')))
            throw std::runtime_error("Expected source blt 0 or 1");
        blt=legacy && value[0]==L'1';
        d.SwapEffect=blt ? DXGI_SWAP_EFFECT_DISCARD : DXGI_SWAP_EFFECT_FLIP_DISCARD;
        paced=GetEnvironmentVariableW(L"DLSS5IT_TEST_PACED_SOURCE",value,2)==1 && value[0]==L'1';
        if (blt && (paced || tearing || !tracing))
            throw std::runtime_error("Blt requires tracing, unpaced, no tearing");
        if (paced) swapFlags|=DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        d.Flags=swapFlags;
        check(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,
              cooperative ? D3D11_CREATE_DEVICE_BGRA_SUPPORT : 0,nullptr,0,
              D3D11_SDK_VERSION,&d,&swap,&device,nullptr,&context));
        if (cooperative) producer=std::make_unique<lens::feed::Producer>(win,device.Get());
        shaders();
        if (paced) {
            ComPtr<IDXGISwapChain2> chain;
            check(swap.As(&chain));
            check(chain->SetMaximumFrameLatency(1));
            canDraw=chain->GetFrameLatencyWaitableObject();
            if (!canDraw) throw std::runtime_error("Clip waitable swap chain unavailable");
        }
        draw(win);
        next=Clock::now()+step;
    }
    ~Clip() {
        if (canDraw) CloseHandle(canDraw);
        std::ofstream log("video.log");
        log << "present_calls=" << shown << " timer_skips=" << missed
            << " last_index=" << previous << " paced_source=" << paced;
        if (tracing || buffers!=2 || waitTimeouts)
            log << " buffers=" << buffers << " wait_timeouts=" << waitTimeouts;
        if (tracing) {
            LARGE_INTEGER frequency{};
            QueryPerformanceFrequency(&frequency);
            log << " qpc_hz=" << frequency.QuadPart << " source_hz=" << sourceHz
                << " tearing=" << tearing << " blt=" << blt;
            std::ofstream csv("video-present.csv");
            csv << "index,present_qpc,return_qpc,wait_timeout\n";
            for (const auto& row:trace)
                csv << row.index << ',' << row.begin << ',' << row.end << ',' << row.timeout << '\n';
        }
        log << '\n';
    }
    LRESULT command(HWND win,WPARAM code,LPARAM frame) {
        if (code==1) paused=true;
        else if (code==2) { paused=true; index=240; stamps={}; timecodes.clear(); draw(win); }
        else if (code==3) { paused=false; next=Clock::now()+step; }
        else if (code==5) {
            if (frame<0 || frame>65535) return 0;
            const auto& stamp=stamps[size_t(frame)%stamps.size()];
            return stamp.label==frame ? LRESULT(stamp.tick.QuadPart) : 0;
        }
        else if (cooperative && code==6) producer.reset();
        else if (cooperative && code==7 && !producer) {
            producer=std::make_unique<lens::feed::Producer>(win,device.Get());
            draw(win);
        } else if (code!=4) return 0;
        return LRESULT(index)+1;
    }
    void tick(HWND win,HANDLE timer) {
        auto now=Clock::now();
        if (!paused && now>=next) {
            const auto advance=1+(now-next)/step;
            index+=unsigned(advance);
            next+=step*advance;
            draw(win);
        } else if (paused) {
            RECT rect{};
            GetClientRect(win,&rect);
            if (unsigned(rect.right)!=w || unsigned(rect.bottom)!=h) draw(win);
        }
        LARGE_INTEGER delay{};
        delay.QuadPart=paused ? -1000000 : -std::max(1LL,(next-Clock::now())/100ns);
        if (!SetWaitableTimer(timer,&delay,0,nullptr,nullptr,FALSE))
            throw std::runtime_error("SetWaitableTimer");
        MsgWaitForMultipleObjectsEx(1,&timer,100,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
};

std::unique_ptr<Clip> clip;
lens::Image image;
HWND editor=nullptr;

// A 32-bit top-down DIB, displayed by the same GDI blit as the static chart.
// The bars and line pairs are stationary references. The middle always moves
// in opposite directions on adjacent tracks, including at the frame centre.
void animateChart(double seconds) {
    constexpr unsigned size=512;
    constexpr uint32_t ink=0x0b1630, white=0xfffaeb;
    constexpr uint32_t palette[]={
        0xff4b53,0xff9638,0xffe26c,0x43df98,0x27daee,0x2868ed,0x955af8,0xf758b0
    };
    if (image.rgba.empty()) {
        image.width=image.height=size;
        image.rgba.resize(size*size*4);
    }
    const unsigned shift=unsigned(seconds*144.0);
    auto* out=image.rgba.data();
    for (unsigned y=0;y<size;++y) {
        const auto track=y/64, dy=y%64;
        const auto bend=dy<32 ? 31-dy : dy-32;
        const bool right=(track&1)!=0;
        const unsigned phase=(right ? 0u-shift-bend : shift+bend);
        for (unsigned x=0;x<size;++x) {
            uint32_t rgb;
            if (y<64) rgb=palette[x/64];
            else if (y>=448) rgb=0x010101u*(x/2);
            else if (track==1 || track==6) {
                const unsigned unit=1u<<(x/128);
                rgb=(x/unit)%2 ? white : ink;
            } else {
                const auto k=(x+phase)%128;
                rgb=k<7 ? white : k<14 ? ink : k<64 ? palette[track] :
                    k<66 ? white : k<116 ? palette[(track+4)%8] : ink;
            }
            if ((dy<2 && track!=4) || x<2 || x>=510 || y>=510) rgb=ink;
            if ((dy==2 || dy==3) && (x%16)<2) rgb=white;
            *out++=uint8_t(rgb);
            *out++=uint8_t(rgb>>8);
            *out++=uint8_t(rgb>>16);
            *out++=255;
        }
    }
}

// Independent renderer with a dedicated device and swap chain. There is no
// decoder, timecode buffer, or communication with the capture process.
class OrbitScene {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11Buffer> scene;
    UINT width=0, height=0;

    static ComPtr<ID3DBlob> compile(const char* entry,const char* profile) {
        ComPtr<ID3DBlob> code,errors;
        const HRESULT hr=D3DCompile(orbit::shader,sizeof(orbit::shader)-1,"orbit.hlsl",
            nullptr,nullptr,entry,profile,D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&errors);
        if (FAILED(hr) && errors)
            throw std::runtime_error(static_cast<const char*>(errors->GetBufferPointer()));
        check(hr);
        return code;
    }
public:
    explicit OrbitScene(HWND win) {
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferCount=2;
        desc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.OutputWindow=win;
        desc.SampleDesc.Count=1;
        desc.Windowed=TRUE;
        desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        const D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
        check(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&level,1,
              D3D11_SDK_VERSION,&desc,&swap,&device,nullptr,&context));
        const auto vs=compile("vs","vs_5_0"), ps=compile("ps","ps_5_0");
        ComPtr<ID3D11VertexShader> vertex;
        ComPtr<ID3D11PixelShader> pixel;
        check(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&vertex));
        check(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&pixel));
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertex.Get(),nullptr,0);
        context->PSSetShader(pixel.Get(),nullptr,0);
        D3D11_BUFFER_DESC b{};
        b.ByteWidth=16;
        b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        check(device->CreateBuffer(&b,nullptr,&scene));
        context->PSSetConstantBuffers(0,1,scene.GetAddressOf());
    }

    void draw(HWND win,double seconds) {
        RECT area{};
        if (!GetClientRect(win,&area) || area.right<=0 || area.bottom<=0) return;
        if (width!=UINT(area.right) || height!=UINT(area.bottom)) {
            context->OMSetRenderTargets(0,nullptr,nullptr);
            target.Reset();
            width=UINT(area.right);
            height=UINT(area.bottom);
            check(swap->ResizeBuffers(0,width,height,DXGI_FORMAT_UNKNOWN,0));
            ComPtr<ID3D11Texture2D> back;
            check(swap->GetBuffer(0,IID_PPV_ARGS(&back)));
            check(device->CreateRenderTargetView(back.Get(),nullptr,&target));
            const D3D11_VIEWPORT viewport{0,0,float(width),float(height),0,1};
            context->RSSetViewports(1,&viewport);
        }
        const float constants[4]{float(width),float(height),float(seconds),0};
        context->UpdateSubresource(scene.Get(),0,nullptr,constants,0,0);
        context->OMSetRenderTargets(1,target.GetAddressOf(),nullptr);
        context->Draw(3,0);
        check(swap->Present(0,0));
    }
};

LRESULT CALLBACK procedure(HWND win,UINT msg,WPARAM w,LPARAM l) {
    switch (msg) {
    case WM_DESTROY: PostQuitMessage(0); return 0;
    case WM_SIZE:
        if (editor) MoveWindow(editor,0,0,LOWORD(l),HIWORD(l),TRUE);
        InvalidateRect(win,nullptr,FALSE);
        return 0;
    case control:
        try { return clip ? clip->command(win,w,l) : 0; }
        catch (...) { PostQuitMessage(1); return 0; }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        auto dc=BeginPaint(win,&ps);
        if (!image.rgba.empty()) {
            RECT r{};
            GetClientRect(win,&r);
            BITMAPINFO b{};
            b.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            b.bmiHeader.biWidth=image.width;
            b.bmiHeader.biHeight=-LONG(image.height);
            b.bmiHeader.biPlanes=1;
            b.bmiHeader.biBitCount=32;
            StretchDIBits(dc,0,0,r.right,r.bottom,0,0,image.width,image.height,
                image.rgba.data(),&b,DIB_RGB_COLORS,SRCCOPY);
        }
        EndPaint(win,&ps);
        return 0;
    }
    }
    return DefWindowProcW(win,msg,w,l);
}

// Optional real input check on our own generated fixture only. Do not send
// input to (or deactivate) a foreground application. Restore the pointer if
// no one moved it in the meantime. No keyboard events, no global hooks.
void trayFocusTest(HWND win) {
    wchar_t cls[64]{};
    const auto foreground=GetForegroundWindow();
    if (!GetClassNameW(foreground,cls,64) || std::wstring_view(cls)!=L"Shell_TrayWnd") return;
    POINT original{};
    RECT client{};
    if (!GetCursorPos(&original) || !GetClientRect(win,&client) || IsIconic(win) ||
        GetSystemMetrics(SM_SWAPBUTTON) || (GetAsyncKeyState(VK_LBUTTON)&0x8000) ||
        (GetAsyncKeyState(VK_RBUTTON)&0x8000)) return;
    POINT center{client.right/2,client.bottom/2};
    if (!ClientToScreen(win,&center) || WindowFromPoint(center)!=win ||
        !SetCursorPos(center.x,center.y)) return;
    POINT actual{};
    if (GetCursorPos(&actual) && actual.x==center.x && actual.y==center.y && GetForegroundWindow()==foreground &&
        WindowFromPoint(actual)==win) {
        INPUT events[2]{};
        for (auto& event:events) event.type=INPUT_MOUSE;
        events[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;
        events[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
        const auto sent=SendInput(2,events,sizeof(INPUT));
        if (sent==1) SendInput(1,&events[1],sizeof(INPUT));
        std::ofstream("pointer.log")<<"Fixture mouse events="<<sent<<'\n';
        Sleep(25);
    }
    if (GetCursorPos(&actual) && actual.x==center.x && actual.y==center.y) SetCursorPos(original.x,original.y);
}

int run(HINSTANCE mod) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int argc=0;
    auto args=CommandLineToArgvW(GetCommandLineW(),&argc);
    if (argc!=4) return 2;
    std::wstring kind=args[1], file=args[2];
    int width=_wtoi(args[3]),height=width*9/16;
    LocalFree(args);
    const bool movie=kind==L"video";
    const bool edit=kind==L"win32";
    const bool animated=kind==L"animated", d3d=kind==L"d3d";
    if (animated) {
        width=height=512;
        animateChart(0);
    } else if (d3d) {
        width=1280;
        height=720;
    } else if (!movie && !edit) {
        image=kind==L"chart" ? lens::makeScene(512,512,0) : lens::loadPng(file);
        width=int(image.width); height=int(image.height);
        for (size_t i=0; i<image.rgba.size(); i+=4) std::swap(image.rgba[i],image.rgba[i+2]);
    }
    WNDCLASSW cls{};
    cls.hInstance=mod;
    cls.lpszClassName=L"DLSS5IT.Source";
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.lpfnWndProc=procedure;
    if (!RegisterClassW(&cls)) throw std::runtime_error("RegisterClassW");
    RECT rect{0,0,width,height};
    AdjustWindowRectExForDpi(&rect,WS_OVERLAPPEDWINDOW,FALSE,0,GetDpiForSystem());
    HWND win=CreateWindowExW(0,cls.lpszClassName,(L"Validation · "+kind).c_str(),WS_OVERLAPPEDWINDOW,
        150,150,rect.right-rect.left,rect.bottom-rect.top,nullptr,nullptr,mod,nullptr);
    if (!win) throw std::runtime_error("CreateWindow");
    HFONT font=nullptr;
    if (movie) clip=std::make_unique<Clip>(win,file.c_str());
    std::unique_ptr<OrbitScene> planet;
    if (d3d) {
        planet=std::make_unique<OrbitScene>(win);
        planet->draw(win,0);
    }
    if (edit) {
        std::wstring text;
        for (int i=1;i<=200;++i) text+=std::format(L"  {:03}   Défilement à {} %     G89JI  /  1lI  /  33 sur 39\r\n",i,i%100);
        editor=CreateWindowExW(0,L"EDIT",text.c_str(),WS_CHILD|WS_VISIBLE|WS_VSCROLL|
            ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,0,0,width,height,win,nullptr,mod,nullptr);
        if (!editor) throw std::runtime_error("CreateWindow EDIT");
        font=CreateFontW(-27,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        SendMessageW(editor,WM_SETFONT,WPARAM(font),TRUE);
    }
    ShowWindow(win,SW_SHOWNORMAL);
    ShowWindow(win,SW_SHOW);
    SetForegroundWindow(win);
    UpdateWindow(win);
    wchar_t opt[2]{};
    if (!edit && GetEnvironmentVariableW(L"DLSS5IT_FIXTURE_MOUSE",opt,2)==1 && opt[0]==L'1')
        trayFocusTest(win);
    if (editor) SetFocus(editor);
    auto timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
    if (!timer) throw std::runtime_error("CreateWaitableTimerExW");
    // The two procedural fixtures use their own window timer. Advance by
    // elapsed wall time even when Windows coalesces multiple timer messages.
    constexpr UINT_PTR animationTimer=1;
    Clock::time_point start{};
    if (animated || d3d) {
        start=Clock::now();
        if (!SetTimer(win,animationTimer,16,nullptr)) throw std::runtime_error("SetTimer");
    }
    MSG msg{};
    while (msg.message!=WM_QUIT) {
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if (msg.message==WM_QUIT) break;
            if (msg.message==WM_TIMER && msg.hwnd==win && msg.wParam==animationTimer && (animated || d3d)) {
                if (!IsIconic(win)) {
                    const double seconds=std::chrono::duration<double>(Clock::now()-start).count();
                    if (planet) planet->draw(win,seconds);
                    else {
                        animateChart(seconds);
                        InvalidateRect(win,nullptr,FALSE);
                    }
                }
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (msg.message==WM_QUIT) break;
        if (clip) clip->tick(win,timer);
        else MsgWaitForMultipleObjectsEx(0,nullptr,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
    CloseHandle(timer);
    if (font) DeleteObject(font);
    return int(msg.wParam);
}
}

int WINAPI wWinMain(HINSTANCE mod,HINSTANCE,PWSTR,int) {
    try {
        check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED));
        const int result=run(mod);
        clip.reset();
        CoUninitialize();
        return result;
    } catch (const std::exception& e) {
        std::ofstream("error.log") << e.what() << '\n';
        return 1;
    }
}
