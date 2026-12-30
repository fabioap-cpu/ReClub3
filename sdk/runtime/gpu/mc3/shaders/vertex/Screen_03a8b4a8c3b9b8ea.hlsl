#include "../common/QuadInterface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/VertexMath.hlsli"
struct VIn {
    float4 position : ATTR0;
    float4 colour : ATTR3;
    float4 highlight : ATTR4;
    float4 uv0 : ATTR9;
    float4 uv1 : ATTR10;
};
#include "../common/ReversedDepth.hlsli"
VOut main(VIn i) {
    VOut outputVertex;
    float4 screenRhw = i.position;
    float w = screenRhw.w == 0 ? 1 : 1 / screenRhw.w;
    precise float4 screenPosition = float4(screenRhw.xy, screenRhw.z / surf.z, w);

#include "../common/QuadPosition.hlsli"

    outputVertex.d0 = saturate(i.colour);
    outputVertex.d1 = saturate(i.highlight);
    outputVertex.b0 = outputVertex.d0;
    outputVertex.b1 = outputVertex.d1;
    outputVertex.tc0 = i.uv0;
    outputVertex.tc1 = i.uv1;
    outputVertex.tc2 = float4(0, 0, 0, 1);
    outputVertex.tc3 = float4(0, 0, 0, 1);
    outputVertex.fogamt = fogfactor(0.0);
    return outputVertex;
}
