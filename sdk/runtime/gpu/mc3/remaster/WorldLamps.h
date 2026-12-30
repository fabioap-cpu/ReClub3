#pragma once
#include "gpu/mc3/remaster/StreetFixtures.h"
#include "gpu/mc3/remaster/WorldAxes.h"
#include "gpu/mc3/remaster/EnvironmentLighting.h"
#include <chrono>
#include <numeric>

namespace gpu::mc3pc {

// Cached sources must have a positive match to a physical fixture. Never
// cache a moving light, a flare alone, a traffic signal or a UI element.
// Keep the pool visible just after its post leaves the camera frustum.
class WorldLamps {
    using Clock = std::chrono::steady_clock;
    struct Record {
        StreetLight lamp;
        Clock::time_point stamp;
        StreetFixtures::Socket socket{};
        Clock::time_point outputStamp{};
        float outputIntensity{};
        bool submitted{};
    };
    // Retain proven sockets through the distance at which their air volumes
    // are still visible. The cache is larger than the per-frame GPU light list.
    static constexpr float FixtureFadeStart=135.f, FixtureRange=175.f;
    static constexpr auto FixtureLifetime=std::chrono::seconds(4);
    std::array<Record,192> stored_{};
    struct ProjectedLamp {
        StreetLight world;
        Clock::time_point stamp;
        bool fixed{};
    };
    std::array<ProjectedLamp,StreetLightList::Capacity> projected_{};
    unsigned projectedSize_=0;
    unsigned size_ = 0;
    unsigned city_ = ~0u;
    float last_[3]{};

    static float SmoothOutput(Record& record,float target,Clock::time_point now) noexcept {
        if (record.outputStamp==Clock::time_point{}) record.outputIntensity=target;
        else {
            const float dt=std::chrono::duration<float>(now-record.outputStamp).count();
            const float response=1.f-std::exp(-std::clamp(dt,0.f,.10f)*8.f);
            record.outputIntensity=std::lerp(record.outputIntensity,target,response);
        }
        record.outputStamp=now;
        return record.outputIntensity;
    }

public:
    void Clear() noexcept { size_ = projectedSize_ = 0; city_ = ~0u; }

    // The projected sprites arrive before the deferred pass. Their
    // ownership test must see the same cached sockets as that pass.
    void PrepareMasks(StreetFixtures& fixtures,StreetLightList& active,const WorldAxes& axes,
                      const EnvironmentLighting* scene) const noexcept {
        if (!axes.Valid() || (scene && unsigned(scene->city)!=city_)) return;
        const float eye[]{axes.x[3],axes.y[3],axes.z[3]};
        using street_detail::Distance2;
        if (Distance2(eye,last_)>20*20) return;
        const auto now=Clock::now();
        for (unsigned i=0;i<projectedSize_;++i) {
            const auto& record=projected_[i];
            if (now-record.stamp>std::chrono::milliseconds(650)) continue;
            auto lamp=record.world;
            axes.ToView(record.world.position,lamp.position);
            axes.ToView(record.world.direction,lamp.direction,0);
            if (!street_detail::Front(lamp)) continue;
            if (record.fixed) active.RememberFixed(lamp);
            else {
                street_detail::ShiftBillboard(lamp,-.5f);
                active.RememberProjected(lamp);
            }
        }
        for (unsigned i=0;i<size_;++i) {
            const auto& record=stored_[i];
            // Keep sprite ownership while the stored emitter contributes.
            if (!record.socket.anchor || !record.submitted || record.outputIntensity<.018f ||
                now-record.stamp>FixtureLifetime ||
                Distance2(eye,record.lamp.position)>=FixtureRange*FixtureRange) continue;
            auto lamp=record.lamp;
            axes.ToView(record.lamp.position,lamp.position);
            axes.ToView(record.lamp.direction,lamp.direction,0);
            if (!street_detail::Front(lamp)) continue;
            auto socket=record.socket;
            axes.ToView(record.socket.position,socket.position);
            fixtures.Remember(lamp,socket);
        }
    }

    uint64_t Update(StreetLightList& active, uint64_t proof, const WorldAxes& axes,
                    const EnvironmentLighting* scene,const StreetFixtures& fixtures,
                    uint64_t& retainedCores) noexcept {
        if (!axes.Valid()) { Clear(); return proof; }
        using street_detail::Distance2;
        const float eye[]{axes.x[3],axes.y[3],axes.z[3]};
        const unsigned city = scene ? unsigned(scene->city) : city_;
        const bool changedMap = city != city_;
        if (changedMap || Distance2(eye,last_) > 20*20) size_=projectedSize_=0;
        std::copy_n(eye,3,last_);
        city_ = city;
        auto now=Clock::now();
        for(unsigned i=0; i<size_;) {
            const auto& record=stored_[i];
            if (Distance2(record.lamp.position,eye)>FixtureRange*FixtureRange || now-record.stamp>FixtureLifetime)
                stored_[i]=stored_[--size_];
            else ++i;
        }
        for(unsigned j=0; j<active.Size(); ++j) {
            if (!(proof & (uint64_t{1}<<j))) continue;
            const auto& src=active.Data()[j];
            auto lamp=src;
            axes.ToWorld(src.position,lamp.position);
            axes.ToWorld(src.direction,lamp.direction,0);
            if (Distance2(lamp.position,eye)>FixtureRange*FixtureRange) continue;
            unsigned i=0;
            while(i<size_ && Distance2(lamp.position,stored_[i].lamp.position)>.25f*.25f) ++i;
            if (i==size_) {
                if (size_==stored_.size()) continue;
                stored_[size_++] = {};
            }
            auto& record = stored_[i];
            if (const auto* socket=fixtures.SocketFor(src)) {
                record.socket=*socket;
                axes.ToWorld(socket->position,record.socket.position);
            }
            // Stabilize the pool's origin and intensity in world space.
            // A billboard can shift slightly with camera angle.
            if (record.stamp != Clock::time_point{}) {
                const float dt = std::chrono::duration<float>(now-record.stamp).count();
                const float response = 1.f-std::exp(-std::clamp(dt,0.f,.25f)*12.f);
                for (unsigned axis=0; axis<3; ++axis) {
                    lamp.position[axis] = std::lerp(record.lamp.position[axis],lamp.position[axis],response);
                    lamp.direction[axis] = std::lerp(record.lamp.direction[axis],lamp.direction[axis],response);
                }
                const float length = std::hypot(lamp.direction[0],lamp.direction[1],lamp.direction[2]);
                if (length>.001f)
                    for (auto& axis:lamp.direction) axis/=length;
                lamp.range = std::lerp(record.lamp.range,lamp.range,response);
                lamp.radius = std::lerp(record.lamp.radius,lamp.radius,response);
                lamp.intensity = std::lerp(record.lamp.intensity,lamp.intensity,response);
            }
            record.lamp=lamp;
            record.stamp=now;
            record.submitted=true;
            axes.ToView(record.lamp.position,lamp.position);
            axes.ToView(record.lamp.direction,lamp.direction,0);
            lamp.intensity=SmoothOutput(record,lamp.intensity,now);
            active.StabilizeFixture(j,lamp);
        }
        // A legacy cone can still be submitted while the physical fixture
        // is culled. Reuse its slot so it cannot hide the cached volume.
        for(unsigned i=0; i<size_; ++i) {
            auto& record=stored_[i];
            if (record.stamp==now) continue;
            record.submitted=false;
            auto lamp=record.lamp;
            const float distance2=Distance2(lamp.position,eye);
            if (distance2>=FixtureRange*FixtureRange) continue;
            axes.ToView(record.lamp.position,lamp.position);
            axes.ToView(record.lamp.direction,lamp.direction,0);
            if (!street_detail::Front(lamp)) continue;
            const float time=std::chrono::duration<float>(now-record.stamp).count();
            const float distanceFade=std::clamp((FixtureRange-std::sqrt(distance2))/
                                                (FixtureRange-FixtureFadeStart),0.f,1.f);
            const float target=lamp.intensity*std::clamp(std::chrono::duration<float>(FixtureLifetime).count()-time,0.f,1.f)*
                               distanceFade*distanceFade*(3.f-2.f*distanceFade);
            lamp.intensity=SmoothOutput(record,target,now);
            unsigned duplicate = active.Size();
            for(unsigned j=0; j<active.Size(); ++j) {
                const auto& candidate=active.Data()[j];
                if (active.Kind(j)!=LightKind::Street ||
                    Distance2(lamp.position,candidate.position)>=1.50f ||
                    std::inner_product(lamp.direction,lamp.direction+3,candidate.direction,0.f)<.92f)
                    continue;
                duplicate=j;
                break;
            }
            if (duplicate<active.Size()) {
                const auto bit=uint64_t{1}<<duplicate;
                if (!(proof&bit) && lamp.intensity>0) {
                    active.StabilizeFixture(duplicate,lamp);
                    proof|=bit;
                }
                record.submitted=(proof&bit)!=0;
                continue;
            }
            if (active.Size()==StreetLightList::Capacity) continue;
            const unsigned slot=active.Size();
            active.Add(lamp,LightKind::Street);
            if (active.Size()>slot) {
                proof |= uint64_t{1}<<slot;
                record.submitted=true;
            }
        }
        // The distant LOD has no mesh socket. Hold only lamps whose halo
        // and cone have been seen together. AGE can omit either sprite as
        // its per-frame visibility result changes while the camera moves.
        constexpr float lifetime=.65f;
        for (unsigned i=0;i<projectedSize_;) {
            const float age=std::chrono::duration<float>(now-projected_[i].stamp).count();
            if (age>=lifetime) projected_[i]=projected_[--projectedSize_];
            else ++i;
        }
        const unsigned observed=active.Size();
        for (unsigned j=0;j<observed;++j) {
            const bool fixed=active.IsNativeFixed(j);
            if ((!fixed && !active.IsProjected(j)) || (proof&(uint64_t{1}<<j))) continue;
            auto lamp=active.Data()[j];
            if (!fixed) {
                if (!active.HasHaloNear(lamp)) retainedCores|=uint64_t{1}<<j;
                street_detail::ShiftBillboard(lamp,.5f);
            }
            auto world=lamp;
            axes.ToWorld(lamp.position,world.position);
            axes.ToWorld(lamp.direction,world.direction,0);
            unsigned i=0;
            while (i<projectedSize_ && Distance2(world.position,projected_[i].world.position)>.60f*.60f) ++i;
            if (i==projectedSize_) {
                if (projectedSize_==projected_.size()) continue;
                ++projectedSize_;
            }
            projected_[i]={world,now,fixed};
        }
        for (unsigned i=0;i<projectedSize_ && active.Size()<StreetLightList::Capacity;++i) {
            const auto& record=projected_[i];
            if (record.stamp==now) continue;
            auto lamp=record.world;
            axes.ToView(record.world.position,lamp.position);
            axes.ToView(record.world.direction,lamp.direction,0);
            if (!street_detail::Front(lamp)) continue;
            bool present=false;
            for (unsigned j=0;j<active.Size();++j) {
                if (active.Kind(j)!=LightKind::Street) continue;
                auto candidate=active.Data()[j];
                if (active.IsProjected(j) && !(proof&(uint64_t{1}<<j)))
                    street_detail::ShiftBillboard(candidate,.5f);
                if (Distance2(lamp.position,candidate.position)<.70f*.70f) {
                    present=true;
                    break;
                }
            }
            if (present) continue;
            const float age=std::chrono::duration<float>(now-record.stamp).count();
            const float fade=std::clamp((lifetime-age)/.40f,0.f,1.f);
            lamp.intensity*=fade*fade*(3-2*fade);
            if (!record.fixed) street_detail::ShiftBillboard(lamp,-.5f);
            const unsigned slot=active.Size();
            const bool needsCore=!record.fixed && !active.HasHaloNear(lamp);
            active.Add(lamp,LightKind::Street,!record.fixed,record.fixed);
            if (active.Size()>slot && needsCore) retainedCores|=uint64_t{1}<<slot;
        }
        return proof;
    }
};
} // namespace gpu::mc3pc
