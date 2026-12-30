#pragma once
#include "studio.hpp"
#include <cmath>
#include <fstream>
#include <format>
#include <locale>
#include <optional>
#include <iomanip>
#include <span>
#include <stdexcept>

namespace lens {
namespace timing {
using Sample=FrameSample;
struct Summary {
    size_t count=0, below20=0;
    double median=0,p95=0;
};
inline bool valid(double value) {return std::isfinite(value) && value>=0;}
// Use the nearest rank, matching the other percentiles in the cadence bench.
// A correction for the exact same capture has a valid age of zero.
inline std::optional<double> correctionAgeP50(std::span<const Sample> frames) {
    std::vector<double> ages;
    for (const auto& f : frames)
        if (f.decoupled && f.corrected && !f.interrupted && valid(f.correctionAgeMs))
            ages.push_back(f.correctionAgeMs);
    if (ages.empty()) return std::nullopt;
    std::sort(ages.begin(),ages.end());
    return ages[(ages.size()-1)/2];
}
inline Summary summarize(std::span<const float> samples) {
    std::vector<float> times;
    size_t below=0;
    for (const float v:samples) {
        if (!valid(v)) continue;
        times.push_back(v);
        if (v<20) ++below;
    }
    const size_t n=times.size();
    if (!n) return {};
    std::sort(times.begin(),times.end());
    return {n,below,(double(times[(n-1)/2])+times[n/2])*.5,times[(95*n-1)/100]};
}
inline bool hasAge(const Sample& s) {
    // WGC timestamps can lead the consumer's clock. An age in the
    // external texture protocol is comparable only with a valid stamp.
    return s.directGpu && s.stamp>0 && s.fresh && !s.frozen && s.presented &&
           valid(s.acquireMs) && valid(s.age) && s.age>=s.acquireMs;
}
struct Metric {
    double Sample::*member;
    const char* english;
    const char* french;
};
inline constexpr Metric metrics[]={
    {&Sample::afterAcquireMs,"Acquired to Present","Acquisition → Present"},
    {&Sample::captureMs,"Capture poll","Lecture de la source"},
    {&Sample::copyMs,"Final batch + wait","Lot final + attente"},
    {&Sample::flipMs,"Present call","Appel Present"},
    {&Sample::fenceMs,"CPU waiting on GPU","Attente CPU du GPU"},
    {&Sample::overlapMs,"CPU during submission","CPU pendant l’envoi"},
    {&Sample::gpuMs,"Display queue GPU","GPU affichage"},
    {&Sample::ms,"Neural rendering","Rendu neuronal"},
    {&Sample::motionMs,"Motion","Mouvement"},
    {&Sample::depthMs,"Depth","Profondeur"},
    {&Sample::stabilityMs,"Stabilization","Stabilisation"},
    {&Sample::srMs,"DLSS Super Resolution","DLSS Super Resolution"},
    {&Sample::fsrMs,"FSR 3.1 FG","FSR 3.1 FG"},
    {&Sample::synthesisMs,"Frame synthesis","Synthèse des images"},
    {&Sample::acquireMs,"Shared GPU at capture","Âge GPU à la capture"},
    {&Sample::age,"Shared GPU to Present","Âge GPU à Present"}
};
struct Report {
    std::array<Summary,std::size(metrics)> values{};
    std::vector<float> history;
    size_t n=0,fresh=0,accepted=0,neural=0,generated=0,async=0,interrupted=0;
    uint64_t dropped=0;
    double elapsed=0, sourceFps=0, neuralFps=0, submitFps=0;
    // The presentation order of metrics can change independently of the
    // chart and game benchmarks. Select individual timings by source field.
    const Summary& metric(double Sample::*key) const {
        for (size_t i=0;i<values.size();++i)
            if (metrics[i].member==key) return values[i];
        throw std::invalid_argument("Unknown frame timing");
    }

    explicit Report(std::span<const Sample> frames) {
        if (frames.empty()) return;
        // A refresh, freeze or translation can redraw the same source.
        // Keep these rows in CSV but exclude them from latency percentiles.
        for (const auto& s:frames) {
            n+=!s.interrupted;
            interrupted+=s.interrupted;
            fresh+=s.fresh;
            neural+=s.evaluations>0;
            generated+=s.generated;
            accepted+=s.presented+s.generated;
            async+=s.asyncGpu;
            dropped+=s.lossDelta;
        }
        const auto& first=frames.front();
        const auto dt=frames.back().completedMs-first.completedMs;
        if (valid(dt) && dt>0) {
            elapsed=dt;
            sourceFps=1000.*double(fresh-first.fresh)/dt;
            neuralFps=1000.*double(neural-(first.evaluations>0))/dt;
            submitFps=1000.*double(accepted-first.presented-first.generated)/dt;
        }
        std::vector<float> samples;
        for (size_t i=0;i<values.size();++i) {
            samples.clear();
            const auto key=metrics[i].member;
            for (const auto& s:frames) {
                if (s.interrupted || !s.fresh || s.frozen || !s.presented) continue;
                if ((key==&Sample::age || key==&Sample::acquireMs) && !hasAge(s)) continue;
                if (key==&Sample::ms && !s.evaluations) continue;
                if (key==&Sample::srMs && (!s.srActive || s.srMs<=0)) continue;
                if (key==&Sample::fsrMs && (!s.fsrEvaluated || s.fsrMs<=0)) continue;
                if (key==&Sample::depthMs && (!s.estimatedDepth || !s.evaluations)) continue;
                if (key==&Sample::overlapMs && !s.asyncGpu) continue;
                if (valid(s.*key)) samples.push_back(float(s.*key));
            }
            if (key==&Sample::afterAcquireMs) history=samples;
            values[i]=summarize(samples);
        }
    }
};

// Allowlist numeric columns only. No raw timestamps, process identifiers,
// application titles, settings paths, driver logs, image data or file hashes.
inline void writeCsv(std::ostream& out,std::span<const Sample> frames) {
    out.imbue(std::locale::classic());
    out<<"row,elapsed_ms,input,source_w,source_h,render_w,render_h,passes,distinct,frozen,loop,"
          "async,estimated_depth,presented,evaluations,reused,generated,dropped,submissions,"
          "capture_ms,prepare_ms,final_batch_ms,after_acquire_ms,present_ms,iteration_ms,"
          "gpu_ms,nr_ms,motion_ms,depth_ms,stability_ms,synthesis_ms,cpu_fence_ms,cpu_in_flight_ms,"
          "shared_age_at_acquire_ms,shared_age_before_present_ms,vram_mib,ram_mib,"
          "sr_requested,sr_active,sr_gpu_ms,fsr_requested,fsr_evaluated,fsr_gpu_ms,"
          "neural_stride,calibrated_fps,calibrating,memory_limited,motion_priority,correction_passes,"
          "decoupled,corrected,correction_age_ms,neural_queue_ms,cancelled_generated,interrupted,series\n";
    size_t row=0;
    out<<std::fixed<<std::setprecision(5);
    for (const auto& s:frames) {
        out<<++row<<',';
        const auto elapsed=s.completedMs-frames.front().completedMs;
        if (valid(elapsed)) out<<elapsed;
        out<<',';
        auto number=[&](double v){ if (!s.interrupted && valid(v)) out<<v; out<<','; };
        out<<(s.directGpu ? "shared" : s.desktopDuplication ? "dxgi" : "windows")<<','
           <<s.sourceWidth<<','<<s.sourceHeight<<','
           <<s.width<<','<<s.height<<','<<s.passes<<','<<s.fresh<<','<<s.frozen<<','<<s.loop<<','
           <<s.asyncGpu<<','<<s.estimatedDepth<<','<<s.presented<<','<<s.evaluations<<','<<s.reused<<','
           <<s.generated<<','<<s.lossDelta<<','<<s.submissions<<',';
        number(s.captureMs);
        number(s.afterAcquireMs-s.copyMs);
        number(s.copyMs);
        number(s.afterAcquireMs);
        number(s.flipMs);
        number(s.frameMs);
        number(s.gpuMs);
        number(s.evaluations ? s.ms : 0);
        number(s.motionMs);
        number(s.depthMs);
        number(s.stabilityMs);
        number(s.synthesisMs);
        number(s.fenceMs);
        number(s.overlapMs);
        if (hasAge(s)) { number(s.acquireMs); number(s.age); }
        else out<<",,";
        if (s.interrupted) out<<",,";
        else out<<s.vram<<','<<s.ram<<',';
        out<<s.srRequested<<','<<s.srActive<<',';
        if (s.srActive && s.srMs>0) number(s.srMs);
        else out<<',';
        out<<s.fsrRequested<<','<<s.fsrEvaluated<<',';
        if (s.fsrEvaluated && s.fsrMs>0) number(s.fsrMs);
        else out<<',';
        out<<s.neuralStride<<','<<s.calibratedFps<<','<<s.calibrating<<','<<s.memoryLimited<<',';
        out<<s.motionPriority<<','<<s.correctionPasses<<',';
        out<<s.decoupled<<','<<s.corrected<<',';
        if (s.decoupled && s.corrected) number(s.correctionAgeMs);
        else out<<',';
        if (s.decoupled && s.evaluations) number(s.neuralQueueMs);
        else out<<',';
        out<<s.cancelledGenerated<<','<<s.interrupted<<','<<s.series<<'\n';
    }
}
inline fs::path save(const fs::path& root,std::span<const Sample> frames,
                     std::span<const Sample> earlierInterruptions={}) {
    if (frames.empty()) throw std::invalid_argument("No frames");
    const auto folder=root/"local"/"diagnostics";
    fs::create_directories(folder);
    const auto name=std::format("live-{}-{}",GetTickCount64(),frames.back().frame);
    const auto file=folder/(name+".csv");
    const auto events=folder/(name+"-interruptions.csv");
    if (fs::exists(file) || (!earlierInterruptions.empty() && fs::exists(events)))
        throw std::runtime_error("File already exists");
    auto write=[](const fs::path& path,std::span<const Sample> rows) {
        std::ofstream out;
        out.exceptions(std::ios::badbit|std::ios::failbit);
        out.open(path);
        writeCsv(out,rows);
        out.close();
    };
    write(file,frames);
    if (!earlierInterruptions.empty()) write(events,earlierInterruptions);
    return file.filename();
}
} // namespace timing
} // namespace lens
