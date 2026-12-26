// Standalone borderless game fixture for cross-process window capture tests.
int runPeerFixture(HINSTANCE instance) {
    WNDCLASSW cls{};
    cls.hInstance=instance;
    cls.lpfnWndProc=DefWindowProcW; // WM_CLOSE destroys the window normally.
    cls.lpszClassName=L"DLSS5IT.PeerFixture";
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if (!RegisterClassW(&cls)) return 1;
    const auto hwnd=CreateWindowExW(WS_EX_APPWINDOW,cls.lpszClassName,L"DLSS5IT test game",
        WS_POPUP|WS_VISIBLE,50,50,560,320,nullptr,nullptr,instance,nullptr);
    if (!hwnd) return 1;
    struct WindowGuard {
        HWND handle;
        ~WindowGuard() { if (IsWindow(handle)) DestroyWindow(handle); }
    } guard{hwnd};
    ShowWindow(hwnd,SW_SHOWNORMAL);
    ShowWindow(hwnd,SW_SHOW);

    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount=2;
    desc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count=1;
    desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow=hwnd;
    desc.Windowed=TRUE;
    desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap;
    if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,
            D3D11_SDK_VERSION,&desc,&swap,&device,nullptr,&context))) return 1;

    ComPtr<ID3D11Texture2D> back;
    ComPtr<ID3D11RenderTargetView> target;
    constexpr float blue[]{36.f/255.f,96.f/255.f,180.f/255.f,1.f};
    std::array<uint32_t,40*20> marker{};
    marker.fill(0xff6391ffu); // RGBA8 accent, little endian.
    const auto start=GetTickCount64();
    int stage=0;
    for (;;) {
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if (msg.message==WM_QUIT) return 0;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        const auto elapsed=GetTickCount64()-start;
        if (!IsWindow(hwnd)) return 0;
        if (elapsed>=8000) {
            // End this disposable fixture without orderly resource or window
            // cleanup. The tracking process must handle abrupt source loss.
            if (std::wstring_view(GetCommandLineW()).ends_with(L"--peer-abort")) ExitProcess(0);
            return 0;
        }
        if (stage==0 && elapsed>=1500) {
            if (!SetWindowPos(hwnd,nullptr,94,104,0,0,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOSIZE)) return 1;
            ++stage;
        }
        if (stage==1 && elapsed>=3500) {
            if (!SetWindowPos(hwnd,nullptr,120,135,513,333,SWP_NOACTIVATE|SWP_NOZORDER)) return 1;
            target.Reset();
            back.Reset();
            if (FAILED(swap->ResizeBuffers(0,513,333,DXGI_FORMAT_UNKNOWN,0))) return 1;
            ++stage;
        }
        if (!back) {
            if (FAILED(swap->GetBuffer(0,IID_PPV_ARGS(&back))) ||
                FAILED(device->CreateRenderTargetView(back.Get(),nullptr,&target))) return 1;
        }
        context->ClearRenderTargetView(target.Get(),blue);
        // The moving rectangle never crosses the centre RGB reference pixel.
        const UINT t=UINT(elapsed/4%800);
        const UINT x=20+(t<400 ? t : 800-t);
        const D3D11_BOX box{x,20,0,x+40,40,1};
        context->UpdateSubresource(back.Get(),0,&box,marker.data(),40*4,0);
        const auto hr=swap->Present(1,0);
        if (FAILED(hr)) return 1;
        if (hr==DXGI_STATUS_OCCLUDED) Sleep(16);
    }
}
