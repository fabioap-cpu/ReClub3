#pragma once

// Additional static surfaces for MaterialPipeline when SelectMaterial returns
// Original. The caller also checks !lighting_.complete and the current main
// colour/depth pair via lighting_.boundary.Matches(bound_rt_, bound_ds_).
#include "gpu/mc3/NativeDraw.h"
#include "gpu/mc3/remaster/Materials.h"

namespace gpu::mc3pc {

// Stable profile number in shaders/remaster/profiles.tsv.
inline constexpr std::uint32_t kCitySurfaceProfile = 11;

inline bool IsCitySurface(const MaterialPass& draw, const NativeDrawPacket& packet,
                          const DrawShaders& sh, const PsoKey& k) noexcept {
    // Depth-writing static surfaces only. Transparent overlays and
    // biased decals must not replace the underlying material attributes.
    if (!sh.fixed_transform || sh.prog || sh.sprite || sh.quad ||
        !k.has_rt || !k.has_ds || !k.zen || !k.zwrite || k.zfunc != 0x203 ||
        (k.sten && k.sfunc != 0x207) || k.zbias || k.zslope != 0 || !draw.solid || draw.alpha ||
        draw.cull > 1 || (draw.mask != 15 && draw.mask != 7) ||
        (draw.primitive != uint32_t(MeshPrimitive::TriangleStrip) &&
         draw.primitive != uint32_t(MeshPrimitive::Triangles))) return false;

    const auto& v = packet.viewport;
    if (v.x || v.y || v.w != 720 || v.h != 480 || v.min_z != 0 || v.max_z != 1) return false;
    const auto& clip = packet.scissors;
    if (packet.scissor_count && (clip[0] || clip[1] || clip[2] < v.w || clip[3] < v.h)) return false;

    // These are the compiled view-position interfaces, independent of texture
    // content. The dual-texture layer retains the game's light contribution.
    const bool layer = draw.vertex == 0x9C363A605C7F4AA1ull || draw.vertex == 0x9D767D58FCC3E03Cull;

    const bool single = layer && (draw.pixel == 0x66F7798ACE2786B6ull ||
                                  draw.pixel == 0xFE4EDF84AEEEA3F3ull ||
                                  draw.pixel == 0xB0557A7C49941005ull);
    const bool dual = layer && draw.pixel == 0xF8021E027F189EB0ull;
    const bool detail = (draw.vertex == 0x999DB1D170176611ull || draw.vertex == 0xB0BA4DC14BB73F53ull) &&
                        draw.pixel == 0xD02E5AE370EB0F51ull;
    // The alpha test runs in the material output, before all attachments.
    if (packet.uniforms.misc[1]!=7.0f && !(single && draw.pixel==0xFE4EDF84AEEEA3F3ull)) return false;
    if (!single && !dual && !detail) return false;

    for (unsigned i = 0; i != 4; ++i) {
        const auto& t = packet.images[i];
        if (draw.texture[i].rendered) return false;
        if (i >= (single ? 1u : 2u)) {
            if (t) return false;
            continue;
        }
        if (!t || !t.desc.data || t.desc.width < 32 || t.desc.height < 32 ||
            t.desc.cube || t.desc.depth != 1 || t.desc.linear || t.format->depth) return false;
        const auto host=t.format->host;
        if (host!=Host::BC1 && host!=Host::BC2 && host!=Host::BC3 && host!=Host::BGRA8) return false;
    }
    return true;
}

} // namespace gpu::mc3pc