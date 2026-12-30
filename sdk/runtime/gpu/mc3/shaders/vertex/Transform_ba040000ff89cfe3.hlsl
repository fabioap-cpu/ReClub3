#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/VertexMath.hlsli"
struct VRaw {
    float4 position : ATTR0;
    uint normal : ATTR2;
    float4 colour : ATTR3;
    float4 uv0 : ATTR9;
};
struct VIn {
    float4 position;
    float4 normal;
    float4 colour;
    float4 uv0;
};
float4 UnpackNp3(uint u) {
    int3 v = int3(int(u << 21) >> 21, int(u << 10) >> 21, int(u) >> 22);
    return float4(max(float3(v) / float3(1023, 1023, 511), -1), 1);
}
#include "../common/ReversedDepth.hlsli"
VOut main(VRaw ri) {
    VIn i;
    i.position = ri.position;
    i.normal = UnpackNp3(ri.normal);
    i.colour = ri.colour;
    i.uv0 = ri.uv0;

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
    {
        float4 projected = mul(float4(i.uv0.xy, 1, 0), tm[2]);
        outputVertex.tc2 = float4(projected.xy, 0, 1);
    }

#include "../common/WorldPosition.hlsli"

    outputVertex.d0 = saturate(i.colour);
    outputVertex.d1 = float4(0, 0, 0, 0);
    outputVertex.b0 = outputVertex.d0;
    outputVertex.b1 = outputVertex.d1;
    outputVertex.tc3 = float4(0, 0, 0, 1);
    outputVertex.fogamt = fogfactor(abs(clipPosition.z));
    return outputVertex;
}
