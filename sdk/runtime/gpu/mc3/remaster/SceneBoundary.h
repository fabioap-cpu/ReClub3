#pragma once

#include <cstdint>

#include "gpu/backend.h"
#include "gpu/ext.h"
#include "gpu/mc3/NativeDraw.h"
#include "gpu/mc3/remaster/StreetLights.h"

namespace gpu::mc3pc {

// Borrowed for a single call. Releasing a target can invalidate the Target
// pointer, and replacing it can preserve its Data and dimensions.
struct SceneAttachment {
    const Target* target;
    const void* resource;
    SceneAttachment(const Target* t) noexcept : target(t), resource(t ? t->res.Get() : nullptr) {}
};

// Reset once per frame. Identify the main colour and depth on their joint
// clear. Accept one whole-scene transfer to the half-resolution chain. With
// motion blur enabled that transfer precedes the player's car and glow.
struct SceneBoundary {
    static constexpr std::uint32_t width = 720, height = 480;
    std::uint32_t color = 0, depth = 0;

    void Clear(SceneAttachment rt, SceneAttachment ds, std::uint32_t flags, float z) noexcept {
        constexpr std::uint32_t both = kClearTarget | kClearZ;
        if (color || (flags & both) != both || z != 1.0f || !FullPair(rt, ds)) return;
        color = rt.target->data;
        depth = ds.target->data;
        colorResource = rt.resource;
        depthResource = ds.resource;
    }

    bool Matches(SceneAttachment rt, SceneAttachment ds) const noexcept {
        return color && FullPair(rt, ds) && rt.target->data == color && ds.target->data == depth &&
               rt.resource == colorResource && ds.resource == depthResource;
    }

    // Only the main camera can supply projection constants. Call this after
    // UploadConstants. ReadSceneProjection separately rejects orthographic UI.
    bool World(const NativeDrawPacket& p, SceneAttachment rt, SceneAttachment ds) noexcept {
        const auto& k = p.pipeline;
        const auto& v = p.viewport;
        if (consumed || !p.vertex.fixed_transform || !k.zen || !k.zwrite || !(k.wmask & 7) ||
            k.zbias || k.zslope || v.w != width || v.h != height || v.min_z != 0 || v.max_z != 1 ||
            !Covers(p, width, height) || !Matches(rt, ds)) return false;
        world = true;
        return true;
    }

    // Call once the binding code has processed CPU writes and resolved the
    // actual sampled resource. Raw Z flags can stay set when no DSV is bound.
    bool Consume(const NativeDrawPacket& p, const NativeMesh& mesh, const Target* rt, const Target* ds,
                 const StageInfo& stages, const void* stageZero) noexcept {
        if (consumed || !world || ds || !rt || rt->depth || rt->environment ||
            rt->gw != width / 2 || rt->gh != height / 2 || !rt->data || rt->data == color ||
            rt->data == depth || !stages.rt[0] || stageZero != colorResource) return false;

        // Earlier RGB-only copies feed visibility and lens effects. A later
        // alpha-only pass reads scene depth. Neither is the scene transfer.
        const auto& k = p.pipeline;
        if (mesh.primitive != MeshPrimitive::TriangleStrip || mesh.count != 4 || !mesh.pretransformed ||
            p.vertex.prog || p.pixel.programmable || !k.blend || (k.src != 1 && k.src != 0x302) ||
            k.dst || k.wmask != 15 || !Covers(p, rt->gw, rt->gh)) return false;
        const auto& image = p.images[0];
        const auto& d = image.desc;
        if (!image || image.format->host != Host::BGRA8 || image.format->compressed || image.format->depth ||
            d.data != color || d.width != width || d.height != height || !d.linear || d.cube || d.depth != 1)
            return false;
        consumed = true;
        return true;
    }

    // The game submits a contiguous block of vehicle lights and street
    // billboards after glow. Either family may be absent. Run just before
    // the first following draw. The same lens sprites also occur earlier,
    // so their image alone cannot identify this transition.
    bool ConsumeLights(SceneAttachment rt, SceneAttachment ds, const DrawShaders& sh, const PsoKey& k,
                       std::uint64_t image, std::uint32_t prim, std::uint32_t count,
                       bool knownHud=false) noexcept {
        if (!consumed || lightsClosed) return false;
        const bool emitter = IsVehicleFlare(sh, k, image, prim, count) ||
                             IsFixedStreetCone(sh,k,image,prim,count) ||
                             IsStreetBillboard(sh, k, image, prim, count);
        if (!lightsPending && !emitter && !knownHud) return false;
        if (!Matches(rt, ds)) {
            // Never delay an interrupted group until after an overlay.
            lightsClosed = lightsPending;
            return false;
        }
        if (emitter) {
            lightsPending = true;
            return false;
        }
        lightsClosed = true;
        return true;
    }

private:
    // The D3D12 frame holds retired resources until the GPU fence passes.
    // These identities are compared only, never dereferenced or released.
    const void* colorResource = nullptr;
    const void* depthResource = nullptr;
    bool world = false, consumed = false;
    bool lightsPending = false, lightsClosed = false;

    static bool FullPair(SceneAttachment rt, SceneAttachment ds) noexcept {
        const auto* c = rt.target;
        const auto* z = ds.target;
        return c && z && rt.resource && ds.resource && rt.resource != ds.resource &&
               c->data && z->data && c->data != z->data && !c->depth && z->depth &&
               !c->environment && !z->environment && c->gw == width && c->gh == height &&
               z->gw == width && z->gh == height && c->w && c->h && c->w == z->w && c->h == z->h;
    }

    static bool Covers(const NativeDrawPacket& p, std::uint32_t w, std::uint32_t h) noexcept {
        const auto& v = p.viewport;
        if (v.x || v.y || v.w < w || v.h < h) return false;
        const auto& r = p.scissors;
        return !p.scissor_count || (!r[0] && !r[1] && r[2] >= w && r[3] >= h);
    }
};

}  // namespace gpu::mc3pc
