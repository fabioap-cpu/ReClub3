#pragma once

// MC3 Remaster. Observe the submitted IA data only. Call within the lifetime of
// the main scene colour/depth pair, on the same thread that assembled the draw.
#include "gpu/backend_common.h"
#include "gpu/mc3/remaster/SceneProjection.h"
#include "gpu/vertex.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace gpu::mc3pc {

enum class LightKind : uint8_t { None, Street, Head, Rear };

// Three float4 rows. View coordinates use the same +Z as SceneProjection.
// Colour and opacity stay separate. A flare provides no physical beam axis.
// Range and radius bound a local reflection, in scene units. These are not
// photometric light properties, which the original additive sprites lack.
struct StreetLight {
    float position[3], range;
    float colour[3], intensity;
    float direction[3], radius;
};
static_assert(sizeof(StreetLight) == 48);

namespace street_detail {

constexpr uint64_t kCone = 0xD259EB173CFD196Dull;
constexpr uint64_t kHalo = 0x422D00B2259BEC0Dull;
constexpr uint64_t kBroadGlow = 0x812D14798509245Bull;
constexpr uint64_t kFlare = 0xFB201552CD2C1482ull;

struct Vertex {
    float p[4], colour[4], uv[2];
};
struct Glow {
    float p[3], size, colour[4];
};

inline float Distance2(const float* a, const float* b) noexcept {
    const float x=a[0]-b[0], y=a[1]-b[1], z=a[2]-b[2];
    return x*x + y*y + z*z;
}
inline bool Common(const DrawShaders& sh, const PsoKey& k) noexcept {
    return !sh.prog && !sh.sprite && !sh.quad && k.has_rt && k.has_ds &&
           k.zen && k.zfunc == 0x203 && !k.zwrite && k.blend && k.src == 0x302 && k.op == 0x8006;
}
inline bool Additive(const DrawShaders& sh, const PsoKey& k) noexcept {
    return sh.ph == 0xC9398CD2E38481BCull && k.dst == 1 && !k.cull && (k.wmask == 15 || k.wmask == 7) && Common(sh,k);
}

inline bool Layout(const Assembled& a, const DrawConstants& c, float w, float h, uint32_t n) noexcept {
    return a.topology == Topology::Triangles && a.regs == 0x209 && !a.decode &&
           a.vertex_count && a.buffer_count && a.buffer_count <= a.buffers.size() &&
           (a.index_count ? a.index_src && a.index_count == n : a.draw_count == n) &&
           c.surf[0] == 720 && c.surf[1] == 480 && c.texsize[0][0] == w && c.texsize[0][1] == h;
}

// Use exactly the assembled buffer coordinates, including rebased 16-bit
// strips, expanded 32-bit fans and sparse streams gathered into draw order.
inline const uint8_t* Attribute(const Assembled& a, uint32_t index, unsigned r, unsigned bytes) noexcept {
    const auto& e = a.elements[r];
    if (e.buffer >= a.buffer_count || e.buffer >= a.buffers.size()) return nullptr;
    const auto& b = a.buffers[e.buffer];
    if (!b.src || !b.stride || bytes > b.bytes) return nullptr;
    const uint64_t offset = uint64_t(index)*b.stride + e.offset;
    return offset <= b.bytes - bytes ? b.src + size_t(offset) : nullptr;
}

inline bool Read(const Assembled& a, uint32_t i, Vertex& v) noexcept {
    uint32_t index = i;
    if (a.index_count) {
        if (i >= a.index_count || !a.index_src) return false;
        uint32_t raw = 0;
        const size_t step = a.index16 ? 2 : 4;
        std::memcpy(&raw, static_cast<const uint8_t*>(a.index_src) + step*i, step);
        const int64_t local = int64_t(raw) + a.base_vertex;
        if (local < 0 || local >= a.vertex_count) return false;
        index = uint32_t(local);
    } else if (i >= a.draw_count || i >= a.vertex_count) return false;

    const auto pos = a.elements[0].format, col = a.elements[3].format, uv = a.elements[9].format;
    const bool packed = col == DXGI_FORMAT_B8G8R8A8_UNORM;
    if ((pos != DXGI_FORMAT_R32G32B32A32_FLOAT && (a.pretransformed || pos != DXGI_FORMAT_R32G32B32_FLOAT)) ||
        (!packed && col != DXGI_FORMAT_R32G32B32A32_FLOAT) ||
        (uv != DXGI_FORMAT_R32G32_FLOAT && uv != DXGI_FORMAT_R32G32B32A32_FLOAT)) return false;
    const auto bytes = pos == DXGI_FORMAT_R32G32B32A32_FLOAT ? 16u : 12u;
    const auto* p = Attribute(a,index,0,bytes);
    const auto* c = Attribute(a,index,3,packed ? 4 : 16);
    const auto* t = Attribute(a,index,9,uv == DXGI_FORMAT_R32G32_FLOAT ? 8 : 16);
    if (!p || !c || !t) return false;
    v.p[3] = 1;
    std::memcpy(v.p,p,bytes);
    std::memcpy(v.uv,t,8);
    if (packed) {
        v.colour[0]=c[2]/255.f; v.colour[1]=c[1]/255.f;
        v.colour[2]=c[0]/255.f; v.colour[3]=c[3]/255.f;
    } else std::memcpy(v.colour,c,16);
    for (float f : v.p) if (!std::isfinite(f)) return false;
    for (float f : v.colour) if (!(f >= 0 && f <= 1)) return false;
    for (float f : v.uv) if (!std::isfinite(f)) return false;
    return true;
}

inline bool View(const DrawConstants& c, const float* p, float* result) noexcept {
    for (unsigned j=0; j<3; ++j) {
        const auto* r = j == 2 ? c.wvp+12 : c.wv+4*j;
        result[j] = p[0]*r[0] + p[1]*r[1] + p[2]*r[2] + r[3];
        if (!std::isfinite(result[j])) return false;
    }
    return true;
}

inline bool UV(const Vertex& v, float u, float w) noexcept {
    return std::abs(v.uv[0]-u) < .001f && std::abs(v.uv[1]-w) < .001f;
}
inline void ShiftBillboard(StreetLight& light,float offset) noexcept {
    const auto* p=light.position;
    const float distance=std::hypot(p[0],p[1],p[2]);
    const float scale=1+offset/std::max(.51f,distance);
    for (auto& coordinate : light.position) coordinate*=scale;
}

inline bool Front(const StreetLight& l) noexcept {
    // Keep an off-screen lamp when its volume can still reach the frame.
    return l.position[2] + l.range > 0;
}

inline LightKind Flare(const Assembled& a, const DrawConstants& c, StreetLight& out) noexcept {
    if (a.pretransformed || a.strip || !Layout(a,c,64,32,12)) return LightKind::None;
    // Original triangle fan: centre, four alternating tips and a closing tip.
    constexpr unsigned order[] = {0,1,2,5,8,11};
    constexpr float u[] = {0,1,0,1,0,1}, v[] = {.5f,.5f,1,.5f,0,.5f};
    Vertex fan[6];
    for (unsigned j=0; j<6; ++j) {
        auto& tip = fan[j];
        if (!Read(a,order[j],tip) || !UV(tip,u[j],v[j])) return LightKind::None;
        if (j && tip.colour[3] != 0) return LightKind::None;
        for (unsigned k=0; k<3; ++k)
            if (tip.colour[k] != fan[0].colour[k]) return LightKind::None;
    }
    if (Distance2(fan[1].p,fan[5].p) > 1e-6f) return LightKind::None;
    const auto* rgb = fan[0].colour;
    if (!(rgb[3] > 0 && rgb[0] > 0)) return LightKind::None;
    // mcGlow uses red for both tail and brake stars. Keep those separate
    // from warm/neutral headlamps, and exclude amber turn indicators.
    const bool rear = rgb[1] <= .36f*rgb[0] && rgb[2] <= .30f*rgb[0];
    const bool head = rgb[1] >= .75f*rgb[0] && rgb[2] >= .65f*rgb[0];
    if (!rear && !head) return LightKind::None;

    StreetLight l{};
    if (!View(c,fan[0].p,l.position) || l.position[2] <= 0) return LightKind::None;
    const float width = std::sqrt(Distance2(fan[1].p,fan[3].p));
    const float height = std::sqrt(Distance2(fan[2].p,fan[4].p));
    if (!(width > 0 && height > 0 && width < 100 && height < 100)) return LightKind::None;
    // Flare tips grow with distance. Constrain the reflection footprint to
    // the independent 0.9–2.25 unit glow diameters seen at the same centres.
    l.range = std::clamp(width,.90f,2.25f);
    l.radius = std::min(.5f*height,.5f*l.range);
    std::copy_n(rgb,3,l.colour);
    l.intensity = rgb[3];
    out = l;
    return rear ? LightKind::Rear : LightKind::Head;
}

inline LightKind Cone(const Assembled& a, const DrawConstants& c, StreetLight& out) noexcept {
    if (a.pretransformed || !a.strip || !Layout(a,c,128,128,4)) return LightKind::None;
    Vertex strip[4];
    for (unsigned j=0; j<4; ++j) if (!Read(a,j,strip[j])) return LightKind::None;
    // The local origin is the fixture. The narrow end straddles it. The
    // widening edge follows +Y in model coordinates, which can point up
    // for a decorative searchlight. Such a beam does not light the street.
    if (!(std::abs(strip[0].p[1]) < .5f && strip[0].p[1] == strip[2].p[1] &&
          strip[1].p[1] == strip[3].p[1] && strip[1].p[1] > 1 &&
          strip[0].p[0] < 0 && strip[2].p[0] > 0 && strip[1].p[0] < strip[0].p[0] &&
          strip[3].p[0] > strip[2].p[0])) return LightKind::None;
    const float origin[3]{}, axis[3]{0,strip[1].p[1],0};
    StreetLight l{};
    float end[3];
    if (!View(c,origin,l.position) || !View(c,axis,end)) return LightKind::None;
    l.range = std::sqrt(Distance2(l.position,end));
    if (!(l.range > 1 && l.range < 100 && Front(l))) return LightKind::None;
    for (unsigned j=0; j<3; ++j) l.direction[j] = (end[j]-l.position[j])/l.range;
    if (l.direction[1] > -.5f) return LightKind::None;
    float left[3], right[3];
    if (!View(c,strip[1].p,left) || !View(c,strip[3].p,right)) return LightKind::None;
    l.radius = .5f*std::sqrt(Distance2(left,right));
    if (!(l.radius > 0 && l.radius <= l.range)) return LightKind::None;
    std::copy_n(strip[0].colour,3,l.colour);
    l.intensity = strip[0].colour[3]*c.tfactor[3];
    if (!(l.intensity > 0 && l.intensity <= 1)) return LightKind::None;
    out = l;
    return LightKind::Street;
}

}  // namespace street_detail

// The alpha-only contact texture is an opaque black rectangle in RGB.
// Unlike a headlamp it is draped over the terrain (one or more triangles).
// The same texture occurs with RGB and RGBA writes in the four cities.
inline bool IsCarGroundDecal(const Assembled& a,const DrawShaders& sh,const PsoKey& k,
                             const DrawConstants& c,uint64_t image,uint32_t prim,uint32_t count) noexcept {
    return image==0xDFEBC563EED40764ull && prim==6 && count>=4 &&
           sh.fixed_transform && sh.vh==0x9D767D58FCC3E03Cull && sh.ph==0x66F7798ACE2786B6ull &&
           street_detail::Common(sh,k) && !k.cull && k.dst==0x303 && (k.wmask==15 || k.wmask==7) &&
           a.topology==Topology::Triangles && !a.pretransformed && c.texsize[0][0]==64 && c.texsize[0][1]==32;
}

inline bool IsVehicleFlare(const DrawShaders& sh, const PsoKey& k, uint64_t image, uint32_t prim,
                           uint32_t count) noexcept {
    return image == street_detail::kFlare && prim == 7 && count == 6 &&
           sh.fixed_transform && sh.vh == 0x9D767D58FCC3E03Cull && street_detail::Additive(sh,k);
}

inline bool IsFixedStreetCone(const DrawShaders& sh,const PsoKey& k,uint64_t image,
                              uint32_t prim,uint32_t count) noexcept {
    return image == street_detail::kCone && prim == 6 && count == 4 && sh.fixed_transform &&
           sh.vh == 0xC5393CCBE54B7162ull && sh.ph == 0xB0557A7C49941005ull && k.dst == 0x303 &&
           k.cull == 1 && k.wmask == 7 && street_detail::Common(sh,k);
}

inline LightKind ExtractStreetLight(const Assembled& a, const DrawShaders& sh, const PsoKey& k,
                                    const DrawConstants& c, uint64_t image, uint32_t prim,
                                    uint32_t count, StreetLight& out) noexcept {
    if (IsVehicleFlare(sh,k,image,prim,count)) return street_detail::Flare(a,c,out);
    if (IsFixedStreetCone(sh,k,image,prim,count)) return street_detail::Cone(a,c,out);
    return LightKind::None;
}

inline bool IsProjectedGlow(const DrawShaders& sh,const PsoKey& k,uint32_t prim,uint32_t count) noexcept {
    return !sh.fixed_transform && prim == 5 && count >= 6 && count <= 384 && count%6 == 0 &&
           sh.vh == 0xAD096081A71293DBull && street_detail::Additive(sh,k);
}
inline bool IsStreetBillboard(const DrawShaders& sh,const PsoKey& k,uint64_t image,uint32_t prim,
                              uint32_t count) noexcept {
    return (image == street_detail::kHalo || image == street_detail::kCone) &&
           IsProjectedGlow(sh,k,prim,count);
}

class StreetLightList {
public:
    static constexpr uint32_t Capacity = 64;

    void Clear() noexcept { size_ = haloCount_ = priorCount_ = priorFixedCount_ = 0; }
    void RememberFixed(const StreetLight& lamp) noexcept {
        if (priorFixedCount_<priorFixed_.size()) priorFixed_[priorFixedCount_++]=lamp;
    }
    void RememberProjected(const StreetLight& lamp) noexcept {
        if (priorCount_<prior_.size()) prior_[priorCount_++]=lamp;
    }
    uint32_t Size() const noexcept { return size_; }
    const StreetLight* Data() const noexcept { return lights_.data(); }
    void StabilizeFixture(unsigned index, const StreetLight& lamp) noexcept {
        lights_[index] = lamp;
        scores_[index] = Score(lamp);
    }
    LightKind Kind(uint32_t i) const noexcept { return i < size_ ? kinds_[i] : LightKind::None; }
    bool IsProjected(uint32_t i) const noexcept { return projected_[i]; }
    bool IsNativeFixed(uint32_t i) const noexcept { return nativeFixed_[i]; }

    bool ContainsNativeFixed(const StreetLight& lamp) const noexcept {
        for (unsigned i=0;i<size_;++i)
            if (nativeFixed_[i] && street_detail::Distance2(lights_[i].position,lamp.position)<1e-6f)
                return true;
        return false;
    }

    bool AdmitNativeFixed(const StreetLight& lamp) noexcept {
        Add(lamp,LightKind::Street,false,true);
        return ContainsNativeFixed(lamp);
    }

    bool MatchesNativeFixedGlow(const street_detail::Glow& glow) const noexcept {
        unsigned matches=0;
        for (unsigned i=0;i<size_;++i)
            if (nativeFixed_[i] && AtFixedSocket(lights_[i],glow)) ++matches;
        return matches==1;
    }

    bool MatchesProjectedHalo(const street_detail::Glow& glow) const noexcept {
        unsigned matches=0;
        for (unsigned i=0;i<size_;++i) {
            if ((!projected_[i] && !nativeFixed_[i]) || kinds_[i]!=LightKind::Street) continue;
            const auto& lamp=lights_[i];
            const float tolerance=std::clamp(.0017f*lamp.position[2],.14f,.29f);
            float distance2=street_detail::Distance2(glow.p,lamp.position);
            if (nativeFixed_[i] && !projected_[i]) {
                auto projected=lamp;
                street_detail::ShiftBillboard(projected,-.5f);
                distance2=std::min(distance2,street_detail::Distance2(glow.p,projected.position));
            }
            if (distance2<tolerance*tolerance) ++matches;
        }
        return matches==1;
    }

    // The light list is frozen once the deferred pass runs. Late AGE draws
    // must query that exact list without admitting or replacing any emitter.
    bool MatchesDrawnProjectedSprite(const street_detail::Glow& glow,bool halo) const noexcept {
        unsigned matches=0;
        for (unsigned i=0;i<size_;++i) {
            if (!projected_[i] || kinds_[i]!=LightKind::Street) continue;
            const auto& lamp=lights_[i];
            if (halo) {
                const float diameter=lamp.radius*2;
                const float tolerance=std::clamp(glow.p[2]*.0017f,.14f,.29f);
                if (glow.size>=.20f*diameter && glow.size<=.80f*diameter &&
                    street_detail::Distance2(lamp.position,glow.p)<tolerance*tolerance)
                    ++matches;
            } else if (AtProjectedCone(lamp,glow)) {
                ++matches;
            }
        }
        return matches==1;
    }

    void CopyHaloEvidence(const StreetLightList& frame) noexcept {
        haloCount_=frame.haloCount_;
        std::copy_n(frame.halos_.begin(),haloCount_,halos_.begin());
        std::copy_n(frame.haloReplaced_.begin(),haloCount_,haloReplaced_.begin());
    }

    bool HasHaloNear(const StreetLight& projected) const noexcept {
        const float tolerance=std::clamp(projected.position[2]*.0017f,.14f,.29f);
        for (unsigned i=0;i<haloCount_;++i)
            if (!haloReplaced_[i] &&
                street_detail::Distance2(halos_[i].p,projected.position)<tolerance*tolerance)
                return true;
        return false;
    }

    void Add(const StreetLight& l, LightKind kind, bool projected=false,bool nativeFixed=false) noexcept {
        if (kind == LightKind::None || !(l.intensity > 0 && l.intensity <= 1) ||
            !(l.range > 0 && l.range < 100 && l.radius > 0 && l.radius <= l.range) ||
            !street_detail::Front(l)) return;
        for (unsigned j=0; j<3; ++j) {
            if (!(l.colour[j] >= 0 && l.colour[j] <= 1) || !std::isfinite(l.direction[j]) ||
                !std::isfinite(l.position[j])) return;
        }
        // Three coincident fan draws make one original star. Never add their
        // brightness, nor collapse a neighbouring brake light into a tail lamp.
        const float score = Score(l);
        if (!(score > 0)) return;
        unsigned weak = 0;
        for (unsigned i=0; i<size_; ++i) {
            if (kinds_[i] == kind && street_detail::Distance2(lights_[i].position,l.position) < 1e-6f) {
                if (l.intensity > lights_[i].intensity) {
                    lights_[i] = l;
                    scores_[i] = score;
                }
                projected_[i]=projected_[i] || projected;
                nativeFixed_[i]=nativeFixed_[i] || nativeFixed;
                return;
            }
            if (scores_[i] < scores_[weak]) weak = i;
        }
        if (size_ == Capacity && score <= scores_[weak]) return;
        const unsigned dst = size_ == Capacity ? weak : size_++;
        lights_[dst] = l;
        kinds_[dst] = kind;
        projected_[dst] = projected;
        nativeFixed_[dst] = nativeFixed;
        scores_[dst] = score;
    }

private:
    using Glow = street_detail::Glow;
    // Two batches of 64. Store values, never frame-ring pointers. When a
    // batch cannot be represented, leave its uncertain matches unlit.
    std::array<Glow,128> halos_{};
    std::array<bool,128> haloReplaced_{};
    std::array<StreetLight,Capacity> lights_{};
    std::array<float,Capacity> scores_{};
    std::array<LightKind,Capacity> kinds_{};
    std::array<bool,Capacity> projected_{};
    std::array<bool,Capacity> nativeFixed_{};
    std::array<StreetLight,Capacity> prior_{}, priorFixed_{};
    uint32_t size_ = 0, haloCount_ = 0, priorCount_ = 0, priorFixedCount_ = 0;

    static bool AtFixedSocket(const StreetLight& lamp,const Glow& glow) noexcept {
        const float tolerance=std::clamp(.002f*glow.p[2],.18f,.34f);
        auto shifted=lamp;
        street_detail::ShiftBillboard(shifted,-.5f);
        const float distance=std::min(street_detail::Distance2(glow.p,lamp.position),
                                      street_detail::Distance2(glow.p,shifted.position));
        return distance<tolerance*tolerance && glow.size>=.20f*lamp.radius &&
               glow.size<=4.f*lamp.radius;
    }

    bool AdmitKnownFixedHalo(const Glow& halo) noexcept {
        if (MatchesNativeFixedGlow(halo)) return true;
        const StreetLight* match=nullptr;
        for (unsigned i=0;i<priorFixedCount_;++i) {
            if (!AtFixedSocket(priorFixed_[i],halo)) continue;
            if (match) return false;
            match=&priorFixed_[i];
        }
        return match && AdmitNativeFixed(*match);
    }

    static float Score(const StreetLight& l) noexcept {
        const float energy = std::max({l.colour[0],l.colour[1],l.colour[2]})*l.intensity;
        const float r2 = l.range*l.range;
        const float eye[3]{};
        return energy*r2/(r2 + street_detail::Distance2(l.position,eye));
    }
    bool AdmitProjected(const StreetLight& lamp) noexcept {
        Add(lamp,LightKind::Street,true);
        for (unsigned i=0;i<size_;++i)
            if (projected_[i] && street_detail::Distance2(lights_[i].position,lamp.position)<1e-6f)
                return true;
        return false;
    }

    bool MatchKnownHalo(const Glow& halo) noexcept {
        const StreetLight* match=nullptr;
        const float tolerance=std::clamp(halo.p[2]*.0017f,.14f,.29f);
        for (unsigned i=0;i<priorCount_;++i) {
            const auto& lamp=prior_[i];
            const float size=lamp.radius*2;
            if (halo.size<.20f*size || halo.size>.80f*size ||
                street_detail::Distance2(lamp.position,halo.p)>=tolerance*tolerance) continue;
            const auto colourError=std::max({std::abs(halo.colour[0]-lamp.colour[0]),
                                            std::abs(halo.colour[1]-lamp.colour[1]),
                                            std::abs(halo.colour[2]-lamp.colour[2])});
            if (colourError>.13f) continue;
            if (match) return false;
            match=&lamp;
        }
        return match ? AdmitProjected(*match) : AdmitKnownFixedHalo(halo);
    }

    static bool AtProjectedCone(const StreetLight& lamp,const Glow& cone) noexcept {
        const float length=lamp.range-lamp.radius;
        const float tolerance=std::clamp(cone.p[2]*.0017f,.17f,.31f);
        if (std::abs(lamp.radius*2-cone.size)>tolerance || length<=0) return false;
        float centre[3];
        for (unsigned axis=0;axis<3;++axis)
            centre[axis]=lamp.position[axis]+length*lamp.direction[axis];
        return street_detail::Distance2(centre,cone.p)<=tolerance*tolerance;
    }

    bool MatchKnownCone(const Glow& cone) noexcept {
        const StreetLight* match=nullptr;
        for (unsigned i=0;i<priorCount_;++i) {
            const auto& lamp=prior_[i];
            if (!AtProjectedCone(lamp,cone)) continue;
            if (match) return false;
            match=&lamp;
        }
        return match && AdmitProjected(*match);
    }

    bool MatchCone(const Glow& cone) noexcept {
        // Reuse the same centre as the halo if we already own the source.
        if (MatchKnownCone(cone)) return true;
        // A street lamp has a halo above the centre of its projected beam.
        // Look for a single physically aligned emitter. Reject ambiguous
        // matches. Tested city groups have separation 0.42–0.513 of the span.
        const Glow* halo = nullptr;
        float len = 0;
        for (unsigned i=0; i<haloCount_; ++i) {
            const auto& h = halos_[i];
            const float dy = h.p[1]-cone.p[1];
            if (dy <= 0 || dy > .53f*cone.size || h.size < .20f*cone.size || h.size > .80f*cone.size) continue;
            const float d2 = street_detail::Distance2(h.p,cone.p);
            if (d2 < .39f*.39f*cone.size*cone.size || d2 > .53f*.53f*cone.size*cone.size ||
                dy*dy < .64f*d2) continue;
            if (halo) return false;
            halo = &h;
            len = std::sqrt(d2);
        }
        if (!halo) return false;
        StreetLight l{};
        for (unsigned j=0; j<3; ++j) {
            l.position[j] = halo->p[j];
            l.direction[j] = (cone.p[j]-halo->p[j])/len;
            l.colour[j] = halo->colour[j];
        }
        l.range = len + .5f*cone.size;
        l.radius = .5f*cone.size;
        // AGE uses vertex alpha for sprite visibility. It must not
        // change admission or output of a proven stationary light.
        l.intensity = .48f;
        return AdmitProjected(l);
    }

    friend bool CaptureStreetBillboards(StreetLightList&, const SceneProjection&, const Assembled&,
                                        const DrawShaders&, const PsoKey&, const DrawConstants&,
                                        uint64_t, uint32_t, uint32_t, uint64_t*, uint64_t*) noexcept;
};

namespace street_detail {

// The title writes XYZRHW quads with four real screen corners. Recover
// distance from 1/RHW, avoiding precision loss from inverting window Z.
inline bool ReadGlow(const Assembled& a, const SceneProjection& camera, uint32_t start, Glow& glow, bool fullUV=false) noexcept {
    Vertex v[6];
    constexpr unsigned corner[]{0,1,2,2,1,3};
    for (unsigned i=0; i<6; ++i) {
        const unsigned k = corner[i];
        if (!Read(a,start+i,v[i])) return false;
        const bool inset=UV(v[i],(k&1) ? .95f : .05f,(k&2) ? .95f : .05f);
        if (!inset && !(fullUV && UV(v[i],float(k&1),float(k>>1)))) return false;
        if (!(v[i].p[3] > 0 && v[i].p[2] >= 0 && v[i].p[2] <= 1) ||
            v[i].p[3] != v[0].p[3] || v[i].p[2] != v[0].p[2]) return false;
        if (!std::equal(v[0].colour,v[0].colour+4,v[i].colour)) return false;
    }
    if (!v[0].colour[3]) return false;
    const auto* lo = v[0].p;
    const auto* hi = v[5].p;
    if (!(hi[0] > lo[0] && hi[1] < lo[1])) return false;
    for (unsigned i=1; i<5; ++i) {
        if (v[i].p[0] != ((corner[i]&1) ? hi[0] : lo[0]) ||
            v[i].p[1] != ((corner[i]&2) ? hi[1] : lo[1])) return false;
    }
    const float z = 1.f/lo[3];
    if (!(z > 0 && z < 10000)) return false;
    const auto* r = camera.rays;
    const float width = (hi[0]-lo[0])*(r[0]/720.f)*z;
    const float height = (hi[1]-lo[1])*(r[1]/480.f)*z;
    if (!(width > 0 && width < 100 && std::abs(width-height) < .01f*width)) return false;
    glow.p[0] = ((lo[0]+hi[0])*(r[0]/1440.f) + r[2])*z;
    glow.p[1] = ((lo[1]+hi[1])*(r[1]/960.f) + r[3])*z;
    glow.p[2] = z;
    if (!std::isfinite(glow.p[0]) || !std::isfinite(glow.p[1])) return false;
    glow.size = width;
    std::copy_n(v[0].colour,4,glow.colour);
    return true;
}

}  // namespace street_detail

// The original submits all 422D halos before D259. Keep only the geometric
// pair. Never promote an unmatched bloom sprite or a HUD icon to a light.
// A true result identifies a matching batch, not a count of admitted lamps.
inline bool CaptureStreetBillboards(StreetLightList& list, const SceneProjection& camera, const Assembled& a,
                                     const DrawShaders& sh, const PsoKey& k, const DrawConstants& c,
                                     uint64_t image, uint32_t prim, uint32_t count,
                                     uint64_t* replacedCones=nullptr, uint64_t* replacedHalos=nullptr) noexcept {
    if (!IsStreetBillboard(sh,k,image,prim,count) || !a.pretransformed || a.strip) return false;
    const bool halo = image == street_detail::kHalo;
    const float size = halo ? 64.f : 128.f;
    if (!street_detail::Layout(a,c,size,size,count)) return false;
    for (uint32_t i=0; i<count; i+=6) {
        street_detail::Glow glow;
        if (!street_detail::ReadGlow(a,camera,i,glow)) continue;
        if (!halo) {
            if (list.MatchCone(glow) && replacedCones) *replacedCones|=uint64_t{1}<<(i/6);
        } else if (list.haloCount_ < list.halos_.size()) {
            const bool replaced=replacedHalos && list.MatchKnownHalo(glow);
            if (replaced) *replacedHalos|=uint64_t{1}<<(i/6);
            const unsigned index=list.haloCount_++;
            list.halos_[index]=glow;
            list.haloReplaced_[index]=replaced;
        }
    }
    return true;
}

}  // namespace gpu::mc3pc
