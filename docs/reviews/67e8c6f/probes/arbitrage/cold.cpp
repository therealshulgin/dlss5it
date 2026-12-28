// Use the worker and test doubles of live-worker-tests without changing studio.cpp.
#include "doubles.hpp"
} // close the anonymous namespace that surrounds the original tests
int main(int argc, char** argv) try {
    using namespace lens;
    require(argc==3,"usage: cold <label> <budget>");
    const auto root=fs::canonical(fs::current_path())/
        std::format("cold-test-{}-{}",GetCurrentProcessId(),GetTickCount64());
    require(fs::create_directory(root),"Test directory exists");
    allowed=4;
    period=333333; // timestamps spaced at 30 Hz
    controlled=true;
    started=0;
    permitted=1000;
    Studio s(root,{});
    Settings c;
    c.mfg=2;
    c.generationBudgetMs=std::stoi(argv[2]);
    s.update(c,viewport());
    s.send(Task::Live);
    for (int i=4;i<=6;++i) {
        allowed=i;
        wait(s,[i](auto x){return x.distinct==i;});
        const auto samples=s.recentMeasurements();
        require(samples.size()==size_t(i),"Unexpected number of samples");
        require(color==90+i,"Real frame lost");
        for (const auto& f : samples) {
            if (i!=4 && f.frame!=i) continue;
            std::cout<<"mode="<<argv[1]<<" budget="<<c.generationBudgetMs
                     <<" frame="<<f.frame<<" generated="<<f.generated
                     <<" cancelled="<<f.cancelledGenerated<<" after_ms="<<f.afterAcquireMs<<'\n';
        }
    }
    s.send(Task::CloseLive);
    wait(s,[](auto x){return !x.live;});
} catch(const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1;}
