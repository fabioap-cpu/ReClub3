// Keep the same view coordinates and deformation as the D0F2E car body.
#if defined(MC3_GBUFFER)
#define MC3Surface mcPlateGeometry
#endif
#include "MaterialMath.hlsli"
#if defined(MC3_GBUFFER)
#undef MC3Surface
float4 MC3Surface(VOut i) {
    float4 plate = mcPlateGeometry(i);
    // The laminated printed plate is much rougher than the glass or paint.
    plate.z = MC3_PROFILE + 0.56;
    return plate;
}
#endif

float3 MC3Material(float3 original, VOut i, float4 t0, float4 t1, float4 t2, float4 t3) {
    // Limit the incident light before multiplying by the plate reflectance.
    // The title's RGB multiplier can exceed 1.5 under the start-line lights.
    // Keep room for projected headlights and avoid clipping ink and lettering.
    float3 light = 2.0 * i.d0.rgb;
    float3 power = light * light;
    float3 exposure = 0.074 + 0.68 * power / (0.53 + power);
    return mcEncoded(mcLinear(t0.rgb) * exposure + mcLinear(mcHighlights(i)));
}
