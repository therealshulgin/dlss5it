// Use only the companion D3D11 test window launched with --peer-fixture.
// No window titles or pixels from the user's desktop are written to the log.
struct PeerSmoke {
    std::ofstream log;
    ULONGLONG start=GetTickCount64();
    HWND peer=nullptr;
    unsigned stage=0;
    uint64_t processed=0;
    explicit PeerSmoke(Panel& p): log(p.root/"local/ui-test.log") {
        log<<std::unitbuf<<"Peer test "<<GetCurrentProcessId()<<'\n';
        p.direct=true;
    }
    void poll(Panel& p) {
        const auto& s=p.state;
        if (GetTickCount64()-start>20000)
            throw std::runtime_error(std::format("Peer test timeout at stage {}",stage));
        if (!peer) {
            if (!FindWindowW(L"DLSS5IT.PeerFixture",L"DLSS5IT test game")) return;
            for (const auto& candidate:WindowSource::list()) {
                wchar_t name[128]{};
                GetClassNameW(candidate.handle,name,128);
                if (wcscmp(name,L"DLSS5IT.PeerFixture") || candidate.process==GetCurrentProcessId()) continue;
                if (!p.selectWindow(candidate.handle)) continue;
                peer=candidate.handle;
                p.settings.effect=false;
                p.startLens();
                log<<"Selected external game fixture\n";
                return;
            }
            return;
        }
        if (!IsWindow(peer)) {
            if (stage<4) throw std::runtime_error(std::format("Peer closed at stage {}",stage));
            if (!p.lens.active() && !IsWindowVisible(p.lens.handle()) && !s.live) {
                log<<"PASS\n";
                p.close=true;
            }
            return;
        }
        if (!p.warning.empty()) throw std::runtime_error(p.warning);
        if (!s.error.empty()) throw std::runtime_error(s.error);
        if (!p.lens.current(s) || !s.image || !IsWindowVisible(p.lens.handle())) return;
        RECT actual{}, expected{};
        if (!GetWindowRect(peer,&expected) || !GetWindowRect(p.lens.handle(),&actual)
           || !EqualRect(&expected,&actual)) return;
        if (stage==3) {
            if (s.livePasses==10 && !s.passesDone && s.frames>=processed+3) {
                log<<"Multipass OK, GPU "<<s.ms<<" ms\n";
                ++stage;
            }
            return;
        }
        if (stage>2) return;
        const RECT boxes[]={{50,50,610,370},{94,104,654,424},{120,135,633,468}};
        if (!EqualRect(&expected,&boxes[stage])) return;
        const auto& image=*s.image;
        if (image.width!=unsigned(actual.right-actual.left) || image.height!=unsigned(actual.bottom-actual.top)) return;
        const auto* rgb=&image.rgba[4*((image.height/2)*image.width+image.width/2)];
        if (rgb[0]!=36 || rgb[1]!=96 || rgb[2]!=180) return;
        log<<"D3D11 source at "<<actual.left<<','<<actual.top<<" "<<image.width<<'x'<<image.height
           <<" exact center RGB\n";
        if (++stage==3) {
            processed=s.frames;
            p.settings.livePasses=10;
            p.settings.effect=true;
        }
    }
};
