#include "../common/FullScreen.hlsli"

Texture2D<float> img : register(t0);
SamplerState ps : register(s1);

FullScreenVertex vs(uint vertexIndex : SV_VertexID) {
    FullScreenVertex vertex;
    vertex.uv = triangleUV(vertexIndex);
    vertex.position = trianglePosition(vertex.uv);
    return vertex;
}

float psmain(FullScreenVertex vertex) : SV_Depth {
    return img.SampleLevel(ps, vertex.uv, 0);
}
