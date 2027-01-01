#include "nr.hpp"
#include <fstream>
#include <cmath>
#include <charconv>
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
    Experiment experiment;
};

template<class T>
T parseNumber(std::wstring_view value, T low, T high) {
    std::string text;
    for (const wchar_t c : value) {
        if (c > 127) throw std::invalid_argument("Use ASCII numbers with a decimal point");
        text.push_back(static_cast<char>(c));
    }
    T result{};
    const auto end = text.data() + text.size();
    auto [p, ec] = std::from_chars(text.data(), end, result);
    if (ec != std::errc{} || p != end || !std::isfinite(result) || result < low || result > high)
        throw std::invalid_argument("Invalid or out-of-range value: " + text);
    return result;
}

Options parse(int argc, wchar_t** argv) {
    Options opts;
    bool generated = false;
    bool custom = false;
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
        } else {
            auto& e = opts.experiment;
            custom = true;
            if (arg == L"--passes") e.passes = parseNumber(value, 1u, 100u);
            else if (arg == L"--series" && value == L"all") e.series = 0;
            else if (arg == L"--series") {
                if (value.size() != 2 || value[0] != L'T' || value[1] < L'1' || value[1] > L'4')
                    throw std::invalid_argument("Unknown series. Choose all, T1, T2, T3 or T4");
                e.series = value[1] - L'0';
            }
            else if (arg == L"--intensity") e.intensity = parseNumber(value, -10.f, 10.f);
            else if (arg == L"--tone") e.tone = parseNumber(value, -10.f, 10.f);
            else if (arg == L"--structure") e.structure = parseNumber(value, -10.f, 10.f);
            else if (arg == L"--style") e.style = parseNumber(value, 0, 2);
            else if (arg == L"--mask") e.mask = parseNumber(value, 0, 1);
            else if (arg == L"--fast") e.fast = parseNumber(value, 0, 1) != 0;
            else throw std::invalid_argument("Unknown option");
        }
    }
    if (custom && (!opts.experiment.passes || opts.model.empty()))
        throw std::invalid_argument("Experiments require --model and --passes");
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
    log << "DLSS5IT " DLSS5IT_VERSION " | MSVC " << _MSC_FULL_VER << " | Windows SDK " << WIN_SDK_VERSION << '\n';
    std::optional<ModelFile> file;
    if (!o.model.empty()) {
#ifndef LENS_NGX
        throw std::runtime_error("NGX backend was not compiled");
#else
        file.emplace(o.model);
        log << file->info() << '\n';
        // The runtime would run the full network and still report success.
        if (o.experiment.fast && !ModelFile::offersFast(file->path()))
            throw std::runtime_error("This model file has no fast network");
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
    runModel(gpu, *file, o.out, color.Get(), control, log, o.experiment);
    log << "DXGI local bytes after release=" << gpu.memoryUsed() << '\n';
#endif
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 1 || (argc == 2 && std::wstring_view(argv[1]) == L"--help")) {
        std::cout << "DLSS5IT " DLSS5IT_VERSION "\n"
                  << "lens-bench --out NEW_DIR [--scene chart|lake|canal | --input FILE.png]\n"
                  << "           [--debug] [--model PATH_TO_nvngx_dlssnr.dll]\n"
                  << "           [--passes 1..100 [--series all|T1|T2|T3|T4] [--style 0..2] [--mask 0|1] [--fast 0|1]\n"
                  << "            [--intensity N] [--tone N] [--structure N]] (strengths -10..10)\n"
                  << "Default: controls only. --model loads your local x64 NGX model DLL.\n";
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
