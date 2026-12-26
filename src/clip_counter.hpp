#pragma once
#include "gpu.hpp"
#include <stdexcept>

namespace lens {
// Only enabled for the controlled benchmark clip. Copy one scanline of its
// time code in the already scheduled presentation batch. No desktop readback.
class ClipCounter {
    Texture buffer;
    static constexpr UINT pitch = 512;
public:
    void record(Gpu& gpu, ID3D12GraphicsCommandList* cmd, ID3D12Resource* raw, UINT x, UINT y) {
        const auto d=raw->GetDesc();
        if (d.Width<x+144 || d.Height<y+17 || d.Format!=DXGI_FORMAT_B8G8R8A8_UNORM)
            throw std::runtime_error("Invalid clip frame for time code");
        if (!buffer) {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type=D3D12_HEAP_TYPE_READBACK;
            heap.CreationNodeMask=heap.VisibleNodeMask=1;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width=pitch;
            desc.Height=desc.SampleDesc.Count=1;
            desc.DepthOrArraySize=desc.MipLevels=1;
            desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (FAILED(gpu.device()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
                D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&buffer))))
                throw std::runtime_error("Clip counter allocation failed");
        }
        D3D12_TEXTURE_COPY_LOCATION src{},dst{};
        src.pResource=raw;
        src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource=buffer.Get();
        dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Footprint={d.Format,128,1,1,pitch};
        const D3D12_BOX box{x+16,y+16,0,x+144,y+17,1};
        transition(cmd,raw,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->CopyTextureRegion(&dst,0,0,0,&src,&box);
        transition(cmd,raw,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
    }
    int read() {
        void* data=nullptr;
        const D3D12_RANGE read{0,pitch}, written{};
        if (FAILED(buffer->Map(0,&read,&data))) throw std::runtime_error("Clip counter readback failed");
        int result=0;
        for (int i=0;i<16;++i)
            if (static_cast<const uint8_t*>(data)[32*i+1]>127) result|=1<<i;
        buffer->Unmap(0,&written);
        return result;
    }
};
} // namespace lens
