#include "studio.hpp"
#include <chrono>
#include <iostream>
#include <fstream>
using namespace lens;
using namespace std::chrono_literals;
bool until(Studio& studio,auto test,int ms) {
    auto end=std::chrono::steady_clock::now()+std::chrono::milliseconds(ms);
    do {if (test(studio.state())) return true; std::this_thread::sleep_for(10ms);}
    while (std::chrono::steady_clock::now()<end);
    return false;
}
int main() try {
    for (int n : {11,12}) {
        auto root = fs::absolute("cache-test-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(n)+"-"+std::to_string(GetTickCount64()));
        auto folder=root/"local";
        fs::create_directories(folder);
        std::ofstream(folder/"cache")<<"test";
        Studio studio(root, {});
        for (int i=0;i<n;++i) studio.send(Task::Refresh);
        if (!until(studio,[](auto s){return s.deviceLost;},8000)) throw std::runtime_error("No failure");
        std::cout << "queued="<<n<<" startup error="<< studio.state().error<<"\n";
        fs::rename(folder/"cache",folder/"old-test-file");
        for(int i=1;i<=3;++i) {
            studio.send(Task::Reinitialize);
            bool recovered=until(studio,[](auto s){return !s.deviceLost && !s.busy && s.error.empty();},1500);
            std::cout<<"reset attempt "<<i<<" recovered="<<recovered<<" cache recreated="<<fs::is_directory(folder/"cache")<<"\n";
            if(recovered) break;
        }
    }
}
catch(const std::exception& e){std::cerr<<e.what()<<'\n'; return 1;}
