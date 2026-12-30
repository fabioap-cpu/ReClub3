#include "MaterialMath.hlsli"

// Opaque static construction with no dedicated material. Leave the light
// mask independent of base colour and retain the city's baked irradiance.
float3 MC3Material(float3 unused, VOut i, float4 t0, float4 t1, float4 t2, float4 t3) {
    float3 base = mcBaseMap(t0, t1);
    float3 indirect = mcBakedIrradiance(i);
    float3 lit = base * indirect;
    float3 emission = mcEmissive(t0, t1);
#if defined(MC3_VIEW_POSITION)
    float3 n = mcUnit(cross(ddx(i.viewPosition), ddy(i.viewPosition)));
    float3 v = mcUnit(-i.viewPosition);
    float incidence = abs(dot(n,v));
    float roughFresnel = mcFresnel(0.04, incidence);
    lit += mcLinear(fogcolor.rgb) * (0.085 * roughFresnel);
    lit += indirect * (0.005 * roughFresnel);
#endif
    return mcEncoded(lit + emission);
}
