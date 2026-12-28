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
    require(r.values.front().count==3 && r.values.front().median==8 && r.values.back().count==1 &&
            r.values.back().median==8,"age eligibility");
    std::ostringstream csv;
    writeCsv(csv,f);
    const auto text=csv.str();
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
    std::getline(records,line);
    require(std::count(line.begin(),line.end(),',')==columns && line.ends_with(",1,1,7") &&
            line.find(std::string(20,','))!=std::string::npos,"fabricated event timings");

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
