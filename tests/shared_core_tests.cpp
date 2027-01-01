// Headless. Production worker and NGX adapter with an inert model, and memory
// endpoints in place of Windows capture and the swap chain. One NGX shutdown
// ends every feature on a D3D12 device. No engine teardown may cause it while
// another part of this process, here the test itself, still uses the core.
#define LENS_REAL_ENGINE
#include "live_worker_fixture.hpp"
#include "ngx_session.hpp"
#include <future>
#include <optional>

namespace {
constexpr int skipped=77;

Status reach(Studio& studio,const char* stage,auto ready) {
    const auto deadline=GetTickCount64()+40000;
    for (;;) {
        const auto s=studio.state();
        if (ready(s)) return s;
        if (studio.done() || GetTickCount64()>=deadline)
            throw std::runtime_error(std::format("{} not reached: {} {}",stage,s.error,s.srError));
        Sleep(5);
    }
}
void refuse(const wchar_t* step) {
    require(SetEnvironmentVariableW(L"DLSS5IT_TEST_REFUSE",step),"Cannot configure the stand-in model");
}
// Allocating an empty map still succeeds after a shutdown by the other copy of
// the SDK. The capabilities do not: they need the core itself.
void checkCore(const char* after) {
    const auto lock=NgxSession::lockApi();
    NVSDK_NGX_Parameter* map=nullptr;
    const auto code=NVSDK_NGX_D3D12_GetCapabilityParameters(&map);
    if (NVSDK_NGX_FAILED(code) || NVSDK_NGX_FAILED(NVSDK_NGX_D3D12_DestroyParameters(map)))
        throw std::runtime_error(std::format("NGX core lost after {} (0x{:08X})",after,unsigned(code)));
    std::cout<<"NGX core alive after "<<after<<'\n';
}

// The core is not safe across threads. While the host uses it, an engine has to
// wait before it starts and before it ends.
void waits(Gpu& gpu,const fs::path& model,const fs::path& cache,NgxSession& session) {
    Blend blend(gpu);
    ModelFile file(model);
    std::ostringstream log;
    std::optional<Engine> engine;
    const auto start=[&] {
        engine.emplace(gpu,blend,file,cache,log,session.core());
        engine->resize(128,96);
    };
    const auto stop=[&] { engine.reset(); };
    const auto held=[](auto call) {
        auto lock=NgxSession::lockApi();
        auto other=std::async(std::launch::async,call);
        const bool waiting=other.wait_for(std::chrono::milliseconds(1500))==std::future_status::timeout;
        lock.unlock();
        other.get();
        return waiting;
    };
    start(); // The first start also loads the driver's part, which takes longer.
    stop();
    const bool before=held(start), after=held(stop);
    std::cout<<"An engine waits for the core at its start: "<<before<<", at its end: "<<after<<'\n';
    require(before && after,"The engine used the NGX core during a call of the host");
}

void teardowns(Studio& studio,bool detached,bool sr) {
    Settings c;
    c.decoupled=detached;
    c.superResolution=sr;
    c.scale=.5f;
    studio.update(c,viewport());
    const auto run=[&](const char* stage) {
        refuse(L"");
        studio.send(Task::Live);
        reach(studio,stage,[&](const Status& s) {
            return s.live && s.frames>10 && (!detached || s.corrected) && (!sr || s.srMode==SrMode::Active);
        });
    };
    const auto stopped=[&](std::string_view error) {
        reach(studio,"Engine failure",[&](const Status& s) {
            return !s.live && s.error.find(error)!=std::string::npos;
        });
    };
    run("First Live session");
    refuse(L"evaluate");
    stopped("nr.evaluate");
    checkCore(detached ? "a detached evaluation error" : "an evaluation error");
    // Detached, this also ends the neural thread and makes restore() fail.
    refuse(L"init");
    studio.send(Task::Live);
    stopped("nr.init");
    checkCore(detached ? "a detached engine start failure" : "an engine start failure");
    run("Live session after the failures");
    studio.send(Task::CloseLive);
    reach(studio,"Normal close",[](const Status& s){return !s.live;});
}
}

int wmain(int argc,wchar_t** argv) try {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    std::cout<<std::unitbuf;
    require(argc==2 || argc==3,"Usage: shared-core-tests.exe <stand-in model> [root with nvngx_dlss.dll]");
    const auto root=argc==3 ? fs::absolute(argv[2])
        : fs::current_path()/std::format("shared-core-{}-{}",GetCurrentProcessId(),GetTickCount64());
    // A D3D12 device is unique per adapter in a process. The worker gets
    // this one, and its engine reaches the same NGX core as this session.
    Gpu gpu(false);
    NgxSession session;
    const auto code=session.acquire(gpu,root/"local/streamline-2.14.16/bin/x64",root/"local/cache/host");
    if (NVSDK_NGX_FAILED(code)) {
        std::cout<<std::format("SKIPPED, no NGX core on this machine (0x{:08X})\n",unsigned(code));
        if (argc==2) fs::remove_all(root);
        return skipped;
    }
    checkCore("its first start"); // No engine yet: only a teardown can change this.
    waits(gpu,argv[1],root/"local/cache",session);
    checkCore("two engines");
    controlled=true; // Every capture differs, so every one is evaluated.
    allowed=1000000;
    {
        Studio studio(root,argv[1]);
        for (const bool detached:{false,true}) teardowns(studio,detached,argc==3);
    }
    checkCore("the end of the worker");
    if (argc==2) fs::remove_all(root);
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
