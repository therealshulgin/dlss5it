#include "nr.hpp"
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace fs = std::filesystem;
using namespace lens;

namespace {
struct Options {
    fs::path out, input, model;
    unsigned scene = 1;
    bool debug = false;
};

Options parse(int argc, wchar_t** argv) {
    Options opts;
    bool generated = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view arg = argv[i];
        if (arg == L"--debug") { opts.debug = true; continue; }
        if (++i >= argc) throw std::invalid_argument("Missing value after option");
        const std::wstring_view value = argv[i];
        if (arg == L"--out") opts.out = value;
        else if (arg == L"--input") opts.input = value;
        else if (arg == L"--model") opts.model = value;
        else if (arg == L"--scene") {
            generated = true;
            if (value == L"chart") opts.scene = 0;
            else if (value == L"lake") opts.scene = 1;
            else if (value == L"canal") opts.scene = 2;
            else throw std::invalid_argument("Unknown scene");
        } else throw std::invalid_argument("Unknown option");
    }
    if (opts.out.empty()) throw std::invalid_argument("--out must name a new directory");
    if (generated && !opts.input.empty()) throw std::invalid_argument("Choose --scene or --input");
    opts.out = fs::absolute(opts.out);
    return opts;
}

struct ComApartment {
    ComApartment() {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) throw std::runtime_error("COM init failed");
    }
    ~ComApartment() { CoUninitialize(); }
};

void run(const Options& o, std::ostream& log) {
    ComApartment apartment;
    log << "DLSS5IT J1 | MSVC " << _MSC_FULL_VER << " | Windows SDK " << WIN_SDK_VERSION << '\n';
    std::optional<ModelFile> file;
    if (!o.model.empty()) {
#ifndef LENS_NGX
        throw std::runtime_error("NGX backend was not compiled");
#else
        file.emplace(o.model);
        log << file->info() << '\n';
#endif
    }
    Gpu gpu(o.debug);
    log << gpu.info() << "\nDXGI local bytes=" << gpu.memoryUsed() << " budget=" << gpu.memoryBudget() << '\n';
    const auto src = o.input.empty() ? makeScene(512, 512, o.scene) : loadPng(o.input);
    log << "source=" << src.width << 'x' << src.height << " SDR RGBA8 -> RGBA16F\n";
    savePng(src, o.out / "source.png");
    if (loadPng(o.out / "source.png") != src) throw std::runtime_error("PNG round-trip error");
    auto color = prepare(gpu, src, log);
    auto control = readFrame(gpu, color.Get());
    if (control.png != src) throw std::runtime_error("RGBA16F conversion changed pixels");
    log << "Control: all decoded RGBA8 pixels preserved\n";
    savePng(control.png, o.out / "control.png");
    if (!file) {
        log << "CONTROL ONLY: no model loaded\n";
        return;
    }
#ifdef LENS_NGX
    runModel(gpu, *file, o.out, color.Get(), control, log);
    log << "DXGI local bytes after release=" << gpu.memoryUsed() << '\n';
#endif
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 1 || (argc == 2 && std::wstring_view(argv[1]) == L"--help")) {
        std::cout << "lens-bench --out NEW_DIR [--scene chart|lake|canal | --input FILE.png]\n"
                  << "           [--debug] [--model PATH_TO_nvngx_dlssnr.dll]\n"
                  << "Default: controls only. --model explicitly opts into the pinned modified RTX 40 DLL.\n";
        return argc == 1 ? 2 : 0;
    }
    std::ofstream log;
    try {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        auto opts = parse(argc, argv);
        if (!fs::create_directories(opts.out)) throw std::runtime_error("Output directory already exists");
        log.open(opts.out / "run.log");
        if (!log) throw std::runtime_error("Cannot open run.log");
        log << std::unitbuf;
        run(opts, log);
        log << "Completed\n";
        if (!log) throw std::runtime_error("Failed to write run.log");
        std::wcout << L"OK: " << opts.out << L'\n';
        return 0;
    } catch (const std::exception& e) {
        if (log.is_open()) log << "ERROR: " << e.what() << '\n';
        std::cerr << "ERROR: " << e.what() << '\n';
        return 1;
    }
}
