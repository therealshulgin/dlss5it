#include "studio.hpp"

#include <algorithm>
#include <barrier>
#include <chrono>
#include <format>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace {
using namespace lens;
using namespace std::chrono_literals;

enum class Action { Retry, Close, Concurrent };
void exercise(unsigned count,Action action) {
    const auto parent=fs::canonical(fs::current_path());
    const auto root=parent/std::format("recovery-{}-{}-{}-{}",
        GetCurrentProcessId(),GetTickCount64(),count,int(action));
    if (!fs::create_directory(root)) throw std::runtime_error("Recovery test directory already exists");
    const auto cache=root/"local"/"cache";
    fs::create_directory(cache.parent_path());
    // Fail construction before the worker can drain the request queue. No
    // actual device removal, model load, capture or display is involved.
    {
        std::ofstream file(cache);
        if (!(file<<"cache collision")) throw std::runtime_error("Could not create the cache collision");
    }
    {
        // The probe calls the normal send() before launching the thread.
        // Scheduling cannot change the number of enqueued requests.
        Studio studio(root,{},count);
        const auto deadline=std::chrono::steady_clock::now()+15s;
        const auto wait=[&](std::string_view stage,auto ready) {
            for (;;) {
                const bool stopped=studio.done();
                const auto s=studio.state();
                if (ready(s)) return;
                if (stopped || std::chrono::steady_clock::now()>=deadline)
                    throw std::runtime_error(std::format(
                        "{} failed with {} requests, pending={}, lost={}, busy={}, error={}",
                        stage,count,studio.pendingRequests(),s.deviceLost,s.busy,s.error));
                std::this_thread::sleep_for(5ms);
            }
        };
        wait("Cache failure",[](const Status& s){return s.deviceLost && !s.error.empty();});
        if (studio.pendingRequests()!=std::min(count,12u))
            throw std::runtime_error("Unexpected queue size before recovery");
        if (action!=Action::Close && !fs::remove(cache)) throw std::runtime_error("Missing cache collision");
        if (action==Action::Retry) {
            studio.send(Task::Reinitialize);
            wait("Reinitialize",[](const Status& s){
                return !s.deviceLost && !s.busy && s.error.empty() && s.image;
            });
            if (!fs::is_directory(cache) || studio.pendingRequests()!=0)
                throw std::runtime_error("Recovery did not restore the cache and drain stale commands");
            // A cleared error alone does not establish a working command loop.
            studio.send({Task::Demo,0});
            wait("New command",[](const Status& s){
                return s.source=="Mire" && s.image && !s.deviceLost && s.error.empty();
            });
        }
        if (action==Action::Concurrent) {
            std::barrier start(2);
            std::jthread retry([&]{
                start.arrive_and_wait();
                studio.send(Task::Reinitialize);
            });
            start.arrive_and_wait();
            studio.shutdown();
        } else studio.shutdown();
        wait("Shutdown",[&](const Status&){return studio.done();});
        const auto pending=studio.pendingRequests();
        studio.send(Task::Reinitialize);
        if (studio.pendingRequests()!=pending) throw std::runtime_error("Restart accepted after shutdown");
    }
    // Only the fresh per-process directory created above belongs to this test.
    if (fs::canonical(root)!=root) throw std::runtime_error("Unexpected recovery directory");
    fs::remove_all(root);
    std::cout<<count<<" refresh requests, "
             <<(action==Action::Retry ? "recovery then " : action==Action::Concurrent ? "concurrent retry and " : "")
             <<"shutdown OK\n";
}
} // namespace

int main() try {
    for (unsigned count : {11u,12u,13u}) exercise(count,Action::Retry);
    exercise(12,Action::Close);
    exercise(12,Action::Concurrent);
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
