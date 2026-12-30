#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/VertexMath.hlsli"
struct VIn {
    float4 position : ATTR0;
    float4 colour : ATTR3;
    float4 uv0 : ATTR9;
    float4 uv1 : ATTR10;
};
#include "../common/ReversedDepth.hlsli"
VOut main(VIn i) {
    VOut outputVertex;
    float4 modelPosition = float4(i.position.xyz, 1);
    precise float4 clipPosition = mul(modelPosition, wvp);
    {
        float4 projected = mul(float4(i.uv0.xy, 1, 0), tm[0]);
        outputVertex.tc0 = float4(projected.xy, 0, 1);
    }
    {
        float4 projected = mul(float4(i.uv0.xy, 1, 0), tm[1]);
        outputVertex.tc1 = float4(projected.xy, 0, 1);
    }

#include "../common/WorldPosition.hlsli"

    outputVertex.d0 = saturate(i.colour);
    outputVertex.d1 = float4(0, 0, 0, 0);
    outputVertex.b0 = outputVertex.d0;
    outputVertex.b1 = outputVertex.d1;
    outputVertex.tc2 = float4(0, 0, 0, 1);
    outputVertex.tc3 = float4(0, 0, 0, 1);
    outputVertex.fogamt = fogfactor(abs(clipPosition.z));
    return outputVertex;
}
