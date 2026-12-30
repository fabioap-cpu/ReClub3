// Dynamic light-space rasterisation. Only GPU buffer views from this
// submission are retained. Nothing is re-transformed or copied on the CPU.
bool D3D12Backend::AllocateShadowAtlas() {
    if (shadowAtlas_.texture) return true;
    const unsigned w = mc3pc::csm::width, h = mc3pc::csm::height;
    auto desc = Texture2DDesc(DXGI_FORMAT_R32_TYPELESS, w, h);
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = DXGI_FORMAT_D32_FLOAT;
    clear.DepthStencil.Depth = 1.f;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    ComPtr<ID3D12Resource> depth;
    const auto state = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    if (FAILED(dev_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, &clear,
                                             IID_PPV_ARGS(&depth)))) {
        LOG_FIRST(3, "d3d12: shadow atlas allocation failed");
        return false;
    }
    shadowAtlas_ = {std::move(depth), state, w, h};
    D3D12_DEPTH_STENCIL_VIEW_DESC dsv{};
    dsv.Format = clear.Format;
    dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    dev_->CreateDepthStencilView(shadowAtlas_.texture.Get(), &dsv,
                                 Cpu(dsv_heap_.Get(), kDsvCount, dsv_inc_));
    if (audit_.enabled) ++audit_.count.lightAllocations;
    return true;
}

ID3D12PipelineState* D3D12Backend::ShadowPipeline(const mc3pc::ShadowDraw& draw) {
    auto& pso = shadowPrograms_[draw.key()];
    if (pso) return pso.Get();
    using enum mc3pc::ShadowKind;
    const auto& shader = draw.kind == Vehicle ? mc3pc::lighting::ShadowVehicle :
                         draw.kind == Rigid ? mc3pc::lighting::ShadowRigid : mc3pc::lighting::ShadowBuilding;
    auto* vs = UseNativeProgram(shader);
    if (!vs) return nullptr;

    D3D12_INPUT_ELEMENT_DESC attributes[2]{};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature = root_.Get();
    p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    p.InputLayout = {attributes, draw.Layout(attributes)};
    p.SampleMask = UINT_MAX;
    p.SampleDesc.Count = 1;
    p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    p.RasterizerState.DepthClipEnable = TRUE;
    p.RasterizerState.DepthBias = 20;
    p.RasterizerState.SlopeScaledDepthBias = 1.15f;
    p.RasterizerState.DepthBiasClamp = .0025f;
    p.DepthStencilState.DepthEnable = TRUE;
    p.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    p.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    p.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    HRESULT result = dev_->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pso));
    if (FAILED(result)) {
        LOG_FIRST(4, "d3d12: depth-only shadow pipeline %x failed %08X", draw.key(), unsigned(result));
        return nullptr;
    }
    return pso.Get();
}

ID3D12Resource* D3D12Backend::DrawShadows(mc3pc::LightGrid& grid) {
    const auto& projection = lighting_.uniforms.projection;
    const auto& lights = lighting_.lights;
    const auto cars = shadows_.Vehicles();
    const auto buildings = shadows_.Buildings();
    namespace csm=mc3pc::csm;
    mc3pc::ShadowView views[csm::total]{};
    for (unsigned n=0;n<csm::total;++n) {
        const auto tile=csm::regions[n];
        grid.atlas[n][0]=float(tile.x);
        grid.atlas[n][1]=float(tile.y);
        grid.atlas[n][2]=float(tile.size);
    }
    const auto* direction=lighting_.environment ? lighting_.environment->direction : nullptr;
    bool key=true;
    for (unsigned split=0;split<csm::count;++split) {
        const auto n=csm::tiles[split];
        csm::Slice slice;
        if(!csm::fit(projection.rays,split,slice) ||
           !views[n].Directional(grid.axes,csm::regions[n].size,grid.toKey,direction,slice)) {
            key=false;
            break;
        }
        grid.atlas[n][3]=slice.texel;
        grid.splits[split]=slice.farZ;
        grid.fades[split]=slice.farZ*(1.f-csm::overlap);
    }
    if (!key) {
        for(auto tile:csm::tiles)views[tile]={};
        grid.toKey[0] = 0.39f;
        grid.toKey[1] = 0.84f;
        grid.toKey[2] = 0.37f;
    }
    if (cars.empty() && buildings.empty()) return nullptr;

    // Retain a lamp while it can still affect the current street. A
    // stronger candidate must stay ahead long enough for the old shadow to
    // fade before the tile can be reused. Match lamps in world coordinates.
    int owner[6] = {-1,-1,-1,-1,-1,-1};
    float scores[mc3pc::StreetLightList::Capacity]{};
    float world[mc3pc::StreetLightList::Capacity][3]{};
    for (unsigned i=0; i<lights.Size(); ++i) {
        if (grid.solar[3]<=.001f || lights.Kind(i) != mc3pc::LightKind::Street) continue;
        const auto& lamp = grid.sources[i];
        const float* p = lamp.lamp.position;
        const float z = p[2]-7.f;
        const float distance2 = p[0]*p[0] + p[1]*p[1] + z*z;
        const float range = lamp.reach + 16.f;
        const float edge = std::clamp((range-std::sqrt(distance2))/10.f,0.f,1.f);
        scores[i] = edge*lamp.reach*lamp.reach/(distance2 + 15.f);
        grid.axes.ToWorld(p,world[i]);
    }
    const float forward[] = {0,0,1};
    const float shadowStep = std::clamp(exposureSeconds_,0.f,.10f)*5.5f;
    // Reserve all tracked lamps before filling unassigned slots.
    for (unsigned n=1; n<=3; ++n) {
        auto& history = lampShadowSlots_[n-1];
        if (history.opacity <= 0) continue;
        for (unsigned i=0; i<lights.Size(); ++i) {
            if (scores[i] <= 0 || std::find(owner+1,owner+4,int(i)) != owner+4) continue;
            if (mc3pc::street_detail::Distance2(history.world,world[i]) < .6f*.6f) {
                owner[n] = int(i);
                break;
            }
        }
        if (owner[n] < 0) history.opacity = 0;
    }
    for (unsigned n=1; n<=3; ++n) {
        auto& history = lampShadowSlots_[n-1];
        int candidate = -1;
        float best = .04f;
        for (unsigned i=0; i<lights.Size(); ++i) {
            if (scores[i] <= best || std::find(owner+1,owner+4,int(i)) != owner+4) continue;
            best = scores[i];
            candidate = int(i);
        }
        int& current = owner[n];
        if (current >= 0 && best > scores[current]*1.4f && candidate >= 0) {
            history.opacity = std::max(0.f,history.opacity-shadowStep);
            if (history.opacity == 0) current = -1;
        } else {
            if (current < 0) current = candidate;
            if (current >= 0) history.opacity = std::min(1.f,history.opacity+shadowStep);
        }
        if (current < 0 && candidate >= 0) {
            current = candidate;
            history.opacity = std::min(1.f,shadowStep);
        }
        if (current < 0) continue;
        const auto& e = grid.sources[current];
        std::copy_n(world[current],3,history.world);
        grid.streetShadowFade[n-1] = history.opacity*
            std::clamp(scores[current]*12.f,0.f,1.f);
        if (!views[n].Perspective(e.lamp.position, e.lamp.direction, forward, 1.77f, 1.77f, e.reach))
            current = -1;
    }
    if (grid.solar[3] > .001f && projectors_.Size()) {
        // Use the headlamp geometry, including the vertical aim supplied by
        // the vehicle. Ignore the originating car up to its front bumper.
        float beamScores[2]{}, cuts[mc3pc::HeadlightProjection::Capacity]{};
        for (unsigned j=0; j<contacts_.Size(); ++j) {
            const auto& car = contacts_.Data()[j];
            const int matched = projectors_.Match(car);
            if (matched < 0) continue;
            const auto& beam = grid.beams[matched];
            float offset = 0;
            for (int i=0; i<3; ++i)
                offset += (beam.position[i]-car.center[i]) * car.rear[i];
            cuts[matched] = std::clamp(car.halfLength + offset + .21f, .74f, 2.45f);
        }
        for (unsigned i=0; i<projectors_.Size(); ++i) {
            const auto& b = grid.beams[i];
            const auto* p = b.position;
            const float dz = p[2]-6.5f;
            const float d2 = p[0]*p[0] + p[1]*p[1] + dz*dz;
            float score = (1.f+0.2f*b.direction[2]) / (d2+10.f);
            if (d2>900.f) continue;
            int next = int(i);
            for (unsigned j=0; j<2; ++j) {
                if (score > beamScores[j]) {
                    std::swap(score, beamScores[j]);
                    std::swap(next,owner[4+j]);
                }
            }
        }
        const float up[] = {0,1,0};
        for (int n=4; n<6; ++n) {
            const auto i = owner[n];
            if (i<0) continue;
            const auto& b = grid.beams[i];
            float nearClip = cuts[i] > 0 ? cuts[i] : 1.33f;
            if (!views[n].Perspective(b.position, b.direction, up, b.broadSlopeX+.12f, b.broadSlopeY+.24f,
                                      std::max(b.range,b.broadRange), nearClip)) owner[n] = -1;
        }
    }
    if (!key && owner[1] < 0 && owner[4] < 0) return nullptr;
    if (!AllocateShadowAtlas()) {
        if (audit_.enabled) ++audit_.count.shadowFailures;
        return nullptr;
    }
    auto& atlas = shadowAtlas_;
    Transition(atlas.texture.Get(), atlas.state, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    auto depth = Cpu(dsv_heap_.Get(), kDsvCount, dsv_inc_);
    cl_->OMSetRenderTargets(0, nullptr, FALSE, &depth);
    cl_->ClearDepthStencilView(depth,D3D12_CLEAR_FLAG_DEPTH,1.f,0,0,nullptr);
    ID3D12PipelineState* bound = nullptr;
    if (key) {
        grid.toKey[3]=1;
        if (audit_.enabled) ++audit_.count.csmFrames;
    }
    for (unsigned n=0; n<csm::total; ++n) {
        auto& view = views[n];
        if (!view.range) continue;
        view.CacheCullingPlanes();
        const auto tile=csm::regions[n];
        const LONG x=LONG(tile.x), y=LONG(tile.y);
        const D3D12_VIEWPORT region{float(x),float(y),float(tile.size),float(tile.size),0,1};
        const D3D12_RECT rect{x,y,x+LONG(tile.size),y+LONG(tile.size)};
        cl_->RSSetViewports(1,&region);
        cl_->RSSetScissorRects(1,&rect);
        std::memcpy(view.projector.rays, projection.rays, sizeof(projection.rays));
        Alloc constants = Upload(256,256);
        std::memcpy(constants.cpu, &view.projector, sizeof(view.projector));
        cl_->SetGraphicsRootConstantBufferView(1, constants.gpu);
        auto drawList = [&](auto list) {
            uint32_t count = 0;
            for (const auto& draw : list) {
                if (!view.Contains(draw)) continue;
                auto* pipeline = ShadowPipeline(draw);
                if (!pipeline) {
                    if (audit_.enabled) ++audit_.count.shadowFailures;
                    continue;
                }
                if (pipeline != bound) cl_->SetPipelineState(pipeline);
                bound = pipeline;
                draw.Replay(cl_.Get());
                if (audit_.enabled && draw.trafficShell && (n==0 || n>=6)) ++audit_.count.csmTraffic;
                ++count;
            }
            return count;
        };
        const auto actors = drawList(cars), scenery = drawList(buildings);
        // An empty slice is still a valid, cleared depth map. Blending
        // through it must not read a stale matrix from another light.
        if (n==0 || n>=6) {
            if (audit_.enabled) audit_.count.csmDraws[n==0?0:n-5]+=actors+scenery;
        }
        else if (!actors && !scenery) continue;
        else if (n<=3) grid.sources[owner[n]].shadow = float(n+1);
        else grid.beams[owner[n]].shadow = float(n+1);
        grid.projectors[n] = view.projector;
        ++lighting_.shadowTiles;
        if (audit_.enabled) {
            ++audit_.count.shadowTiles;
            audit_.count.shadowVehicles += actors;
            audit_.count.shadowBuildings += scenery;
        }
    }
    cl_->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
    binds_ = {};
    Transition(atlas.texture.Get(), atlas.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    return atlas.texture.Get();
}
