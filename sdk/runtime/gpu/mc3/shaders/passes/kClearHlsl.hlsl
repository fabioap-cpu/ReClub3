#include "../common/FullScreen.hlsli"

cbuffer B : register(b1) { float4 colour; };

float4 vs(uint vertexIndex : SV_VertexID) : SV_Position {
    return trianglePosition(triangleUV(vertexIndex));
}

float4 psmain() : SV_Target {
    return colour;
}
