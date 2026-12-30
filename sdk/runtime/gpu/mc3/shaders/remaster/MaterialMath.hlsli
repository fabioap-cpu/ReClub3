#define MC3_PHYSICAL_MATERIALS 1
// The original art is sampled through UNORM views. Work in linear light
// while combining lobes and return to the game's colour space before fog.
float3 mcLinear(float3 encoded) {
    float3 c0 = saturate(encoded);
    return lerp(c0 / 12.92, pow((c0 + 0.055) / 1.055, 2.4), step(0.04045, c0));
}

float3 mcEncoded(float3 light) {
    float3 x = saturate(light);
    return lerp(12.92 * x, 1.055 * pow(x, 1.0 / 2.4) - 0.055, step(0.0031308, x));
}

float mcLuma(float3 value) {
    return dot(value, float3(0.2126, 0.7152, 0.0722));
}

float mcFresnel(float f0, float cosine) {
    float m = 1.0 - saturate(cosine);
    float m2 = m * m;
    return f0 + (1.0 - f0) * m2 * m2 * m;
}

float3 mcUnit(float3 vectorIn) {
    return vectorIn * rsqrt(max(dot(vectorIn, vectorIn), 1.0e-18));
}

#if defined(MC3_PROFILE)
#include "Asphalt.hlsli"
#include "StreetFinishes.hlsli"
#include "SurfaceParameters.hlsli"
#if MC3_PROFILE == 16
static float3 mcPlantPigment;
static float3 mcPlantNormal;
static float mcPlantLeaf;
#endif
#endif

// View-space G-buffer for contact occlusion and reflections. XY stores
// the signed octahedral normal, Z the material and roughness, W the precise
// projection used by the depth test, quantised to half on store.
#if defined(MC3_GBUFFER)
float2 mcEncodeNormal(float3 normal) {
    float3 n = normal / max(dot(abs(normal), float3(1,1,1)), 1.0e-8);
    float2 s = step(0, n.xy) * 2.0 - 1.0;
    return n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * s;
}

float4 MC3Surface(VOut i) {
    float3 position = i.viewPosition;
    float3 normal;
#if defined(MC3_VEHICLE_VIEW)
    normal = mcUnit(i.viewNormal);
    float roughness = (MC3_PROFILE == 1) ? 0.21 : 0.09;
#elif defined(MC3_PAVING)
    RoadField road = mcResolvedRoad;
    normal = road.normal;
    float roughness = road.rough;
#elif defined(MC3_TURF)
    normal = mcResolvedTurf.normal;
    float roughness = mcResolvedTurf.rough;
#elif MC3_PROFILE == 16
    normal = mcPlantNormal;
    float roughness = lerp(.88,.52,mcPlantLeaf);
#elif MC3_PROFILE == 14
    normal = mcUnit(cross(ddx(position), ddy(position)));
    float roughness = 0.075;
#elif defined(MC3_WALL)
    normal = mcWall.normal;
    float roughness = mcWall.roughness;
#else
    normal = mcUnit(cross(ddx(position), ddy(position)));
    float roughness = (MC3_PROFILE == 4) ? 0.55 : ((MC3_PROFILE == 7) ? 0.65 : 0.78);
#endif
    if (dot(normal, position) > 0) normal = -normal;
    // The pixel pass reconstructs with positive Z pointing into the scene.
    normal.z *= sign(position.z);
    float family = MC3_PROFILE;
#if defined(MC3_TURF)
    if (mcResolvedTurf.cover<.52) family = 11;
#endif
    return float4(mcEncodeNormal(normal), family + roughness, i.pos.z);
}
#endif
