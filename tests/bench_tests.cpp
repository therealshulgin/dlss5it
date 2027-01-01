#include "gpu.hpp"
#include "adapter_selection.hpp"
#include "fg_compat.hpp"
#include "image.hpp"
#include "model_file.hpp"

#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {

namespace fs = std::filesystem;

void expectFailure(std::string_view reason, auto operation) {
    try {
        operation();
    } catch (const std::exception& e) {
        if (std::string_view(e.what()).find(reason) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("Expected failure mentioning " + std::string(reason));
}

void testAdapterSelection() {
    using enum lens::AdapterPreference;
    using lens::adapterPreference;
    constexpr auto nvidia = 0x10de;
    constexpr auto rtx4090 = L"NVIDIA GeForce RTX 4090";
    if (adapterPreference(nvidia, false, rtx4090) != preferred ||
        adapterPreference(nvidia, false, L"NVIDIA GeForce RTX 4070 Ti SUPER") != preferred ||
        adapterPreference(nvidia, false, L"NVIDIA GeForce RTX 5070 Laptop GPU") != preferred ||
        adapterPreference(0x8086, false, L"Intel(R) Iris(R) Xe Graphics") != excluded ||
        adapterPreference(nvidia, false, L"NVIDIA GeForce RTX 3080 Laptop GPU") != fallback ||
        adapterPreference(nvidia, false, L"NVIDIA GeForce RTX 3080 Ti Laptop GPU") != fallback ||
        adapterPreference(nvidia, false, L"GeForce RTX 3060 Ti") != fallback ||
        adapterPreference(nvidia, false, L"NVIDIA GeForce RTX 3090") != fallback ||
        adapterPreference(nvidia, true, rtx4090) != excluded ||
        adapterPreference(0x1002, false, rtx4090) != excluded)
        throw std::runtime_error("Unexpected GeForce adapter preference");
    for (auto name : {L"NVIDIA GeForce RTX 2080 Ti", L"NVIDIA Quadro RTX 4000", L"NVIDIA RTX 5000 Ada",
                      L"NVIDIA GeForce GTX 1080", L"GeForce RTX 40", L"GeForce RTX 40xx", L"GeForce RTX 40900"}) {
        if (adapterPreference(nvidia, false, name) != excluded)
            throw std::runtime_error("Unsupported adapter accepted");
    }
    std::cout << "GeForce RTX adapter selection passed\n";
}

void testFgPolicy() {
    using namespace lens::fg;
    static_assert(maximum(0,{})==1 && maximum(1,{})==2 && maximum(99,{})==6);
    static_assert(maximum(0,{true,5})==1 && maximum(1,{true,5})==2);
    static_assert(maximum(5,{true,1})==2 && maximum(5,{true,3})==4);
    static_assert(maximum(5,{true,5,false})==1);
    static_assert(confirmed(90,180,90,0,2) && !confirmed(90,90,0,0,2));
    static_assert(!confirmed(90,91,1,0,2) && !confirmed(90,180,90,1,2));
    static_assert(!confirmed(0,0,0,0,2) && !confirmed(90,181,90,0,2));
    static_assert(confirmed(90,171,81,0,2) && !confirmed(90,170,80,0,2));
    static_assert(!confirmed(90,180,90,0,6) && !confirmed(90,180,0,0,6));
    static_assert(!confirmed(90,540,81,0,6) && !confirmed(90,540,91,0,6));
    static_assert(!confirmed(90,540,90,1,6) && !confirmed(29,174,29,0,6));
    static_assert(!confirmed(90,90,90,0,1) && !confirmed(90,630,90,0,7));
    static_assert(!confirmed(UINT64_MAX,UINT64_MAX,UINT64_MAX,0,6));
    for (unsigned factor=3;factor<=6;++factor) {
        const auto low=81*factor+9,high=81*factor+9*(factor-1);
        if (maximum(factor-1,{true,5})!=factor || maximum(5,{true,factor-1})!=factor ||
            !confirmed(90,90*factor,90,0,factor) ||
            !confirmed(90,low,81,0,factor) || !confirmed(90,high,81,0,factor) ||
            confirmed(90,low-1,81,0,factor) || confirmed(90,high+1,81,0,factor) ||
            confirmed(90,80*factor+10,80,0,factor))
            throw std::runtime_error("Invalid fixed DLSS-G factor or confirmation threshold");
    }
    const auto folder=fs::temp_directory_path()/std::format("dlss5it-config-{}-{}",GetCurrentProcessId(),GetTickCount64());
    if (!fs::create_directory(folder)) throw std::runtime_error("Cannot create isolated test");
    const auto ini=folder/"dlssg_sm86.ini";
    const auto stock=settings(folder);
    auto read=[&](const char* text) {
        std::ofstream(ini)<<text;
        return settings(folder);
    };
    const auto disabled=read("[General]\nEnabled=0\n");
    const auto compatible=read("[General]\nEnabled=1\n[FrameGeneration]\nEngine=DLSS\nMaxGeneratedFrames=3\n");
    const auto six=read("[FrameGeneration]\nEngine=DLSS\nMaxGeneratedFrames=5\n");
    const auto wrongEngine=read("[FrameGeneration]\nEngine=XeSS\n");
    const auto tooHigh=read("[FrameGeneration]\nEngine=DLSS\nMaxGeneratedFrames=6\n");
    fs::remove(ini);
    fs::remove(folder);
    if (stock.configured || disabled.configured || !compatible.configured || maximum(5,compatible)!=4 ||
        !six.configured || maximum(5,six)!=6 || maximum(1,six)!=2 ||
        wrongEngine.valid || tooHigh.valid) throw std::runtime_error("Invalid community FG policy");
}

void testModelGuard() {
    const auto folder = fs::temp_directory_path() /
        (L"dlss5it-model-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    const auto path = folder / L"nvngx_dlssnr.dll";
    if (!fs::create_directory(folder)) throw std::runtime_error("Cannot create unique test directory");
    const auto inspect = [&] { (void)lens::ModelFile{path}; };
    try {
        expectFailure("model file", inspect);
        {
            std::ofstream fixture(path, std::ios::binary);
            fixture.exceptions(std::ios::failbit | std::ios::badbit);
            fixture << "Truncated model";
            fixture.close();
        }
        expectFailure("PE header", inspect);
        // Header-only fixtures exercise file inspection without loading code.
        IMAGE_DOS_HEADER dos{};
        dos.e_magic = IMAGE_DOS_SIGNATURE;
        dos.e_lfanew = sizeof(dos);
        IMAGE_NT_HEADERS64 pe{};
        pe.Signature = IMAGE_NT_SIGNATURE;
        pe.FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
        pe.FileHeader.Characteristics = IMAGE_FILE_DLL;
        pe.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
        const auto write = [&] {
            std::ofstream fixture(path, std::ios::binary);
            fixture.exceptions(std::ios::failbit | std::ios::badbit);
            fixture.write(reinterpret_cast<const char*>(&dos), sizeof(dos));
            fixture.write(reinterpret_cast<const char*>(&pe), sizeof(pe));
            fixture.close();
        };
        write();
        expectFailure("x64 PE DLL", inspect);
        pe.FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
        pe.FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE;
        write();
        expectFailure("x64 PE DLL", inspect);
        pe.FileHeader.Characteristics |= IMAGE_FILE_DLL;
        write();
        const auto first = lens::ModelFile(path).info();
        pe.FileHeader.TimeDateStamp++;
        write();
        const lens::ModelFile second(path);
        if (first.find("SHA-256 ") == std::string::npos || first == second.info())
            throw std::runtime_error("Expected distinct model fingerprints in the log");
        if (std::ofstream(path, std::ios::binary | std::ios::app))
            throw std::runtime_error("Model opened for writing during a session");
    } catch (...) {
        std::error_code ec;
        fs::remove(path, ec);
        fs::remove(folder, ec);
        throw;
    }
    fs::remove(path);
    fs::remove(folder);
    std::cout << "Model file checks passed for missing, invalid and distinct x64 files\n";
}

// The second network is known by the name of its weights. The fixture is a
// copy of this program with the resources of a model file, never executed.
void testFastNetwork() {
    using lens::ModelFile;
    const auto folder = fs::temp_directory_path() /
        std::format("dlss5it-weights-{}-{}", GetCurrentProcessId(), GetTickCount64());
    const auto path = folder / L"nvngx_dlssnr.dll";
    if (!fs::create_directory(folder)) throw std::runtime_error("Cannot create unique test directory");
    struct Cleanup {
        fs::path folder;
        ~Cleanup() { std::error_code ec; fs::remove_all(folder, ec); }
    } cleanup{folder};
    const auto require = [](bool ok, const char* text) { if (!ok) throw std::runtime_error(text); };
    const auto add = [&](const wchar_t* name) {
        std::array<BYTE, 64> weights{};
        const auto update = BeginUpdateResourceW(path.c_str(), FALSE);
        require(update && UpdateResourceW(update, RT_RCDATA, name, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US),
                                          weights.data(), DWORD(weights.size())) && EndUpdateResourceW(update, FALSE),
                "Cannot write the resource fixture");
    };
    require(!ModelFile::offersFast(path), "A missing file offers a network");
    std::ofstream(path) << "Not a program";
    require(!ModelFile::offersFast(path), "A text file offers a network");
    std::array<wchar_t, 32768> self{};
    require(GetModuleFileNameW(nullptr, self.data(), DWORD(self.size())) != 0, "Cannot find the test program");
    fs::copy_file(self.data(), path, fs::copy_options::overwrite_existing);
    {
        std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
        file.exceptions(std::ios::failbit | std::ios::badbit);
        IMAGE_DOS_HEADER dos{};
        file.read(reinterpret_cast<char*>(&dos), sizeof(dos));
        const auto at = dos.e_lfanew + offsetof(IMAGE_NT_HEADERS64, FileHeader.Characteristics);
        WORD flags = 0;
        file.seekg(at).read(reinterpret_cast<char*>(&flags), sizeof(flags));
        flags |= IMAGE_FILE_DLL;
        file.seekp(at).write(reinterpret_cast<const char*>(&flags), sizeof(flags));
    }
    add(L"WEIGHTS_HT"); // The full network alone, as in 310.8.0.0.
    require(!ModelFile::offersFast(path) && ModelFile(path).info().find("fast network") == std::string::npos,
            "The full network was taken for the fast one");
    add(L"WEIGHTS_CC_SMALL_FP8");
    const ModelFile open(path);
    require(ModelFile::offersFast(path) && open.info().find("x64 PE | fast network | Authenticode ") != std::string::npos,
            "The fast network of an open file was not found");
    std::cout << "Fast network found by its weights, absent from older, missing and foreign files\n";
}

void testGpuCopy() {
    using namespace lens;
    Gpu gpu(false);
    const auto image = makeScene(513, 257, 0);
    auto src = gpu.make(image.width, image.height, DXGI_FORMAT_R8G8B8A8_UNORM);
    auto dst = gpu.make(image.width, image.height, DXGI_FORMAT_R8G8B8A8_UNORM);
    expectFailure("size mismatch", [&] {
        gpu.upload(src.Get(), std::span<const uint8_t>(image.rgba).first(image.rgba.size() - 1));
    });
    gpu.upload(src.Get(), image.rgba);
    auto* cmd = gpu.begin();
    transition(cmd, src.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(cmd, dst.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    cmd->CopyResource(dst.Get(), src.Get());
    transition(cmd, src.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
    transition(cmd, dst.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
    const double ms = gpu.finish();
    if (gpu.read(dst.Get()) != image.rgba) throw std::runtime_error("D3D12 copy changed RGBA pixels");
    std::cout << gpu.info() << "\n513x257 exact copy, " << ms << " ms GPU\n";
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 1) {
            testAdapterSelection();
            testFgPolicy();
            testModelGuard();
            testFastNetwork();
        }
        else if (argc == 2 && std::string_view(argv[1]) == "--gpu") testGpuCopy();
        else throw std::invalid_argument("Usage: bench-tests [--gpu]");
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
