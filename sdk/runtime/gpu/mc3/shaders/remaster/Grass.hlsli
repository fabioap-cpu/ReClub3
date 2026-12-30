#include "MaterialMath.hlsli"

float3 MC3Material(float3 unused, VOut i, float4 t0, float4 t1, float4 t2, float4 t3) {
#if defined(MC3_TURF)
    // Low-frequency occlusion from the level. Key, street and vehicle
    // lamps are integrated in linear light against the resolved blades.
    float ambient = .47+.53*saturate(mcLuma(i.d0.rgb));
    return mcEncoded(mcResolvedTurf.pigment*float3(.265,.292,.315)*ambient);
#else
    return mcEncoded(mcLinear(t0.rgb)*mcBakedIrradiance(i));
#endif
}
