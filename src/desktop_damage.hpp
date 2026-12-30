#pragma once

#include <dxgi1_2.h>
#include <array>
#include <cstdint>
#include <span>

namespace lens {
// Coordinates are local to an unrotated output. Copy the final pixels
// directly from the acquired image, never from another part of the cache.
// In particular, overlapping moves and dirty rectangles need no scratch GPU
// texture. Include the old location conservatively even on a move-only frame.
struct DesktopDamage {
    static constexpr UINT capacity=64;
    std::array<RECT,capacity> boxes{};
    UINT count=0;
    uint64_t pixels=0;

    std::span<const RECT> regions() const { return {boxes.data(),count}; }
    bool touches(RECT crop) const {
        if (!count) return true; // Unknown coverage always refreshes the crop.
        for (const auto& r : regions())
            if (r.left<crop.right && crop.left<r.right && r.top<crop.bottom && crop.top<r.bottom) return true;
        return false;
    }

    // False means the duplication session is invalid. All other failures
    // leave count zero, requesting a full copy from the owned surface.
    template<class Output>
    bool read(Output& output,const DXGI_OUTDUPL_FRAME_INFO& info,LONG width,LONG height) {
        count=0;
        pixels=0;
        if (info.AccumulatedFrames!=1 || info.RectsCoalesced || info.ProtectedContentMaskedOut ||
            !info.TotalMetadataBufferSize || info.TotalMetadataBufferSize>sizeof(boxes)) return true;

        std::array<DXGI_OUTDUPL_MOVE_RECT,capacity/2> moves;
        UINT moveBytes=0,dirtyBytes=0;
        auto hr=output.GetFrameMoveRects(UINT(sizeof(moves)),moves.data(),&moveBytes);
        if (hr==S_OK) hr=output.GetFrameDirtyRects(UINT(sizeof(boxes)),boxes.data(),&dirtyBytes);
        if (hr!=S_OK) return hr!=DXGI_ERROR_ACCESS_LOST && hr!=DXGI_ERROR_INVALID_CALL;
        if (moveBytes>sizeof(moves) || dirtyBytes>sizeof(boxes) ||
            moveBytes%sizeof(moves[0]) || dirtyBytes%sizeof(boxes[0]) ||
            moveBytes+dirtyBytes!=info.TotalMetadataBufferSize) return true;
        const auto valid=[&](RECT r) {
            return r.left>=0 && r.top>=0 && r.right<=width && r.bottom<=height &&
                   r.right>r.left && r.bottom>r.top;
        };
        UINT n=dirtyBytes/UINT(sizeof(boxes[0]));
        const UINT moved=moveBytes/UINT(sizeof(moves[0]));
        if (n+2*moved>capacity) return true;
        for (UINT i=0;i<n;++i) if (!valid(boxes[i])) return true;
        for (UINT i=0;i<moved;++i) {
            const auto& dest=moves[i].DestinationRect;
            const auto& from=moves[i].SourcePoint;
            if (!valid(dest)) return true;
            const auto w=dest.right-dest.left, h=dest.bottom-dest.top;
            if (from.x<0 || from.y<0 || from.x>width-w || from.y>height-h) return true;
            boxes[n++]=dest;
            boxes[n++]={from.x,from.y,from.x+w,from.y+h};
        }
        count=n;
        for (const auto& r : regions()) pixels+=uint64_t(r.right-r.left)*(r.bottom-r.top);
        return true;
    }
};
} // namespace lens
