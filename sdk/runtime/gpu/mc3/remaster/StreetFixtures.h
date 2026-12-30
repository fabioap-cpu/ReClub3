#pragma once

// MC3 Remaster. Read the actual underside of each fixture on the main camera.
// Other meshes sharing the atlases include signs, metalwork and signal heads.
#include "gpu/mc3/remaster/StreetLights.h"
#include "FixtureProfiles.h"
#include <bit>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace gpu::mc3pc {

class StreetFixtures {
public:
    static constexpr uint32_t Capacity=48;
    struct Socket {
        float position[3];
        const fixture_detail::Anchor* anchor;
        float rise;
    };

    void Clear() noexcept { size_=cachedSize_=0; spriteCount_=0; }
    void Remember(const StreetLight& lamp,const Socket& socket) noexcept {
        if (cachedSize_==Capacity || !socket.anchor) return;
        auto& link=cachedLinks_[cachedSize_];
        link={};
        link.socket=socket;
        ProjectSocket(link,lamp);
        cachedLamps_[cachedSize_++]=lamp;
    }
    const Socket* SocketFor(const StreetLight& lamp) const noexcept {
        for (unsigned i=0;i<size_;++i)
            if (street_detail::Distance2(lamps_[i].position,lamp.position)<1e-6f)
                return &links_[i].socket;
        return nullptr;
    }
    uint32_t Size() const noexcept { return size_; }
    const StreetLight* Data() const noexcept { return lamps_.data(); }

    // Optional profile is the only input required by MC3FixtureUV in the PS.
    // Always retain the full original draw, including all non-lens triangles.
    bool Observe(const Assembled& a,const DrawShaders& sh,const PsoKey& k,const DrawConstants& c,
                 uint64_t image,uint32_t prim,uint32_t count,uint32_t* profile=nullptr) noexcept {
        if (profile) *profile=0;
        if (prim!=6 || !a.strip || a.pretransformed || sh.prog || sh.sprite || sh.quad ||
            !sh.fixed_transform || sh.vh!=0x9D767D58FCC3E03Cull || sh.ph!=0x66F7798ACE2786B6ull ||
            !k.has_rt || !k.has_ds || !k.zen || !k.zwrite || k.zfunc!=0x203 || !k.blend ||
            k.src!=0x303 || k.dst!=0x302 || k.op!=0x8006 || k.wmask!=15) return false;
        const auto* model=Identify(a,k,c,image,count);
        if (!model || model->lamps+size_>Capacity) return false;

        // Local Y follows the post. Ignore fallen poles and singular poses.
        float down[]{-c.wv[1],-c.wv[5],-c.wvp[13]};
        const float len=std::sqrt(Dot(down,down));
        if (!(len>.9f && len<1.1f && down[1]<-.6f)) return false;
        for (auto& f:down) f/=len;
        StreetLight group[2]{};
        Link sockets[2]{};
        for (unsigned j=0;j<model->lamps;++j) {
            const auto& anchor=model->anchors[j];
            auto& lamp=group[j];
            auto& link=sockets[j];
            float lens[3], socket[3];
            for (unsigned axis=0;axis<3;++axis) {
                V lo,hi;
                if (!street_detail::Read(a,anchor.low[axis],lo) ||
                    !street_detail::Read(a,anchor.high[axis],hi)) return false;
                lens[axis]=.5f*(lo.p[axis]+hi.p[axis]);
                socket[axis]=lens[axis]+anchor.delta[axis];
                for (unsigned k=0;k<3;++k) lamp.colour[k]+=(lo.colour[k]+hi.colour[k])/6.f;
            }
            if (!street_detail::View(c,lens,lamp.position) ||
                !street_detail::View(c,socket,link.socket.position)) return false;
            std::copy_n(down,3,lamp.direction);
            // Lamp output belongs to the mesh and the scene lighting settings.
            // AGE stars carry visibility alpha that changes with the camera.
            lamp.intensity=.48f;
            lamp.range=lens[1]*len;
            lamp.radius=.5f*lamp.range;
            // Keep the measured beam dimensions even when the sprite
            // is clipped or omitted by the original visibility pass.
            float widest=0;
            for (const auto& beam:anchor.beams) {
                if (beam.drop<=0 || beam.diameter<=widest) continue;
                widest=beam.diameter;
                lamp.radius=.5f*beam.diameter;
                lamp.range=beam.drop+lamp.radius;
            }
            link.socket.anchor=&anchor;
            link.socket.rise=anchor.rise*len;
            ProjectSocket(link,lamp);
        }
        for (unsigned j=0;j<model->lamps;++j) {
            bool duplicate=false;
            for (unsigned i=0;i<size_;++i)
                if (street_detail::Distance2(lamps_[i].position,group[j].position)<.0001f) duplicate=true;
            if (duplicate) continue;
            lamps_[size_]=group[j];
            links_[size_++]=sockets[j];
        }
        if (profile) *profile=model->profile;
        return true;
    }

    // A bit corresponds to six vertices in the original triangle list.
    // Always give CaptureStreetBillboards the complete draw first. Preserve
    // all unmarked vertices, including traffic signals and unmatched neon.
    uint64_t Mask(const SceneProjection& camera,const Assembled& a,const DrawShaders& sh,
                  const PsoKey& k,const DrawConstants& c,uint64_t image,
                  uint32_t prim,uint32_t count,bool submitted,uint64_t* repeated=nullptr,
                  uint64_t* alternate=nullptr,uint64_t* remembered=nullptr,
                  const StreetLightList* projected=nullptr,uint64_t* lateOwner=nullptr) noexcept {
        const bool broad=image==street_detail::kBroadGlow && IsProjectedGlow(sh,k,prim,count);
        if ((!IsStreetBillboard(sh,k,image,prim,count) && !broad) || !a.pretransformed || a.strip)
            return 0;
        const bool halo=image==street_detail::kHalo;
        const float pixels=halo ? 64.f : 128.f;
        if (!street_detail::Layout(a,c,pixels,pixels,count)) return 0;
        uint64_t bits=0;
        for (uint32_t j=0;j<count;j+=6) {
            street_detail::Glow g;
            if (!street_detail::ReadGlow(a,camera,j,g,broad)) continue;
            const bool fixedGlow=(broad || halo) && projected && projected->MatchesNativeFixedGlow(g);
            if (fixedGlow) {
                if (broad && alternate) ++*alternate;
                bits|=uint64_t{1}<<(j/6);
                continue;
            }
            if (submitted && !broad && projected && projected->MatchesDrawnProjectedSprite(g,halo)) {
                if (lateOwner) ++*lateOwner;
                bits|=uint64_t{1}<<(j/6);
                continue;
            }

            Link* match=nullptr;
            const StreetLight* matchedLamp=nullptr;
            bool ambiguous=false;
            auto find=[&](auto& links,const auto& lamps,unsigned length) {
                for (unsigned i=0;i<length;++i) {
                    const bool matches = broad ? MatchesBroadGlow(links[i],lamps[i],g) :
                                         halo ? MatchesHalo(links[i],g) : MatchesCone(links[i],lamps[i],g);
                    if (!matches) continue;
                    if (match && !SameSocket(*matchedLamp,lamps[i])) { ambiguous=true; return; }
                    if (!match || Dot(lamps[i].position,lamps[i].direction)>
                                  Dot(matchedLamp->position,matchedLamp->direction)) {
                        match=&links[i];
                        matchedLamp=&lamps[i];
                    }
                }
            };
            find(links_,lamps_,size_);
            if (ambiguous) continue;
            if (!match) {
                find(cachedLinks_,cachedLamps_,cachedSize_);
                if (ambiguous) continue;
                if (match && remembered) ++*remembered;
            }
            if (!match) {
                if (broad) {
                    const float chroma=*std::max_element(g.colour,g.colour+3)-
                                       *std::min_element(g.colour,g.colour+3);
                    if (chroma>.27f || !projected || !projected->MatchesProjectedHalo(g)) continue;
                    if (alternate) ++*alternate;
                } else {
                    if (!RepeatedSprite(g,halo)) continue;
                    if (repeated) ++*repeated;
                }
            } else {
                if (broad && alternate) ++*alternate;
                if (halo && !submitted) {
                    match->halo=true;
                    match->glow=g;
                }
            }
            bits|=uint64_t{1}<<(j/6);
        }
        return bits;
    }

    // A second legacy path draws a world-space textured strip.
    // Replace it only when its origin and direction identify one lamp.
    bool ConsumeFixedCone(const StreetLight& source) const noexcept {
        unsigned match=size_;
        for (unsigned i=0;i<size_;++i) {
            if (street_detail::Distance2(lamps_[i].position,source.position)>.65f*.65f ||
                Dot(lamps_[i].direction,source.direction)<.97f) continue;
            if (match!=size_) return false;
            match=i;
        }
        return match!=size_;
    }

    // Call once after the complete source batch. The returned bits index
    // the final active list, separate from the per-draw sprite mask.
    uint64_t Merge(StreetLightList& active) const noexcept {
        if (!size_) return 0;
        StreetLightList output;
        for (unsigned i=0;i<active.Size();++i) {
            const auto& l=active.Data()[i];
            bool paired=false;
            if (active.Kind(i)==LightKind::Street)
                for (unsigned j=0;j<size_;++j)
                    if ((links_[j].halo && street_detail::Distance2(links_[j].glow.p,l.position)<.0001f) ||
                        (street_detail::Distance2(lamps_[j].position,l.position)<.65f*.65f &&
                         Dot(lamps_[j].direction,l.direction)>.97f))
                        paired=true;
            if (!paired) output.Add(l,active.Kind(i),active.IsProjected(i),active.IsNativeFixed(i));
        }
        // LOD cross-fades can submit both meshes of one lens. Keep their
        // sockets for sprite ownership, but submit the lower emitter once.
        for (unsigned i=0;i<size_;++i) {
            const auto& lamp=lamps_[i];
            const float height=Dot(lamp.position,lamp.direction);
            bool lowerAlreadyPresent=false;
            for (unsigned j=0;j<size_;++j) {
                if (i==j || !SameSocket(lamp,lamps_[j])) continue;
                if (Dot(lamps_[j].position,lamp.direction)>height) {
                    lowerAlreadyPresent=true;
                    break;
                }
            }
            if (!lowerAlreadyPresent) output.Add(lamp,LightKind::Street);
        }
        uint64_t bits=0;
        for (unsigned i=0;i<output.Size();++i) {
            if (output.Kind(i)!=LightKind::Street) continue;
            for (unsigned j=0;j<size_;++j)
                if (street_detail::Distance2(output.Data()[i].position,lamps_[j].position)<1e-6f)
                    bits|=uint64_t{1}<<i;
        }
        output.CopyHaloEvidence(active);
        active=output;
        return bits;
    }

private:
    struct Link {
        street_detail::Glow glow;
        float expected[3];
        Socket socket;
        bool halo;
    };
    std::array<StreetLight,Capacity> lamps_{},cachedLamps_{};
    std::array<Link,Capacity> links_{},cachedLinks_{};
    unsigned size_=0,cachedSize_=0;

    static void ProjectSocket(Link& link,const StreetLight& lamp) noexcept {
        const auto* p=link.socket.position;
        const float distance=std::sqrt(Dot(p,p));
        link.expected[2]=0;
        if (distance<=.5f) return;
        const float scale=1.f-.5f/distance;
        for (unsigned i=0;i<3;++i)
            link.expected[i]=scale*p[i]-link.socket.rise*lamp.direction[i];
    }
    struct SubmittedSprite { street_detail::Glow glow; bool halo; };
    std::array<SubmittedSprite,256> submittedSprites_{};
    unsigned spriteCount_=0;

    bool RepeatedSprite(const street_detail::Glow& g,bool halo) noexcept {
        for (unsigned i=0;i<spriteCount_;++i) {
            const auto& prior=submittedSprites_[i];
            if (halo!=prior.halo || std::abs(g.size-prior.glow.size)>.002f ||
                street_detail::Distance2(g.p,prior.glow.p)>.001f*.001f ||
                !std::equal(g.colour,g.colour+4,prior.glow.colour)) continue;
            return true;
        }
        if (spriteCount_<submittedSprites_.size()) submittedSprites_[spriteCount_++]={g,halo};
        return false;
    }

    static float SocketTolerance(float z) noexcept {
        // Inversion of XYZRHW loses precision with distance. Keep the
        // small search radius local to one verified fixture arm.
        return std::clamp(z*.0017f,.012f,.28f);
    }
    using V=street_detail::Vertex;

    static float Dot(const float* a,const float* b) noexcept {
        return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
    }

    static bool SameSocket(const StreetLight& a,const StreetLight& b) noexcept {
        if (Dot(a.direction,b.direction)<.999f) return false;
        const float delta[]{b.position[0]-a.position[0], b.position[1]-a.position[1],
                            b.position[2]-a.position[2]};
        const float along=Dot(delta,a.direction);
        return std::abs(along)<.18f && Dot(delta,delta)-along*along<.035f*.035f;
    }

    // Some Tokyo models share both texture and index count. Require exact
    // positions and UVs in IA order, independent of vertex rebasing and LOD.
    // Day/night colours can differ and are deliberately read from this draw.
    static const fixture_detail::Fixture* Identify(const Assembled& a,const PsoKey& k,
                      const DrawConstants& c,uint64_t image,uint32_t count) noexcept {
        bool computed=false;
        uint64_t identity=14695981039346656037ull;
        for (const auto& model:fixture_detail::kFixtures) {
            if (image!=model.image || count!=model.count || k.cull!=model.cull) continue;
            if (!computed) {
                if (!street_detail::Layout(a,c,float(model.width),float(model.height),count)) return nullptr;
                auto mix=[&](float f) {
                    const uint32_t bits=std::bit_cast<uint32_t>(f);
                    identity=(identity^bits)*1099511628211ull;
                };
                for (uint32_t i=0;i<count;++i) {
                    V v;
                    if (!street_detail::Read(a,i,v)) return nullptr;
                    mix(v.p[0]); mix(v.p[1]); mix(v.p[2]); mix(v.uv[0]); mix(v.uv[1]);
                }
                computed=true;
            }
            if (model.geometry==identity) return &model;
        }
        return nullptr;
    }

    static bool MatchesHalo(const Link& link,const street_detail::Glow& g) noexcept {
        // No size heuristic. Tokyo stars span 0.84 to 2.64 in the samples,
        // compared with up to 7.8 for an SD globe. Match the authored point.
        const float tolerance=SocketTolerance(g.p[2]);
        return link.expected[2]>0 && street_detail::Distance2(g.p,link.expected)<tolerance*tolerance;
    }
    static bool MatchesBroadGlow(const Link& link,const StreetLight& lamp,
                                 const street_detail::Glow& g) noexcept {
        // This texture is also used on vehicles. Only claim projected
        // neutral glows centred on a verified static lamp socket.
        const float tolerance=std::max(.19f,SocketTolerance(g.p[2]));
        return link.expected[2]>0 &&
            std::min(street_detail::Distance2(g.p,link.expected),
                     street_detail::Distance2(g.p,lamp.position))<tolerance*tolerance;
    }
    static bool MatchesCone(const Link& link,const StreetLight& lamp,
                            const street_detail::Glow& g) noexcept {
        if (link.expected[2]<=0) return false;
        // A decorative lamp can have just a star. Keep all other cones,
        // including a neighbouring light on the same pole or behind it.
        const float tolerance=SocketTolerance(g.p[2]);
        for (const auto& beam:link.socket.anchor->beams) {
            if (!(beam.drop>0 && std::abs(g.size-beam.diameter)<tolerance)) continue;
            float expected[3];
            for (unsigned j=0;j<3;++j)
                expected[j]=(link.halo ? link.glow.p[j] : link.expected[j])+beam.drop*lamp.direction[j];
            if (street_detail::Distance2(g.p,expected)<tolerance*tolerance) return true;
        }
        return false;
    }
};

} // namespace gpu::mc3pc