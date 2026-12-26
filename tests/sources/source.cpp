// Independent Win32 targets for cross-process testing. No capture code, no model.
#include "image.hpp"
#include <windows.h>
#include <shellapi.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <format>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>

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
    unsigned w = 0, h = 0, index = 0;
    struct Presented { uint16_t label = 0; LARGE_INTEGER tick{}; };
    std::array<Presented,256> stamps{};
    Timecodes timecodes;
    unsigned previous = 0, shown = 0, missed = 0;
    Clock::time_point next = Clock::now();
    bool paused = false;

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
        RECT client{};
        GetClientRect(win,&client);
        if (!client.right || !client.bottom) return;
        if (w!=unsigned(client.right) || h!=unsigned(client.bottom)) {
            context->OMSetRenderTargets(0,nullptr,nullptr);
            target.Reset();
            w=client.right; h=client.bottom;
            check(swap->ResizeBuffers(0,w,h,DXGI_FORMAT_UNKNOWN,0));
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
        auto& stamp=stamps[index%stamps.size()];
        stamp.label=uint16_t(index);
        QueryPerformanceCounter(&stamp.tick);
        timecodes.put(stamp.label,stamp.tick.QuadPart);
        check(swap->Present(0,0));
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
        d.BufferCount=2;
        d.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.OutputWindow=win;
        d.SampleDesc.Count=1;
        d.Windowed=TRUE;
        d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        check(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,
              D3D11_SDK_VERSION,&d,&swap,&device,nullptr,&context));
        shaders();
        draw(win);
        next=Clock::now()+16666667ns;
    }
    ~Clip() {
        std::ofstream("video.log") << "present_calls=" << shown << " timer_skips=" << missed
            << " last_index=" << previous << '\n';
    }
    LRESULT command(HWND win,WPARAM code,LPARAM frame) {
        if (code==1) paused=true;
        else if (code==2) { paused=true; index=240; stamps={}; timecodes.clear(); draw(win); }
        else if (code==3) { paused=false; next=Clock::now()+16666667ns; }
        else if (code==5) {
            if (frame<0 || frame>65535) return 0;
            const auto& stamp=stamps[size_t(frame)%stamps.size()];
            return stamp.label==frame ? LRESULT(stamp.tick.QuadPart) : 0;
        }
        else if (code!=4) return 0;
        return LRESULT(index)+1;
    }
    void tick(HWND win,HANDLE timer) {
        auto now=Clock::now();
        constexpr auto step=16666667ns;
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
    if (!movie && !edit) {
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
    if (editor) SetFocus(editor);
    auto timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
    if (!timer) throw std::runtime_error("CreateWaitableTimerExW");
    MSG msg{};
    while (msg.message!=WM_QUIT) {
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if (msg.message==WM_QUIT) break;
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
