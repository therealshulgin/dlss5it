// Offline reference for a rectangular HUD exclusion in presentation pixels.
// Both PNGs must already be at display resolution. The result is a separate
// view, never an input for the next neural pass or its history.
#include "gpu.hpp"
#include "image.hpp"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace lens;
struct Rect { unsigned x, y, w, h; };

unsigned number(std::wstring_view text) {
    if (text.empty() || text.size()>9) throw std::invalid_argument("Invalid coordinate");
    unsigned n = 0;
    for (wchar_t c : text) {
        if (c<L'0' || c>L'9') throw std::invalid_argument("Expected nonnegative decimal coordinate");
        n = n*10 + unsigned(c-L'0');
    }
    return n;
}

Image protect(Gpu& gpu, const Image& original, const Image& rendered, Rect r) {
    const auto w = original.width, h = original.height;
    if (rendered.width!=w || rendered.height!=h)
        throw std::invalid_argument("Input dimensions differ");
    if (!r.w || !r.h || r.x>=w || r.y>=h || r.w>w-r.x || r.h>h-r.y)
        throw std::invalid_argument("Rectangle outside image");
    auto src = gpu.make(w,h,DXGI_FORMAT_R8G8B8A8_UNORM);
    auto view = gpu.make(w,h,DXGI_FORMAT_R8G8B8A8_UNORM);
    gpu.upload(src.Get(),original.rgba);
    gpu.upload(view.Get(),rendered.rgba);
    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    from.pResource = src.Get();
    to.pResource = view.Get();
    from.Type = to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    const D3D12_BOX box{r.x,r.y,0,r.x+r.w,r.y+r.h,1};
    auto* cmd = gpu.begin();
    transition(cmd,src.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(cmd,view.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST);
    cmd->CopyTextureRegion(&to,r.x,r.y,0,&from,&box);
    transition(cmd,view.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COMMON);
    transition(cmd,src.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
    gpu.finish();

    Image out{w,h,gpu.read(view.Get())};
    size_t restored = 0;
    for (unsigned y=0; y<h; ++y) {
        for (unsigned x=0; x<w; ++x) {
            const size_t i = 4*(size_t(y)*w+x);
            const bool inside = x>=r.x && x-r.x<r.w && y>=r.y && y-r.y<r.h;
            const auto& expected = inside ? original : rendered;
            if (std::memcmp(&out.rgba[i],&expected.rgba[i],4)) throw std::runtime_error("HUD mismatch");
            if (inside && std::memcmp(&original.rgba[i],&rendered.rgba[i],4)) ++restored;
        }
    }
    std::cout << "Exact RGBA inside " << r.w*r.h << ", outside " << w*h-r.w*r.h
              << ", pixels restored " << restored << '\n';
    return out;
}

void selfTest(Gpu& gpu) {
    const auto a = makeScene(129,97,0), b = makeScene(129,97,2);
    if (a==b) throw std::runtime_error("Test images match");
    for (auto r : {Rect{0,0,1,1},Rect{128,96,1,1},Rect{7,15,37,8},Rect{0,0,129,97}})
        protect(gpu,a,b,r);
    for (auto r : {Rect{0,0,0,1},Rect{127,96,3,1},Rect{~0u,42,1,1},Rect{5,21,34,~0u}}) {
        try { protect(gpu,a,b,r); }
        catch (const std::invalid_argument&) { continue; }
        throw std::runtime_error("Accepted invalid rectangle");
    }
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc==2 && std::wstring_view(argv[1])==L"--test") {
            Gpu gpu(false);
            selfTest(gpu);
            return 0;
        }
        if (argc!=8) throw std::invalid_argument("lens-hud source.png rendered.png new.png x y width height");
        const Rect region{number(argv[4]),number(argv[5]),number(argv[6]),number(argv[7])};
        if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) throw std::runtime_error("COM unavailable");
        struct ComScope { ~ComScope() { CoUninitialize(); } } scope;
        Gpu gpu(false);
        const auto result = protect(gpu,loadPng(argv[1]),loadPng(argv[2]),region);
        savePng(result,argv[3]);
        if (loadPng(argv[3])!=result) throw std::runtime_error("PNG verification failed");
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
