    // Private render resources. The scene and its depth buffer remain owned by
    // the game target cache. Only these intermediate maps belong to Remaster.
    static constexpr DXGI_FORMAT kLightFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
    static constexpr DXGI_FORMAT kReflectanceFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    static constexpr uint32_t kLightBase = kRtvCount + kFrames + 1;
    enum LightMap : uint32_t { Surfaces, Highlights, Scattered, Indirect, Reflectance, Radiance,
                               ControlRadiance, ControlDisplay, LitDisplay, Velocity, Exposed, SolarAir, MaterialLight, ResolvedSurface, ResolvedAlbedo, ResolvedLight, BounceIrradiance, Relit, FacadeAtlas, SolarHighlights,
                               ReflectionDepth2, ReflectionDepth4, ReflectionDepth8, ReflectionHits,
                               ReflectionHistoryA, ReflectionHistoryB, ReflectedScene, FroxelAir, LightMapCount };
    struct LightBuffer {
        ComPtr<ID3D12Resource> texture;
        D3D12_RESOURCE_STATES state{};
        uint32_t width = 0, height = 0;
    };
    struct LightView {
        ID3D12Resource* resource = nullptr;
        DXGI_FORMAT format = kBgra;
    };
    struct LightUniforms {
        mc3pc::SceneProjection projection{};
        float size[4]{};
        float atmosphere[4]{};
    };
    struct LightFrame {
        mc3pc::SceneBoundary boundary;
        mc3pc::StreetLightList lights;
        mc3pc::WorldAxes axes;
        const mc3pc::EnvironmentLighting* environment = nullptr;
        LightUniforms uniforms;
        bool camera = false;
        bool hasSurface = false;
        bool complete = false;
        bool localDrawn = false, lampComparison = false, bounceDrawn = false, facadeCaptured = false, solarGlints = false;
        bool motionDrawn = false, motionComparison = false, cachedLampMasks = false;
        bool reflectionsDrawn = false, froxelsDrawn = false;
        uint32_t shadowTiles = 0;
    } lighting_{};
    mc3pc::SolarLighting solar_{};
    uint32_t solarTime_ = 0;
    const mc3pc::EnvironmentLighting* lastSector_ = nullptr;
    void SelectEnvironment(const mc3pc::EnvironmentLighting* sector);
    LightBuffer lightMaps_[LightMapCount]{};
    std::array<D3D12_GPU_VIRTUAL_ADDRESS,5> dayLensBuffer_{};
    bool PrepareClouds();
    bool cloudTried_ = false, cloudReady_ = false;
    ComPtr<ID3D12Resource> cloudColumns_;
    ComPtr<ID3D12RootSignature> lightingRoot_;
    mc3pc::VehicleContactList contacts_;
    mc3pc::HeadlightProjection projectors_;
    mc3pc::StreetFixtures fixtures_;
    mc3pc::WorldLamps emission_;
    mc3pc::MapStreetLamps mapLamps_;
    bool mapLampsPrepared_=false;
    void PrepareMapLamps();
    struct LampShadowSlot { float world[3]{}; float opacity{}; };
    std::array<LampShadowSlot,3> lampShadowSlots_{};
    std::unique_ptr<mc3pc::LightGrid> capturedGrid_;
    mc3pc::MotionHistory motionHistory_;
    struct ReflectionHistory {
        mc3pc::WorldAxes axes;
        mc3pc::SceneProjection projection;
        uint64_t frame = 0;
        uint32_t width = 0, height = 0;
        unsigned city = ~0u;
    } reflectionHistory_{};
    bool ShadeRoadReflections(Target& rt,Target& ds,LightView geometry);
    std::chrono::steady_clock::time_point cameraTime_{};
    float exposureSeconds_ = 0;
    ID3D12Resource* ExposeScene(Target& rt, Target& ds, const mc3pc::LightGrid& grid,
                                 D3D12_GPU_VIRTUAL_ADDRESS displayData);
    LightBuffer shadowAtlas_{};
    mc3pc::ShadowGeometry shadows_;
    mc3pc::FacadeReflections facadeReflections_;
    mc3pc::CityFinish activeReflectionFacade_ = mc3pc::CityFinish::Authored;
    mc3pc::GrassBed grass_;
    mc3pc::TurfLayout activeTurf_=mc3pc::TurfLayout::None;
    bool DrawGrass(Target& rt, Target& ds);
    std::unordered_map<uint32_t, ComPtr<ID3D12PipelineState>> shadowPrograms_;
    bool AllocateShadowAtlas();
    ID3D12PipelineState* ShadowPipeline(const mc3pc::ShadowDraw& draw);
    ID3D12Resource* DrawShadows(mc3pc::LightGrid& grid);
    void CaptureLightMaps(uint64_t frame);
    D3D12_GPU_VIRTUAL_ADDRESS axisBuffer_ = 0;
    struct MaterialAxes {
        mc3pc::WorldAxes axes;
        float weather, pavingKind, binding, pavingResolution;
        float skySource[4]{}, skySourceColour[4]{};
        float skyAmbient[4]{0,0,0,-1};
        float paneLayout[4]{};
        float imageData[4]{}; // material family, audit tag, low 32 bits for the UV inspection pass
    } lastAxes_{};
    static_assert(sizeof(MaterialAxes) == 144);
    bool skyMaterial_ = false;
    unsigned activePaneLayout_ = 0;
    ComPtr<ID3D12Resource> paving_[2];
    bool pavingReady_ = false, pavingTried_ = false;
    uint32_t pavingSize_ = 4096, pavingLevels_ = 13;
    mc3pc::SkyWeather weather_ = mc3pc::SkyWeather::Unknown;
    bool PreparePaving();
    struct SurfaceMaps {
        ComPtr<ID3D12Resource> channel[2];
        uint32_t levels=0;
        bool attempted=false;
    };
    std::unordered_map<uint64_t,SurfaceMaps> surfaceMaps_;
    unsigned activeSurfaceBake_{};
    bool BindSurfaceMaps(DrawTextures& stages);
    bool lastPipelineWritesSurface_ = false;
    bool writesSurface_ = false;

    void ResetLighting(bool active);
    bool AllocateMap(LightMap map, uint32_t w, uint32_t h);
    bool PrepareSurface();
    void SetSurfaceBinding(bool attach);
    D3D12_CPU_DESCRIPTOR_HANDLE MapView(LightMap map);
    ID3D12PipelineState* LightingPipeline(const NativeShader& pixel, DXGI_FORMAT format);
    void RunLightPass(ID3D12PipelineState* pipeline, D3D12_CPU_DESCRIPTOR_HANDLE output, uint32_t w, uint32_t h,
                      D3D12_GPU_VIRTUAL_ADDRESS constants, LightView src0, LightView src1,
                      LightView src2, LightView src3, ID3D12Resource* shadowAtlas = nullptr,
                      LightView solarAir = {nullptr,kBgra},
                      LightView materialLight = {nullptr,kBgra},
                      const D3D12_CPU_DESCRIPTOR_HANDLE* materialTargets = nullptr,
                      LightView facadeAtlas = {nullptr,kBgra},
                      LightView froxelAtlas = {nullptr,kBgra});
    bool ShadeScene(Target& rt, Target& ds);
    bool FinishScene();
    bool IlluminateStreet(Target& rt, Target& ds);
    D3D12_GPU_VIRTUAL_ADDRESS RoadCoordinates(const mc3pc::WorldAxes& axes, uint64_t image);
