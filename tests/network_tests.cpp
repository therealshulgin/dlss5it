// The real adapter with a stand-in runtime instead of the private model.
// Checks which network each NGX feature asks for, and the fallback.
#include "nr.hpp"
#include "blend.hpp"
#include <algorithm>
#include <array>
#include <format>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace lens;
namespace fs=std::filesystem;
namespace {
void require(bool ok,const char* text) {
    if (!ok) throw std::runtime_error(text);
}
void refuse(const wchar_t* step) {
    require(SetEnvironmentVariableW(L"DLSS5IT_TEST_REFUSE",step),"Cannot configure the stand-in");
}
struct Runtime {
    HMODULE module;
    explicit Runtime(const fs::path& path) : module(GetModuleHandleW(path.c_str())) {
        require(module!=nullptr,"The adapter did not load the stand-in");
    }
    int& value(const char* name) const {
        auto* p=reinterpret_cast<int*>(GetProcAddress(module,name));
        require(p!=nullptr,"Missing stand-in counter");
        return *p;
    }
    std::vector<int> requests() const {
        const int* first=&value("requests");
        return {first,first+value("requestCount")};
    }
};
}

int wmain(int argc,wchar_t** argv) try {
    if (argc!=2) throw std::invalid_argument("Usage: network-tests <stand-in model DLL>");
    // The loader compares long names, a temporary folder can use short ones.
    const auto root=fs::canonical(fs::temp_directory_path())/
        std::format("dlss5it-network-{}-{}",GetCurrentProcessId(),GetTickCount64());
    const auto older=root/"older"/"nvngx_dlssnr.dll", newer=root/"newer"/"nvngx_dlssnr.dll", cache=root/"cache";
    for (const auto& folder:{older.parent_path(),newer.parent_path(),cache}) fs::create_directories(folder);
    struct Cleanup { fs::path path; ~Cleanup(){ std::error_code ec; fs::remove_all(path,ec); } } cleanup{root};
    fs::copy_file(argv[1],older);
    fs::copy_file(argv[1],newer);
    // Only the name of the weights tells both files apart.
    std::array<BYTE,16> weights{};
    const auto update=BeginUpdateResourceW(newer.c_str(),FALSE);
    require(update && UpdateResourceW(update,RT_RCDATA,L"WEIGHTS_CC_SMALL_FP8",MAKELANGID(LANG_ENGLISH,SUBLANG_ENGLISH_US),
            weights.data(),DWORD(weights.size())) && EndUpdateResourceW(update,FALSE),"Cannot write the resource fixture");
    Gpu gpu(false);
    Blend blend(gpu);
    auto source=gpu.make(128,96,colorFormat,true);
    using Requests=std::vector<int>;
    {
        std::ostringstream log;
        ModelFile file(newer);
        Engine engine(gpu,blend,file,cache,log);
        const Runtime runtime(newer);
        engine.resize(128,96);
        require(runtime.requests()==Requests{1} && !engine.fast(),"The default is not the full network");
        engine.resize(128,96,true);
        require(runtime.requests()==Requests{1,2} && engine.fast() && runtime.value("liveFeatures")==1,
                "A new choice did not rebuild the feature once");
        engine.resize(128,96,true);
        engine.resizeWithin(96,64,128,96,true);
        require(runtime.requests().size()==2,"An unchanged network rebuilt the feature");
        // Optical Flow keeps a second feature for the first pass of a chain.
        engine.step(source.Get(),{},0,true,true,nullptr,true);
        require(runtime.requests()==Requests{1,2,2} && runtime.value("liveFeatures")==2,
                "The guided feature uses another network");
        engine.resize(128,96);
        require(runtime.requests()==Requests{1,2,2,1} && !engine.fast() && runtime.value("liveFeatures")==1,
                "Back to the full network left a feature behind");
        refuse(L"fast");
        engine.resize(128,96,true);
        engine.step(source.Get(),{},0,false,true);
        require(runtime.requests()==Requests{1,2,2,1,2,1} && !engine.fast() && runtime.value("liveFeatures")==1 &&
                log.str().find("nr.create.fast -> 0xBAD00001")!=std::string::npos,"A refusal did not fall back");
        engine.resize(128,96,true);
        engine.step(source.Get(),{},0,true,true,nullptr,true);
        require(runtime.requests()==Requests{1,2,2,1,2,1,1} && !engine.fast(),
                "A refusal is retried at each frame, or the guided feature ignores it");
        engine.resize(192,96,true);
        require(runtime.requests().size()==9 && runtime.requests()[7]==2 && runtime.requests()[8]==1,
                "A new capacity must try the choice again");
        refuse(L"");
        engine.resize(128,96,true);
        require(engine.fast() && runtime.value("liveFeatures")==1,"No recovery after a refusal");
    }
    {
        // The bench must not measure the full network under the wrong name.
        ModelFile file(newer);
        Experiment fast;
        fast.passes=1;
        fast.fast=true;
        const auto control=readFrame(gpu,source.Get());
        std::string error;
        std::ostringstream log;
        const auto bench=[&] {
            log.str({});
            error.clear();
            try { runModel(gpu,file,cache,source.Get(),control,log,fast); }
            catch (const std::exception& e) { error=e.what(); }
        };
        refuse(L"fast");
        bench();
        refuse(L"");
        require(error=="The model refused its fast network","The bench went on with the full network");
        bench(); // The stand-in draws nothing: this run ends at its first picture.
        require(log.str().find("Creating feature 18, fast network")!=std::string::npos &&
                error.find("fast")==std::string::npos,"The bench does not ask for the fast network");
    }
    {
        std::ostringstream log;
        ModelFile file(older);
        Engine engine(gpu,blend,file,cache,log);
        const Runtime runtime(older);
        engine.resize(128,96,true);
        engine.resize(128,96,false);
        engine.resize(128,96,true);
        require(runtime.requests()==Requests{1} && !engine.fast(),
                "An older file received a request that it would silently ignore");
    }
    require(!GetModuleHandleW(newer.c_str()) && !GetModuleHandleW(older.c_str()),"The stand-in stayed loaded");
    std::cout<<"Full network by default, one rebuild per change, guided pass, refusal, recovery and older file OK\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
