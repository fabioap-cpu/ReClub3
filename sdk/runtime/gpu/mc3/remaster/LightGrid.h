#pragma once
#include "gpu/mc3/remaster/StreetLights.h"
#include "gpu/mc3/remaster/EnvironmentLighting.h"
#include "gpu/mc3/remaster/ShadowView.h"
#include "gpu/mc3/remaster/HeadlightProjection.h"
#include "gpu/mc3/remaster/VehicleContacts.h"
#include "gpu/mc3/remaster/Taillight.h"
#include "gpu/mc3/remaster/FacadeReflections.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gpu::mc3pc {

// A tile only references lights that can contribute to one of its pixels.
// A conservative projected AABB includes oblique reflections near the edge
// of the view and cones whose origin is just outside the image.
struct LightGrid {
    static constexpr unsigned Columns = 16, Rows = 9;
    struct Tile { uint32_t bits[4]; };
    struct Emitter {
        StreetLight lamp;
        float reach, street, rear, shadow;
    };
    static_assert(sizeof(Tile) == 16 && sizeof(Emitter) == 64);
    static_assert(StreetLightList::Capacity <= 64);

    Emitter sources[StreetLightList::Capacity]{};
    Tile tiles[Columns * Rows]{};
    VehicleContact vehicles[VehicleContactList::Capacity]{};
    ShadowProjector projectors[csm::total]{};
    float toKey[4]{};
    WorldAxes axes{};
    Headlight beams[HeadlightProjection::Capacity]{};
    float sky[4]{.48f,.48f,.51f,1}, sun[4]{.38f,.38f,.41f,1};
    float climate[4]{.70f,.28f,.61f,1}, fog[4]{.10f,.10f,.10f,1450};
    float solar[4]{0,0,0,1};
    float skyMap[4]{}; // shared skydome city and weather
    float atlas[csm::total][4]{}; // xy origin, extent, world units per texel
    float splits[4]{}, fades[4]{};
    float water[4]{};
    float streetShadowFade[4]{};
    FacadeReflection facade[FacadeReflections::Capacity]{};
    float facadeCount[4]{};
    float airVolume[4]{}; // half-resolution target extent and froxel slice extent
    ReflectionProbe reflectionProbes[4]{};
    float facadeSlots[FacadeReflections::Capacity/4][4]{};
    float captureLookup[24][4]{};
    void Configure(const EnvironmentLighting* e) noexcept {
        if (!e) return;
        for (int j=0; j<3; ++j) {
            sky[j]=e->ambient[j];
            sun[j]=e->directionalColour[j];
            fog[j]=e->fogColour[j];
        }
        sky[3]=e->hour==EnvironmentHour::Midnight ? 1.f : 0.f;
        skyMap[0]=float(e->city);
        skyMap[1]=float(e->weather);
        sun[3]=e->globalLightMod;
        climate[0]=e->glowIntensity;
        climate[1]=e->weather==EnvironmentWeather::Rainy ? 1.f :
                   e->weather==EnvironmentWeather::Cloudy ? .52f : .28f;
        climate[2]=e->roadShininess;
        climate[3]=e->glowSize;
        fog[3]=e->fogEnd;
    }
    void Build(const SceneProjection& camera, const StreetLightList& lights,
               const VehicleContactList& contacts, const HeadlightProjection& projectorsIn,
               uint64_t proof, uint64_t visibleLenses, uint64_t retainedCores) noexcept {
        for (uint32_t i=0; i<projectorsIn.Size(); ++i) {
            auto& e = beams[i] = projectorsIn.Data()[i];
            const float length = std::max(e.broadRange, e.range);
            const float radius = length * std::hypot(0.5f, std::max(e.broadSlopeX,e.broadSlopeY));
            float centre[3];
            for (int j=0; j<3; ++j) centre[j] = e.position[j] + e.broadDirection[j]*(0.5f*length);
            Cover(camera,centre,radius,i+96);
        }
        for (uint32_t i = 0; i < lights.Size(); ++i) {
            const auto& l = lights.Data()[i];
            const bool street = lights.Kind(i) == LightKind::Street;
            const bool rear = lights.Kind(i) == LightKind::Rear;
            const float reach = street ? std::clamp(l.range * 2.86f,18.f,39.f) : std::clamp(l.range * 2.5f, 3.2f, 5.2f);
            const bool lens = (proof & (uint64_t{1}<<i)) != 0;
            const bool mesh = (visibleLenses & (uint64_t{1}<<i)) != 0;
            auto& emitter = sources[i];
            // A verified halo/cone pair owns a real volume even at a
            // distance where the lens mesh is represented by its sprite.
            const float streetMode=lens ? (mesh ? 3.f : 2.f) :
                                   lights.IsProjected(i) ? ((retainedCores&(uint64_t{1}<<i)) ? 5.f : 4.f) :
                                   lights.IsNativeFixed(i) ? 6.f : float(street);
            emitter={l,reach,streetMode,float(rear),0.0f};
            if (streetMode==4.f || streetMode==5.f)
                street_detail::ShiftBillboard(emitter.lamp,.5f);
            if (rear) {
                const auto mix = taillight::place(emitter.lamp,contacts.Data(),contacts.Size());
                emitter.rear += mix;
                emitter.reach += mix*.95f;
            }
            Cover(camera,emitter.lamp.position,emitter.reach,i);
        }
        for (uint32_t j = 0; j < contacts.Size(); ++j) {
            const auto& car = contacts.Data()[j];
            vehicles[j] = car;
            const float radius = std::hypot(car.halfLength, car.halfWidth) + 1.15f;
            Cover(camera, car.center, radius, j + 64);
        }
    }

private:
    void Cover(const SceneProjection& camera, const float* origin, float reach, uint32_t slot) noexcept {
        float nearZ = origin[2] - reach;
        float farZ = origin[2] + reach;
        if (farZ <= camera.depth[2]) return;
        uint32_t begin[2]{}, end[2]{Columns,Rows};
        if (nearZ > camera.depth[2]) {
            for (uint32_t j = 0; j < 2; ++j) {
                const float centre = origin[j];
                const float lo = centre - reach;
                const float hi = centre + reach;
                float a = lo / (lo < 0 ? nearZ : farZ);
                float b = hi / (hi < 0 ? farZ : nearZ);
                a = (a - camera.rays[2+j]) / camera.rays[j];
                b = (b - camera.rays[2+j]) / camera.rays[j];
                const float count = float(end[j]);
                begin[j] = uint32_t(std::clamp(std::floor(std::min(a,b)*count), 0.0f, count));
                end[j] = uint32_t(std::clamp(std::ceil(std::max(a,b)*count), 0.0f, count));
            }
        }
        for (uint32_t y = begin[1]; y < end[1]; ++y)
            for (uint32_t x = begin[0]; x < end[0]; ++x)
                tiles[y * Columns + x].bits[slot / 32] |= 1u << (slot % 32);
    }
};

}  // namespace gpu::mc3pc
