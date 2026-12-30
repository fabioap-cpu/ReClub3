#include "Varyings.hlsli"
#include "../../common/VertexMath.hlsli"
#include "../../common/ReversedDepth.hlsli"

struct SceneVertex {
    float4 position : ATTR0;
    float4 colour : ATTR3;
    float4 primary : ATTR9;
#if defined(MC3_DOUBLE_UV)
    float4 secondary : ATTR10;
#endif
};

VOut main(SceneVertex vertex) {
    float4 model = float4(vertex.position.xyz, 1);
    precise float4 clip = mul(model, wvp);

    // Keep the edge convention of target-sized triangles. All existing
    // depth-equal scene passes share this precise reversed-Z projection.
    float2 pixel = (float2(clip.x, -clip.y) / clip.w + 1) * 0.5 * surf.xy;
    if (surf.w == 0 && abs(pixel.x - (surf.x - 0.5)) < 1e-3) clip.x = clip.w;
    if (surf.w == 0 && abs(pixel.y - (surf.y - 0.5)) < 1e-3) clip.y = -clip.w;
    precise float depth = dot(model, wvp._m03_m13_m23_m33 - wvp._m02_m12_m22_m32);

    VOut result;
    result.pos = clip;
    result.pos.z = ReversedClip(depth, clip.w);
    result.d0 = saturate(vertex.colour);
    result.d1 = 0;
    result.b0 = result.d0;
    result.b1 = 0;
    result.tc0 = vertex.primary;
#if defined(MC3_PROJECTED_ROAD)
    float4 projected = mul(float4(vertex.primary.xy, 1, 0), tm[1]);
    result.tc1 = float4(projected.xy, 0, 1);
#elif defined(MC3_DOUBLE_UV)
    result.tc1 = vertex.secondary;
#else
    result.tc1 = float4(0,0,0,1);
#endif
    result.tc2 = float4(0,0,0,1);
    result.tc3 = float4(0,0,0,1);
    result.fogamt = fogfactor(abs(clip.z));
    result.viewPosition = mul(model, wv).xyz;
    return result;
}
