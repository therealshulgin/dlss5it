#pragma once
#include "studio.hpp"
#include "super_resolution.hpp"
#include <array>
#include <ostream>

namespace lens {
// One reconstruction history on the display queue. It never feeds back into
// NR, the next pass, or the corrections retained by the detached worker.
class LiveUpscaler {
    Gpu& gpu;
    std::ostream& log;
    std::unique_ptr<SuperResolution> sr;
    std::string error;
    std::array<unsigned,4> dimensions{};
    SrMode mode=SrMode::Off;
    ID3D12Resource* last=nullptr; // owned by SuperResolution
    void release() {
        last=nullptr;
        if (sr) {
            try { sr->clear(); }
            catch (const std::exception& e) {
                error=e.what();
                log<<"dlss_sr.release "<<error<<'\n';
                sr.reset();
            }
        }
    }
public:
    LiveUpscaler(Gpu& device,std::ostream& trace) : gpu(device), log(trace) {}
    void init(const fs::path& plugins,const fs::path& cache) {
        try {
            sr=std::make_unique<SuperResolution>(gpu,plugins,cache);
            log<<"dlss_sr.available=1\n";
        } catch (const std::exception& e) {
            error=e.what();
            log<<"dlss_sr.unavailable "<<error<<'\n';
        }
    }

    void publish(Status& status) const {
        status.srAvailable=bool(sr);
        status.srError=error;
    }

    void clear() {
        if (mode==SrMode::Active) release();
        mode=SrMode::Off;
        dimensions={};
        if (sr) error.clear();
    }

    // Cache declines too. Never retry a failed create on every frame.
    SrMode prepare(bool requested,bool enabled,unsigned iw,unsigned ih,unsigned ow,unsigned oh) {
        if (!requested) { clear(); return SrMode::Off; }
        if (!sr) return SrMode::Unavailable;
        if (!enabled) { clear(); return SrMode::Paused; }
        if (iw==ow && ih==oh) { clear(); return SrMode::Native; }
        if (iw>=ow || ih>=oh || (iw==64 && ih==64)) {
            clear();
            return SrMode::Unsupported;
        }
        const std::array sizes{iw,ih,ow,oh};
        if (dimensions==sizes) return mode;
        dimensions=sizes;
        last=nullptr;
        error.clear();
        try {
            mode=sr->configure(iw,ih,ow,oh) ? SrMode::Active : SrMode::Unsupported;
            log<<"dlss_sr.configure "<<iw<<'x'<<ih<<" -> "<<ow<<'x'<<oh
               <<" supported="<<(mode==SrMode::Active)<<'\n';
        } catch (const std::exception& e) {
            fail(e);
        }
        return mode;
    }

    void fail(const std::exception& e) {
        gpu.discard();
        if (FAILED(gpu.device()->GetDeviceRemovedReason())) throw;
        // A failed command list cannot serve as the next temporal reference.
        release();
        error=e.what();
        mode=SrMode::Failed;
        log<<"dlss_sr.failure "<<error<<'\n';
    }

    void invalidate() { last=nullptr; }
    ID3D12Resource* retained() const { return last; }
    ID3D12Resource* reconstruct(ID3D12Resource* input,ID3D12Resource* motion,
                                ID3D12Resource* depth,bool reset,double intervalMs) {
        const bool restart=reset || !last || !motion || !(intervalMs>0 && intervalMs<=150.);
        last=sr->evaluate(input,motion,depth,restart,restart ? 0.f : float(intervalMs));
        return last;
    }
};
} // namespace lens
