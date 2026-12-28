// Gate Run. Same scene and timing markers on three standalone renderers.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <string_view>
#if defined(GATE_DX12)
#include <d3d12.h>
#include <dxgi1_6.h>
#elif defined(GATE_VULKAN)
#include "game_vk_includes.hpp"
#endif

namespace {
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

struct Frame {
    float width, height, travel, y;
    float gates[4];
    float first, velocity, score, lost;
    UINT marker, padding[3];
};
static_assert(sizeof(Frame)==64);

// Benchmark-only time codes use the same scanline as the marked video.
// The game knows only its own Present timestamps, never the capture path.
bool measuring=false;
bool automatic=false;
DWORD focusTestOwner=0;
#ifdef GATE_VULKAN
bool mailbox=false;
UINT mailboxFps=60;
#endif
LONGLONG presented[65536]{};
UINT sequence=0;

#if !defined(GATE_VULKAN)
constexpr char shader[]=R"(
cbuffer Scene : register(b0) {
    float2 resolution; float travel; float pilot;
    float4 gates;
    float first; float velocity; float score; float lost;
    uint marker;
};
float4 vs(uint id:SV_VertexID) : SV_Position {
    return float4(id==1 ? 3 : -1, id==2 ? -3 : 1, 0, 1);
}
float hash(float n) {
    float3 p=frac(n*float3(.1031,.1030,.0973));
    p+=dot(p,p.yzx+33.33);
    return frac((p.x+p.y)*p.z);
}
float hills(float x) {
    float i=floor(x);
    return lerp(hash(i),hash(i+1),smoothstep(0,1,frac(x)));
}
float box(float2 p,float2 b) { float2 d=abs(p)-b; return max(d.x,d.y); }
float ink(float d) { return saturate(.5-d); }

float3 landscape(float2 p) {
    float3 c=lerp(float3(.025,.037,.14),float3(.56,.26,.56),smoothstep(0,310,p.y));
    c=lerp(c,float3(1,.53,.34),smoothstep(215,370,p.y));
    float2 sky=(p+float2(travel*.03,0))/31;
    float n=hash(floor(sky.x)+92*floor(sky.y));
    float2 star=frac(sky)-(.1+.8*float2(hash(n*71),hash(n*56)));
    c+=float3(.6,.9,1)*ink(length(star)*31-n*n)*(1-smoothstep(95,260,p.y));
    float2 sun=p-float2(685,244);
    float r=length(sun);
    c+=float3(.35,.15,.035)*exp(-r*r/24000);
    float bands=saturate((sun.y+30)/125);
    float disc=ink(r-105)*smoothstep(0,.09,frac(p.y/12)+.1-bands*.58);
    c=lerp(c,lerp(float3(1,.95,.62),float3(1,.31,.3),saturate((sun.y+96)/192)),disc);
    [unroll] for (int i=0;i<3;i++) {
        float x=(p.x+travel*(.09+i*.19))/130+25*i;
        float ridge=373+54*i-83*hills(x)-25*hills(x*3)-9*hills(x*11);
        float3 rock=lerp(float3(.32,.19,.44),float3(.05,.06,.17),i*.5);
        c=lerp(c,rock*(1+.25*saturate((p.y-ridge)/80)),ink(ridge-p.y));
    }
    if (p.y>467) {
        float t=(p.y-462)/78;
        float2 grid=float2((p.x-480)/t+travel,320/t)/105;
        float2 edge=abs(frac(grid+.5)-.5);
        c=float3(.035,.045,.12)+float3(.15,.55,.72)*exp(-t*11);
        c+=float3(.09,.37,.53)*(1-smoothstep(0,.027,min(edge.x,edge.y)))*t;
    }
    return c;
}
float digit(float2 p,uint value) {
    static const uint font[10]={63,6,91,79,102,109,125,7,127,111};
    uint mask=font[value%10];
    uint h=p.y<-5 ? 1 : p.y>5 ? 8 : 64;
    uint v=p.x<0 ? (p.y<0 ? 32 : 16) : (p.y<0 ? 2 : 4);
    float2 a=abs(p);
    float dh=box(float2(p.x,min(a.y,abs(a.y-10))),float2(5,1.3));
    float dv=box(a-float2(6,5),float2(1.3,3.8));
    return ink(min((mask&h) ? dh : 10,(mask&v) ? dv : 10));
}
float4 ps(float4 pos:SV_Position) : SV_Target {
    if (marker && pos.y>=396 && pos.y<405 && pos.x>=12 && pos.x<140) {
        uint bit=(uint(pos.x)-12)/8;
        float value=float((marker>>bit)&1);
        return float4(value,value,value,1);
    }
    float2 p=(pos.xy-resolution*.5)/min(resolution.x/960,resolution.y/540)+float2(480,270);
    if (any(p<0) || any(p>=float2(960,540))) return float4(.02,.025,.055,1);
    float3 c=landscape(p);
    float3 mint=float3(.25,1,.92), white=float3(.98,.96,.85), orange=float3(1,.46,.12);
    [unroll] for (int i=0;i<4;i++) {
        float x=abs(p.x-first-i*342), y=abs(p.y-gates[i])-84;
        float body=max(x-15,-y);
        float cap=max(x-23,abs(y-6)-6);
        float glow=length(float2(max(0,x-23),y));
        c=lerp(c,float3(.04,.055,.14),ink(min(body,cap)));
        c=lerp(c,float3(.105,.18,.3),ink(max(x-10,15-y)));
        c=lerp(c,mint,ink(max(x-20,abs(y-4)-2)));
        c+=mint*(.35*exp(-glow*.06)+.32*ink(max(abs(x-12)-1,12-y)));
    }
    float2 q=p-float2(175,pilot);
    q.y+=q.x*velocity*.00065;
    float tail=saturate((q.x+135)/115);
    float plume=q.y+sin(q.x*.1+travel*.055)*3*(1-tail);
    c+=orange*tail*exp(-abs(plume)*.2)*ink(q.x+10);
    c=lerp(c,white,ink(max(abs(plume)-tail*3,-q.x-53))*ink(q.x+10));
    float fin=max(max(-q.x-23,q.x-6),abs(q.y)-(6-q.x)*.63);
    float hull=max(-q.x-17,abs(q.y)-(29-q.x)*.225);
    c=lerp(c,orange,ink(fin));
    c=lerp(c,white,ink(hull));
    c=lerp(c,float3(.05,.13,.23),ink(length((q-float2(3,-1))*float2(.45,1))-3));
    float3 signal=lost>0 ? orange : mint;
    c=lerp(c,float3(.025,.045,.105),.93*ink(box(p-float2(94,41),float2(78,22))-1));
    float2 mark=abs(p-float2(41,41));
    c=lerp(c,signal,ink(max(abs(mark.x+mark.y*.55-9)-2,mark.y-11)));
    if (p.x<160 && p.y<61) {
        int col=clamp(int((p.x-62)/23),0,3);
        uint divisor=col==0 ? 1000 : col==1 ? 100 : col==2 ? 10 : 1;
        c=lerp(c,white,digit(p-float2(73+23*col,41),uint(score)/divisor));
    }
    if (lost>0) {
        float2 k=p-float2(480,270);
        c=lerp(c,float3(.035,.045,.12),.9*ink(length(k)-43));
        float ring=max(abs(length(k)-32)-2,min(k.x+11,15-k.y));
        float arrow=box(k-float2(-20,25),float2(7,2));
        c=lerp(c,orange,ink(min(ring,arrow)));
        float key=box(k+float2(8,0),float2(2,14));
        key=min(key,max(abs(length(k+float2(0,7))-7)-2,-k.x));
        key=min(key,box(float2(k.x+4,abs(k.y+7)-7),float2(4,2)));
        key=min(key,box(float2(k.x-.7*k.y,k.y-7),float2(2,7)));
        c=lerp(c,white,ink(key));
    }
    return float4(c,1);
}
)";

void check(HRESULT hr) { if (FAILED(hr)) throw hr; }
ComPtr<ID3DBlob> compile(const char* entry,const char* profile) {
    ComPtr<ID3DBlob> code,errors;
    const auto hr=D3DCompile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,entry,profile,
                             D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
    if (errors) OutputDebugStringA(static_cast<const char*>(errors->GetBufferPointer()));
    check(hr);
    return code;
}
#endif
#if defined(GATE_DX12)
#include "game_dx12.hpp"
constexpr auto apiLabel=L"DX12";
#elif defined(GATE_VULKAN)
#include "game_vk.hpp"
constexpr auto apiLabel=L"Vulkan";
#else
constexpr auto apiLabel=L"DX11";
ID3D11Device* benchmarkDevice=nullptr;
UINT gameQueueLength() {
    ComPtr<IDXGIDevice1> dxgi;
    UINT latency=0;
    if (benchmarkDevice && SUCCEEDED(benchmarkDevice->QueryInterface(IID_PPV_ARGS(&dxgi))) &&
        SUCCEEDED(dxgi->GetMaximumFrameLatency(&latency))) return latency;
    return 0;
}
class Display {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    UINT width=0,height=0;
public:
    explicit Display(HWND window) {
        DXGI_SWAP_CHAIN_DESC d{};
        d.OutputWindow=window;
        d.Windowed=TRUE;
        d.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count=1;
        d.BufferCount=2;
        d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        const D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
        check(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,&level,1,D3D11_SDK_VERSION,&d,&swap,&device,nullptr,&context));
        if (measuring) benchmarkDevice=device.Get();
        ComPtr<IDXGIFactory> factory;
        check(swap->GetParent(IID_PPV_ARGS(&factory)));
        check(factory->MakeWindowAssociation(window,DXGI_MWA_NO_ALT_ENTER));
        auto vert=compile("vs","vs_5_0"), pixel=compile("ps","ps_5_0");
        check(device->CreateVertexShader(vert->GetBufferPointer(),vert->GetBufferSize(),nullptr,&vs));
        check(device->CreatePixelShader(pixel->GetBufferPointer(),pixel->GetBufferSize(),nullptr,&ps));
        D3D11_BUFFER_DESC b{};
        b.ByteWidth=UINT(sizeof(Frame));
        b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        check(device->CreateBuffer(&b,nullptr,&constants));
    }
    void draw(Frame frame,UINT w,UINT h) {
        if (width!=w || height!=h) {
            context->OMSetRenderTargets(0,nullptr,nullptr);
            target.Reset();
            if (width) check(swap->ResizeBuffers(0,w,h,DXGI_FORMAT_UNKNOWN,0));
            ComPtr<ID3D11Texture2D> buffer;
            check(swap->GetBuffer(0,IID_PPV_ARGS(&buffer)));
            check(device->CreateRenderTargetView(buffer.Get(),nullptr,&target));
            width=w; height=h;
        }
        frame.width=float(w); frame.height=float(h);
        if (measuring) frame.marker=sequence=sequence%65535+1;
        D3D11_VIEWPORT viewport{0,0,float(w),float(h),0,1};
        context->UpdateSubresource(constants.Get(),0,nullptr,&frame,0,0);
        context->RSSetViewports(1,&viewport);
        context->OMSetRenderTargets(1,target.GetAddressOf(),nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vs.Get(),nullptr,0);
        context->PSSetShader(ps.Get(),nullptr,0);
        context->PSSetConstantBuffers(0,1,constants.GetAddressOf());
        context->Draw(3,0);
        if (measuring) {
            LARGE_INTEGER tick{};
            QueryPerformanceCounter(&tick);
            presented[sequence]=tick.QuadPart;
        }
        const auto hr=swap->Present(1,0);
        check(hr);
        if (hr==DXGI_STATUS_OCCLUDED) Sleep(16);
    }
};

#endif
float route(float x) { return 270+103*std::sin(x*.0039f)+43*std::sin(x*.0086f); }
struct Flight {
    bool up=false,down=false,started=false,paused=false;
    Frame f{};
    Flight() { f.y=route(175); step(0,false); }
    void step(float dt,bool autopilot) {
        if (paused || f.lost) return;
        if (!autopilot && !started) dt=0;
        f.travel+=dt*std::min(300.f,205.f+f.travel*.012f);
        if (autopilot) {
            f.y=route(f.travel+175);
            f.velocity=130*std::cos((f.travel+175)*.0039f);
        } else {
            f.velocity+=(325.f*(int(down)-int(up))-f.velocity)*std::min(1.f,dt*13);
            f.y=std::clamp(f.y+dt*f.velocity,15.f,521.f);
        }
        const int base=std::max(0,int((f.travel-640)/342));
        f.first=720.f+342.f*base-f.travel;
        f.score=float(base);
        for (int i=0;i<4;++i) {
            const float dx=f.first+342.f*i-175;
            f.gates[i]=route(720.f+342.f*(base+i));
            if (dx<-48) ++f.score;
            if (std::abs(dx)<47 && std::abs(f.y-f.gates[i])>71) f.lost=1;
        }
    }
} game;
void fullscreen(HWND win) {
    static WINDOWPLACEMENT saved{sizeof(WINDOWPLACEMENT)};
    const auto style=GetWindowLongPtrW(win,GWL_STYLE);
    if (style & WS_OVERLAPPEDWINDOW) {
        MONITORINFO m{sizeof(m)};
        if (!GetMonitorInfoW(MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST),&m) ||
            !GetWindowPlacement(win,&saved)) return;
        const auto& r=m.rcMonitor;
        SetWindowLongPtrW(win,GWL_STYLE,(style & ~WS_OVERLAPPEDWINDOW)|WS_POPUP);
        SetWindowPos(win,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtrW(win,GWL_STYLE,(style & ~WS_POPUP)|WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(win,&saved);
        SetWindowPos(win,nullptr,0,0,0,0,SWP_FRAMECHANGED|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER);
    }
}
LRESULT CALLBACK events(HWND win,UINT msg,WPARAM key,LPARAM data) {
    if (msg==WM_APP+124 && measuring && key<65536) return LRESULT(presented[key]);
    if (msg==WM_APP+125 && measuring) return gameQueueLength();
    // In the cooperative focus experiment only, let the launching test
    // restore its own output after the game-focused segment.
    if (msg==WM_APP+126 && focusTestOwner && GetForegroundWindow()==win)
        return AllowSetForegroundWindow(focusTestOwner);
    if (msg==WM_DESTROY) { PostQuitMessage(0); return 0; }
    if (msg==WM_DPICHANGED && (GetWindowLongPtrW(win,GWL_STYLE)&WS_OVERLAPPEDWINDOW)) {
        const auto& r=*reinterpret_cast<const RECT*>(data);
        SetWindowPos(win,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE|SWP_NOZORDER);
        return 0;
    }
    if (msg==WM_KILLFOCUS) game.up=game.down=false;
    if (msg==WM_KEYDOWN || msg==WM_KEYUP) {
        const bool pressed=msg==WM_KEYDOWN;
        if (key==VK_UP || key=='W') game.up=pressed;
        if (key==VK_DOWN || key=='S') game.down=pressed;
        if (game.up || game.down) game.started=true;
        if (pressed && !(data & (1L<<30))) {
            if (key=='R') game=Flight{};
            if (key==VK_SPACE) game.paused=!game.paused;
            if (key==VK_F11) fullscreen(win);
            if (key==VK_ESCAPE) DestroyWindow(win);
        }
        return 0;
    }
    return DefWindowProcW(win,msg,key,data);
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR args,int) try {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    measuring=std::wstring_view(args)==L"--benchmark";
#ifdef GATE_VULKAN
    mailbox=std::wstring_view(args)==L"--mailbox" || GetEnvironmentVariableW(L"DLSS5IT_TEST_MAILBOX",nullptr,0)>0;
    wchar_t cap[16]{};
    const auto length=GetEnvironmentVariableW(L"DLSS5IT_TEST_MAILBOX_FPS",cap,16);
    if (mailbox && length) {
        if (length>=16) throw std::runtime_error("Invalid Mailbox frame rate");
        wchar_t* end=nullptr;
        const auto fps=wcstoul(cap,&end,10);
        if (*end || fps<30 || fps>240) throw std::runtime_error("Invalid Mailbox frame rate");
        mailboxFps=UINT(fps);
    }
#endif
    constexpr std::wstring_view focusPrefix=L"--focus-test=";
    if (std::wstring_view(args).starts_with(focusPrefix)) {
        wchar_t* end=nullptr;
        focusTestOwner=wcstoul(args+focusPrefix.size(),&end,10);
        if (!focusTestOwner || focusTestOwner==ASFW_ANY || *end) return 2;
    }
    automatic=measuring || focusTestOwner || std::wstring_view(args)==L"--test";
    WNDCLASSW cls{};
    cls.hInstance=instance;
    cls.lpszClassName=L"DLSS5IT.Source";
    cls.lpfnWndProc=events;
    cls.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    if (!RegisterClassW(&cls)) return 1;
    RECT rect{0,0,960,540};
    if (!AdjustWindowRectExForDpi(&rect,WS_OVERLAPPEDWINDOW,FALSE,0,GetDpiForSystem())) return 1;
    const auto win=CreateWindowExW(0,cls.lpszClassName,L"Gate Run",WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,CW_USEDEFAULT,rect.right-rect.left,rect.bottom-rect.top,nullptr,nullptr,instance,nullptr);
    if (!win) return 1;
    Display display(win);
    ShowWindow(win,SW_SHOWNORMAL);
    ShowWindow(win,SW_SHOW);
    auto previous=Clock::now();
    std::wstring last;
    for (;;) {
        MSG m{};
        while (PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
            if (m.message==WM_QUIT) return 0;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
#ifdef GATE_VULKAN
        if (mailbox) display.pace();
#endif
        const auto now=Clock::now();
        game.step(std::min(.05f,std::chrono::duration<float>(now-previous).count()),automatic);
        previous=now;
        const auto& f=game.f;
        const auto mode=f.lost ? L"Crashed - R to retry" : game.paused ? L"Paused" :
                        automatic ? L"Autopilot" : L"Up / Down or W / S";
        const auto title=std::wstring(L"Gate Run ")+apiLabel+L"  |  "+std::to_wstring(int(f.score))+L"  |  "+mode+
                         L"  |  Space pause   R restart   F11 fullscreen";
        if (last!=title) { SetWindowTextW(win,title.c_str()); last=title; }
        RECT r{};
        if (!GetClientRect(win,&r)) return 1;
        if (!r.right || !r.bottom || IsIconic(win)) { Sleep(16); continue; }
        display.draw(f,UINT(r.right),UINT(r.bottom));
    }
} catch (...) { return 1; }
