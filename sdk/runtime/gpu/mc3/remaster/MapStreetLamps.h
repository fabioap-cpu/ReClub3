#pragma once

#include "gpu/mc3/remaster/StreetFixtures.h"
#include "gpu/mc3/remaster/WorldAxes.h"
#include "gpu/mc3/remaster/EnvironmentLighting.h"
#include <filesystem>
#include <fstream>
#include <string_view>
#include <vector>

namespace gpu::mc3pc {

// Static emitters are authored in the city packages. The game supplies no
// per-frame emitter list to this class. Geometry and sprite packets may
// identify a visible lens or a legacy overlay, but do not power the light.
class MapStreetLamps {
    struct Placement {
        float position[3];
        float radius, range;
        float spriteRadius, drop, rise, halo;
        float colour[3];
    };
    static_assert(sizeof(Placement)==48);

    struct Candidate {
        StreetLight lamp;
        const Placement* placement{};
        float score{};
    };
    static constexpr unsigned Slots=48;
    std::array<std::vector<Placement>,4> cities_;
    std::vector<Candidate> candidates_;
    std::array<Candidate,Slots> active_{};
    unsigned city_=~0u, size_=0, previousSize_=0;
    bool tried_=false;

    static bool Valid(const Placement& p) noexcept {
        for (float a:p.position)
            if (!std::isfinite(a) || std::abs(a)>4096) return false;
        for (float a:p.colour)
            if (!(a>=0 && a<=1)) return false;
        return p.radius>.2f && p.range>=p.radius && p.range<=40.f &&
               p.spriteRadius>.25f && p.spriteRadius<20.f &&
               p.drop>=0 && p.drop<42.f && p.rise>=-2.f && p.rise<=2.f &&
               p.halo>.1f && p.halo<10.f;
    }

    void Load(const std::filesystem::path& path) {
        tried_=true;
        std::ifstream in(path,std::ios::binary);
        struct Header {
            char magic[4];
            uint32_t version, count[4];
        } header{};
        if (!in.read(reinterpret_cast<char*>(&header),sizeof(header)) ||
            std::string_view(header.magic,4)!="MCLP" || header.version!=1) return;
        std::array<std::vector<Placement>,4> pending;
        for (unsigned i=0;i<pending.size();++i) {
            if (header.count[i]<400 || header.count[i]>12000) return;
            auto& lamps=pending[i];
            lamps.resize(header.count[i]);
            if (!in.read(reinterpret_cast<char*>(lamps.data()),sizeof(Placement)*lamps.size()) ||
                !std::all_of(lamps.begin(),lamps.end(),Valid)) return;
        }
        if (in.peek()!=std::char_traits<char>::eof()) return;
        for (const auto& bank:pending)
            if (bank.size()>candidates_.capacity()) candidates_.reserve(bank.size());
        cities_=std::move(pending);
    }

    static bool InfluencesFrame(const SceneProjection& camera,const StreetLight& light) noexcept {
        const float reach=std::clamp(light.range*2.86f,18.f,39.f);
        const float z=light.position[2];
        if (z+reach<=camera.depth[2]) return false;
        for (unsigned axis=0;axis<2;++axis) {
            const float edge=camera.rays[axis+2];
            const float other=edge+camera.rays[axis];
            const float lo=std::min(edge,other),hi=std::max(edge,other);
            const float value=light.position[axis];
            if (value<lo*z-reach*std::hypot(1.f,lo) ||
                value>hi*z+reach*std::hypot(1.f,hi)) return false;
        }
        return true;
    }

    static unsigned Corresponding(const Candidate* entries,unsigned count,
                                  const StreetLight& lamp,float tolerance) noexcept {
        unsigned nearest=count;
        float distance=tolerance*tolerance;
        for (unsigned i=0;i<count;++i) {
            const float next=street_detail::Distance2(entries[i].lamp.position,lamp.position);
            if (next>=distance) continue;
            const auto* axis=entries[i].lamp.direction;
            if (next>.24f*.24f && axis[0]*lamp.direction[0]+axis[1]*lamp.direction[1]+axis[2]*lamp.direction[2]<.90f)
                continue;
            nearest=i;
            distance=next;
        }
        return nearest;
    }

    bool Matches(const street_detail::Glow& g,bool halo,bool broad) const noexcept {
        unsigned matches=0;
        for (unsigned i=0;i<size_;++i) {
            const auto& candidate=active_[i];
            const auto& placement=*candidate.placement;
            auto expected=candidate.lamp;
            street_detail::ShiftBillboard(expected,-.5f);
            for (unsigned j=0;j<3;++j)
                expected.position[j]-=placement.rise*expected.direction[j];
            const float tolerance=std::clamp(.17f+g.p[2]*.0017f,.20f,.44f);
            float distance2=street_detail::Distance2(g.p,expected.position);
            if (halo || broad) {
                if (!broad && (g.size<.35f*placement.halo || g.size>2.3f*placement.halo)) continue;
                distance2=std::min(distance2,street_detail::Distance2(g.p,candidate.lamp.position));
            } else {
                if (placement.drop<.15f || std::abs(g.size-2*placement.spriteRadius)>tolerance)
                    continue;
                for (unsigned j=0;j<3;++j)
                    expected.position[j]+=placement.drop*expected.direction[j];
                distance2=street_detail::Distance2(g.p,expected.position);
            }
            if (distance2<tolerance*tolerance) ++matches;
        }
        return matches==1;
    }

public:
    void ResetFrame() noexcept { size_=0; }
    unsigned Size() const noexcept { return size_; }

    void Prepare(const std::filesystem::path& path,const SceneProjection& camera,const WorldAxes& axes,
                 const EnvironmentLighting* environment) {
        if (!environment || !axes.Valid()) return;
        if (!tried_) Load(path);
        const auto city=unsigned(environment->city);
        if (city>=cities_.size() || cities_[city].empty()) return;
        if (city!=city_) previousSize_=0;
        city_=city;
        candidates_.clear();
        const float eye[]{axes.x[3],axes.y[3],axes.z[3]};
        const float down[]{0,-1,0};
        for (const auto& placement:cities_[city]) {
            const float distance2=street_detail::Distance2(eye,placement.position);
            if (distance2>155*155) continue;
            StreetLight light{};
            axes.ToView(placement.position,light.position);
            axes.ToView(down,light.direction,0);
            std::copy_n(placement.colour,3,light.colour);
            light.range=placement.range;
            light.radius=placement.radius;
            if (!InfluencesFrame(camera,light)) continue;
            const float fade=std::clamp((155.f-std::sqrt(distance2))/32.f,0.f,1.f);
            light.intensity=.48f*fade*fade*(3-2*fade);
            const bool previous=std::any_of(active_.begin(),active_.begin()+previousSize_,
                                            [&](const Candidate& c){return c.placement==&placement;});
            const float score=(previous ? 1.16f : 1.f)*light.intensity/
                              (18*18+distance2);
            if (score>0) candidates_.push_back({light,&placement,score});
        }
        size_=std::min<unsigned>(Slots,unsigned(candidates_.size()));
        std::partial_sort(candidates_.begin(),candidates_.begin()+size_,candidates_.end(),
                          [](const Candidate& a,const Candidate& b) {
                              return a.score==b.score ? a.placement<b.placement : a.score>b.score;
                          });
        std::copy_n(candidates_.begin(),size_,active_.begin());
        previousSize_=size_;
    }

    bool OwnsFixed(const StreetLight& lamp) const noexcept {
        return Corresponding(active_.data(),size_,lamp,.60f)!=size_;
    }

    uint64_t Mask(const SceneProjection& camera,const Assembled& a,const DrawShaders& sh,
                  const PsoKey& k,const DrawConstants& c,uint64_t image,uint32_t prim,uint32_t count) const noexcept {
        if (!size_ || !a.pretransformed || a.strip) return 0;
        const bool broad=image==street_detail::kBroadGlow && IsProjectedGlow(sh,k,prim,count);
        if (!broad && !IsStreetBillboard(sh,k,image,prim,count)) return 0;
        const bool halo=image==street_detail::kHalo;
        const float dims=halo ? 64.f : 128.f;
        if (!street_detail::Layout(a,c,dims,dims,count)) return 0;
        uint64_t mask=0;
        for (uint32_t i=0;i<count;i+=6) {
            street_detail::Glow glow;
            if (street_detail::ReadGlow(a,camera,i,glow,broad) && Matches(glow,halo,broad))
                mask|=uint64_t{1}<<(i/6);
        }
        return mask;
    }

    unsigned Merge(StreetLightList& lights,uint64_t& proof,uint64_t& lenses,uint64_t& retained) const noexcept {
        if (!size_) return 0;
        StreetLightList result;
        uint64_t resultProof=0,resultLenses=0,resultRetained=0,emittersWithLens=0,covered=0;
        for (unsigned i=0;i<lights.Size();++i) {
            if (lights.Kind(i)!=LightKind::Street) continue;
            auto lamp=lights.Data()[i];
            auto bit=uint64_t{1}<<i;
            if (lights.IsProjected(i) && !(proof&bit))
                street_detail::ShiftBillboard(lamp,.5f);
            const unsigned socket=Corresponding(active_.data(),size_,lamp,.65f);
            if (socket==size_) continue;
            covered|=bit;
            if (lenses&bit) emittersWithLens|=uint64_t{1}<<socket;
        }
        result.CopyHaloEvidence(lights);
        for (unsigned i=0;i<size_;++i) {
            const uint64_t target=uint64_t{1}<<result.Size();
            result.Add(active_[i].lamp,LightKind::Street,false,true);
            if (emittersWithLens&(uint64_t{1}<<i)) {
                resultProof|=target;
                resultLenses|=target;
            }
        }
        const unsigned sourced=result.Size();
        // Keep traffic in the shared light grid. Additional, unclassified
        // AGE sources cannot evict a static map emitter.
        for (bool street:{false,true}) {
            for (unsigned i=0;i<lights.Size() && result.Size()<StreetLightList::Capacity;++i) {
                const uint64_t bit=uint64_t{1}<<i;
                if ((lights.Kind(i)==LightKind::Street)!=street || (covered&bit)) continue;
                const uint64_t target=uint64_t{1}<<result.Size();
                result.Add(lights.Data()[i],lights.Kind(i),lights.IsProjected(i),lights.IsNativeFixed(i));
                if (proof&bit) resultProof|=target;
                if (lenses&bit) resultLenses|=target;
                if (retained&bit) resultRetained|=target;
            }
        }
        lights=result;
        proof=resultProof;
        lenses=resultLenses;
        retained=resultRetained;
        return sourced;
    }
};

} // namespace gpu::mc3pc
