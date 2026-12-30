#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>

#include "gpu/backend.h"
#include "gpu/backend_common.h"
#include "gpu/ext.h"
#include "gpu/mc3/remaster/SceneProjection.h"

namespace gpu::mc3pc {

struct ShadowProjector {
    float rows[4][4];  // clip[i] = dot(rows[i], float4(positiveZView, 1))
    float rays[4];     // SceneProjection::rays for this camera
};
static_assert(sizeof(ShadowProjector) == 80);
static_assert(offsetof(DrawConstants, wvp) == 35*16 && offsetof(DrawConstants, wv) == 44*16);
static_assert(sizeof(VertexConstants) == 192*16);

enum class ShadowKind : uint8_t { Vehicle, Rigid, Building };

// Only GPU addresses in the current frame upload arena survive this call.
// Rebind the two required attributes as independent streams at offset zero.
// This works for interleaved, split, gathered and converted vertex streams.
struct ShadowDraw {
    ShadowKind kind{};
    uint8_t format[2]{};
    bool strip = false, trafficShell = false;
    uint32_t count = 0;
    int32_t baseVertex = 0;
    float center[3]{}, radius = 0;
    D3D12_GPU_VIRTUAL_ADDRESS constants = 0;
    D3D12_VERTEX_BUFFER_VIEW vertex[2]{};
    D3D12_INDEX_BUFFER_VIEW index{};

    uint32_t key() const noexcept {
        return uint32_t(kind) | (uint32_t(format[0]) << 8) | (uint32_t(format[1]) << 16);
    }

    uint32_t Layout(D3D12_INPUT_ELEMENT_DESC* out) const noexcept {
        out[0] = {"ATTR", 0, DXGI_FORMAT(format[0]), 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
        if (kind != ShadowKind::Vehicle) return 1;
        out[1] = {"ATTR", 3, DXGI_FORMAT(format[1]), 1, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
        return 2;
    }

    // The caller supplies the depth-only PSO, the DSV and the light at b1.
    void Replay(ID3D12GraphicsCommandList* list) const noexcept {
        list->SetGraphicsRootConstantBufferView(0, constants);
        list->IASetVertexBuffers(0, kind == ShadowKind::Vehicle ? 2 : 1, vertex);
        list->IASetPrimitiveTopology(strip ? D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP :
                                            D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if (index.SizeInBytes) {
            list->IASetIndexBuffer(&index);
            list->DrawIndexedInstanced(count, 1, 0, baseVertex, 0);
        } else {
            list->DrawInstanced(count, 1, 0, 0);
        }
    }
};

namespace shadow_detail {

// The ambient shell blends its baked glazing with inverse alpha. Its
// depth-writing triangles are the vehicle body, not a transparent effect.
inline bool TrafficShell(const DrawShaders& sh,const PsoKey& k,const DrawConstants& dc) noexcept {
    return sh.prog && !sh.fixed_transform &&
           sh.vh==0xD0F2E656BB8639B4ull && sh.ph==0x65EB947A376EE4BEull &&
           k.blend && k.op==0x8006 && k.src==0x303 && k.dst==0x302 &&
           k.wmask==15 && k.cull==1 && dc.texsize[0][0]==256 && dc.texsize[0][1]==128;
}

inline bool Select(const Assembled& a, const DrawShaders& sh, const PsoKey& k,
                   const DrawConstants& dc, ShadowKind& kind) noexcept {
    if (a.topology != Topology::Triangles || a.pretransformed || !a.vertex_count ||
        !k.has_rt || !k.has_ds || !k.zen || !k.zwrite || k.zfunc != 0x203 || (k.sten && k.sfunc != 0x207) ||
        (k.wmask & 7) != 7 || k.zbias || k.zslope != 0 || sh.sprite || sh.quad ||
        dc.surf[0] != 720 || dc.surf[1] != 480 || dc.misc[1] != 7) return false;
    if (k.blend && (k.op != 0x8006 || k.src != 1 || k.dst) && !TrafficShell(sh,k,dc)) return false;

    if (sh.fixed_transform && !sh.prog) {
        if (k.cull != 1 || k.wmask != 15) return false;
        if (sh.vh != 0x9C363A605C7F4AA1ull && sh.vh != 0x9D767D58FCC3E03Cull) return false;
        if (sh.ph != 0x66F7798ACE2786B6ull && sh.ph != 0xF8021E027F189EB0ull) return false;
        kind = ShadowKind::Building;
        return true;
    }
    if (!sh.prog || sh.fixed_transform) return false;
    switch (sh.vh) {
        case 0x0E0B2720725C26B1ull:
        case 0x35898A5A504C50A9ull:
        case 0x568D91D70F15B58Aull:
        case 0x7601B31287FADC7Aull:
        case 0x8CF24BDC4CA71937ull:
        case 0xD0F2E656BB8639B4ull:
        case 0xEBF679B12C83748Dull:
            kind = ShadowKind::Vehicle;
            return true;
        case 0xF2B8E82E52CB9262ull:
        case 0x76226132D1FC46F9ull:
            kind = ShadowKind::Rigid;
            return true;
        default: return false; // skinned actors use a different palette
    }
}

inline bool BindAttribute(const Assembled& a, const D3D12_VERTEX_BUFFER_VIEW* vb,
                          uint32_t reg, ShadowDraw& draw) noexcept {
    if (!(a.regs & (1u << reg)) || ((a.decode >> (4*reg)) & 15u) != kDecodeNone) return false;
    const auto& e = a.elements[reg];
    if (e.buffer >= a.buffer_count || (e.offset & 3)) return false;
    const auto& source = a.buffers[e.buffer];
    auto view = vb[e.buffer];
    const uint32_t bytes = e.format == DXGI_FORMAT_R32G32B32A32_FLOAT ? 16u :
        (!reg && e.format == DXGI_FORMAT_R32G32B32_FLOAT) ? 12u :
        (reg && (e.format == DXGI_FORMAT_B8G8R8A8_UNORM || e.format == DXGI_FORMAT_R8G8B8A8_UNORM)) ? 4u : 0u;
    if (!bytes || !view.BufferLocation || view.StrideInBytes != source.stride ||
        source.stride < bytes || view.SizeInBytes != source.bytes ||
        uint64_t(a.vertex_count-1)*source.stride + e.offset + bytes > source.bytes ||
        view.BufferLocation > (std::numeric_limits<uint64_t>::max)()-e.offset) return false;
    view.BufferLocation += e.offset;
    view.SizeInBytes -= e.offset;
    const unsigned slot = reg ? 1u : 0u;
    draw.vertex[slot] = view;
    draw.format[slot] = e.format;
    return true;
}

inline bool Index(const Assembled& a, uint32_t element, uint32_t& vertex) noexcept {
    if (!a.index_count) {
        vertex = element;
    } else {
        const auto* src = static_cast<const uint8_t*>(a.index_src);
        const uint32_t width = a.index16 ? 2 : 4;
        uint32_t index = 0;
        std::memcpy(&index, src + size_t(width)*element, width);
        const auto rebased = int64_t(index) + a.base_vertex;
        if (rebased < 0 || rebased >= a.vertex_count) return false;
        vertex = uint32_t(rebased);
    }
    return vertex < a.vertex_count;
}

// These are ranking estimates only. Never rebuild geometry from this sample.
// Every replay keeps the complete original triangle list or strip.
inline bool EstimateBuilding(const Assembled& a, const DrawConstants& dc, ShadowDraw& draw) noexcept {
    const auto& element = a.elements[0];
    const auto& stream = a.buffers[element.buffer];
    if (!stream.src) return false;
    float low[3]{}, high[3]{};
    for (uint32_t i = 0; i != 5; ++i) {
        uint32_t vertex;
        if (!Index(a, uint32_t((uint64_t(draw.count-1)*i)/4), vertex)) return false;
        float p[3];
        std::memcpy(p, stream.src + size_t(vertex)*stream.stride + element.offset, sizeof(p));
        for (int j = 0; j != 3; ++j) {
            const float* row = j == 2 ? dc.wvp+12 : dc.wv+j*4;
            const float value = p[0]*row[0] + p[1]*row[1] + p[2]*row[2] + row[3];
            if (!std::isfinite(value)) return false;
            if (i == 0 || value < low[j]) low[j] = value;
            if (i == 0 || value > high[j]) high[j] = value;
        }
    }
    float diameter2 = 0;
    for (int j = 0; j != 3; ++j) {
        draw.center[j] = 0.5f*(low[j]+high[j]);
        const float delta = high[j]-low[j];
        diameter2 += delta*delta;
    }
    // Reserve room for unsampled corners. Prefer upright structures over flat
    // terrain and very small trim when the bounded building list fills.
    draw.radius = 3.0f + 0.7f * std::sqrt(diameter2);
    return high[1]-low[1] >= 0.30f && std::isfinite(draw.radius);
}

inline bool EstimateVehicle(const VertexConstants& vc, const SceneProjection& camera, ShadowDraw& draw) noexcept {
    // Object origin only, no CPU vertex fetch. Use the same homogeneous
    // inverse projection as the depth shader to preserve scaled objects.
    if (vc[58][0] != 360 || vc[58][1] != -240 || vc[59][0] != 360 || vc[59][1] != 240 ||
        !(camera.rays[0] > 0) || !(camera.rays[1] < 0)) return false;
    const auto* r = camera.rays;
    const float w = vc[103][3];
    draw.center[0] = 0.5f*(vc[100][3]+w)*r[0] + w*r[2];
    draw.center[1] = 0.5f*(w-vc[101][3])*r[1] + w*r[3];
    draw.center[2] = w;
    draw.radius = 6.0f;
    return true;
}

template <size_t Capacity>
struct Batch {
    std::array<ShadowDraw, Capacity> draws{};
    size_t size = 0;

    static float Distance2(const ShadowDraw& d) noexcept {
        const auto* c = d.center;
        return c[0]*c[0]+c[1]*c[1]+c[2]*c[2];
    }
    static bool Nearer(const ShadowDraw& a, const ShadowDraw& b) noexcept {
        return Distance2(a) < Distance2(b);
    }
    bool Add(const ShadowDraw& draw) noexcept {
        if (!std::isfinite(Distance2(draw))) return false;
        if (size < Capacity) {
            draws[size++] = draw;
            if (size == Capacity) std::make_heap(draws.begin(), draws.end(), Nearer);
        } else {
            if (!Nearer(draw, draws[0])) return false;
            std::pop_heap(draws.begin(), draws.end(), Nearer);
            draws.back() = draw;
            std::push_heap(draws.begin(), draws.end(), Nearer);
        }
        return true;
    }
};
} // namespace shadow_detail

class ShadowGeometry {
public:
    // Mandatory before the current upload arena is recycled, including a
    // mid-frame Submit(true). No pointer or allocation escapes a frame.
    void Reset() noexcept { vehicles.size = buildings.size = 0; }
    std::span<const ShadowDraw> Vehicles() const noexcept { return {vehicles.draws.data(), vehicles.size}; }
    std::span<const ShadowDraw> Buildings() const noexcept { return {buildings.draws.data(), buildings.size}; }

    bool Observe(const Assembled& a, const DrawShaders& sh, const PsoKey& k,
                 const VertexConstants& vc, const DrawConstants& dc, const SceneProjection& camera,
                 const D3D12_VERTEX_BUFFER_VIEW* vb, const D3D12_INDEX_BUFFER_VIEW& ib,
                 D3D12_GPU_VIRTUAL_ADDRESS vertexCB, D3D12_GPU_VIRTUAL_ADDRESS drawCB) noexcept {
        using namespace shadow_detail;
        ShadowDraw draw;
        if (!Select(a, sh, k, dc, draw.kind) || !vb || !a.buffer_count || a.buffer_count>a.buffers.size()) return false;
        draw.trafficShell = TrafficShell(sh,k,dc);
        draw.constants = draw.kind == ShadowKind::Building ? drawCB : vertexCB;
        if (!draw.constants || (draw.constants & 255) || !BindAttribute(a,vb,0,draw)) return false;
        if (draw.kind == ShadowKind::Vehicle && !BindAttribute(a,vb,3,draw)) return false;
        draw.strip = a.strip;
        draw.count = a.index_count ? a.index_count : a.draw_count;
        if (draw.count < 3) return false;
        if (a.index_count) {
            if (!a.index_src || !ib.BufferLocation || ib.Format != (a.index16 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT)
                || uint64_t(draw.count)*(a.index16 ? 2 : 4) > ib.SizeInBytes) return false;
            draw.index = ib;
            draw.baseVertex = a.base_vertex;
        } else if (draw.count > a.vertex_count) return false;
        if (draw.kind == ShadowKind::Building)
            return EstimateBuilding(a,dc,draw) && buildings.Add(draw);
        return EstimateVehicle(vc,camera,draw) && vehicles.Add(draw);
    }
private:
    shadow_detail::Batch<512> vehicles;
    shadow_detail::Batch<1024> buildings;
};

} // namespace gpu::mc3pc
