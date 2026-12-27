#include "studio.hpp"
#include "explorer.hpp"

#include <objbase.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {
using namespace lens;
using namespace std::chrono_literals;

void require(bool ok, std::string_view reason) {
    if (!ok) throw std::runtime_error(std::string(reason));
}

// The worker publishes immutable image snapshots under its lock. Never read a
// step from one snapshot and compare a picture obtained from a later one.
Status awaitState(Studio& studio, std::string_view action, auto ready, bool allowError = false) {
    const auto deadline = std::chrono::steady_clock::now() + 60s;
    for (;;) {
        const auto s = studio.state();
        if (!allowError && !s.error.empty())
            throw std::runtime_error(std::format("{} failed: {}", action, s.error));
        if (ready(s)) return s;
        if (std::chrono::steady_clock::now() >= deadline)
            throw std::runtime_error(std::format(
                "{} timed out: step={} latest={} busy={} running={} loop={} message={} error={}",
                action, s.step, s.latest, s.busy, s.running, s.loop, s.message, s.error));
        std::this_thread::sleep_for(3ms);
    }
}

bool idle(const Status& s) { return !s.busy && !s.running && s.image && !s.live; }

void checkRgb(const Image& actual, const Image& expected, std::string_view stage) {
    require(actual.width == expected.width && actual.height == expected.height &&
            actual.rgba.size() == expected.rgba.size() && !actual.rgba.empty(), "Image size mismatch");
    // The display texture is opaque. Only RGB belongs to the NR comparison.
    unsigned worst = 0;
    size_t different = 0;
    for (size_t p = 0; p < actual.rgba.size(); p += 4) {
        for (size_t c = p; c < p + 3; ++c) {
            const auto d = static_cast<unsigned>(std::abs(int(actual.rgba[c]) - int(expected.rgba[c])));
            worst = std::max(worst, d);
            different += d != 0;
        }
    }
    if (different) throw std::runtime_error(std::format(
        "{}: {} RGB components differ, max delta={} on 255", stage, different, worst));
}

Status reset(Studio& studio, const Settings& settings) {
    studio.update(settings, {});
    studio.send({Task::Reset});
    auto s = awaitState(studio, "reset", [](const Status& v) {
        return idle(v) && v.step == 0 && v.latest == 0 && v.original && v.error.empty();
    }, true);
    checkRgb(*s.image, *s.original, "reset");
    return s;
}

Status runSeries(Studio& studio, const Settings& config) {
    // Observe zero before Run. This also separates consecutive runs that have
    // the same goal (and even the same image, for T1).
    reset(studio, config);
    studio.send({Task::Run});
    awaitState(studio, "run start", [](const Status& s) { return s.running || s.latest > 0; });
    const auto done = awaitState(studio, "run completion", [](const Status& s) {
        return idle(s) && s.latest > 0;
    });
    require(done.latest == config.count && done.step == config.count, "Unexpected pass count");
    std::cout << std::format("beta={} temporal={} passes={} oldest={} vram={}\n",
                             config.feedback, config.temporal, done.latest, done.oldest, done.vram);
    return done;
}

void exportGains(Studio& studio, Settings config, const fs::path& root, const fs::path& reference) {
    // Reuse the same T2 pass for all three exports. Gain affects display only.
    const auto folder = root / "runs" / std::format("studio-gain-{}-{}", GetCurrentProcessId(), GetTickCount64());
    require(fs::create_directories(folder), "Gain output directory already exists");
    std::ofstream report(folder / "verification.log");
    report.exceptions(std::ios::failbit | std::ios::badbit);
    const auto t2 = studio.state();
    const auto baseline = reference.empty() ? *t2.image : loadPng(reference / "T2" / "pass-010.png");
    const auto review = [&](int pass) {
        require(studio.state().step != pass, "Expected distinct review step for export synchronization");
        studio.send({Task::Review, pass});
        return awaitState(studio, "gain review", [&](const Status& v) {
            return idle(v) && v.latest == 10 && v.step == pass;
        });
    };
    review(9);
    for (int gain : {0, 1, 2}) {
        config.gain = static_cast<float>(gain);
        studio.update(config, {});
        const auto displayed = review(10);
        const auto name = std::format("canal-T2-pass-010-external-gain-{}.png", gain);
        const auto path = folder / name;
        require(!fs::exists(path), "Refusing to overwrite gain output");
        studio.send({Task::Export, 0, path});
        review(9); // FIFO barrier: WIC must have committed and closed the PNG.
        const auto png = loadPng(path);
        std::ifstream sidecar(folder/(name+".json"));
        const std::string json(std::istreambuf_iterator<char>{sidecar},{});
        require(json.find(std::format("\"gain\": {},",gain))!=std::string::npos &&
                json.find("\"pass\": 10,")!=std::string::npos &&
                json.find("\"feedback\": 1,")!=std::string::npos,"Invalid export settings");
        checkRgb(png, *displayed.image, name);
        if (gain == 0) checkRgb(png, *t2.original, "gain 0 vs source");
        if (gain == 1) checkRgb(png, baseline, "gain 1 vs unamplified T2");
        if (gain == 2) {
            size_t changed = 0;
            require(png.rgba.size() == baseline.rgba.size(), "Unexpected gain output dimensions");
            for (size_t c = 0; c < png.rgba.size(); ++c)
                if (c % 4 != 3 && png.rgba[c] != baseline.rgba[c]) ++changed;
            require(changed > 0, "Gain 2 had no RGB effect");
            report << "RGB components changed vs gain 1: " << changed << '\n';
        }
        report << name << " OK " << (gain == 0 ? "RGB = source" : gain == 1 ? "RGB = T2" : "RGB differs from T2")
               << std::endl;
    }
    std::cout << "Gain 0, 1, 2 exports verified in " << folder.filename().string() << '\n';
}

void referenceTests(Studio& studio, Settings config, const fs::path& root, const fs::path& reference) {
    const bool comparePng = !reference.empty();
    if (comparePng) {
        const auto initial = studio.state();
        checkRgb(*initial.original, loadPng(reference / "source.png"), "reference input");
    } else {
        std::cout << "No reference directory, checking repetition and reset invariants only\n";
    }
    Picture first;
    for (int id = 1; id <= 4; ++id) {
        const auto name = std::format("T{}", id);
        config.temporal = id >= 3;
        config.feedback = id % 2 == 0 ? 1.f : 0.f;
        const auto done = runSeries(studio, config);
        require(done.oldest <= 1, "Short series lost its first frame");
        for (int k = 1; k <= config.count; ++k) {
            require(studio.state().step != k, "Review must move to a distinct step");
            studio.send({Task::Review, k});
            const auto s = awaitState(studio, "review", [&](const Status& v) {
                return idle(v) && v.latest == config.count && v.step == k;
            });
            const auto label = std::format("{} pass {}", name, k);
            if (!first) first = s.image;
            if (k == 1 || id == 1) checkRgb(*s.image, *first, label);
            if (comparePng) {
                auto expected = loadPng(reference / name / std::format("pass-{:03}.png", k));
                checkRgb(*s.image, expected, label);
            }
        }
        if (id == 2) {
            require(*done.image != *first, "Feedback made no change after ten steps");
            exportGains(studio, config, root, reference);
        }
        std::cout << name << " checks passed\n";
    }
}

void loopAndRecovery(Studio& studio, const Settings& config) {
    reset(studio, config);
    studio.send({Task::Loop});
    awaitState(studio, "loop", [](const Status& s) {
        return s.loop && s.running && s.latest >= 3;
    });
    studio.send({Task::Stop});
    const auto stopped = awaitState(studio, "stop", [](const Status& s) {
        return idle(s) && s.step == s.latest && s.latest >= 3;
    });
    std::this_thread::sleep_for(150ms); // Allow several scheduled ticks at 60 Hz.
    const auto paused = studio.state();
    require(idle(paused) && paused.step == stopped.step && paused.latest == stopped.latest,
            "Worker kept generating after stop");

    studio.send({Task::Step});
    awaitState(studio, "manual step", [&](const Status& s) {
        return idle(s) && s.latest == stopped.latest + 1 && s.step == s.latest;
    });
    const auto missing = fs::temp_directory_path() / std::format(
        "dlss5it-missing-{}-{}", GetCurrentProcessId(), GetTickCount64());
    require(!fs::exists(missing), "Expected an absent export parent");
    studio.send({Task::Export, 0, missing / "unwritable.png"});
    const auto failed = awaitState(studio, "expected export failure", [](const Status& s) {
        return !s.busy && !s.error.empty();
    }, true);
    require(!fs::exists(missing), "Invalid export created output");
    std::cout << "Expected export failure: " << failed.error << '\n';
    const auto original = reset(studio, config);
    studio.send({Task::Step});
    const auto recovered = awaitState(studio, "restart after export failure", [](const Status& s) {
        return idle(s) && s.latest == 1 && s.step == 1;
    });
    checkRgb(*recovered.original, *original.image, "source after recovery");
    require(*recovered.image != *original.image, "No NR result after recovery");
}

void explorerTest(Studio& studio, Settings config, const fs::path& root) {
    // The previous run has 100 ordinary passes in the FP16 history.
    Gallery expected{};
    const auto full=studio.state();
    require(full.latest==100 && full.oldest==1,"Missing full reference series");
    expected[0]=full.original;
    for (size_t i=0;i<defaultStages.size();++i) {
        const int pass=defaultStages[i];
        studio.send({Task::Review,pass});
        expected[i+1]=awaitState(studio,"review reference",[&](const Status& s) {
            return idle(s) && s.step==pass;
        }).image;
    }
    config.gain=2.f; // External display gain must never reach the gallery.
    reset(studio,config);
    studio.send(Task::Explore);
    const auto completed=awaitState(studio,"explore",[](const Status& s) {
        return idle(s) && s.exploring && s.latest==100;
    });
    const auto compare=[&](const Status& s) {
        require(s.stages==defaultStages && s.step==100 && s.goal==100,"Incorrect explorer stages");
        for (size_t i=0;i<s.gallery.size();++i) {
            require(bool(s.gallery[i]),"Missing checkpoint");
            checkRgb(*s.gallery[i],*expected[i],std::format("gallery frame {}",i));
        }
    };
    compare(completed);
    const auto folder=root/"runs"/std::format("explorer-{}-{}",GetCurrentProcessId(),GetTickCount64());
    require(fs::create_directories(folder),"Unexpected existing output");
    config.model.style=2;
    config.feedback=.25f;
    config.temporal=true;
    config.gain=.75f;
    studio.update(config,{});
    studio.send({Task::ExportGallery,0,folder/"canal.png"});
    awaitState(studio,"export gallery",[](const Status& s) { return s.message=="Planche et recette enregistrées"; });
    studio.send({Task::Replay,0,folder/"canal.png.json"});
    const auto replay=awaitState(studio,"replay",[](const Status& s) { return s.replay && idle(s); });
    require(replay.replay->feedback==1 && !replay.replay->temporal,"Recipe was mutated after the run");
    compare(replay);
    std::cout<<"Explorer 0/1/3/10/20/100 and replay match full history RGB in "<<folder.filename().string()<<'\n';
    reset(studio,config);
    Request custom{Task::Explore};
    custom.stages={1,2,4,6,9};
    studio.send(custom);
    const auto shortened=awaitState(studio,"custom stages",[](const Status& s) { return s.exploring && idle(s); });
    require(shortened.latest==9 && shortened.stages==custom.stages && shortened.gallery.back(),"Custom checkpoints");
    studio.send(Task::Explore);
    awaitState(studio,"restart",[](const Status& s) { return s.running && s.latest>=3; });
    studio.send(Task::Stop);
    const auto partial=awaitState(studio,"stop explorer",[](const Status& s) { return idle(s); });
    require(partial.exploring && partial.gallery[2] && !partial.gallery.back(),"Interrupted gallery");
    studio.send(Task::Step);
    awaitState(studio,"leave explorer",[](const Status& s) { return idle(s) && !s.exploring && s.step==1; });
    std::cout<<"Custom stages, stop and return to normal series verified\n";
}

void exercise(const fs::path& root, const fs::path& model, const fs::path& reference) {
    Settings settings;
    settings.count = 10;
    settings.hz = 60;
    settings.split = 0.f;
    settings.gain = 1.f;
    Studio studio(root, model);
    studio.update(settings, {});
    const auto initial = awaitState(studio, "load canal", [](const Status& s) {
        return idle(s) && s.original && s.step == 0 && s.latest == 0;
    });
    checkRgb(*initial.original, makeScene(512, 512, 2), "canal fixture");
    referenceTests(studio, settings, root, reference);
    for (auto [count, beta] : {std::pair{20, 0.5f}, std::pair{50, 0.9f}, std::pair{100, 1.f}}) {
        settings.count = count;
        settings.feedback = beta;
        runSeries(studio, settings);
    }
    explorerTest(studio,settings,root);
    loopAndRecovery(studio, settings);
    const auto visible=studio.state();
    studio.simulateDeviceLoss();
    const auto lost=awaitState(studio,"device error",[](const Status& s) { return s.deviceLost; },true);
    require(!lost.running && !lost.live && !lost.error.empty(),"A failed device must stop all work");
    studio.send(Task::Reinitialize);
    const auto clean=awaitState(studio,"recreate device",[](const Status& s) {
        return !s.deviceLost && s.original && idle(s) && !s.step;
    },true);
    checkRgb(*clean.original,*visible.original,"device recovery source");
    studio.send(Task::Step);
    const auto first=awaitState(studio,"re-run",[](const Status& s) { return idle(s) && s.step==1; });
    checkRgb(*first.image,*visible.image,"re-created NR output");
    std::cout<<"Simulated device loss, source recovery and first pass verified\n";
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 3 && argc != 4) {
        std::cerr << "studio-tests ROOT MODEL_DLL [J2_CANAL_DIRECTORY]\n";
        return 2;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        std::cerr << "COM initialization failed\n";
        return 1;
    }
    int result = 0;
    try {
        const auto root = std::filesystem::absolute(argv[1]);
        auto reference = root / "runs" / "j2-canal";
        if (argc == 4) reference = std::filesystem::absolute(argv[3]);
        else if (!std::filesystem::exists(reference)) reference.clear();
        exercise(root, std::filesystem::absolute(argv[2]), reference);
        std::cout << "Studio tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        result = 1;
    }
    CoUninitialize();
    return result;
}
