// Part of the Direct3D 12 backend. All allocation, drawing and retirement
// happen on the render thread. There is no scene readback or CPU wait here.
void D3D12Backend::SelectEnvironment(const mc3pc::EnvironmentLighting* sector) {
    // All four sectors of the sky share the same light. Retain the last
    // valid match while the player looks away, including inside tunnels.
    if (!sector && solarTime_) return;
    if (sector == lastSector_ && lighting_.environment) return;
    if (sector) lastSector_=sector;
    if (!solarTime_) {
        lighting_.environment=sector;
        return;
    }
    solar_.evaluate(*sector,solarTime_);
    lighting_.environment=&solar_.environment;
}
void D3D12Backend::ResetLighting(bool active) {
    lighting_ = {};
    contacts_.Clear();
    grass_.Clear();
    projectors_.Reset();
    fixtures_.Clear();
    mapLamps_.ResetFrame();
    mapLampsPrepared_=false;
    shadows_.Reset();
    axisBuffer_ = 0;
    dayLensBuffer_.fill(0);
    writesSurface_ = false;
    if (active) return;
    emission_.Clear();
    lampShadowSlots_ = {};
    facadeReflections_.Clear();
    motionHistory_.Forget();
    reflectionHistory_={};
    if (shadowAtlas_.texture) Release(std::move(shadowAtlas_.texture));
    shadowAtlas_ = {};
    for (auto& map : lightMaps_) {
        if (map.texture) Release(std::move(map.texture));
        map = {};
    }
}

D3D12_CPU_DESCRIPTOR_HANDLE D3D12Backend::MapView(LightMap map) {
    return Cpu(rtv_heap_.Get(), kLightBase + uint32_t(map), rtv_inc_);
}

bool D3D12Backend::AllocateMap(LightMap map, uint32_t w, uint32_t h) {
    auto& buffer = lightMaps_[map];
    if (buffer.texture && buffer.width == w && buffer.height == h) return true;
    if (!w || !h) return false;
    const auto format = (map==ReflectionDepth2 || map==ReflectionDepth4 || map==ReflectionDepth8) ?
                        DXGI_FORMAT_R32G32_FLOAT :
                        (map == Reflectance || map == MaterialLight ||
                         map == ResolvedAlbedo || map == ResolvedLight) ? kReflectanceFormat :
                        (map == ControlDisplay || map == LitDisplay) ? kBgra : kLightFormat;
    D3D12_RESOURCE_DESC desc = Texture2DDesc(format, w, h);
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = format;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    ComPtr<ID3D12Resource> texture;
    const auto state = D3D12_RESOURCE_STATE_RENDER_TARGET;
    if (FAILED(dev_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, &clear,
                                             IID_PPV_ARGS(&texture)))) {
        LOG_FIRST(3, "d3d12: cannot create lighting target %u (%u x %u)", unsigned(map), w, h);
        return false;
    }
    if (buffer.texture) Release(std::move(buffer.texture));
    buffer = {std::move(texture), state, w, h};
    dev_->CreateRenderTargetView(buffer.texture.Get(), nullptr, MapView(map));
    if (audit_.enabled) ++audit_.count.lightAllocations;
    return true;
}

bool D3D12Backend::PrepareSurface() {
    // All instances of the paired pixel shader have a second output. Only
    // the visible scene is consumed by the indirect lighting pass.
    if (!bound_rt_ || !bound_ds_ || !AllocateMap(Surfaces, bound_rt_->w, bound_rt_->h)) return false;
    if (!AllocateMap(Reflectance, bound_rt_->w, bound_rt_->h) ||
        !AllocateMap(MaterialLight,bound_rt_->w,bound_rt_->h)) return false;
    for (auto index : {Surfaces, Reflectance, MaterialLight}) {
        auto& buffer = lightMaps_[index];
        Transition(buffer.texture.Get(), buffer.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    if (!lighting_.hasSurface && lighting_.boundary.Matches(bound_rt_, bound_ds_)) {
        const float empty[4]{};
        cl_->ClearRenderTargetView(MapView(Surfaces), empty, 0, nullptr);
        cl_->ClearRenderTargetView(MapView(Reflectance), empty, 0, nullptr);
        const float neutral[]{0,0,0,1};
        cl_->ClearRenderTargetView(MapView(MaterialLight),neutral,0,nullptr);
        lighting_.hasSurface = true;
        if (audit_.enabled) ++audit_.count.lightSurfaces;
    }
    return true;
}

void D3D12Backend::SetSurfaceBinding(bool attach) {
    D3D12_CPU_DESCRIPTOR_HANDLE targets[]{View(*bound_rt_),MapView(Surfaces),
                                         MapView(Reflectance),MapView(MaterialLight)};
    auto depth = Cpu(dsv_heap_.Get(), bound_ds_->view, dsv_inc_);
    cl_->OMSetRenderTargets(attach ? 4 : 1, targets, FALSE, &depth);
}

ID3D12PipelineState* D3D12Backend::LightingPipeline(const NativeShader& pixel, DXGI_FORMAT format) {
    const auto& vertex = mc3pc::lighting::Triangle;
    const uint64_t key[]{vertex.source, pixel.source, uint64_t(format)};
    auto& pso = blit_psos_[Hash(key, sizeof(key))];
    if (pso) return pso.Get();
    auto* vs = UseNativeProgram(vertex);
    auto* ps = UseNativeProgram(pixel);
    if (!vs || !ps) return nullptr;
    auto desc = FullScreenPipelineDesc(vs, ps, format);
    if (pixel.source==mc3pc::lighting::ResolveGBuffer.source) {
        desc.NumRenderTargets=3;
        desc.RTVFormats[1]=desc.RTVFormats[2]=kReflectanceFormat;
    }
    if (!lightingRoot_ && !CreateRootLayout(lightingRoot_, 6)) return nullptr;
    desc.pRootSignature = lightingRoot_.Get();
    if (FAILED(dev_->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso)))) {
        LOG_FIRST(4, "d3d12: failed lighting pipeline %016llX", pixel.source);
        return nullptr;
    }
    return pso.Get();
}

void D3D12Backend::RunLightPass(ID3D12PipelineState* pipeline, D3D12_CPU_DESCRIPTOR_HANDLE output,
                               uint32_t w, uint32_t h, D3D12_GPU_VIRTUAL_ADDRESS constants,
                               LightView src0, LightView src1, LightView src2, LightView src3,
                               ID3D12Resource* shadowAtlas, LightView solarAir, LightView materialLight,
                               const D3D12_CPU_DESCRIPTOR_HANDLE* materialTargets, LightView facadeAtlas,
                               LightView froxelAtlas) {
    const LightView in[]{src0,src1,src2,src3,{shadowAtlas,DXGI_FORMAT_R32_FLOAT},solarAir,
                         materialLight,facadeAtlas,froxelAtlas};
    uint32_t slot = AllocSrvSlots(uint32_t(std::size(in)));
    for (uint32_t i = 0; i < std::size(in); ++i) {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = in[i].format;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = 1;
        dev_->CreateShaderResourceView(in[i].resource, &view, Cpu(srv_heap_.Get(), slot + i, srv_inc_));
    }
    SetBlitTarget(output,w,h);
    if (materialTargets) cl_->OMSetRenderTargets(3,materialTargets,FALSE,nullptr);
    cl_->SetGraphicsRootSignature(lightingRoot_.Get());
    if (cloudReady_ || !cloudColumns_)
        cl_->SetGraphicsRootDescriptorTable(4,Gpu(srv_heap_.Get(),kSrvCount+2,srv_inc_));
    DrawFullScreen(pipeline, constants, slot);
    cl_->SetGraphicsRootSignature(root_.Get());
    cl_->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
}

// The cloud texture is never a scene target after this pass. Its fixed
// descriptor stays valid through all display resizes and style switches.
bool D3D12Backend::PrepareClouds() {
    cloudTried_=true;
    const auto descriptor=Cpu(srv_heap_.Get(),kSrvCount+2,srv_inc_);
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format=kLightFormat;
    view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels=1;
    // Even an out-of-memory startup gets a valid clear-sky SRV.
    dev_->CreateShaderResourceView(nullptr,&view,descriptor);
    auto* program=LightingPipeline(mc3pc::lighting::BakeClouds,kLightFormat);
    if(!program) return false;
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    for (UINT n:{1536u,1024u,512u}) {
        auto desc=Texture2DDesc(kLightFormat,n,n);
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        auto state=D3D12_RESOURCE_STATE_RENDER_TARGET;
        if (FAILED(dev_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,
                                                 IID_PPV_ARGS(&cloudColumns_)))) continue;
        auto output=Cpu(rtv_heap_.Get(),kLightBase+LightMapCount,rtv_inc_);
        dev_->CreateRenderTargetView(cloudColumns_.Get(),nullptr,output);
        Alloc constants=Upload(256,256);
        std::memset(constants.cpu,0,256);
        RunLightPass(program,output,n,n,constants.gpu,{},{},{},{});
        Transition(cloudColumns_.Get(),state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        dev_->CreateShaderResourceView(cloudColumns_.Get(),&view,descriptor);
        cloudReady_=true;
        if (audit_.enabled) audit_.count.cloudSize=n;
        LOGR("MC3 PC: atmospheric light columns %u x %u",n,n);
        return true;
    }
    return false;
}

bool D3D12Backend::ShadeScene(Target& rt, Target& ds) {
    using namespace mc3pc;
    const auto w = rt.w, h = rt.h;
    if (!AllocateMap(Highlights, (w + 3) / 4, (h + 3) / 4) ||
        !AllocateMap(Scattered, (w + 7) / 8, (h + 7) / 8) ||
        !AllocateMap(Indirect, (w + 1) / 2, (h + 1) / 2)) return false;
    auto* extract = LightingPipeline(lighting::Highlights, kLightFormat);
    auto* scatter = LightingPipeline(lighting::Scatter, kLightFormat);
    auto* indirect = LightingPipeline(lighting::Indirect, kLightFormat);
    auto* composite = LightingPipeline(lighting::Composite, rt.fmt);
    if (!extract || !scatter || !indirect || !composite) return false;

    auto& params = lighting_.uniforms;
    if (solarTime_ && lighting_.environment) {
        for (int j=0;j<3;++j) params.atmosphere[j]=lighting_.environment->fogColour[j];
    }
    params.size[0] = float(w);
    params.size[1] = float(h);
    params.size[2] = 1.0f / float(w);
    params.size[3] = 1.0f / float(h);
    static_assert(sizeof(params) == 64);
    Alloc cb = Upload(256, 256);
    std::memcpy(cb.cpu, &params, sizeof(params));

    Resolve(rt);
    const LightView scene{Feedback(rt), rt.fmt};
    if (!scene.resource) return false;
    auto& surface = lightMaps_[Surfaces];
    Transition(surface.texture.Get(), surface.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    const LightView attributes{surface.texture.Get(), kLightFormat};
    const auto oldDepth = ds.state;
    Transition(ds.res.Get(), ds.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    const LightView depth{ds.res.Get(), kDepthRead};

    auto pass = [&](LightMap map, ID3D12PipelineState* pipeline, LightView src,
                    LightView z = {}, LightView normals = {}, LightView halo = {}) {
        auto& dst = lightMaps_[map];
        Transition(dst.texture.Get(), dst.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
        RunLightPass(pipeline, MapView(map), dst.width, dst.height, cb.gpu, src, z, normals, halo);
        Transition(dst.texture.Get(), dst.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        return LightView{dst.texture.Get(), kLightFormat};
    };
    const auto emitters = pass(Highlights, extract, scene);
    const auto glow = pass(Scattered, scatter, emitters);
    const auto reflections = pass(Indirect, indirect, scene, depth, attributes, glow);
    Transition(rt.res.Get(), rt.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    RunLightPass(composite, View(rt), w, h, cb.gpu, scene, depth, reflections, glow);
    // The title is about to sample this very resource. Keep the same view
    // and go back to the read state expected by BindStageTexturesAndTargets.
    Transition(rt.res.Get(), rt.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Transition(ds.res.Get(), ds.state, oldDepth);
    return true;
}

bool D3D12Backend::FinishScene() {
    const auto& scene = lighting_.boundary;
    auto c = targets_.find(SizedTargetKey(scene.color, false, scene.width, scene.height));
    auto z = targets_.find(SizedTargetKey(scene.depth, true, scene.width, scene.height));
    if (c == targets_.end() || z == targets_.end() || !scene.Matches(&c->second, &z->second)) return false;
    auto& map = lightMaps_[Surfaces];
    auto& rt = c->second;
    if (map.width != rt.w || map.height != rt.h) return false;
    cl_->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    bound_rt_ = bound_ds_ = nullptr;
    binds_ = {};
    if (!DrawGrass(rt,z->second) && audit_.enabled) ++audit_.count.turfFailures;
    lighting_.complete = ShadeScene(rt, z->second);
    return lighting_.complete;
}

D3D12_GPU_VIRTUAL_ADDRESS D3D12Backend::RoadCoordinates(const mc3pc::WorldAxes& camera, uint64_t image) {
    // Match the tile to the actual bound AGE surface before shading.
    // Pavement includes both red tiles and concrete slabs.
    const float water = weather_ == mc3pc::SkyWeather::Rain ? 1.f :
                        weather_ == mc3pc::SkyWeather::Cloud ? .52f : .28f;
    const float pavingKind = activeSurfaceBake_ ? float(activeSurfaceBake_) :
        mc3pc::IsSanDiegoFreeway(image) ? 2.f : float(mc3pc::BrickPaving(image));
    MaterialAxes axes{camera,water,pavingKind,activeSurfaceBake_ ? 2.f : float(pavingReady_),float(pavingSize_)};
    if (const auto* environment = lighting_.environment) {
        for (unsigned j = 0; j < 3; ++j) {
            axes.skySource[j] = -environment->direction[j];
            axes.skySourceColour[j] = environment->directionalColour[j];
            axes.skyAmbient[j] = environment->ambient[j];
        }
        axes.skySource[3] = float(environment->hour);
        axes.skySourceColour[3] = float(environment->weather);
        axes.skyAmbient[3] = float(environment->city);
    }
    axes.paneLayout[0] = float(activePaneLayout_);
    axes.paneLayout[1] = float(mc3pc::TurfForImage(image));
    if (lighting_.environment) {
        axes.paneLayout[2] = solarTime_ ? 1.f : (skyMaterial_ ? 1.f : 0.f);
        axes.paneLayout[3] = solarTime_ ? solar_.altitude :
            (lighting_.environment->hour == mc3pc::EnvironmentHour::Midnight ? -.62f : .07f);
    }
    axes.imageData[0]=float(mc3pc::FinishForImage(image));
    if (audit_.identities) {
        axes.imageData[1]=61417.f;
        axes.imageData[2]=float(uint16_t(image));
        axes.imageData[3]=float(uint16_t(image>>16));
        if (audit_.seenSurfaces.insert(image).second)
            audit_.surfaceList << image << std::endl;
    }
    if (!axisBuffer_ || std::memcmp(&axes, &lastAxes_, sizeof(axes)) != 0) {
        Alloc block = Upload(256, 256);
        std::memcpy(block.cpu, &axes, sizeof(axes));
        axisBuffer_ = block.gpu;
        lastAxes_ = axes;
    }
    return axisBuffer_;
}

void D3D12Backend::CaptureLightMaps(uint64_t frame) {
    if (!lighting_.hasSurface || !audit_.enabled || !audit_.captureMaterials) return;
    auto save = [&](LightBuffer& m, const char* label, uint32_t bytes, bool display = false) {
        if (!m.texture) return;
        auto initial = m.state;
        Transition(m.texture.Get(), m.state, D3D12_RESOURCE_STATE_COPY_SOURCE);
        std::vector<uint8_t> data;
        if (ReadBack(m.texture.Get(), m.width, m.height, data, bytes)) {
            if (display) {
                CaptureLog shot{};
                shot.dir = audit_.dir;
                const auto name = std::string(label) + "-" + std::to_string(frame);
                WriteBmp(shot, name.c_str(), data, m.width, m.height);
                Transition(m.texture.Get(), m.state, initial);
                return;
            }
            const auto file = std::string(label) + "-" + std::to_string(frame) + "-" +
                              std::to_string(m.width) + "x" + std::to_string(m.height) + ".raw";
            std::ofstream out(audit_.dir / file, std::ios::binary);
            out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
        }
        Transition(m.texture.Get(), m.state, initial);
    };
    save(lightMaps_[Surfaces], "surface", 8);
    save(lightMaps_[Reflectance], "reflectance", 4);
    if (audit_.identities) return;
    save(lightMaps_[MaterialLight], "material-light", 4);
    if (lighting_.localDrawn && capturedGrid_ && capturedGrid_->facadeCount[1]>.5f) {
        save(lightMaps_[ResolvedSurface],"resolved-surface",8);
        save(lightMaps_[ResolvedAlbedo],"resolved-albedo",4);
        save(lightMaps_[ResolvedLight],"resolved-light",4);
    }
    if (lighting_.localDrawn) save(lightMaps_[Radiance], "radiance", 8);
    if (lighting_.facadeCaptured) save(lightMaps_[FacadeAtlas], "facade-atlas", 8);
    if (lighting_.solarGlints) save(lightMaps_[SolarHighlights], "solar-glints", 8);
    if (lighting_.froxelsDrawn) save(lightMaps_[FroxelAir],"froxel-air",8);
    if (lighting_.reflectionsDrawn) {
        save(lightMaps_[ReflectionHits],"reflection-hits",8);
        save(lightMaps_[reflectionHistory_.frame&1 ? ReflectionHistoryA : ReflectionHistoryB],
             "reflection-history",8);
        save(lightMaps_[ReflectionDepth8],"reflection-depth8",8);
    }
    if (lighting_.bounceDrawn) {
        save(lightMaps_[BounceIrradiance], "bounce", 8);
        save(lightMaps_[Relit], "relit-hdr", 8);
    }
    if (lighting_.lampComparison) {
        save(lightMaps_[ControlRadiance], "control", 8);
        save(lightMaps_[ControlDisplay], audit_.materialControl ? "incoming" :
             audit_.lensControl ? "double-lens" : (audit_.csmControl ? "csm-off" : audit_.solarControl ? "sun-off" : "street-off"), 4, true);
        save(lightMaps_[LitDisplay], audit_.materialControl ? "relit" :
             audit_.lensControl ? "single-lens" : (audit_.csmControl ? "csm-on" : audit_.solarControl ? "sun-on" : "street-on"), 4, true);
    }
    if (lighting_.motionComparison) {
        save(lightMaps_[Velocity], "velocity", 8);
        save(lightMaps_[Exposed], "exposure", 8);
        save(lightMaps_[ControlDisplay], "sharp", 4, true);
        save(lightMaps_[LitDisplay], "moving", 4, true);
    }
    if (lighting_.localDrawn && capturedGrid_ && capturedGrid_->airVolume[0]>0)
        save(lightMaps_[SolarAir],"solar-air",8);
    if (lighting_.shadowTiles && !audit_.motionControl && !audit_.materialControl && !audit_.solarControl)
        save(shadowAtlas_, "shadow", 4);
    if (lighting_.localDrawn && capturedGrid_) {
        std::ofstream out(audit_.dir / ("grid-" + std::to_string(frame) + ".raw"),std::ios::binary);
        out.write(reinterpret_cast<const char*>(capturedGrid_.get()), sizeof(*capturedGrid_));
    }
}


bool D3D12Backend::ShadeRoadReflections(Target& rt,Target& ds,LightView geometry) {
    if (!reflection_ || !lighting_.axes.Valid() || !lighting_.environment) return false;
    const uint32_t w=rt.w,h=rt.h,halfW=(w+1)/2,halfH=(h+1)/2;
    constexpr auto depthFormat=DXGI_FORMAT_R32G32_FLOAT;
    const uint64_t frame=presents_+1;
    const auto target=frame&1 ? ReflectionHistoryA : ReflectionHistoryB;
    const auto prior=frame&1 ? ReflectionHistoryB : ReflectionHistoryA;
    if (!AllocateMap(ReflectionDepth2,halfW,halfH) ||
        !AllocateMap(ReflectionDepth4,(w+3)/4,(h+3)/4) ||
        !AllocateMap(ReflectionDepth8,(w+7)/8,(h+7)/8) ||
        !AllocateMap(ReflectionHits,halfW,halfH) ||
        !AllocateMap(target,halfW,halfH) || !AllocateMap(prior,halfW,halfH) ||
        !AllocateMap(ReflectedScene,w,h)) return false;
    auto* base=LightingPipeline(mc3pc::lighting::ReflectionDepthBase,depthFormat);
    auto* reduce=LightingPipeline(mc3pc::lighting::ReflectionDepthReduce,depthFormat);
    auto* trace=LightingPipeline(mc3pc::lighting::ReflectionTrace,kLightFormat);
    auto* temporal=LightingPipeline(mc3pc::lighting::ReflectionTemporal,kLightFormat);
    auto* composite=LightingPipeline(mc3pc::lighting::ReflectionComposite,kLightFormat);
    if (!base || !reduce || !trace || !temporal || !composite) return false;

    const auto& axes=lighting_.axes;
    const auto& history=reflectionHistory_;
    const unsigned city=unsigned(lighting_.environment->city);
    const float jump=std::hypot(axes.x[3]-history.axes.x[3],axes.y[3]-history.axes.y[3],
                                axes.z[3]-history.axes.z[3]);
    const float turn=axes.x[2]*history.axes.x[2]+axes.y[2]*history.axes.y[2]+axes.z[2]*history.axes.z[2];
    const bool retain=history.frame && frame-history.frame==1 && history.width==w &&
                      history.height==h && history.city==city && jump<4 && turn>.94f &&
                      !mc3::paused.load(std::memory_order_relaxed);
    struct ReflectionConstants {
        LightUniforms camera;
        mc3pc::WorldAxes current,previous;
        float previousRays[4],state[4];
    } data{lighting_.uniforms,axes,history.axes,{},
           {float(halfW),float(halfH),float(retain),float(frame&255)}};
    static_assert(sizeof(data)==192);
    std::copy_n(history.projection.rays,4,data.previousRays);
    const Alloc constants=Upload(256,256);
    std::memcpy(constants.cpu,&data,sizeof(data));
    const LightView depthView{ds.res.Get(),kDepthRead};
    const auto view=[&](LightMap map,DXGI_FORMAT format=kLightFormat) {
        return LightView{lightMaps_[map].texture.Get(),format};
    };
    auto render=[&](LightMap map,ID3D12PipelineState* pipeline,LightView source={},
                    LightView aux={},LightView coarsest={},LightView middle={},LightView finest={}) {
        auto& dst=lightMaps_[map];
        Transition(dst.texture.Get(),dst.state,D3D12_RESOURCE_STATE_RENDER_TARGET);
        RunLightPass(pipeline,MapView(map),dst.width,dst.height,constants.gpu,
                     source,depthView,geometry,aux,nullptr,coarsest,middle,nullptr,finest);
        Transition(dst.texture.Get(),dst.state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    };
    render(ReflectionDepth2,base);
    render(ReflectionDepth4,reduce,{},{},{},{},view(ReflectionDepth2,depthFormat));
    render(ReflectionDepth8,reduce,{},{},{},{},view(ReflectionDepth4,depthFormat));
    const auto scene=view(lighting_.bounceDrawn ? Relit : Radiance);
    render(ReflectionHits,trace,scene,{},view(ReflectionDepth8,depthFormat),
           view(ReflectionDepth4,depthFormat),view(ReflectionDepth2,depthFormat));
    const LightView old=retain ? view(prior) : LightView{};
    render(target,temporal,view(ReflectionHits),old);
    render(ReflectedScene,composite,scene,view(target),{},{},view(ReflectionHits));
    reflectionHistory_={axes,lighting_.uniforms.projection,frame,w,h,city};
    if (audit_.enabled) {
        ++audit_.count.reflectionFrames;
        if (retain) ++audit_.count.reflectionHistoryFrames;
    }
    return true;
}

void D3D12Backend::PrepareMapLamps() {
    if (mapLampsPrepared_ || !lighting_.axes.Valid() || !lighting_.environment) return;
    static const auto bank=app::ExeDir()/L"remaster-world-lamps.bin";
    mapLamps_.Prepare(bank,lighting_.uniforms.projection,lighting_.axes,lighting_.environment);
    mapLampsPrepared_=true;
}

bool D3D12Backend::IlluminateStreet(Target& rt, Target& ds) {
    PrepareMapLamps();
    auto& lights = lighting_.lights;
    uint64_t visibleLenses=fixtures_.Merge(lights);
    uint64_t retainedCores=0;
    uint64_t proof=emission_.Update(lights,visibleLenses,lighting_.axes,
                                          lighting_.environment,fixtures_,retainedCores);
    const unsigned mapped=mapLamps_.Merge(lights,proof,visibleLenses,retainedCores);
    if (audit_.enabled) {
        audit_.count.fixtureEmitters += std::popcount(proof);
        audit_.count.mapLampEmitters+=mapped;
    }
    auto& surface = lightMaps_[Surfaces];
    if (!surface.texture || surface.width != rt.w || surface.height != rt.h) return false;
    if (!AllocateMap(Radiance, rt.w, rt.h)) return false;
    auto* program = LightingPipeline(mc3pc::lighting::LocalLights, kLightFormat);
    auto* tone = LightingPipeline(mc3pc::lighting::DisplayRadiance, rt.fmt);
    if (!program || !tone) return false;

    struct SceneData {
        LightUniforms camera;
        mc3pc::LightGrid grid;
    } scene{};
    static_assert(sizeof(SceneData) == 64 + mc3pc::StreetLightList::Capacity * 64 + 16 * 9 * 16 + 12 * 128 + 9 * 80 + 64 + 16 * 80 + 80 + 16 * 16 + mc3pc::FacadeReflections::Capacity * 48 + (24 + mc3pc::FacadeReflections::Capacity/4 + 24) * 16);
    scene.camera = lighting_.uniforms;
    scene.grid.Build(scene.camera.projection,lights,contacts_,projectors_,proof,visibleLenses,retainedCores);
    scene.grid.Configure(lighting_.environment);
    scene.grid.skyMap[3]=.01f*float(mc3::vignetteStrength.load(std::memory_order_relaxed));
    if (solarTime_ && lighting_.environment) {
        scene.grid.sky[3]=solar_.night;
        scene.grid.solar[0]=1.f;
        scene.grid.solar[1]=solar_.altitude;
        scene.grid.solar[2]=solar_.daylight;
        scene.grid.solar[3]=solar_.lamps;
        scene.grid.skyMap[0]=float(lighting_.environment->city);
        scene.grid.skyMap[1]=float(lighting_.environment->weather);
        if (audit_.enabled) {
            ++audit_.count.clockFrames;
            if (solar_.daylight > .75f) ++audit_.count.daytimeFrames;
            audit_.count.lampPower=uint64_t(solar_.lamps*1000.f);
        }
    }
    scene.grid.axes = lighting_.axes;
    if (lighting_.environment)
        scene.grid.facadeCount[0] = float(facadeReflections_.Fill(scene.grid.facade,scene.grid.reflectionProbes,
                                             scene.grid.facadeSlots,lighting_.axes,unsigned(lighting_.environment->city),presents_+1));
    if (audit_.enabled && diag::Perf() && presents_ % 120 == 0)
        LOGI("perf: offscreen facade cards %.0f",scene.grid.facadeCount[0]);
    static const auto waterEpoch = std::chrono::steady_clock::now();
    const auto elapsed = std::chrono::steady_clock::now() - waterEpoch;
    scene.grid.water[0] = float(std::fmod(std::chrono::duration<double>(elapsed).count(),128.0));
    cl_->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    bound_rt_ = bound_ds_ = nullptr;
    binds_ = {};
    Resolve(rt);
    const LightView source{Feedback(rt), rt.fmt};
    if (!source.resource) return false;
    auto* atlas = DrawShadows(scene.grid);
    if (audit_.lampTimeline) {
        for (const auto& source : scene.grid.sources) {
            if (source.street<=0 || source.lamp.intensity<=0) continue;
            const auto* p=source.lamp.position;
            float world[3];
            scene.grid.axes.ToWorld(p,world);
            const int tile=int(source.shadow)-2;
            const float fade=tile>=0 && tile<3 ? scene.grid.streetShadowFade[tile] : 0;
            const auto* rays=scene.camera.projection.rays;
            const float u=p[2]>.01f ? (p[0]/p[2]-rays[2])/rays[0] : -2.f;
            const float v=p[2]>.01f ? (p[1]/p[2]-rays[3])/rays[1] : -2.f;
            audit_.lampTrace<<presents_+1<<'\t'<<world[0]<<'\t'<<world[1]<<'\t'<<world[2]
                            <<'\t'<<p[0]<<'\t'<<p[1]<<'\t'<<p[2]<<'\t'<<source.street
                            <<'\t'<<source.lamp.intensity<<'\t'<<source.shadow<<'\t'<<fade<<'\t'<<u<<'\t'<<v<<'\n';
        }
    }
    auto& volume = lightMaps_[SolarAir];
    ID3D12PipelineState* volumeProgram = nullptr;
    const bool outdoor=lighting_.environment!=nullptr;
    bool streetAir=false;
    for (const auto& source : scene.grid.sources)
        streetAir|=source.street>1.5f && scene.grid.solar[3]>.001f;
    if ((outdoor || streetAir) && AllocateMap(SolarAir,(rt.w+1)/2,(rt.h+1)/2)) {
        volumeProgram = LightingPipeline(mc3pc::lighting::SolarVolume,kLightFormat);
        if (volumeProgram) {
            scene.grid.airVolume[0] = float(volume.width);
            scene.grid.airVolume[1] = float(volume.height);
            scene.grid.airVolume[2] = 0;
            scene.grid.airVolume[3] = 0;
        }
    }
    const LightView air{volumeProgram ? volume.texture.Get() : nullptr,kLightFormat};
    const uint32_t slices=scene.grid.solar[2]>.20f ? 32 : 24;
    const uint32_t froxelWidth=(rt.w+7)/8,froxelHeight=(rt.h+7)/8;
    ID3D12PipelineState* injectAir=nullptr;
    auto& froxel=lightMaps_[FroxelAir];
    if (volumeProgram && froxelHeight*slices<=D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION &&
        AllocateMap(FroxelAir,froxelWidth,froxelHeight*slices)) {
        injectAir=LightingPipeline(mc3pc::lighting::FroxelLighting,kLightFormat);
        if (injectAir) {
            scene.grid.airVolume[2]=float(froxelWidth);
            scene.grid.airVolume[3]=float(froxelHeight);
        }
    }
    const LightView fogCells{injectAir ? froxel.texture.Get() : nullptr,kLightFormat};
    ID3D12PipelineState* materialResolve=nullptr;
    if (AllocateMap(ResolvedSurface,rt.w,rt.h) && AllocateMap(ResolvedAlbedo,rt.w,rt.h) &&
        AllocateMap(ResolvedLight,rt.w,rt.h)) {
        materialResolve=LightingPipeline(mc3pc::lighting::ResolveGBuffer,kLightFormat);
        if (materialResolve) scene.grid.facadeCount[1]=1.f;
    }
    ID3D12PipelineState* sunGlintPass=nullptr;
    if (materialResolve && scene.grid.solar[2]>.035f && scene.grid.solar[1]>-.075f &&
        AllocateMap(SolarHighlights,(rt.w+1)/2,(rt.h+1)/2)) {
        sunGlintPass=LightingPipeline(mc3pc::lighting::SunGlints,kLightFormat);
        if (sunGlintPass) scene.grid.facadeCount[2]=1;
    }
    using Facades=mc3pc::FacadeReflections;
    auto& facadeMap=lightMaps_[FacadeAtlas];
    const bool newFacadeMap=!facadeMap.texture;
    ID3D12PipelineState* facadePass=nullptr;
    if (materialResolve && scene.grid.facadeCount[0]>0 &&
        AllocateMap(FacadeAtlas,Facades::Columns*Facades::Tile,Facades::Rows*Facades::Tile)) {
        facadePass=LightingPipeline(mc3pc::lighting::CaptureFacades,kLightFormat);
        if (facadePass) {
            scene.grid.facadeCount[3]=1;
            for (unsigned i=0;i<unsigned(scene.grid.facadeCount[0]);++i) {
                unsigned slot=unsigned(scene.grid.facadeSlots[i/4][i%4])-1;
                scene.grid.captureLookup[slot/4][slot%4]=float(i+1);
            }
        }
    }
    if (audit_.enabled && audit_.captureMaterials) {
        if (!capturedGrid_) capturedGrid_ = std::make_unique<mc3pc::LightGrid>();
        *capturedGrid_ = scene.grid;
    }
    Alloc cb = Upload((sizeof(scene) + 255) & ~size_t(255), 256);
    std::memcpy(cb.cpu, &scene, sizeof(scene));
    Transition(ds.res.Get(), ds.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Transition(surface.texture.Get(), surface.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    auto& reflectance = lightMaps_[Reflectance];
    auto& radiance = lightMaps_[Radiance];
    Transition(reflectance.texture.Get(), reflectance.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    auto& materialLight = lightMaps_[MaterialLight];
    Transition(materialLight.texture.Get(),materialLight.state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    LightView emission{materialLight.texture.Get(),kReflectanceFormat};
    LightView geometry{surface.texture.Get(),kLightFormat};
    LightView albedo{reflectance.texture.Get(),kReflectanceFormat};
    if (materialResolve) {
        const D3D12_CPU_DESCRIPTOR_HANDLE targets[]{MapView(ResolvedSurface),MapView(ResolvedAlbedo),
                                                    MapView(ResolvedLight)};
        for (auto map : {ResolvedSurface,ResolvedAlbedo,ResolvedLight}) {
            auto& field=lightMaps_[map];
            Transition(field.texture.Get(),field.state,D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
        RunLightPass(materialResolve,targets[0],rt.w,rt.h,cb.gpu,source,{ds.res.Get(),kDepthRead},
                     geometry,albedo,nullptr,{},emission,targets);
        for (auto map : {ResolvedSurface,ResolvedAlbedo,ResolvedLight}) {
            auto& field=lightMaps_[map];
            Transition(field.texture.Get(),field.state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
        geometry={lightMaps_[ResolvedSurface].texture.Get(),kLightFormat};
        albedo={lightMaps_[ResolvedAlbedo].texture.Get(),kReflectanceFormat};
        emission={lightMaps_[ResolvedLight].texture.Get(),kReflectanceFormat};
    }
    LightView nativeBuildings{};
    if (facadePass) {
        Transition(facadeMap.texture.Get(),facadeMap.state,D3D12_RESOURCE_STATE_RENDER_TARGET);
        const auto view=MapView(FacadeAtlas);
        const float neutral[4]{};
        if (newFacadeMap) cl_->ClearRenderTargetView(view,neutral,0,nullptr);
        else {
            D3D12_RECT cleared[Facades::Columns*Facades::Rows];
            unsigned count=0;
            for (unsigned slot=0;slot<Facades::Columns*Facades::Rows;++slot) {
                if (!facadeReflections_.NeedsClear(slot)) continue;
                LONG x=LONG(slot%Facades::Columns*Facades::Tile);
                LONG y=LONG(slot/Facades::Columns*Facades::Tile);
                cleared[count++]={x,y,x+LONG(Facades::Tile),y+LONG(Facades::Tile)};
            }
            if (count) cl_->ClearRenderTargetView(view,neutral,count,cleared);
        }
        facadeReflections_.Cleared();
        RunLightPass(facadePass,view,facadeMap.width,facadeMap.height,cb.gpu,source,
                     {ds.res.Get(),kDepthRead},geometry,albedo,atlas,{},emission);
        Transition(facadeMap.texture.Get(),facadeMap.state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        nativeBuildings={facadeMap.texture.Get(),kLightFormat};
        lighting_.facadeCaptured=true;
    }
    if (injectAir) {
        Transition(froxel.texture.Get(),froxel.state,D3D12_RESOURCE_STATE_RENDER_TARGET);
        RunLightPass(injectAir,MapView(FroxelAir),froxel.width,froxel.height,cb.gpu,
                     {},{},{},{},atlas);
        Transition(froxel.texture.Get(),froxel.state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        lighting_.froxelsDrawn=true;
        if (audit_.enabled) ++audit_.count.froxelFrames;
    }
    if (volumeProgram) {
        Transition(volume.texture.Get(),volume.state,D3D12_RESOURCE_STATE_RENDER_TARGET);
        RunLightPass(volumeProgram,MapView(SolarAir),volume.width,volume.height,cb.gpu,
                     {},{ds.res.Get(),kDepthRead},{},{},atlas,{},{},nullptr,{},fogCells);
        Transition(volume.texture.Get(),volume.state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    Transition(radiance.texture.Get(), radiance.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    RunLightPass(program, MapView(Radiance), rt.w, rt.h, cb.gpu, source, {ds.res.Get(), kDepthRead},
                 geometry,albedo,atlas,air,emission,nullptr,nativeBuildings,fogCells);
    Transition(radiance.texture.Get(), radiance.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    // Optional measurement: replay this very draw from the same pre-light
    // colour, depth, G-buffer and shadows. Disable ONLY light transport from
    // street luminaires. Lens, haze, vehicle lights and all tile lists stay.
    if ((audit_.lampControl || audit_.csmControl || audit_.materialControl || audit_.solarControl || audit_.lensControl) && AllocateMap(ControlRadiance,rt.w,rt.h) &&
        AllocateMap(ControlDisplay,rt.w,rt.h) && AllocateMap(LitDisplay,rt.w,rt.h)) {
        auto* display = LightingPipeline(mc3pc::lighting::DisplayRadiance, kBgra);
        if (display) {
            SceneData experiment = scene;
            if (audit_.materialControl) experiment.grid.skyMap[2]=1;
            else if (audit_.csmControl) experiment.grid.toKey[3]=0;
            else if (audit_.solarControl) experiment.grid.airVolume[0]=0;
            else if (audit_.lensControl) {
                for (auto& emitter : experiment.grid.sources)
                    if (emitter.street>2.5f) emitter.street=2.f;
            } else for (auto& emitter : experiment.grid.sources)
                if (emitter.street > 0) emitter.reach = 0;
            Alloc off = Upload((sizeof(scene) + 255) & ~size_t(255), 256);
            std::memcpy(off.cpu, &experiment, sizeof(scene));
            auto& control = lightMaps_[ControlRadiance];
            Transition(control.texture.Get(), control.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
            RunLightPass(program, MapView(ControlRadiance), rt.w, rt.h, off.gpu, source,
                         {ds.res.Get(), kDepthRead},geometry,albedo,atlas,air,emission,nullptr,nativeBuildings,fogCells);
            Transition(control.texture.Get(), control.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            RunLightPass(display, MapView(ControlDisplay), rt.w, rt.h, cb.gpu,
                         {control.texture.Get(), kLightFormat}, {}, {}, {});
            RunLightPass(display, MapView(LitDisplay), rt.w, rt.h, cb.gpu,
                         {radiance.texture.Get(), kLightFormat}, {}, {}, {});
            lighting_.lampComparison = true;
        }
    }
    if (materialResolve &&
        AllocateMap(BounceIrradiance,(rt.w+1)/2,(rt.h+1)/2) &&
        AllocateMap(Relit,rt.w,rt.h)) {
        auto* gather=LightingPipeline(mc3pc::lighting::DiffuseBounce,kLightFormat);
        auto* apply=LightingPipeline(mc3pc::lighting::ApplyDiffuseBounce,kLightFormat);
        if (gather && apply) {
            auto& indirect=lightMaps_[BounceIrradiance];
            auto& relit=lightMaps_[Relit];
            const LightView lit{radiance.texture.Get(),kLightFormat};
            const LightView depthView{ds.res.Get(),kDepthRead};
            Transition(indirect.texture.Get(),indirect.state,D3D12_RESOURCE_STATE_RENDER_TARGET);
            RunLightPass(gather,MapView(BounceIrradiance),indirect.width,indirect.height,cb.gpu,
                         lit,depthView,geometry,albedo,nullptr,{},emission);
            Transition(indirect.texture.Get(),indirect.state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            Transition(relit.texture.Get(),relit.state,D3D12_RESOURCE_STATE_RENDER_TARGET);
            RunLightPass(apply,MapView(Relit),rt.w,rt.h,cb.gpu,lit,depthView,geometry,albedo,nullptr,
                         {indirect.texture.Get(),kLightFormat});
            Transition(relit.texture.Get(),relit.state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            lighting_.bounceDrawn=true;
        }
    }
    if (materialResolve) lighting_.reflectionsDrawn=ShadeRoadReflections(rt,ds,geometry);
    Transition(rt.res.Get(), rt.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    auto* image = ExposeScene(rt, ds, scene.grid, cb.gpu);
    LightView glints{};
    if (sunGlintPass) {
        auto& highlights=lightMaps_[SolarHighlights];
        Transition(highlights.texture.Get(),highlights.state,D3D12_RESOURCE_STATE_RENDER_TARGET);
        RunLightPass(sunGlintPass,MapView(SolarHighlights),highlights.width,highlights.height,cb.gpu,
                     {radiance.texture.Get(),kLightFormat},{ds.res.Get(),kDepthRead},geometry,{},atlas);
        Transition(highlights.texture.Get(),highlights.state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        glints={highlights.texture.Get(),kLightFormat};
        lighting_.solarGlints=true;
    }
    RunLightPass(tone, View(rt), rt.w, rt.h, cb.gpu, {image, kLightFormat}, {}, {}, {},nullptr,glints);
    lighting_.localDrawn = true;
    Transition(ds.res.Get(), ds.state, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    if (audit_.enabled) {
        ++audit_.count.litStreets;
        audit_.count.projectedBeams += projectors_.Size();
        audit_.count.contactVehicles += contacts_.Size();
        for (uint32_t i = 0; i < contacts_.Size(); ++i)
            for (unsigned j = 0; j < 4; ++j)
                audit_.count.contactWheels += (contacts_.LiveWheels(i) >> j) & 1u;
        for (uint32_t j = 0; j < lights.Size(); ++j) {
            switch (lights.Kind(j)) {
                case mc3pc::LightKind::Street: ++audit_.count.streetLights; break;
                case mc3pc::LightKind::Rear: {
                    ++audit_.count.tailLights;
                    const auto& source = scene.grid.sources[j];
                    const float* axis = source.lamp.direction;
                    if (axis[0]*axis[0]+axis[1]*axis[1]+axis[2]*axis[2]>.01f)
                        ++audit_.count.directionalTails;
                    if (source.rear>1.45f) ++audit_.count.brakeLights;
                    break;
                }
                case mc3pc::LightKind::Head: ++audit_.count.headLights; break;
                default: break;
            }
        }
    }
    return true;
}

