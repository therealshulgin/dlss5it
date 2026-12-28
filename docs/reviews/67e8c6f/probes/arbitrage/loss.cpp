#include <atomic>
std::atomic<bool> inject{false}, consumed{false};
#include "doubles.hpp"
} // anonymous namespace in live_worker_tests
int main() try {
    using namespace lens;
    for (bool async : {false,true}) for (bool retry : {true,false}) {
        controlled=true;
        started=permitted=0;
        inject=consumed=false;
        allowed=1;
        const auto root=fs::canonical(fs::current_path())/
            std::format("loss-test-{}-{}-{}-{}",GetCurrentProcessId(),GetTickCount64(),async,retry);
        require(fs::create_directory(root),"Test directory exists");
        Studio s(root,{});
        struct Gates { ~Gates(){ permitted=1000; } } release;
        Settings c;
        c.decoupled=true;
        c.livePasses=100;
        c.asyncGpu=async;
        auto v=viewport();
        s.update(c,v);
        s.send(Task::Live);
        wait(s,[](auto x){return x.firstFrame && started==1;});
        require(color==64,"No raw frame");
        auto awaitState=[&](auto pred) {
            for (int i=0;i<1000;++i) {
                if (pred(s.state())) return;
                Sleep(5);
            }
            throw std::runtime_error("Recovery timeout");
        };
        inject=true;
        s.send(Task::Refresh);
        awaitState([](auto){return consumed.load();});
        Sleep(25);
        permitted=1000;
        awaitState([](auto x){return x.deviceLost && !x.live;});
        std::cout<<"loss async="<<async<<" chain=100 lost=1 steps="<<started.load();
        if (retry) {
            s.send(Task::Reinitialize);
            awaitState([](auto x){return !x.deviceLost && !x.busy;});
            c.decoupled=false;
            c.livePasses=1;
            ++v.generation;
            s.update(c,v);
            s.send(Task::Live);
            wait(s,[](auto x){return x.live && x.firstFrame && x.generation==1;});
            require(started==2 && color==92,"Invalid first synchronous result after retry");
            std::cout<<" retry=sync pixel="<<color.load();
        } else std::cout<<" retry=none";
        s.shutdown();
        awaitState([&](auto){return s.done();});
        std::cout<<" shutdown=ok\n";
    }
} catch(const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1;}
