// Inside Studio::Worker for validation builds only. An explicit request reads
// two small, co-located RGB patches after the matching Present. Nothing on disk.
    void checkProbe(ID3D12Resource* raw, ID3D12Resource* displayed) {
        RECT region{};
        {
            std::scoped_lock lock(host.mutex_);
            if (IsRectEmpty(&host.sample_)) return;
            region=host.sample_;
        }
        RECT clipped{};
        if (!IntersectRect(&clipped,&region,&port.rect) || !EqualRect(&region,&clipped))
            throw std::runtime_error("Probe outside test lens");
        const auto w=unsigned(region.right-region.left), h=unsigned(region.bottom-region.top);
        if (!w || !h || w>512 || h>512) throw std::runtime_error("Test probe size limit");
        const UINT x=UINT(region.left-port.rect.left),y=UINT(region.top-port.rect.top);
        const D3D12_BOX box{x,y,0,x+w,y+h,1};
        auto read=[&](ID3D12Resource* src) {
            auto patch=gpu.make(w,h,src->GetDesc().Format);
            D3D12_TEXTURE_COPY_LOCATION a{},b{};
            a.pResource=src;
            b.pResource=patch.Get();
            a.Type=b.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            auto* cmd=gpu.begin();
            constexpr auto from=D3D12_RESOURCE_STATE_COPY_SOURCE, to=D3D12_RESOURCE_STATE_COPY_DEST;
            constexpr auto idle=D3D12_RESOURCE_STATE_COMMON;
            transition(cmd,src,idle,from);
            transition(cmd,patch.Get(),idle,to);
            cmd->CopyTextureRegion(&b,0,0,0,&a,&box);
            transition(cmd,patch.Get(),to,idle);
            transition(cmd,src,from,idle);
            gpu.finish();
            return gpu.read(patch.Get());
        };
        auto result=std::make_shared<TestProbe>();
        result->features=(config.optical ? 1u : 0u) | (config.stabilize ? 2u : 0u) | (config.protectHud ? 4u : 0u);
        result->hasVectors=s.hasVectors;
        result->stabilized=s.stabilized;
        result->screen=region;
        result->passes=s.livePasses;
        result->split=config.compareLive ? config.split : 0;
        result->frame=s.frames;
        result->width=w;
        result->height=h;
        result->original=read(raw);
        result->displayed=read(displayed);
        for (size_t i=0;i<result->original.size();i+=4)
            std::swap(result->original[i],result->original[i+2]);
        std::scoped_lock lock(host.mutex_);
        if (EqualRect(&host.sample_,&region)) {
            host.probe_=std::move(result);
            host.sample_={};
        }
    }
