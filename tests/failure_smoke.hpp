// Check the production model validator at the first user request. A missing
// or incompatible file may not turn into a successful frame or a visible lens.
struct FailureSmoke {
    std::ofstream log;
    ULONGLONG start=GetTickCount64();
    unsigned phase=0;
    bool wrong;
    FailureSmoke(Panel& p,bool variant) : log(p.root/"local/ui-test.log"),wrong(variant) {
        log<<std::unitbuf<<"Model failure test "<<GetCurrentProcessId()<<" variant="<<wrong<<'\n';
    }
    void poll(Panel& p) {
        const auto& s=p.state;
        if (GetTickCount64()-start>20000) throw std::runtime_error("Expected DLL rejection timed out");
        if (phase==0 && s.original && !s.busy) {
            log<<"Started without inference\n";
            p.request(Task::Step);
            ++phase;
        } else if (phase==1 && !s.error.empty()) {
            if (s.live || s.running || s.step || !s.original || s.original!=s.image)
                throw std::runtime_error("Unexpected result on model error");
            const auto signature=wrong ? "Missing export: NVSDK_NGX_D3D12_CreateFeature"
                                       : "Cannot resolve model file";
            if (s.error.find(signature)==std::string::npos) throw std::runtime_error(s.error);
            log<<"Rejected before inference: "<<s.error<<'\n';
            p.request({Task::Demo,0});
            ++phase;
        } else if (phase==2 && s.source=="Mire" && s.error.empty()) {
            if (p.lens.active() || IsWindowVisible(p.lens.handle())) throw std::runtime_error("Lens visible");
            log<<"Panel recovered, original accessible\nOK\n";
            p.close=true;
        }
    }
};
