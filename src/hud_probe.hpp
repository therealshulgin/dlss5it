#pragma once

#ifdef LENS_STUDIO_PROBES
#include "gpu.hpp"
#include "image.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <ostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace lens {
// Diagnostic runs only. Synchronous reads disrupt frame pacing. This compares
// the real endpoint to the original capture, before any staged interpolation.
// Neither the full capture nor the RGB-bearing history is ever written to disk.
class HudProbe {
    using Timer=std::chrono::steady_clock;
    Timer::time_point next{};
    static constexpr unsigned side=192;

public:
    void sample(Gpu& gpu,ID3D12Resource* mask,ID3D12Resource* raw,ID3D12Resource* real,
                uint64_t frame,const std::filesystem::path& cache,std::ostream& log,bool saveCrop) {
        const auto start=Timer::now();
        if (start<next) return;
        next=start+std::chrono::seconds(1);
        if (!mask || !raw || !real) {
            log<<"hud_probe frame="<<frame<<" unavailable=1\n"<<std::flush;
            return;
        }
        const auto m=mask->GetDesc(),a=raw->GetDesc(),b=real->GetDesc();
        const bool bgra=a.Format==DXGI_FORMAT_B8G8R8A8_UNORM;
        if (m.Format!=DXGI_FORMAT_R32_UINT || b.Format!=DXGI_FORMAT_R8G8B8A8_UNORM ||
            (!bgra && a.Format!=b.Format) || m.Width!=a.Width || m.Height!=a.Height ||
            m.Width!=b.Width || m.Height!=b.Height)
            throw std::runtime_error("Mismatched HUD diagnostic surfaces");

        const auto history=gpu.read(mask),source=gpu.read(raw),rendered=gpu.read(real);
        const unsigned w=unsigned(m.Width),h=m.Height;
        if (history.size()!=size_t(w)*h*4 || source.size()!=history.size() || rendered.size()!=history.size())
            throw std::runtime_error("Unexpected HUD diagnostic layout");
        // The centre regions overlap the grid. They are not additional votes.
        std::array<unsigned,9> grid{};
        unsigned confirmed=0,center64=0,center192=0,bad=0,bad64=0,bad192=0,stale=0;
        const auto channel=[&](size_t i,unsigned c){return source[i+(bgra ? 2-c : c)];};
        for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
            const size_t i=(size_t(y)*w+x)*4;
            if ((history[i+3]>>6)!=3) continue; // confidence bits 30 and 31
            ++confirmed;
            ++grid[(3*y/h)*3+3*x/w];
            bool mismatch=false,previous=false;
            for (unsigned c=0;c<3;++c) {
                mismatch=mismatch || channel(i,c)!=rendered[i+c];
                previous=previous || channel(i,c)!=history[i+c];
            }
            bad+=unsigned(mismatch);
            stale+=unsigned(previous);
            const auto centered=[&](unsigned n) {
                return x+n/2>=w/2 && x<w/2+n/2 && y+n/2>=h/2 && y<h/2+n/2;
            };
            if (centered(64)) { ++center64; bad64+=unsigned(mismatch); }
            if (centered(side)) { ++center192; bad192+=unsigned(mismatch); }
        }

        std::string file="none";
        if (saveCrop && w>=2*side && h>=2*side) {
            // Left to right: original, real output, binary confirmation mask.
            // Only the small central square is eligible. No window names,
            // paths, player lists or peripheral UI are added to the file.
            Image crop{3*side,side,std::vector<uint8_t>(3*side*side*4,255)};
            for (unsigned y=0;y<side;++y) for (unsigned x=0;x<side;++x) {
                const size_t i=(size_t(h/2-side/2+y)*w+w/2-side/2+x)*4;
                const size_t j=(size_t(y)*crop.width+x)*4;
                for (unsigned c=0;c<3;++c) {
                    crop.rgba[j+c]=channel(i,c);
                    crop.rgba[j+4*side+c]=rendered[i+c];
                    crop.rgba[j+8*side+c]=(history[i+3]>>6)==3 ? 255 : 0;
                }
            }
            file=std::format("hud-center-{}-{}-{}.png",GetCurrentProcessId(),GetTickCount64(),frame);
            savePng(crop,cache/file);
        }
        const auto cost=std::chrono::duration<double,std::milli>(Timer::now()-start).count();
        log<<"hud_probe frame="<<frame<<" size="<<w<<'x'<<h<<" confirmed="<<confirmed
           <<" center64="<<center64<<" center192="<<center192<<" rgb_mismatch="<<bad
           <<" center64_mismatch="<<bad64<<" center192_mismatch="<<bad192
           <<" history_mismatch="<<stale<<" grid=";
        for (size_t i=0;i<grid.size();++i) log<<(i ? "," : "")<<grid[i];
        log<<" crop="<<file<<" readback_ms="<<cost<<'\n'<<std::flush;
    }
};
} // namespace lens
#endif
