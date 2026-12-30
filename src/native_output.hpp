#pragma once
#include "native_cadence.hpp"
#include "blend.hpp"
#include "texture_fg.hpp"
#include "presenter.hpp"
#include "slot_timer.hpp"
#ifdef LENS_STUDIO_PROBES
#include "../tests/fg_pixels.hpp"
#endif
#include <array>
#include <atomic>
#include <chrono>
#include <exception>
#include <functional>
#include <future>
#include <thread>
#include <condition_variable>
#include <mutex>
#include <utility>

namespace lens {
// One group in flight. Its inputs belong to the consumer until take()
// has observed the final fence. There is no queue of completed real frames.
class NativeOutput {
    using Clock=SlotTimer::Clock;
    using Time=Clock::time_point;
    static double ms(Clock::duration d) { return std::chrono::duration<double,std::milli>(d).count(); }
public:
    Gpu gpu;
    struct Surfaces { Texture color, vectors, depth, autoHud; };
    struct Input {
        Surfaces frame;
        std::array<HudRegion,maxHudRegions> hud{};
        unsigned hudCount=0;
        Time pollStart, acquired, ready;
        double phaseMs=0;
        double hz=60, interval=0, missed=0, change=0, activity=0;
        unsigned ceiling=2;
        int budget=0;
        bool adaptive=false, reset=false;
#ifdef LENS_STUDIO_PROBES
        std::thread::id producer;
        bool pixels=false;
        HWND peer=nullptr;
#endif
    };
    struct Result {
        Surfaces spare;
        std::exception_ptr failure;
        Time started{},flip{},ended{};
        std::array<Time,5> intermediateEnds{};
        uint64_t tick=0,submissions=0;
        int64_t qpc=0;
        unsigned factor=1,generated=0;
        bool presented=false,cancelled=false;
        double gpuMs=0,waitMs=0,copyMs=0;
#ifdef LENS_STUDIO_PROBES
        Time firstIntermediate{},lastIntermediate{};
        UINT midId=0,realId=0,observedStart=0,observedBeforeMid=0,observedBeforeReal=0;
        UINT refreshStart=0,refreshBeforeMid=0,refreshBeforeReal=0;
        bool onWorker=false;
        double difference=-1;
        bool gameFocus=false;
#endif
    };
    explicit NativeOutput(const Gpu& owner) : gpu(owner,Gpu::SeparateQueue{}) {}
    ~NativeOutput() {
        cancel();
        if (worker_.joinable()) {
            { std::scoped_lock lock(mutex_); quit_=true; }
            wake_.notify_one();
            worker_.join();
        }
    }
    bool pending() const { return result_.valid(); }
    bool ready() const { return pending() && result_.wait_for(std::chrono::seconds(0))==std::future_status::ready; }
    // WGC keeps replacing its buffer until we poll. The fixed pair has its
    // own capture clock, which can run past completion of the previous real.
    bool waitCapture(const Presenter& output,const std::function<bool()>& interrupted) {
        using namespace std::chrono_literals;
        if (nextPair_!=Time{}) {
            bool waited=false;
            while (Clock::now()<nextPair_) {
                if (interrupted()) return false;
                waited|=ready();
                captureTimer_.waitUntil(std::min(nextPair_,Clock::now()+2ms));
            }
            // If DXGI has not reported either member of the previous pair
            // yet, let WGC refresh the input instead of filling the flip queue.
            // Limit the correction if statistics stop advancing.
            if (ready()) {
                const auto id=output.lastPresentId();
                const auto limit=nextPair_+tick_;
                while (Clock::now()<limit) {
                    const auto observed=output.observedId();
                    if (!observed || observed>=id || id-observed<=1 || id-observed>5) break;
                    if (interrupted()) return false;
                    captureTimer_.waitUntil(Clock::now()+500us);
                    nextPair_=Clock::now();
                    waited=true;
                }
            }
            return waited;
        }
        while (pending() && !ready()) {
            const auto deadline=acquireAt_.load();
            const auto now=Clock::now();
            if (deadline<=now || interrupted()) break;
            result_.wait_until(std::min(deadline,now+3ms));
        }
        return false;
    }
    void cancel() { cancelled_=true; }
    Result take() { return result_.get(); }
    void submit(TextureFg& fg,Presenter& output,Input in,bool parallel,std::function<bool()> interrupted) {
        if (pending()) throw std::logic_error("NGX output still in use");
        if (in.hudCount>in.hud.size()) throw std::invalid_argument("Invalid NGX HUD count");
        // One new endpoint per two refresh periods. Recover at most half a
        // refresh after a stall, never a burst of overdue pairs.
        if (parallel && !in.adaptive && in.ceiling==2 && !in.reset) {
            tick_=std::chrono::ceil<Clock::duration>(std::chrono::duration<double>(1./in.hz));
            nextPair_=std::clamp(nextPair_,in.pollStart-tick_/2,in.pollStart)+tick_*2;
            nextPair_+=std::chrono::round<Clock::duration>(std::chrono::duration<double,std::milli>(in.phaseMs));
        } else nextPair_={};
#ifdef LENS_STUDIO_PROBES
        in.producer=std::this_thread::get_id();
#endif
        cancelled_=false;
        acquireAt_=Time::max();
        std::packaged_task<Result()> job([this,&fg,&output,in=std::move(in),stop=std::move(interrupted)]() mutable {
            Result result;
            const auto startGpu=gpu.elapsedMs(),startWait=gpu.waitMs();
            const auto startLists=gpu.submissions();
            try { run(fg,output,in,stop,result); }
            catch (...) {
                // A later failure cannot undo an accepted Present. Return its
                // timestamps and textures before the producer handles the error.
                result.failure=std::current_exception();
                gpu.discard();
                history_=false;
            }
            result.gpuMs=gpu.elapsedMs()-startGpu;
            result.waitMs=gpu.waitMs()-startWait;
            result.submissions=gpu.submissions()-startLists;
            return result;
        });
        if (parallel && !worker_.joinable()) worker_=std::thread([this] {
            for (;;) {
                std::packaged_task<Result()> next;
                {
                    std::unique_lock lock(mutex_);
                    wake_.wait(lock,[this]{ return quit_ || job_.valid(); });
                    if (quit_ && !job_.valid()) return;
                    next=std::move(job_);
                }
                next();
            }
        });
        result_=job.get_future();
        if (!parallel) { job(); return; }
        { std::scoped_lock lock(mutex_); job_=std::move(job); }
        wake_.notify_one();
    }
private:
    std::mutex mutex_;
    std::condition_variable wake_;
    std::packaged_task<Result()> job_;
    std::future<Result> result_;
    std::thread worker_;
    std::atomic<bool> cancelled_{false};
    std::atomic<Time> acquireAt_{Time{}};
    bool quit_=false,history_=false;
    NativeCadence policy_;
    SlotTimer timer_,captureTimer_;
    Time nextPair_{};
    Clock::duration tick_{};

    Time due_{},last_{};
    double cost_=0;
#ifdef LENS_STUDIO_PROBES
    FgPixels pixels_;
#endif

    void run(TextureFg& fg,Presenter& out,Input& in,const std::function<bool()>& interrupted,Result& r) {
        using namespace std::chrono_literals;
        r.started=Clock::now();
#ifdef LENS_STUDIO_PROBES
        r.onWorker=std::this_thread::get_id()!=in.producer;
        if (!in.adaptive && in.ceiling==2) r.observedStart=out.observedId(&r.refreshStart);
#endif
        const bool pair=!in.adaptive && in.ceiling==2;
        r.spare=std::move(in.frame);
        auto& frame=r.spare;
        auto stop=[&] { return cancelled_.load() || interrupted(); };
        if (in.reset) { policy_={}; due_=last_={}; history_=false; cost_=0; }
        const auto plan=in.adaptive ? policy_.next(in.ceiling,in.hz,in.interval,in.missed,
            ms(in.ready-in.acquired),ms(r.started-in.acquired),cost_,in.change,in.budget,in.activity)
            : NativeCadence::Plan{in.ceiling,0};
        if (plan.expireCost) cost_=0;
        const auto limit=in.adaptive ? in.acquired+std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double,std::milli>(plan.allowanceMs)) : Time::max();
        const auto spacing=std::chrono::ceil<Clock::duration>(std::chrono::duration<double>(1./in.hz));
        const bool seed=!history_;
        const auto lead=std::chrono::ceil<Clock::duration>(std::chrono::duration<double,std::milli>(
            std::clamp(ms(in.ready-in.acquired)*.6,2.,8.)));
        acquireAt_=seed || plan.factor==1 ? Time{} :
            std::min(limit,std::max(due_,last_)+spacing*plan.factor)-lead;
        r.factor=seed ? 1 : plan.factor;
        // A 1x decision bypasses NGX. Re-prime it before reusing a vector
        // field, which always relates consecutive captures only.
        history_=false;
        if (seed || plan.factor==1) due_={};
        Time midStart{};
        bool caughtUp=false;
        auto pace=[&](bool real) {
            if (due_==Time{}) return !stop();
            // Synchronized Presents give each member its own refresh. Avoid
            // queueing back-to-back even when processing misses its slot.
            if (pair) {
                // Both flips request one refresh. When the preceding endpoint
                // has already been reported, submit the new real as soon as
                // the copy and a short guard have finished. Otherwise retain
                // half a refresh of CPU spacing to limit queue buildup.
                due_=real ? midStart+spacing/(caughtUp ? 4 : 2) : last_+spacing/2;
            } else due_=std::max(due_+spacing,last_+spacing*3/4);
            auto deadline=std::min(due_,limit);
            while (Clock::now()<deadline) {
                if (stop()) return false;
                timer_.waitUntil(std::min(deadline,Clock::now()+2ms));
            }
            return !stop() && (real || Clock::now()<limit);
        };
        auto copy=[&](ID3D12Resource* resource,unsigned index,ID3D12GraphicsCommandList* batch=nullptr) {
            const auto start=Clock::now();
            auto* list=batch ? batch : gpu.begin();
#ifdef LENS_STUDIO_PROBES
            if (in.pixels) pixels_.record(gpu,list,resource,index);
#else
            (void)index;
#endif
            out.copy(list,resource);
            r.copyMs+=ms(Clock::now()-start);
        };
        bool full=true;
        for (unsigned index=1;index<plan.factor;++index) {
            if (stop()) { r.cancelled=true; return; }
            if (Clock::now()>=limit) { full=false; break; }
            const auto before=Clock::now();
            // The swapchain consumes the interpolated texture on this very
            // queue. Only the completed copy needs a fence before Present.
            ID3D12GraphicsCommandList* batch=nullptr;
            auto* image=fg.interpolate(frame.color.Get(),frame.vectors.Get(),frame.depth.Get(),
                                       plan.factor,index,seed,&gpu,seed ? nullptr : &batch,
                                       std::span<const HudRegion>(in.hud.data(),in.hudCount),frame.autoHud.Get());
            if (seed) continue;
            copy(image,index,batch);
            const auto cost=ms(Clock::now()-before);
            cost_=cost_ ? std::lerp(cost_,cost,.15) : cost;
            if (!pace(false)) { full=false; break; }
            if (pair) {
                UINT refresh{};
                const auto observed=out.observedId(&refresh);
                caughtUp=observed && observed==out.lastPresentId();
#ifdef LENS_STUDIO_PROBES
                r.observedBeforeMid=observed;
                r.refreshBeforeMid=refresh;
#endif
            }
            midStart=Clock::now();
            if (!out.flip(pair)) return;
#ifdef LENS_STUDIO_PROBES
            if (pair) r.midId=out.lastPresentId();
            if (!r.generated) r.firstIntermediate=midStart;
            r.lastIntermediate=midStart;
#endif
            last_=Clock::now();
            if (due_==Time{}) due_=last_;
            r.intermediateEnds[r.generated++]=last_;
        }
        if (stop()) { r.cancelled=true; return; }
        // Never discard the real frame on a missed deadline.
        copy(frame.color.Get(),r.generated+1);
        if (!full || !r.generated) due_={};
        if (!pace(true)) { r.cancelled=true; return; }
#ifdef LENS_STUDIO_PROBES
        if (pair) r.observedBeforeReal=out.observedId(&r.refreshBeforeReal);
#endif
        LARGE_INTEGER qpc{};
        r.tick=GetTickCount64();
        QueryPerformanceCounter(&qpc);
        r.qpc=qpc.QuadPart;
        r.flip=Clock::now();
        r.presented=out.flip(pair);
        last_=r.ended=Clock::now();
        if (due_==Time{}) due_=last_;
        history_=r.presented && full && plan.factor>1;
#ifdef LENS_STUDIO_PROBES
        if (pair && r.presented) r.realId=out.lastPresentId();
        r.gameFocus=in.peer && GetForegroundWindow()==in.peer;
        if (in.pixels) r.difference=pixels_.minimumDifference(r.generated+1,!r.generated);
#endif
    }
};
}
