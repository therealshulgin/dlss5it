// Opt-in. Uses the user's local model and synthetic input only.
#include "nr.hpp"
#include "blend.hpp"
#include <iostream>
#include <chrono>
#include <stdexcept>

int wmain(int argc,wchar_t** argv) try {
    using namespace lens;
    namespace fs=std::filesystem;
    using Clock=std::chrono::steady_clock;
    if (argc!=2) throw std::invalid_argument("Usage: scale-model-tests <path to local model>");
    const auto cache=fs::absolute("local/cache");
    fs::create_directories(cache);
    Gpu gpu(false);
    ModelFile file(fs::absolute(argv[1]));
    Blend blend(gpu);
    Engine engine(gpu,blend,file,cache,std::cout);
    auto input=prepare(gpu,makeScene(1920,1080,2),std::cout);
    const auto run=[&](unsigned w,unsigned h,bool adaptive) {
        const auto start=Clock::now();
        if (adaptive) engine.resizeWithin(w,h,1920,1080);
        else engine.resize(w,h);
        const auto init=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        const auto ms=engine.step(input.Get(),{},0,false,true);
        std::cout << (adaptive ? "capacity " : "exact ") << w << "x" << h
                  << " init=" << init << " ms, NR=" << ms << " ms\n";
        return readFrame(gpu,engine.output());
    };
    bool ok=true;
    for (auto width:{1680u,1440u,1200u,960u}) {
        const auto height=(width*9+8)/16;
        const auto exact=run(width,height,false);
        run(1920,1080,true);
        const auto sub=run(width,height,true);
        const auto diff=compare(exact,sub);
        std::cout << "MAE " << diff.mae << " max " << diff.maximum << " pixels " << diff.changedPixels << '\n';
        ok &= exact.half==sub.half;
    }
    return ok ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
