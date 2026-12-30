#pragma once
#include "gpu.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>

namespace lens {
// Diagnostic only. Sample a central scanline before each back-buffer copy.
// Keep two endpoints + five intermediate samples in memory, never save pixels.
class FgPixels {
    static constexpr unsigned width=512, pitch=width*4;
    Texture buffer;
    std::array<std::array<uint8_t,pitch>,7> lines{};
public:
    void record(Gpu& gpu,ID3D12GraphicsCommandList* cmd,ID3D12Resource* frame,unsigned index) {
        const auto d=frame->GetDesc();
        if (d.Width<width || d.Format!=DXGI_FORMAT_R8G8B8A8_UNORM || index>=lines.size())
            throw std::runtime_error("Invalid FG sample");
        if (!buffer) {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type=D3D12_HEAP_TYPE_READBACK;
            heap.CreationNodeMask=heap.VisibleNodeMask=1;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width=lines.size()*pitch;
            desc.Height=desc.SampleDesc.Count=1;
            desc.DepthOrArraySize=desc.MipLevels=1;
            desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (FAILED(gpu.device()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
                D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&buffer))))
                throw std::runtime_error("Cannot allocate FG samples");
        }
        D3D12_TEXTURE_COPY_LOCATION src{},dst{};
        src.pResource=frame;
        src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource=buffer.Get();
        dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Offset=pitch*index;
        dst.PlacedFootprint.Footprint={d.Format,width,1,1,pitch};
        const auto x=(UINT(d.Width)-width)/2,y=d.Height/2;
        const D3D12_BOX box{x,y,0,x+width,y+1,1};
        transition(cmd,frame,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->CopyTextureRegion(&dst,0,0,0,&src,&box);
        transition(cmd,frame,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
    }
    // Read after the existing submission fence. Even the nearest pair of
    // lines must differ by this many RGB code values per channel on average.
    double minimumDifference(unsigned factor,bool seed,bool bothEndpoints=false) {
        void* data=nullptr;
        const unsigned first=bothEndpoints ? 0u : (seed ? factor : 1u);
        const D3D12_RANGE read{first*pitch,(factor+1)*pitch},written{};
        if (FAILED(buffer->Map(0,&read,&data))) throw std::runtime_error("Cannot read FG samples");
        for (unsigned i=first;i<=factor;i++)
            std::memcpy(lines[i].data(),static_cast<uint8_t*>(data)+i*pitch,pitch);
        buffer->Unmap(0,&written);
        double minimum=255.;
        if (!seed) for (unsigned i=1;i<=factor;i++) for(unsigned j=0;j<i;j++) {
            int diff=0;
            for (unsigned k=0;k<pitch;k++) if (k%4!=3) diff+=std::abs(int(lines[i][k])-lines[j][k]);
            minimum=std::min(minimum,diff/(3.*width));
        }
        lines[0]=lines[factor];
        return seed ? -1. : minimum;
    }
};
}
