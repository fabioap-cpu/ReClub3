// The depth target is in PS_RESOURCE until the lighting pass is complete.
// A missing camera or a rejected cut simply displays the sharp current frame.
ID3D12Resource* D3D12Backend::ExposeScene(Target& rt, Target& ds,
                                         const mc3pc::LightGrid& grid,
                                         D3D12_GPU_VIRTUAL_ADDRESS displayData) {
    const auto sharpMap=lighting_.reflectionsDrawn ? ReflectedScene : (lighting_.bounceDrawn ? Relit : Radiance);
    auto* sharp = lightMaps_[sharpMap].texture.Get();
    const float strength = .01f * float(mc3::shutterStrength.load(std::memory_order_relaxed));
    if (!(strength>0) || !mc3::active.load(std::memory_order_relaxed) ||
        mc3::paused.load(std::memory_order_relaxed) || mc3::graphicsActive.load(std::memory_order_relaxed)) {
        motionHistory_.Forget();
        return sharp;
    }

    mc3pc::MotionHistory::View view{};
    view.frame=presents_;
    view.axes=lighting_.axes;
    view.width=rt.w;
    view.height=rt.h;
    const auto& camera=lighting_.uniforms.projection;
    std::copy_n(camera.rays,4,view.rays);
    std::copy_n(camera.depth,4,view.depth);
    view.count=contacts_.Size();
    static_assert(mc3pc::VehicleContactList::Capacity==12);
    static_assert(offsetof(mc3pc::VehicleContact,wheel)==sizeof(mc3pc::MotionPose));
    for (unsigned j=0;j<view.count;++j)
        std::memcpy(&view.pose[j],&grid.vehicles[j],sizeof(view.pose[0]));

    mc3pc::MotionUniforms motion{};
    if (!motionHistory_.Advance(motion,view,exposureSeconds_,strength)) {
        if (audit_.enabled) ++audit_.count.motionResets;
        return sharp;
    }
    for (unsigned j=0;j<144;++j) motion.mask[j/4][j%4]=grid.tiles[j].bits[2];
    auto* velocityProgram=LightingPipeline(mc3pc::lighting::Velocity,kLightFormat);
    auto* shutterProgram=LightingPipeline(mc3pc::lighting::Shutter,kLightFormat);
    if (!velocityProgram || !shutterProgram || !AllocateMap(Velocity,rt.w,rt.h) ||
        !AllocateMap(Exposed,rt.w,rt.h)) {
        if (audit_.enabled) ++audit_.count.motionFailures;
        return sharp;
    }
    Alloc cb=Upload((sizeof(motion)+255)&~size_t(255),256);
    std::memcpy(cb.cpu,&motion,sizeof(motion));
    auto& vectors=lightMaps_[Velocity];
    auto& image=lightMaps_[Exposed];
    Transition(vectors.texture.Get(),vectors.state,D3D12_RESOURCE_STATE_RENDER_TARGET);
    RunLightPass(velocityProgram,MapView(Velocity),rt.w,rt.h,cb.gpu,{}, {},
                 {ds.res.Get(),kDepthRead},{lightMaps_[Surfaces].texture.Get(),kLightFormat});
    Transition(vectors.texture.Get(),vectors.state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Transition(image.texture.Get(),image.state,D3D12_RESOURCE_STATE_RENDER_TARGET);
    RunLightPass(shutterProgram,MapView(Exposed),rt.w,rt.h,cb.gpu,
                 {sharp,kLightFormat},{vectors.texture.Get(),kLightFormat},{},{});
    Transition(image.texture.Get(),image.state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    lighting_.motionDrawn=true;
    if (audit_.enabled) {
        ++audit_.count.motionPasses;
        audit_.count.motionPairs+=motionHistory_.Pairs();
    }
    // Diagnostic only. Neither display copy is sampled by the title.
    if (audit_.motionControl && !lighting_.lampComparison &&
        AllocateMap(ControlDisplay,rt.w,rt.h) && AllocateMap(LitDisplay,rt.w,rt.h)) {
        if (auto* display=LightingPipeline(mc3pc::lighting::DisplayRadiance,kBgra)) {
            RunLightPass(display,MapView(ControlDisplay),rt.w,rt.h,displayData,
                         {sharp,kLightFormat},{},{},{});
            RunLightPass(display,MapView(LitDisplay),rt.w,rt.h,displayData,
                         {image.texture.Get(),kLightFormat},{},{},{});
            lighting_.motionComparison=true;
        }
    }
    return image.texture.Get();
}
