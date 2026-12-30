#pragma once
#include "gpu/mc3/remaster/GrassBed.h"
#include "gpu/mc3/remaster/ShadowGeometry.h"

namespace gpu::mc3pc {

// Read the actual fixed-transform positions. The native mesh assembler
// can supply a strip or a list, gathered or split streams, and 16/32-bit
// indices with a signed base. Reject unrecognised declarations.
inline bool CollectLawn(GrassBed& bed, TurfLayout layout, const Assembled& a,
                        const DrawConstants& dc, const WorldAxes& axes,
                        const SceneProjection& camera) {
    if (!axes.Valid() || a.topology!=Topology::Triangles || a.pretransformed || !a.vertex_count ||
        (a.index_count && !a.index_src) || (a.regs&1)==0 || !a.buffer_count) return false;
    auto attribute = [&](unsigned slot, unsigned bytes) -> const VertexBuffer* {
        const auto& spec=a.elements[slot];
        if ((a.regs & (1u<<slot))==0 || spec.buffer>=a.buffer_count ||
            ((a.decode>>(4*slot))&15u)!=kDecodeNone) return nullptr;
        if (spec.format != DXGI_FORMAT_R32G32B32_FLOAT && spec.format != DXGI_FORMAT_R32G32B32A32_FLOAT &&
            !(bytes==8 && spec.format==DXGI_FORMAT_R32G32_FLOAT)) return nullptr;
        const auto& stream=a.buffers[spec.buffer];
        if (!stream.src || stream.stride<bytes ||
            uint64_t(a.vertex_count-1)*stream.stride+spec.offset+bytes>stream.bytes) return nullptr;
        return &stream;
    };
    const auto* positions=attribute(0,12);
    const auto* texcoords=attribute(9,8);
    if (!positions || (!texcoords && layout!=TurfLayout::Lawn && layout!=TurfLayout::Dry)) return false;
    auto corner = [&](uint32_t element, GrassBed::Corner& result) {
        uint32_t v;
        if (!shadow_detail::Index(a,element,v)) return false;
        float model[3], uv[2]{}, view[3], world[3];
        std::memcpy(model,positions->src+size_t(v)*positions->stride+a.elements[0].offset,12);
        if (texcoords) std::memcpy(uv,texcoords->src+size_t(v)*texcoords->stride+a.elements[9].offset,8);
        for (int j=0; j<3; ++j) {
            const float* row=j==2 ? dc.wvp+12 : dc.wv+j*4;
            view[j] = model[0]*row[0]+model[1]*row[1]+model[2]*row[2]+row[3];
        }
        axes.ToWorld(view,world);
        result = {world[0],world[1],world[2],uv[0],uv[1]};
        return true;
    };
    const auto count=a.index_count ? a.index_count : a.draw_count;
    if (count<3 || (!a.strip && count%3) || (!a.index_count && count>a.vertex_count)) return false;
    GrassBed::Corner v[3]{};
    for (uint32_t i=0; i<count; ++i) {
        if (!corner(i,v[i%3])) return false;
        if (i>=2 && (a.strip || i%3==2)) bed.Triangle(v[0],v[1],v[2],layout,axes,camera.rays);
    }
    return true;
}

} // namespace gpu::mc3pc
