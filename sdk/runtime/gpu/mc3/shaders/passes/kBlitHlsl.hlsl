#include "../common/FullScreen.hlsli"

cbuffer B : register(b1) {
    float4 uvrect;
    float4 opts;   // LUT, retain source alpha, samples per axis, RGB scale
};
Texture2D img : register(t0);
Texture2D lut : register(t1);
SamplerState ls : register(s0);
SamplerState ps : register(s1);

FullScreenVertex vs(uint vertexIndex : SV_VertexID) {
    FullScreenVertex vertex;
    float2 uv = triangleUV(vertexIndex);
    vertex.position = trianglePosition(uv);
    vertex.uv = uvrect.xy + uv * uvrect.zw;
    return vertex;
}

float4 psmain(FullScreenVertex vertex) : SV_Target {
    float4 colour = 0;
    int samples = max((int)opts.z, 1);
    float2 footprint = fwidth(vertex.uv);
    for (int y = 0; y < samples; ++y) {
        for (int x = 0; x < samples; ++x) {
            float2 offset = (float2(x, y) + 0.5) / samples - 0.5;
            colour += img.SampleLevel(ls, vertex.uv + footprint * offset, 0);
        }
    }
    colour /= samples * samples;
    colour.rgb *= opts.w;
    if (opts.x > 0) {
        colour.rgb = float3(lut.Sample(ps, float2(colour.r, 0.5)).r,
                            lut.Sample(ps, float2(colour.g, 0.5)).g,
                            lut.Sample(ps, float2(colour.b, 0.5)).b);
    }
    return float4(colour.rgb, opts.y > 0 ? colour.a : 1);
}
