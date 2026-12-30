#pragma once

// A complete description of one draw. The producer owns the title's state.
// Only the fenced payloads of streams and textures remain external.
#include "gpu/backend_common.h"
#include "gpu/mc3/NativePixelStage.h"
#include "gpu/mc3/NativeSamplers.h"
#include "gpu/mc3/NativeTexture.h"
#include "gpu/mc3/remaster/WorldAxes.h"
#include "gpu/mc3/NativeSurface.h"
#include "gpu/mc3/NativeVertexStage.h"

#include <array>
#include <memory>

namespace gpu {

struct NativeClearPacket {
    NativeSurfaceView rt, zs;
    Viewport viewport;
};

struct NativeDrawPacket {
    NativeVertexStage vertex;
    NativePixelStage pixel;
    NativeSamplers samplers;
    NativeTextureBindings images;
    std::array<std::unique_ptr<StagePalette>, 4> palettes;
    // Optional independent input snapshot for the differential diagnostic.
    // Normal packets never copy the title's state or retain shader objects.
    std::unique_ptr<State> comparison;
    NativeSurfaceView rt, zs;
    Viewport viewport;
    std::array<uint32_t, 4> scissors{};
    uint32_t scissor_count = 0;
    uint32_t stencilReference = 0, anisotropy = 0;
    float blendFactor[4]{};
    PsoKey pipeline{};

    // Store colours packed, and allocate the eight-light block only for
    // fixed transform draws. GPU-specific extent/texel values are bound later.
    struct Uniforms {
        uint32_t colours[18]{};
        uint32_t textureFactor = 0, fogColour = 0;
        float fog[4]{}, misc[4]{}, depth[4]{}, inverseScale = 1;
        float bump[4][4]{}, luminance[4][2]{};
        struct FixedGeometry : DrawConstants {
            mc3pc::WorldAxes axes;
        };
        std::unique_ptr<FixedGeometry> lighting;
    } uniforms;
};

void CaptureNativeDraw(const State&, const NativeMesh&, NativeDrawPacket&);
void ResolveNativeOutput(const NativeDrawPacket&, const TargetBase* depth, PsoKey& output);
void ResolveNativeUniforms(const NativeDrawPacket&, const StageInfo&, GuestExtent, float scale, DrawConstants&);
RECT NativeScissor(const NativeDrawPacket&, uint32_t width, float pixelsX, float pixelsY);

}  // namespace gpu
