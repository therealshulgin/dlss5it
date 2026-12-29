// CPU-only adapter and INI decisions. Never create a DXGI factory or load a DLL.
#include "fg_compat.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
namespace fs=std::filesystem;
namespace fg=lens::fg;
constexpr auto ampere=L"NVIDIA GeForce RTX 3080 Laptop GPU";
constexpr auto ada=L"NVIDIA GeForce RTX 4090";
constexpr auto newer=L"NVIDIA GeForce RTX 5090";

void require(bool value,const char* message) {
    if (!value) throw std::runtime_error(message);
}

void adapters() {
    constexpr unsigned nvidia=0x10de;
    for (bool optIn:{false,true}) {
        require(fg::requestsCommunity(nvidia,false,ampere,optIn),"Ampere needs the extension");
        require(fg::requestsCommunity(nvidia,false,ada,optIn)==optIn,"Ada opt-in");
        require(!fg::requestsCommunity(nvidia,false,newer,optIn),"Stock on newer adapter");
        require(!fg::requestsCommunity(nvidia,true,ampere,optIn),"Unexpected software adapter");
        require(!fg::requestsCommunity(0x8086,false,ada,optIn),"Unexpected vendor");
        for (bool reverse:{false,true}) {
            fg::StreamlineInventory mixed;
            mixed.add(reverse?newer:ada,optIn);
            mixed.add(reverse?ada:newer,optIn);
            require(!mixed.requested() && mixed.ambiguous()==optIn,"Streamline mixed adapter order");
            fg::StreamlineInventory hybrid;
            hybrid.add(L"Intel(R) Graphics",optIn);
            hybrid.add(ampere,optIn);
            require(hybrid.requested(),"Optimus with only one supported GPU");
            hybrid.add(ada,optIn);
            require(hybrid.requested()==optIn,"Optimus with competing GPUs");
        }
    }
}

struct Fixture {
    // New path per case also avoids Win32 profile cache reuse between INIs.
    fs::path directory;
    explicit Fixture(unsigned index) {
        directory=fs::current_path()/("sm86 config "+std::to_string(GetCurrentProcessId())+"-"+
                                    std::to_string(GetTickCount64())+"-"+std::to_string(index));
        require(fs::create_directory(directory),"Cannot create fixture");
    }
    ~Fixture() {
        std::error_code ec;
        fs::remove(directory/"dlssg_sm86.ini",ec);
        fs::remove(directory,ec);
    }
};

void configuration(unsigned index,bool enabled,const char* engine,int cap) {
    Fixture fixture(index);
    if (engine) {
        std::ofstream ini(fixture.directory/"dlssg_sm86.ini");
        ini<<"[General]\nEnabled="<<int(enabled)<<"\n[FrameGeneration]\nEngine="<<engine
           <<"\nMaxGeneratedFrames="<<cap<<"\n";
        ini.close();
        require(ini.good(),"Cannot write fixture");
    }
    const bool configured=enabled && engine;
    const bool valid=engine && std::string_view(engine)=="DLSS" && cap>=1 && cap<=5;
    require(fg::settings(fixture.directory).configured==configured,"Raw diagnostic changed");
    for (bool resident:{false,true}) for (bool request:{false,true}) {
        int checks=0;
        const auto result=fg::settings(fixture.directory,resident,[&]{++checks;return request;});
        require(checks==int(configured && !resident),"Unexpected adapter query");
        const bool active=configured && (resident || request);
        require(result.configured==active,"Unexpected scope for extension settings");
        if (!active) {
            require(result.valid && result.generatedLimit==5 && fg::maximum(3,result)==4,
                    "Inactive INI blocked or capped stock runtime");
        } else {
            require(result.valid==valid,"Active INI validation");
            if (valid) require(result.generatedLimit==unsigned(cap) &&
                               fg::maximum(3,result)==1u+std::min(3u,unsigned(cap)),"Active cap");
            else require(fg::maximum(3,result)==1,"Invalid active configuration accepted");
        }
    }
}
}

int main() try {
    adapters();
    configuration(0,false,nullptr,0);
    configuration(1,false,"DLSS",0);
    configuration(2,true,"DLSS",0);
    configuration(3,true,"DLSS",1);
    configuration(4,true,"DLSS",2);
    configuration(5,true,"DLSS",5);
    configuration(6,true,"DLSS",6);
    configuration(7,true,"other",1);
    std::cout<<"SM86 adapter selection and 32 configuration cases passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
