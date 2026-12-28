// One D3D12 queue, no live capture, private model or visible swap chain.
#include "presenter.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <type_traits>

namespace {
using namespace lens;
using Pixels = std::vector<uint8_t>;
using Clock = std::chrono::steady_clock;
constexpr auto format = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr unsigned width = 1920, height = 1080;
static_assert(!std::is_copy_constructible_v<Gpu::Submission> &&
              !std::is_move_constructible_v<Gpu::Submission>);

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void reject(auto operation) {
    try { operation(); }
    catch (const std::logic_error&) { return; }
    throw std::runtime_error("Invalid submission state was accepted");
}

void copy(ID3D12GraphicsCommandList* list, Texture& src, Texture& dst) {
    constexpr auto common = D3D12_RESOURCE_STATE_COMMON;
    constexpr auto read = D3D12_RESOURCE_STATE_COPY_SOURCE;
    constexpr auto write = D3D12_RESOURCE_STATE_COPY_DEST;
    transition(list, src.Get(), common, read);
    transition(list, dst.Get(), common, write);
    list->CopyResource(dst.Get(), src.Get());
    transition(list, src.Get(), read, common);
    transition(list, dst.Get(), write, common);
}

void lifecycle(Gpu& gpu, const Pixels& pixels) {
    auto src = gpu.make(width,height,format), dst = gpu.make(width,height,format);
    gpu.upload(src.Get(), pixels);
    const auto count = gpu.submissions();
    require(gpu.retired(),"Uploaded crop must be idle");
    gpu.begin();
    require(!gpu.retired(),"Recording must retain the crop");
    gpu.discard();
    require(gpu.retired(),"Canceled list retained a crop");
    reject([&]{ gpu.finish(); });
    require(count==gpu.submissions(), "Canceled recording reached GPU");
    const double previous = gpu.elapsedMs();
    auto* list = gpu.begin();
    gpu.beginTimedRange(); // An open interval ends at list completion.
    copy(list,src,dst);
    auto pending = gpu.submit(src,dst);
    require(gpu.pending() && !gpu.retired() && gpu.submissions()==count+1 && gpu.elapsedMs()==previous,
            "Submission did not defer timestamp collection");
    reject([&]{ gpu.begin(); });
    reject([&]{ gpu.finish(); });
    reject([&]{ gpu.beginTimedRange(); });
    const auto range = pending.wait();
    require(gpu.retired() && !gpu.pending() && pending.ready() && range>=0 && range<=gpu.elapsedMs()-previous+1e-8,
            "Incorrect range or completion state");
    reject([&]{ pending.wait(); });
    require(gpu.read(dst.Get())==pixels, "Deferred 1080p copy changed pixels");

    const auto preparation=gpu.preparationMs();
    const auto total=gpu.elapsedMs();
    list=gpu.begin();
    copy(list,src,dst);
    gpu.endPreparation();
    reject([&]{gpu.endPreparation();});
    reject([&]{gpu.endTimedRange();});
    gpu.beginTimedRange();
    copy(list,src,dst);
    gpu.endTimedRange();
    reject([&]{gpu.beginTimedRange();});
    const double measured=gpu.submit(src,dst).wait();
    const double prefix=gpu.preparationMs()-preparation;
    require(prefix>0 && measured>0 && measured+prefix<=gpu.elapsedMs()-total+1e-8,
            "Overlapping prefix and main GPU range");
    const auto completed=gpu.preparationMs();
    gpu.begin();
    gpu.endPreparation();
    gpu.discard();
    gpu.begin();
    gpu.finish();
    require(gpu.preparationMs()==completed,"Canceled prefix leaked into the next batch");

    copy(gpu.begin(), src, dst);
    auto canceled = gpu.submit(src,dst);
    gpu.discard();
    require(canceled.ready() && !gpu.pending(), "Discard left a submission outstanding");
    reject([&]{ canceled.wait(); });

    auto other = pixels;
    other.front() ^= 0xff;
    other.back() ^= 0xff;
    gpu.upload(src.Get(), other);
    struct Interrupt {};
    try {
        copy(gpu.begin(),src,dst);
        auto interrupted = gpu.submit(src,dst);
        src.Reset(); // Submission owns the final source reference.
        throw Interrupt{};
    } catch (Interrupt&) {}
    require(!gpu.pending() && gpu.read(dst.Get())==other,
            "Exception lost the submitted image or left commands outstanding");
}

// Model CPU work available after dispatch with a repeatable, bounded image
// histogram. This is a scheduling probe, not a game or capture measurement.
unsigned histogram(const Pixels& pixels, unsigned channel) {
    std::array<unsigned,256> buckets{};
    for (size_t i=channel;i<pixels.size();i+=32) ++buckets[pixels[i]];
    return *std::max_element(buckets.begin(), buckets.end());
}

struct Samples {
    std::vector<double> wall, blocked, gpu;
    unsigned sum=0, outstanding=0;
    static double median(std::vector<double> v) {
        std::sort(v.begin(),v.end());
        return (v[v.size()/2-1]+v[v.size()/2])*.5;
    }
    void report(const char* mode) const {
        std::cout << mode << " n=" << wall.size() << " median ms: wall=" << median(wall)
                  << " CPU fence=" << median(blocked) << " GPU=" << median(gpu)
                  << " submitted before completion=" << outstanding << '\n';
    }
};

void compare(Gpu& gpu, const Pixels& pixels) {
    auto src = gpu.make(width,height,format);
    auto sync = gpu.make(width,height,format), deferred = gpu.make(width,height,format);
    gpu.upload(src.Get(), pixels);
    Samples immediate, overlap;
    const auto sample = [&](bool async, unsigned i, bool record) {
        auto& dst = async ? deferred : sync;
        auto& out = async ? overlap : immediate;
        const auto count = gpu.submissions();
        const double before = gpu.elapsedMs(), blocked = gpu.waitMs();
        const auto start = Clock::now();
        auto* list = gpu.begin();
        gpu.beginTimedRange();
        for (int n=0;n<7;n++) copy(list,src,dst);
        gpu.endTimedRange();
        copy(list,src,dst);
        double range;
        bool running=false;
        if (async) {
            auto pending = gpu.submit(src,dst);
            running = !pending.ready();
            out.sum += histogram(pixels, i%3);
            range = pending.wait();
        } else {
            range = gpu.finish();
            out.sum += histogram(pixels, i%3);
        }
        const auto wall = std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        const double duration = gpu.elapsedMs()-before, wait = gpu.waitMs()-blocked;
        require(gpu.submissions()==count+1 && !gpu.pending(), "List counted twice");
        require(std::isfinite(range) && range>=0 && range<=duration+1e-8 && wait>=0 && wait<=wall+1e-6,
                "GPU or fence timing outside the sample");
        if (record) {
            out.wall.push_back(wall);
            out.gpu.push_back(duration);
            out.blocked.push_back(wait);
            out.outstanding += running;
        }
    };
    for (unsigned i=0;i<44;++i) {
        sample(i%2==0,i,i>=4);
        sample(i%2!=0,i,i>=4);
    }
    require(immediate.sum && immediate.sum==overlap.sum, "Different CPU workloads");
    require(gpu.read(sync.Get())==pixels && gpu.read(deferred.Get())==pixels, "1080p output mismatch");
    immediate.report("sync");
    overlap.report("async");
}
}

int main() try {
    auto gpu = std::make_unique<lens::Gpu>(false);
    Pixels pixels(width*height*4);
    for (size_t i=0;i<pixels.size();i++) pixels[i]=uint8_t(i*13+(i>>10));
    lifecycle(*gpu,pixels);
    compare(*gpu,pixels);
    gpu->begin();
    auto last = gpu->submit();
    gpu.reset();
    require(last.ready(),"GPU teardown left a live token");
    reject([&]{ last.wait(); });
    std::cout << "1080p RGBA identity, ordered ranges, cancellation and unwind OK\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
