#include "gpu/mc3/NativeDraw.h"
#include "gpu/mc3/RenderAudit.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "app/app.h"

namespace gpu {
namespace {

Topology MeshTopology(MeshPrimitive p) {
    switch (p) {
        case MeshPrimitive::Points: return Topology::Points;
        case MeshPrimitive::Lines:
        case MeshPrimitive::LineLoop:
        case MeshPrimitive::LineStrip: return Topology::Lines;
        default: return Topology::Triangles;
    }
}

void CaptureUniforms(const State& s, NativeDrawPacket& packet) {
    auto& inputs = packet.uniforms;
    const auto shaders = ResolveNativeVertexStage(packet.vertex);
    inputs.textureFactor = s.rs[kRsTextureFactor];
    inputs.fogColour = s.rs[kRsFogColor];
    for (unsigned i = 0; i != 8; ++i) {
        inputs.colours[2*i] = SimpleState(s, kMPsConstant0 + 4*i);
        inputs.colours[2*i + 1] = SimpleState(s, kMPsConstant1 + 4*i);
    }
    inputs.colours[16] = SimpleState(s, kMPsFinalConstant0);
    inputs.colours[17] = SimpleState(s, kMPsFinalConstant1);
    for (size_t i = 0; i != 4; ++i) {
        const auto& t = s.tss[i];
        inputs.bump[i][0] = Bits(t[kTssBumpEnvMat00]);
        inputs.bump[i][1] = Bits(t[kTssBumpEnvMat01]);
        inputs.bump[i][2] = Bits(t[kTssBumpEnvMat10]);
        inputs.bump[i][3] = Bits(t[kTssBumpEnvMat11]);
        inputs.luminance[i][0] = Bits(t[kTssBumpEnvLScale]);
        inputs.luminance[i][1] = Bits(t[kTssBumpEnvLOffset]);
    }

    // Projection range, clip units and alpha tests are calculated before the
    // command leaves the producing thread. A draw never reads a later camera.
    DrawConstants c{};
    FillSurfaceConstants(s, {1, 1}, c);
    FillFogConstants(s, shaders.prog, c);
    FillDepthConstants(s, shaders, packet.pipeline, c);
    inputs.inverseScale = c.surf[2];
    std::memcpy(inputs.fog, c.fog, sizeof(c.fog));
    std::memcpy(inputs.misc, c.misc, sizeof(c.misc));
    std::memcpy(inputs.depth, c.zparams, sizeof(c.zparams));

    if (shaders.fixed_transform) {
        GuestExtent size{};
        SurfaceSize(s.rt.header ? s.rt : s.zs, size.w, size.h);
        inputs.lighting = std::make_unique<NativeDrawPacket::Uniforms::FixedGeometry>();
        inputs.lighting->axes = mc3pc::WorldAxes::FromView(s.transforms[2].data());
        FillTransformConstants(s, size, *inputs.lighting);
        FillLightConstants(s, shaders.fk, *inputs.lighting);
    }
}
}  // namespace

void CaptureNativeDraw(const State& s, const NativeMesh& mesh, NativeDrawPacket& packet) {
    if (SpriteOnStage3(s, uint32_t(mesh.primitive))) {
        CaptureNativeDraw(SpriteStageZero(s), mesh, packet);
        return;
    }
    packet.vertex = CaptureNativeVertexStage(s, mesh);
    packet.pixel = CaptureNativePixelStage(s);
    packet.samplers = CaptureNativeSamplers(s);
    packet.anisotropy = app::Get().aniso;
    packet.viewport = s.viewport;
    packet.scissor_count = s.scissor_count;
    if (s.scissor_count) std::copy_n(s.scissors.begin(), 4, packet.scissors.begin());
    Color(SimpleState(s, kMBlendColor), packet.blendFactor);
    packet.stencilReference = SimpleState(s, kMStencilRef) & 255;
    static const bool check = mc3pc::Switch("MC3_RENDER_CHECK") && mc3pc::Switch("MC3_RENDER_AUDIT");
    if (check) {
        // Prime stride avoids following one mesh when consecutive frames are
        // almost identical. Freeze the mutable shaders before queuing the draw.
        static thread_local unsigned sample;
        static const bool exhaustive = mc3pc::Switch("MC3_RENDER_CHECK_ALL");
        if (exhaustive || (sample++ % 47u) == 0) {
            auto& copy = packet.comparison;
            copy = std::make_unique<State>(s);
            if (s.vs) {
                copy->vs = std::make_shared<VertexShader>(*s.vs);
                copy->vs->hash = 0;
            }
            if (s.ps) copy->ps = std::make_shared<PixelShader>(*s.ps);
        }
    }
    for (int i = 0; i < 4; ++i) {
        const auto& image = packet.images.resolve(size_t(i), s.textures[size_t(i)]);
        if (image && image.desc.format == 0x0B && s.palettes[size_t(i)]) {
            auto& palette = packet.palettes[size_t(i)];
            palette = std::make_unique<StagePalette>();
            ReadStagePalette(s, i, image.desc, *palette);
        }
    }

    const auto topology = MeshTopology(mesh.primitive);
    packet.pipeline.topo = uint32_t(topology);
    KeyBlend(s, packet.pipeline);
    KeyDepthStencil(s, topology, nullptr, packet.pipeline);
    KeyRasterizer(s, topology, packet.pipeline);
    CaptureUniforms(s, packet);
}

void ResolveNativeOutput(const NativeDrawPacket& packet, const TargetBase* depth, PsoKey& output) {
    output = packet.pipeline;
    if (depth) {
        output.zslope *= float(depth->w) / depth->gw;
    } else {
        output.zen = output.zwrite = output.zfunc = output.sten = 0;
        output.sfunc = output.smask = output.swmask = 0;
        output.sfail = output.szfail = output.spass = 0;
        output.zslope = 0;
    }
}

void ResolveNativeUniforms(const NativeDrawPacket& p, const StageInfo& stages, GuestExtent size,
                           float scale, DrawConstants& c) {
    const auto& u = p.uniforms;
    if (u.lighting) c = *u.lighting;
    c.surf[0] = float(size.w);
    c.surf[1] = float(size.h);
    c.surf[2] = u.inverseScale;
    c.surf[3] = p.pipeline.topo == uint32_t(Topology::Points) ? scale : 0.0f;
    std::memcpy(c.fog, u.fog, sizeof(c.fog));
    std::memcpy(c.zparams, u.depth, sizeof(c.zparams));
    std::memcpy(c.misc, u.misc, sizeof(c.misc));
    for (int i = 0; i < 18; ++i) Color(u.colours[i], c.pc[i]);
    Color(u.fogColour, c.fog_color);
    Color(u.textureFactor, c.tfactor);
    std::memcpy(c.bump, u.bump, sizeof(c.bump));
    for (int i = 0; i < 4; ++i) {
        const auto& image = p.images[size_t(i)];
        if (image) BindTexelConstants(i, image.desc, stages, c);
        if (stages.rt[i] && p.vertex.viewportOffset) c.rtshift[i] = -0.5f * scale;
        c.bumpl[i][0] = u.luminance[i][0];
        c.bumpl[i][1] = u.luminance[i][1];
    }
}

RECT NativeScissor(const NativeDrawPacket& p, uint32_t width, float pixelsX, float pixelsY) {
    return ClipViewport(p.viewport, p.scissor_count ? p.scissors.data() : nullptr, width, pixelsX, pixelsY);
}
}  // namespace gpu
