#include "MaterialMath.hlsli"

// The Xbox colour layers supply lane paint and the pavement layout. The
// lighting inputs are independent of their legacy diffuse coefficients.
float3 MC3Material(float3 unused, VOut i, float4 t0, float4 t1, float4 t2, float4 t3) {
#if defined(MC3_PAVING)
    RoadField road = mcResolvedRoad;
    float3 pigment = mcPavementColour(road,t0,t1);
    float3 v = mcUnit(-i.viewPosition);
    float noV = saturate(dot(road.normal,v));
    float occlusion = .43+.57*saturate(mcLuma(i.d0.rgb));
    float3 ambient = float3(.29,.32,.38) * occlusion;
    float3 sky = lerp(float3(.069,.077,.089),mcLinear(fogcolor.rgb),.38);
    float horizon = mcFresnel(lerp(.044,.022,road.wet),noV) * (1-road.rough);
    float3 indirect = pigment * ambient * (1-.46*horizon);
    return mcEncoded(indirect + sky*horizon*(.25+.41*road.wet));
#else
    return mcEncoded(mcBaseMap(t0,t1) * mcBakedIrradiance(i));
#endif
}
