#include "Varyings.hlsli"
#include "../../common/Textures.hlsli"

// The material sees all its source samples before shading. Coverage belongs
// to this pass so a lighting treatment cannot alter the alpha comparison.
struct MaterialInputs {
    float4 t0, t1, t2, t3;
    float3 colour;
    float opacity;
};

float2 mcProjectedUV(float4 coordinate, float2 bias) {
    return coordinate.xy / coordinate.w + bias;
}

float2 mcTargetUV(float4 coordinate, float2 bias, float offset) {
    float2 uv = mcProjectedUV(coordinate, bias);
    return uv + offset * (ddx(uv) + ddy(uv));
}

float3 mcHighlights(VOut i) {
    return misc.w == 0 ? float3(0,0,0) : i.d1.rgb;
}

float3 mcBlendLayer(float3 under, float3 over, float weight) {
    return clamp(max(weight,0)*over + under*(1-saturate(weight)), -1, 1);
}
