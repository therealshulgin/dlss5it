#pragma once
#include "studio.hpp"
#include "depth.hpp"
#include <optional>
#include <ostream>
#include <roapi.h>

namespace lens {
// Keep source history separate from WGC's borrowed resource. Record the copy
// alongside the presentation work, before the next capture can replace it.
inline void remember(Gpu& gpu, ID3D12GraphicsCommandList* batch, Texture& history, ID3D12Resource* src) {
    const auto d=src->GetDesc();
    if (!history || history->GetDesc().Width!=d.Width || history->GetDesc().Height!=d.Height ||
        history->GetDesc().Format!=d.Format)
        history=gpu.make(UINT(d.Width),d.Height,d.Format);
    constexpr auto idle=D3D12_RESOURCE_STATE_COMMON;
    transition(batch,src,idle,D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(batch,history.Get(),idle,D3D12_RESOURCE_STATE_COPY_DEST);
    batch->CopyResource(history.Get(),src);
    transition(batch,history.Get(),D3D12_RESOURCE_STATE_COPY_DEST,idle);
    transition(batch,src,D3D12_RESOURCE_STATE_COPY_SOURCE,idle);
}

// The capture and NR threads each own their queue, list, shaders and heaps.
// Hand off immutable textures in COMMON only after the sender's fence retires.
// One slot, no waiting input queue. A busy renderer skips obsolete captures.
class NeuralStream {
public:
    struct Frame {
        Texture raw, result;
        int passes=0;
        uint64_t serial=0;
        int64_t stamp=0;
        double nrMs=0, depthMs=0, gpuMs=0;
        std::optional<bool> fast; // Whether the fast network ran, if requested.
    };

    NeuralStream(Gpu& device, const fs::path& model, const fs::path& cache, std::ostream& log,
                 std::unique_ptr<ModelFile>& file, std::unique_ptr<Engine>& engine, std::mutex* hostCore)
        : gpu_(device,Gpu::SeparateQueue{}), mixer_(gpu_), file_(std::move(file)), engine_(std::move(engine)) {
        if (engine_) engine_->bindQueue(gpu_,mixer_);
        thread_=std::thread([this,model,cache,&log,hostCore] { run(model,cache,log,hostCore); });
    }
    ~NeuralStream() { join(); }
    void restore(Gpu& device, Blend& mixer, std::unique_ptr<ModelFile>& file, std::unique_ptr<Engine>& engine) {
        join();
        if (error_) std::rethrow_exception(error_);
        if (!engine_) return;
        engine_->bindQueue(device,mixer);
        file=std::move(file_);
        engine=std::move(engine_);
    }
    void invalidate() { ++epoch_; }
    bool ready() {
        std::scoped_lock lock(mutex_);
        return state_==Ready;
    }
    bool idle() {
        std::scoped_lock lock(mutex_);
        return state_==Idle;
    }

    // Only the display worker calls submit/take. The old anchor can be
    // reused as scratch once the previous display submission has retired.
    void submit(Frame& spare, const Settings& settings, unsigned w,unsigned h,
                unsigned maxW,unsigned maxH, int passes, uint64_t serial,int64_t stamp) {
        {
            std::scoped_lock lock(mutex_);
            if (error_) std::rethrow_exception(error_);
            if (state_!=Idle) throw std::logic_error("Neural slot already in use");
            job_={std::move(spare),settings,w,h,maxW,maxH,passes,epoch_.load()};
            job_.frame.passes=passes;
            job_.frame.serial=serial;
            job_.frame.stamp=stamp;
            state_=Running;
        }
        changed_.notify_one();
    }
    bool take(Frame& anchor, Frame& spare) {
        std::scoped_lock lock(mutex_);
        if (state_!=Ready) return false;
        if (error_) std::rethrow_exception(error_);
        state_=Idle;
        if (job_.epoch!=epoch_) {
            jobError_=nullptr;
            spare=std::move(job_.frame);
            return false;
        }
        if (jobError_) std::rethrow_exception(jobError_);
        spare=std::move(anchor);
        anchor=std::move(job_.frame);
        return true;
    }

private:
    Gpu gpu_;
    Blend mixer_;
    std::unique_ptr<ModelFile> file_;
    std::unique_ptr<Engine> engine_;
    struct Job {
        Frame frame;
        Settings settings;
        unsigned w,h,maxW,maxH;
        int passes;
        uint64_t epoch;
    } job_{};
    std::mutex mutex_;
    std::condition_variable changed_;
    enum { Idle, Running, Ready } state_=Idle;
    std::atomic<uint64_t> epoch_{0};
    std::exception_ptr error_,jobError_;
    bool stopping_=false;
    std::thread thread_; // Construct last, join before any member is released.

    void join() {
        if (!thread_.joinable()) return;
        {
            std::scoped_lock lock(mutex_);
            stopping_=true;
            ++epoch_;
        }
        changed_.notify_one();
        thread_.join();
    }

    void evaluate(Gpu& gpu, Engine& engine, DepthEstimator& depth) {
        auto& j=job_;
        auto& f=j.frame;
        if (j.epoch!=epoch_) return;
        const auto& c=j.settings;
        engine.resizeWithin(j.w,j.h,j.maxW,j.maxH,c.model.fast);
        f.fast=c.model.fast ? std::optional(engine.fast()) : std::nullopt;
        engine.setDepth(c.estimatedDepth ? depth.prepare(f.raw.Get(),j.w,j.h) : nullptr);
        if (!c.estimatedDepth) depth.clear();
        const auto before=gpu.elapsedMs(), preparation=gpu.preparationMs();
        f.nrMs=0;
        for (int i=0;i<j.passes;++i) {
            if (j.epoch!=epoch_) return;
            ID3D12GraphicsCommandList* batch=nullptr;
            // Each snapshot is independent. Consecutive display motion
            // vectors cannot be used as history for non-adjacent NR jobs.
            f.nrMs+=engine.step(f.raw.Get(),c.model,i ? c.feedback : 0.f,i && c.temporal,i==0,
                                nullptr,false,false,i+1==j.passes ? &batch : nullptr,
                                !i && c.estimatedDepth ? &depth : nullptr);
            if (batch) {
                remember(gpu,batch,f.result,engine.output());
                f.nrMs+=gpu.finish();
            }
        }
        f.gpuMs=gpu.elapsedMs()-before;
        f.depthMs=gpu.preparationMs()-preparation;
    }

    void run(const fs::path& model,const fs::path& cache,std::ostream& log,std::mutex* hostCore) noexcept {
        const auto hr=RoInitialize(RO_INIT_MULTITHREADED);
        try {
            if (FAILED(hr)) throw std::runtime_error("Neural thread initialization failed");
            DepthEstimator depth(gpu_);
            for (;;) {
                {
                    std::unique_lock lock(mutex_);
                    changed_.wait(lock,[&]{return stopping_ || state_==Running;});
                    if (stopping_) break;
                }
                if (!engine_) {
                    if (!file_) {
                        file_=std::make_unique<ModelFile>(model);
                        log<<file_->info()<<'\n';
                    }
                    engine_=std::make_unique<Engine>(gpu_,mixer_,*file_,cache,log,hostCore);
                }
                std::exception_ptr failed;
                try {
                    evaluate(gpu_,*engine_,depth);
                } catch (...) {
                    gpu_.discard();
                    if (FAILED(gpu_.device()->GetDeviceRemovedReason())) throw;
                    // A late per-source failure must not stop an unrelated
                    // new source. Rebuild the engine if that job was retired.
                    failed=std::current_exception();
                    engine_.reset();
                    depth.clear();
                }
                std::scoped_lock lock(mutex_);
                jobError_=failed;
                state_=Ready;
            }
        } catch (...) {
            std::scoped_lock lock(mutex_);
            error_=std::current_exception();
            state_=Ready;
        }
        if (SUCCEEDED(hr)) RoUninitialize();
    }
};
} // namespace lens
