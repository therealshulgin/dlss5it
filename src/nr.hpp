#pragma once
#include "frames.hpp"
#include "model_file.hpp"
#include <iosfwd>
#include <memory>
#include <mutex>
namespace lens {
struct Experiment {
    unsigned passes = 0; // 0 selects the one-pass repeatability test
    int series = 0;      // 0 selects all four series
    float intensity = 1, tone = 1, structure = 1;
    int style = 0, mask = 1;
    // Smaller network of newer model files. Fixed when the feature is created,
    // so resize() and resizeWithin() take it. step() does not read it.
    bool fast = false;
};
#ifdef LENS_NR_HOST
#define LENS_API __declspec(dllexport)
#else
#define LENS_API __declspec(dllimport)
#endif
// Gpu and Blend are shared across the executable/DLL boundary. A change to
// either layout, Blend::Impl included, must change both entry point names so
// mixed installations fail to bind.
struct AdapterV4 {};
LENS_API void runModel(Gpu&, const ModelFile&, const std::filesystem::path& output,
              ID3D12Resource* source, const Frame& control, std::ostream& log, const Experiment&,
              AdapterV4 = {});

class Blend;
class DepthEstimator;
// Lives on one GPU thread. Its output remains valid until resize or disposal.
class Engine {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    // The NGX core shuts down per device, for every module at once. A host
    // that keeps it alive for its own features passes the lock around their
    // calls. Null makes this engine the only user, and lets it shut down.
    LENS_API Engine(Gpu&, Blend&, const ModelFile&, const std::filesystem::path& cache, std::ostream&,
                    std::mutex* hostCore = nullptr, AdapterV4 = {});
    LENS_API ~Engine();
    // Transfer exclusive ownership between retired queues of the same
    // D3D12 device. Both the new queue and its mixer must outlive use.
    LENS_API void bindQueue(Gpu&, Blend&);
    LENS_API void resize(unsigned w, unsigned h, bool fast = false);
    // Keep an existing feature at the manual ceiling for automatic scale
    // changes. Every actual texture still has the exact working dimensions.
    // Another network rebuilds the feature. A file without it keeps the full one.
    LENS_API void resizeWithin(unsigned w, unsigned h, unsigned capacityW, unsigned capacityH,
                               bool fast = false);
    // The network in use. False if the file or its runtime refused the fast one.
    LENS_API bool fast() const;
    // R32_FLOAT inverted relative depth in COMMON, retained for every pass
    // until changed or resized. Null restores the original constant 0.5.
    LENS_API void setDepth(ID3D12Resource* map);
#ifdef LENS_NR_PROBES
    // Test-only assertion on the next evaluation. Null expects constant depth.
    LENS_API void expectDepthForTest(ID3D12Resource* map);
#endif
    // Optional current-to-previous offsets in working pixels, RG16F in COMMON.
    // With deferred, return zero and leave the list open for display. The
    // caller must finish it before reusing this engine. finish() returns NR ms.
    LENS_API double step(ID3D12Resource* source, const Experiment&, float feedback,
                         bool temporal, bool restart, ID3D12Resource* vectors = nullptr,
                         bool separateFirst = false, bool resetHistoryOnly = false,
                         ID3D12GraphicsCommandList** deferred = nullptr,
                         DepthEstimator* preparedDepth = nullptr);
    LENS_API ID3D12Resource* output() const;
};
#undef LENS_API
}
