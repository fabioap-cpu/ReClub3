// Draw real ground cover once the opaque contacts have been resolved,
// before scene illumination, velocity, transparent effects and the HUD.
// Every instance contributes to the same colour, depth, normals and
// reflectance as the underlying terrain.
bool D3D12Backend::DrawGrass(Target& rt, Target& ds) {
    const auto& roots=grass_.Roots();
    if (audit_.enabled) {
        audit_.count.turfTriangles+=grass_.Tested();
        audit_.count.turfClipped+=grass_.Clipped();
    }
    if (roots.empty()) return true;
    if (!lighting_.axes.Valid() || !lighting_.hasSurface) return false;
    const auto& vertex=mc3pc::lighting::GrassVertex;
    const auto& pixel=mc3pc::lighting::GrassPixel;
    const uint64_t key[]{vertex.source,pixel.source,uint64_t(rt.fmt)};
    auto& pso=blit_psos_[Hash(key,sizeof(key))];
    if (!pso) {
        auto* vs=UseNativeProgram(vertex);
        auto* ps=UseNativeProgram(pixel);
        if (!vs || !ps) return false;
        auto d=FullScreenPipelineDesc(vs,ps,rt.fmt);
        const D3D12_INPUT_ELEMENT_DESC attributes[] = {
            {"ATTR",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
            {"ATTR",1,DXGI_FORMAT_R32_UINT,0,12,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1}
        };
        d.InputLayout={attributes,2};
        d.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        d.NumRenderTargets=4;
        d.RTVFormats[1]=kLightFormat;
        d.RTVFormats[2]=kReflectanceFormat;
        d.RTVFormats[3]=kReflectanceFormat;
        d.DSVFormat=kDepthFormat;
        d.DepthStencilState.DepthEnable=TRUE;
        d.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_GREATER_EQUAL;
        d.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;
        if (FAILED(dev_->CreateGraphicsPipelineState(&d,IID_PPV_ARGS(&pso)))) {
            LOG_FIRST(3,"d3d12: failed ground cover pipeline");
            return false;
        }
    }
    const float wet=weather_==mc3pc::SkyWeather::Rain ? 1.f :
                    weather_==mc3pc::SkyWeather::Cloud ? .38f : .07f;
    struct LawnView {
        mc3pc::SceneProjection projection;
        mc3pc::WorldAxes axes;
        float weather[4];
    } lawn{lighting_.uniforms.projection,lighting_.axes,{wet,1.f/rt.w,1.f/rt.h,mc3pc::GrassBed::Radius}};
    static_assert(sizeof(lawn)==96);
    Alloc cb=Upload(256,256);
    std::memcpy(cb.cpu,&lawn,sizeof(lawn));
    const auto bytes=static_cast<uint32_t>(roots.size()*sizeof(mc3pc::GrassBed::Root));
    Alloc vb=Upload(bytes,16);
    std::memcpy(vb.cpu,roots.data(),bytes);
    const D3D12_VERTEX_BUFFER_VIEW view{vb.gpu,bytes,sizeof(mc3pc::GrassBed::Root)};
    Transition(rt.res.Get(),rt.state,D3D12_RESOURCE_STATE_RENDER_TARGET);
    Transition(ds.res.Get(),ds.state,D3D12_RESOURCE_STATE_DEPTH_WRITE);
    for (auto map : {Surfaces,Reflectance,MaterialLight}) {
        auto& m=lightMaps_[map];
        Transition(m.texture.Get(),m.state,D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    const D3D12_CPU_DESCRIPTOR_HANDLE colour[]{View(rt),MapView(Surfaces),MapView(Reflectance),MapView(MaterialLight)};
    const auto depth=Cpu(dsv_heap_.Get(),ds.view,dsv_inc_);
    cl_->OMSetRenderTargets(4,colour,FALSE,&depth);
    SetFullViewport(rt.w,rt.h);
    cl_->SetGraphicsRootSignature(root_.Get());
    cl_->SetPipelineState(pso.Get());
    cl_->SetGraphicsRootConstantBufferView(0,cb.gpu);
    cl_->IASetVertexBuffers(0,1,&view);
    // Three 5-vertex leaf strips and two degenerate joins.
    cl_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    cl_->DrawInstanced(19,static_cast<UINT>(roots.size()),0,0);
    cl_->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
    binds_={};
    if (audit_.enabled) {
        ++audit_.count.turfFrames;
        audit_.count.turfRoots+=roots.size();
    }
    return true;
}
