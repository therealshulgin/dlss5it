#include "gpu.hpp"
#include "image.hpp"
#include "model_file.hpp"

#include <filesystem>
#include <fstream>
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
            fixture << "Not the approved model";
            fixture.close();
        }
        expectFailure("SHA-256", inspect);
    } catch (...) {
        std::error_code ec;
        fs::remove(path, ec);
        fs::remove(folder, ec);
        throw;
    }
    fs::remove(path);
    fs::remove(folder);
    std::cout << "Missing model and wrong SHA-256 rejected\n";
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
        if (argc == 1) testModelGuard();
        else if (argc == 2 && std::string_view(argv[1]) == "--gpu") testGpuCopy();
        else throw std::invalid_argument("Usage: bench-tests [--gpu]");
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
