#include "Varyings.hlsli"
#include "../../common/VertexMath.hlsli"
#include "../../common/ReversedDepth.hlsli"

struct SkyVertex {
    float4 position : ATTR0;
    uint packedNormal : ATTR2;
    float4 colour : ATTR3;
    float4 primary : ATTR9;
};

VOut main(SkyVertex vertex) {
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
    result.tc1 = float4(0,0,0,1);
    result.tc2 = float4(0,0,0,1);
    result.tc3 = float4(0,0,0,1);
    result.fogamt = fogfactor(abs(clip.z));
    // The title centres the dome on the eye. WV carries its rotation.
    result.viewPosition = mul(model, wv).xyz;
    return result;
}
