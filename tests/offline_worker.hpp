// CPU history and offline series only exist in the regression suite.
// Included inside Studio::Worker for tests of the T1-T4 reference paths.
    Picture src;
    std::string srcName;
    struct Record { std::vector<uint8_t> pixels; double ms; };
    std::deque<Record> history;
    size_t maxHistory = 1;

    Texture input, review, preview;
    float offlineGain = 1.f;
    Clock::time_point next{};

    void load(Image image, std::string name) {
        if (image.width < 64 || image.height < 64 || std::max(image.width,image.height)>8192 ||
            uint64_t(image.width)*image.height > 16777216)
            throw std::runtime_error("Choisir une image de 64 à 8192 px par côté et de 16 mégapixels maximum.");
        auto texture = prepare(gpu,image,log);
        src = std::make_shared<Image>(std::move(image));
        srcName = std::move(name);
        input = std::move(texture);
        maxHistory = std::clamp<size_t>((384ull << 20) / (size_t(src->width)*src->height*8), 1, 100);
        rewind();
    }

    void rewind() {
        history.clear();
        s = Status{};
        s.original = s.image = src;
        s.width = src->width;
        s.height = src->height;
        s.source = srcName;
        s.message = "Original";
        offlineGain = config.gain;
        log << "reset " << s.width << "x" << s.height << '\n';
    }

    void inspect(int index) {
        if (index && (index < s.oldest || index > s.latest)) return;
        s.step = index;
        if (!index) {
            s.image = src;
            s.ms = 0;
            offlineGain = config.gain;
            return;
        }
        const auto& r = history.at(size_t(index - s.oldest));
        resizeTexture(gpu,review,s.width,s.height,colorFormat);
        resizeTexture(gpu,preview,s.width,s.height,rgba);
        gpu.upload(review.Get(), r.pixels);
        if (config.gain == 1.f) {
            // Use the bench's half -> byte rounding for unmodified history.
            auto png = readFrame(gpu,review.Get()).png;
            for (size_t i = 3; i < png.rgba.size(); i += 4) png.rgba[i] = 255;
            s.image = std::make_shared<Image>(std::move(png));
        } else if (config.gain == 0.f) s.image = src;
        else {
            mixer.show(input.Get(),review.Get(),preview.Get(),config.gain,0.f);
            s.image = pixels(preview.Get());
        }
        s.ms = r.ms;
        offlineGain = config.gain;
    }

    void step() {
        if (!s.latest || different(used,config)) {
            const bool loop = s.loop;
            const int goal = s.goal;
            const bool run = s.running;
            rewind();
            s.running = run;
            s.loop = loop;
            s.goal = goal;
            used = config;
            log << std::format("series goal={} loop={} beta={} temporal={} gain={} intensity={} tone={} structure={} style={} mask={}\n",
                goal,loop,used.feedback,used.temporal,used.gain,used.model.intensity,used.model.tone,
                used.model.structure,used.model.style,used.model.mask);
        }
        ensure(s.width,s.height);
        // Initial model loading may have taken seconds. Prioritize a waiting
        // stop/reset request before submitting even the first evaluation.
        {
            std::scoped_lock lock(host.mutex_);
            if (host.quit_ || !host.requests_.empty()) return;
        }
        s.ms = nr->step(input.Get(), used.model, used.feedback, used.temporal, !s.latest);
        auto raw = readFrame(gpu,nr->output());
        if (history.size() >= maxHistory) history.pop_front();
        history.push_back({std::move(raw.half),s.ms});
        s.step = ++s.latest;
        s.oldest = s.latest - int(history.size()) + 1;
        if (config.gain == 1) {
            for (size_t i = 3; i < raw.png.rgba.size(); i += 4) raw.png.rgba[i] = 255;
            s.image = std::make_shared<Image>(std::move(raw.png));
            offlineGain = 1.f;
        } else inspect(s.step);
        s.vram = unsigned(gpu.memoryUsed() >> 20);
        s.message = s.loop ? "Boucle" : "Calcul";
        if (!s.loop && s.latest >= s.goal) {
            s.running = false;
            s.message = "Terminé";
            log << "completed steps=" << s.latest << '\n';
        }
        next = Clock::now() + std::chrono::milliseconds(1000 / std::clamp(config.hz,1,60));
    }

    void exportStep(const fs::path& path) {
        const auto& cfg=s.step ? used : config;
        const auto& model=cfg.model;
        const auto text=std::format(
            "{{\n  \"format\": \"DLSS5IT-1\", \"width\": {}, \"height\": {}, \"pass\": {},\n"
            "  \"gain\": {}, \"feedback\": {}, \"temporal\": {}, \"hz\": {},\n"
            "  \"intensity\": {}, \"tone\": {}, \"structure\": {}, \"style\": {}, \"mask\": {},\n"
            "  \"depth\": 0.5, \"motion\": \"zero\", \"gpu_ms\": {}\n}}\n",
            s.width,s.height,s.step,offlineGain,cfg.feedback,cfg.temporal,cfg.hz,
            model.intensity,model.tone,model.structure,model.style,model.mask,s.ms);
        auto json=path;
        json+=L".json";
        if (fs::exists(json)) throw std::runtime_error("Fichier de réglages déjà présent.");
        savePng(*s.image,path);
        auto f=CreateFileW(json.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (f==INVALID_HANDLE_VALUE) throw std::runtime_error("PNG enregistré, création du JSON impossible.");
        DWORD written=0;
        bool ok=WriteFile(f,text.data(),DWORD(text.size()),&written,nullptr) && written==text.size();
        if (!CloseHandle(f) || !ok) throw std::runtime_error("PNG enregistré, JSON incomplet.");
    }

    void offlineCommand(const Request& r) {
        switch (r.task) {
        case Task::Load: {
                const auto name=r.file.filename().u8string();
                load(loadPng(r.file),{reinterpret_cast<const char*>(name.data()),name.size()});
            }
            break;
        case Task::Demo:
            load(makeScene(512,512,r.number),std::array{"Mire","Lac","Canal"}.at(r.number));
            break;
        case Task::Reset:
            rewind();
            break;
        case Task::Review:
            s.running = false;
            s.loop = false;
            inspect(r.number);
            s.message = "Inspection";
            break;
        case Task::Stop:
            s.running = s.loop = false;
            s.message = "En pause";
            log << "stopped steps=" << s.latest << '\n';
            break;
        case Task::Step:
        case Task::Loop:
        case Task::Restart:
        case Task::Run:
            if (r.task == Task::Restart || (r.task == Task::Run && s.latest >= config.count)
                || different(used,config)) rewind();
            s.running = true;
            s.loop = r.task == Task::Loop;
            s.goal = r.task == Task::Step ? s.latest+1 : config.count;
            next = {};
            break;
        case Task::Export:
            if (!s.image) throw std::runtime_error("Pas d’image à exporter.");
            exportStep(r.file);
            s.message = "PNG et réglages enregistrés";
            log << "export step=" << s.step << " gain=" << offlineGain << '\n';
            break;
        default: break;
        }
    }
