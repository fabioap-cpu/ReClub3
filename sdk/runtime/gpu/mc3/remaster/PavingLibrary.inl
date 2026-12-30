// The PC material library is generated once on the direct queue. No XBE
// texture data is copied into these arrays. Each slice has its own metre
// scale, height field, normal map and complete chain down to one texel.
bool D3D12Backend::PreparePaving() {
    if (pavingTried_) return pavingReady_;
    pavingTried_ = true;
    using namespace mc3pc::lighting;
    // Keep the layer order in sync with PavingBake and MC3_PROFILE 4-6,13.
    static constexpr float scale[] = {8.f,4.f,5.f,3.f,4.f};
    static constexpr float relief[] = {.024f,.016f,.016f,.014f,.048f};
    static_assert(std::size(scale) == std::size(relief));
    static constexpr UINT layers = UINT(std::size(scale));
    const DXGI_FORMAT formats[2]{DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8_UNORM};
    auto* albedo = LightingPipeline(PavingBase, formats[0]);
    auto* normal = LightingPipeline(PavingNormal, formats[1]);
    ID3D12PipelineState* down[2]{LightingPipeline(PavingLevel, formats[0]),
                                LightingPipeline(PavingLevel, formats[1])};
    if (!albedo || !normal || !down[0] || !down[1]) return false;
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    ComPtr<ID3D12Resource> maps[2];
    const auto state = D3D12_RESOURCE_STATE_RENDER_TARGET;
    for (; pavingSize_>=1024; pavingSize_ >>= 1) {
        bool ok = true;
        pavingLevels_ = std::bit_width(pavingSize_);
        for (int j=0; j<2; ++j) {
            auto d = Texture2DDesc(formats[j],pavingSize_,pavingSize_);
            d.DepthOrArraySize = UINT16(layers);
            d.MipLevels = UINT16(pavingLevels_);
            d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            D3D12_FEATURE_DATA_FORMAT_SUPPORT usage{formats[j]};
            if (FAILED(dev_->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT,&usage,sizeof(usage))) ||
                !(usage.Support1 & D3D12_FORMAT_SUPPORT1_RENDER_TARGET) ||
                FAILED(dev_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,
                                                      IID_PPV_ARGS(&maps[j])))) {
                ok = false;
                break;
            }
        }
        if (ok) break;
        maps[0].Reset();
        maps[1].Reset();
    }
    if (!maps[0] || !maps[1]) return false;

    // The subresource barriers allow the downsample pass to read mip N
    // while drawing mip N+1 of the very same resource.
    auto sample = [&](int kind, UINT layer, UINT level, bool valid) {
        UINT slot=AllocSrvSlots(5);
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};
        d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.Format = formats[kind];
        d.Texture2DArray.MostDetailedMip = level;
        d.Texture2DArray.MipLevels = 1;
        d.Texture2DArray.FirstArraySlice = layer;
        d.Texture2DArray.ArraySize = 1;
        dev_->CreateShaderResourceView(valid ? maps[kind].Get() : nullptr,&d,Cpu(srv_heap_.Get(),slot,srv_inc_));
        return slot;
    };
    cl_->SetGraphicsRootSignature(lightingRoot_.Get());
    for (UINT layer=0; layer<layers; ++layer) {
        for (int kind=0; kind<2; ++kind) {
            for (UINT level=0; level<pavingLevels_; ++level) {
                const UINT size = pavingSize_ >> level;
                UINT view;
                ID3D12PipelineState* pipeline;
                if (level) {
                    view = sample(kind,layer,level-1,true);
                    pipeline = down[kind];
                } else {
                    view = sample(0,layer,0,kind==1);
                    pipeline = kind ? normal : albedo;
                }
                struct Settings { uint32_t layer, dimension; float metres, height; };
                Settings params{layer,level ? size*2 : size,scale[layer],relief[layer]};
                Alloc cb = Upload(256,256);
                std::memcpy(cb.cpu, &params, sizeof(params));
                const UINT index = layer*pavingLevels_+level;
                const auto rtv = Cpu(rtv_heap_.Get(), kLightBase+LightMapCount, rtv_inc_);
                D3D12_RENDER_TARGET_VIEW_DESC desc{};
                desc.Format = formats[kind];
                desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
                desc.Texture2DArray.MipSlice = level;
                desc.Texture2DArray.FirstArraySlice = layer;
                desc.Texture2DArray.ArraySize = 1;
                // OMSetRenderTargets copies the CPU-only RTV descriptor.
                dev_->CreateRenderTargetView(maps[kind].Get(), &desc, rtv);
                SetBlitTarget(rtv,size,size);
                DrawFullScreen(pipeline,cb.gpu,view);
                cl_->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
                D3D12_RESOURCE_BARRIER barrier{};
                barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                barrier.Transition = {maps[kind].Get(),index,state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
                cl_->ResourceBarrier(1,&barrier);
            }
        }
    }
    cl_->SetGraphicsRootSignature(root_.Get());
    binds_ = {};
    for (int j=0; j<2; ++j) {
        paving_[j] = std::move(maps[j]);
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};
        d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.Format = formats[j];
        d.Texture2DArray.MipLevels = pavingLevels_;
        d.Texture2DArray.ArraySize = layers;
        dev_->CreateShaderResourceView(paving_[j].Get(),&d,Cpu(srv_heap_.Get(),kSrvCount+j,srv_inc_));
    }
    if (audit_.enabled) {
        ++audit_.count.pavingBuilds;
        audit_.count.pavingSize = pavingSize_;
        audit_.count.pavingMips = pavingLevels_;
    }
    LOGR("MC3 PC: procedural paving and turf 5 x %u x %u, %u mips, paired material and normals",
         pavingSize_,pavingSize_,pavingLevels_);
    pavingReady_ = true;
    return true;
}

bool D3D12Backend::BindSurfaceMaps(DrawTextures& stages) {
    constexpr auto format=DXGI_FORMAT_R8G8B8A8_UNORM;
    const auto identity=stages.materialImages[0];
    const unsigned kind=mc3pc::SurfaceBakeKind(identity);
    if (!kind || !stages.res[0] || stages.rt[0] || stages.res[2] || stages.res[3] ||
        stages.sv[0].ViewDimension!=D3D12_SRV_DIMENSION_TEXTURE2D) return false;
    auto& cached=surfaceMaps_[identity];
    bool baked=false;
    if (!cached.attempted) {
        cached.attempted=true;
        auto* base=LightingPipeline(mc3pc::lighting::BakeBrickMaterial,format);
        auto* down=LightingPipeline(mc3pc::lighting::BakeBrickMip,format);
        const auto src=stages.res[0]->GetDesc();
        if (!base || !down || !src.Width || !src.Height) return false;
        const uint32_t dimension=pavingSize_;
        const uint32_t levels=std::bit_width(dimension);
        auto desc=Texture2DDesc(format,dimension,dimension);
        desc.MipLevels=uint16_t(levels);
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        constexpr auto initial=D3D12_RESOURCE_STATE_RENDER_TARGET;
        constexpr auto ready=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        ComPtr<ID3D12Resource> maps[2];
        for (auto& map:maps) {
            if (FAILED(dev_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,initial,
                                                      nullptr,IID_PPV_ARGS(&map)))) return false;
        }
        // The source is already in shader-resource state after the
        // regular guest texture upload. No changes to its contents.
        const auto rtv=Cpu(rtv_heap_.Get(),kLightBase+LightMapCount,rtv_inc_);
        cl_->SetGraphicsRootSignature(lightingRoot_.Get());
        for(uint32_t channel=0;channel<2;++channel) {
            struct Params { float texelX,texelY,polarity; uint32_t channel, kind; };
            const Params params{1.f/float(src.Width),1.f/float(src.Height),kind==3 ? -1.f : 1.f,channel,kind};
            auto cb=Upload(256,256);
            std::memcpy(cb.cpu,&params,sizeof(params));
            for(uint32_t level=0;level<levels;++level) {
                const uint32_t side=dimension>>level;
                const uint32_t slot=AllocSrvSlots(7);
                auto input=stages.sv[0];
                if (level) {
                    input.Format=format;
                    input.Texture2D.MostDetailedMip=level-1;
                }
                input.Texture2D.MipLevels=1;
                dev_->CreateShaderResourceView(level ? maps[channel].Get() : stages.res[0],&input,
                                               Cpu(srv_heap_.Get(),slot,srv_inc_));
                D3D12_RENDER_TARGET_VIEW_DESC output{};
                output.Format=format;
                output.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D;
                output.Texture2D.MipSlice=level;
                dev_->CreateRenderTargetView(maps[channel].Get(),&output,rtv);
                SetBlitTarget(rtv,side,side);
                DrawFullScreen(level ? down : base,cb.gpu,slot);
                cl_->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
                D3D12_RESOURCE_BARRIER barrier{};
                barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                barrier.Transition={maps[channel].Get(),level,initial,ready};
                cl_->ResourceBarrier(1,&barrier);
            }
            cached.channel[channel]=std::move(maps[channel]);
        }
        cached.levels=levels;
        cl_->SetGraphicsRootSignature(root_.Get());
        bound_rt_=bound_ds_=nullptr;
        binds_={};
        baked=true;
        LOGR("MC3 PC: surface %016llx kind %u, %ux%u, %u mips, 2 physical maps",identity,kind,dimension,dimension,levels);
    }
    if (!cached.levels) return false;
    activeSurfaceBake_=kind;
    for(uint32_t channel=0;channel<2;++channel) {
        const auto slot=channel+2;
        stages.res[slot]=cached.channel[channel].Get();
        auto& view=stages.sv[slot];
        view={};
        view.Format=format;
        view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels=cached.levels;
    }
    return baked;
}
