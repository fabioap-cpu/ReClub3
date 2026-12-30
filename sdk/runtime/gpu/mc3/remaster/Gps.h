#pragma once

// Route only the game's verified GPS assets to their native material.
// Call for the active main colour and depth pair, within the Remaster path.
#include "gpu/mc3/remaster/StreetLights.h"

namespace gpu::mc3pc {

enum class GpsDraw : uint8_t { None, Pointer, Arrow };

inline GpsDraw MatchGpsDraw(const Assembled& a,const DrawShaders& sh,const PsoKey& k,
                            const DrawConstants& c,uint64_t image,
                            uint32_t prim,uint32_t count) noexcept {
    if (!k.has_rt || !k.has_ds || !k.zen || !k.zwrite || k.zfunc!=0x203 || k.cull ||
        sh.prog || !sh.fixed_transform || sh.sprite || sh.quad || a.pretransformed ||
        a.topology!=Topology::Triangles || a.decode || !a.vertex_count || !a.buffer_count ||
        a.buffer_count>a.buffers.size() || c.surf[0]!=720 || c.surf[1]!=480 ||
        (a.index_count ? !a.index_src || a.index_count!=count : a.draw_count!=count))
        return GpsDraw::None;
    if (image==0x79ABB2EC1C7E8654ull && prim==6 && count==545 && a.strip && a.regs==0x205 &&
        sh.vh==0xB837D97FA59308F2ull && sh.ph==0xB1ABB96016740B8Aull &&
        !k.blend && k.wmask==15 && c.texsize[0][0]==16 && c.texsize[0][1]==16)
        return GpsDraw::Arrow;
    if (image!=0x05EEB79DC3F3D6D6ull || prim!=5 || count!=3 || a.strip ||
        sh.vh!=0x9D767D58FCC3E03Cull || sh.ph!=0x66F7798ACE2786B6ull ||
        !k.blend || k.src!=0x302 || k.dst!=0x303 || k.op!=0x8006 || k.wmask!=7 ||
        !street_detail::Layout(a,c,8.f,8.f,3)) return GpsDraw::None;
    // White is shared widely. Only the exact upright local triangle is a GPS
    // pointer. Matrix rotation, camera scale and player tint are all dynamic.
    constexpr float horizontal[]{0,-.7f,.7f};
    street_detail::Vertex v;
    for (unsigned j=0;j<3;++j) {
        if (!street_detail::Read(a,j,v) || v.p[0]!=horizontal[j] || v.p[1]!=0 ||
            v.p[2]!=(j ? 1.1f : -1.1f)) return GpsDraw::None;
    }
    return GpsDraw::Pointer;
}

} // namespace gpu::mc3pc
