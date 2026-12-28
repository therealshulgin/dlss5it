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
            text.find(",1,1,33.00000,9.00000,1\n")!=std::string::npos &&
            text.find(",0,0,,,0\n")!=std::string::npos,"detached diagnostic columns");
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
    for (auto& s:f) s.frozen=true;
    require(Report(f).history.empty(),"frozen source in latency percentiles");
    std::cout<<"Timing percentiles, rates, invalid ages and sanitized CSV OK\n";
    return 0;
} catch(const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1;}
