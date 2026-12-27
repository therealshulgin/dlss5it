// Gate Run D3D12 backend. The game owns a two-buffer flip chain and submits
// the same scene constants and full-screen triangle as the D3D11 renderer.
IDXGISwapChain3* measuredChain=nullptr;
UINT gameQueueLength() {
    UINT latency=0;
    return measuredChain && SUCCEEDED(measuredChain->GetMaximumFrameLatency(&latency)) ? latency : 0;
}

class Display {
    static constexpr UINT count=2;
    static constexpr auto format=DXGI_FORMAT_R8G8B8A8_UNORM;
    static constexpr UINT flags=DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

    ComPtr<IDXGIFactory4> factory;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<IDXGISwapChain3> swap;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    struct Buffer {
        ComPtr<ID3D12Resource> target;
        ComPtr<ID3D12CommandAllocator> allocator;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
        UINT64 done=0;
    } buffers[count];
    HANDLE ready=nullptr;
    UINT width=0,height=0;
    UINT64 serial=0;

    void createPipeline() {
        D3D12_ROOT_PARAMETER scene{};
        scene.ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        scene.Constants={0,0,UINT(sizeof(Frame)/4)};
        scene.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC signature{};
        signature.NumParameters=1;
        signature.pParameters=&scene;
        ComPtr<ID3DBlob> blob;
        check(D3D12SerializeRootSignature(&signature,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr));
        check(device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)));

        const auto vert=compile("vs","vs_5_0"), pixel=compile("ps","ps_5_0");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
        pso.pRootSignature=root.Get();
        pso.VS={vert->GetBufferPointer(),vert->GetBufferSize()};
        pso.PS={pixel->GetBufferPointer(),pixel->GetBufferSize()};
        pso.BlendState.RenderTarget[0]={FALSE,FALSE,D3D12_BLEND_ONE,D3D12_BLEND_ZERO,D3D12_BLEND_OP_ADD,
            D3D12_BLEND_ONE,D3D12_BLEND_ZERO,D3D12_BLEND_OP_ADD,D3D12_LOGIC_OP_NOOP,D3D12_COLOR_WRITE_ENABLE_ALL};
        pso.SampleMask=~0u;
        pso.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        pso.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        pso.RasterizerState.DepthClipEnable=TRUE;
        pso.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pso.NumRenderTargets=1;
        pso.RTVFormats[0]=format;
        pso.SampleDesc.Count=1;
        check(device->CreateGraphicsPipelineState(&pso,IID_PPV_ARGS(&pipeline)));
    }

    void waitFor(UINT64 value) {
        if (fence->GetCompletedValue()<value) check(fence->SetEventOnCompletion(value,nullptr));
        check(device->GetDeviceRemovedReason());
    }
    void resize(UINT w,UINT h) {
        if (width) {
            waitFor(serial);
            for (auto& b:buffers) b.target.Reset();
            check(swap->ResizeBuffers(count,w,h,format,flags));
        }
        for (UINT i=0;i<count;++i) {
            auto& b=buffers[i];
            check(swap->GetBuffer(i,IID_PPV_ARGS(&b.target)));
            device->CreateRenderTargetView(b.target.Get(),nullptr,b.rtv);
        }
        width=w;
        height=h;
    }
public:
    explicit Display(HWND window) {
        check(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)));
        check(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q{};
        q.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        check(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        check(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));

        DXGI_SWAP_CHAIN_DESC1 d{};
        d.Format=format;
        d.SampleDesc.Count=1;
        d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount=count;
        d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        d.Flags=flags;
        ComPtr<IDXGISwapChain1> chain;
        check(factory->CreateSwapChainForHwnd(queue.Get(),window,&d,nullptr,nullptr,&chain));
        check(factory->MakeWindowAssociation(window,DXGI_MWA_NO_ALT_ENTER));
        check(chain.As(&swap));
        check(swap->SetMaximumFrameLatency(1));

        createPipeline();
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        desc.NumDescriptors=count;
        check(device->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&heap)));
        auto handle=heap->GetCPUDescriptorHandleForHeapStart();
        for (auto& b:buffers) {
            check(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&b.allocator)));
            b.rtv=handle;
            handle.ptr+=device->GetDescriptorHandleIncrementSize(desc.Type);
        }
        check(device->CreateCommandList(0,q.Type,buffers[0].allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
        check(list->Close());
        check(swap->GetDesc1(&d));
        resize(d.Width,d.Height);
        ready=swap->GetFrameLatencyWaitableObject();
        if (!ready) throw E_FAIL;
        if (measuring) measuredChain=swap.Get();
    }
    ~Display() {
        measuredChain=nullptr;
        if (SUCCEEDED(queue->Signal(fence.Get(),++serial)))
            fence->SetEventOnCompletion(serial,nullptr);
        CloseHandle(ready);
    }
    Display(const Display&)=delete;
    Display& operator=(const Display&)=delete;

    void draw(Frame frame,UINT w,UINT h) {
        if (width!=w || height!=h) resize(w,h);
        // Keep pumping window messages when the compositor suspends the game.
        const auto result=WaitForSingleObject(ready,100);
        if (result==WAIT_TIMEOUT) { check(device->GetDeviceRemovedReason()); return; }
        if (result!=WAIT_OBJECT_0) throw E_FAIL;
        auto& b=buffers[swap->GetCurrentBackBufferIndex()];
        waitFor(b.done);
        check(b.allocator->Reset());
        check(list->Reset(b.allocator.Get(),pipeline.Get()));
        frame.width=float(w);
        frame.height=float(h);
        if (measuring) frame.marker=sequence=sequence%65535+1;

        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition={b.target.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                            D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_RENDER_TARGET};
        list->ResourceBarrier(1,&barrier);
        const D3D12_VIEWPORT viewport{0,0,float(w),float(h),0,1};
        const D3D12_RECT rect{0,0,LONG(w),LONG(h)};
        list->RSSetViewports(1,&viewport);
        list->RSSetScissorRects(1,&rect);
        list->OMSetRenderTargets(1,&b.rtv,FALSE,nullptr);
        list->SetGraphicsRootSignature(root.Get());
        list->SetGraphicsRoot32BitConstants(0,UINT(sizeof(Frame)/4),&frame,0);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3,1,0,0);
        std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        list->ResourceBarrier(1,&barrier);
        check(list->Close());
        ID3D12CommandList* commands[]={list.Get()};
        queue->ExecuteCommandLists(1,commands);
        if (measuring) {
            LARGE_INTEGER tick{};
            QueryPerformanceCounter(&tick);
            presented[sequence]=tick.QuadPart;
        }
        const auto hr=swap->Present(1,0);
        check(hr);
        b.done=++serial;
        check(queue->Signal(fence.Get(),serial));
        if (hr==DXGI_STATUS_OCCLUDED) Sleep(16);
    }
};
