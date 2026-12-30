#include "diagnostics.hpp"
#include <iostream>
#include <limits>
#include <sstream>

int main() try {
    using namespace lens;
    using namespace lens::timing;
    auto require=[](bool pass,const char* why){if (!pass) throw std::runtime_error(why);};
    const std::array<float,6> values{10,20,30,40,-1,std::numeric_limits<float>::quiet_NaN()};
    const auto stats=summarize(values);
    require(stats.count==4 && stats.below20==1 && stats.median==25 && stats.p95==40,"percentiles");
    require(!summarize({}).count && !Report({}).n,"empty summary");
    std::vector<FrameSample> f(5);
    int i=0;
    for (auto& s:f) {
        s.directGpu=s.fresh=s.presented=true;
        s.stamp=123456789012;
        s.completedMs=9876543210.+25*i;
        s.afterAcquireMs=5.+i;
        s.gpuMs=10.+i;
        s.ms=4.;
        s.acquireMs=3;
        s.age=8.+i;
        s.evaluations=3;
        ++i;
    }
    f[1].fresh=false;
    f[1].evaluations=0;
    f[2].presented=false;
    f[2].lossDelta=2;
    f[3].generated=2;
    f[3].srRequested=f[3].srActive=true;
    f[3].srMs=1.25;
    f[3].fsrRequested=f[3].fsrEvaluated=true;
    f[3].fsrMs=.375;
    f[4].srRequested=true;
    f[3].decoupled=f[3].corrected=true;
    f[3].correctionAgeMs=33;
    f[3].neuralQueueMs=9;
    f[3].cancelledGenerated=1;
    f[3].acquireMs=-2;
    f[4].directGpu=false;
    f[4].evaluations=0;
    auto r=Report(f);
    require(r.n==5 && r.fresh==4 && r.dropped==2 && r.generated==2 && r.neural==3 &&
            r.sourceFps==30 && r.neuralFps==20 && r.submitFps==50,"throughput and intervals");
    const auto& post=r.metric(&FrameSample::afterAcquireMs);
    const auto& age=r.metric(&FrameSample::age);
    require(post.count==3 && post.median==8 && age.count==1 && age.median==8,"age eligibility");
    require(r.metric(&FrameSample::gpuMs).median==13 && r.metric(&FrameSample::ms).count==2 &&
            r.history==std::vector<float>{5,8,9},"wrong chart or game benchmark timing");
    std::ostringstream csv;
    writeCsv(csv,f);
    const auto text=csv.str();
    require(text.find("sr_requested,sr_active,sr_gpu_ms,")!=std::string::npos &&
            text.find(",1,1,1.25000,")!=std::string::npos &&
            r.metric(&FrameSample::srMs).count==1 && r.metric(&FrameSample::srMs).median==1.25,
            "Super Resolution diagnostic values");
    require(text.find("fsr_requested,fsr_evaluated,fsr_gpu_ms,")!=std::string::npos &&
            text.find(",1,1,0.37500,")!=std::string::npos &&
            r.metric(&FrameSample::fsrMs).count==1 && r.metric(&FrameSample::fsrMs).median==.375,
            "FSR frame generation diagnostics");
    require(text.find("preview_ms")==std::string::npos &&
            text.find("present_ms,iteration_ms,gpu_ms,")!=std::string::npos,"obsolete preview timing");
    require(text.find("decoupled,corrected,correction_age_ms,neural_queue_ms,cancelled_generated")!=std::string::npos &&
            text.find(",1,1,33.00000,9.00000,1,0,0\n")!=std::string::npos &&
            text.find(",0,0,,,0,0,0\n")!=std::string::npos,"detached diagnostic columns");
    require(text.find("123456789012")==std::string::npos && text.find("9876543210")==std::string::npos &&
        text.find("100.00000,windows")!=std::string::npos,"raw clock leak or relative time error");
    std::istringstream input(text);
    std::string line;
    std::getline(input,line);
    const auto columns=std::count(line.begin(),line.end(),',');
    size_t rows=0;
    while (std::getline(input,line)) {
        require(std::count(line.begin(),line.end(),',')==columns,"unstable CSV schema");
        ++rows;
    }
    require(rows==f.size(),"missing rows");
    FrameSample desktop{};
    desktop.desktopDuplication=desktop.calibrating=desktop.memoryLimited=true;
    desktop.neuralStride=3;
    desktop.calibratedFps=120;
    desktop.motionPriority=true;
    desktop.correctionPasses=2;
    std::ostringstream dxgi;
    writeCsv(dxgi,std::span(&desktop,1));
    require(dxgi.str().find(",dxgi,")!=std::string::npos &&
            dxgi.str().find(",neural_stride,calibrated_fps,calibrating,memory_limited,")!=std::string::npos &&
            dxgi.str().find("motion_priority,correction_passes,")!=std::string::npos &&
            dxgi.str().find(",3,120,1,1,1,2,")!=std::string::npos,"missing capture/tuning settings");
    FrameSample partial{};
    partial.interrupted=true;
    partial.completedMs=f.back().completedMs+10;
    partial.series=7;
    partial.generated=2;
    partial.cancelledGenerated=1;
    partial.evaluations=3;
    f.push_back(partial);
    auto interrupted=Report(f);
    require(interrupted.interrupted==1 && interrupted.n==r.n && interrupted.neural==r.neural+1 &&
            interrupted.generated==r.generated+2 && interrupted.accepted==r.accepted+2 &&
            interrupted.fresh==r.fresh && interrupted.history==r.history,"interruption accounting");
    std::ostringstream events;
    writeCsv(events,std::span(&partial,1));
    std::istringstream records(events.str());
    std::getline(records,line);
    require(line.ends_with(",interrupted,series"),"missing event fields");
    std::istringstream names(line);
    std::getline(records,line);
    require(std::count(line.begin(),line.end(),',')==columns && line.ends_with(",1,1,7"),
            "incorrect event fields");
    std::istringstream fields(line);
    std::string name,value;
    bool timings=false,checked=false;
    while (std::getline(names,name,',') && std::getline(fields,value,',')) {
        if (name=="capture_ms") timings=true;
        if (timings) require(value.empty(),"fabricated event timings");
        if (timings && name=="ram_mib") { checked=true; break; }
    }
    require(checked,"missing event timing columns");

    std::vector<FrameSample> ages(5);
    for (auto& sample:ages) sample.decoupled=true;
    require(!correctionAgeP50(ages),"raw captures have no correction age");
    for (int j=0;j<5;++j) {
        ages[j].corrected=true;
        ages[j].correctionAgeMs=20.*(j+1);
        require(correctionAgeP50(ages)==20.*(1+j/2),"rank included a raw row");
    }
    ages[4].correctionAgeMs=0;
    require(correctionAgeP50(ages)==40.,"lost exact zero-age correction");
    for (auto& s:f) s.frozen=true;
    require(Report(f).history.empty(),"frozen source in latency percentiles");
    std::cout<<"Timing percentiles, rates, invalid ages and sanitized CSV OK\n";
    return 0;
} catch(const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1;}
