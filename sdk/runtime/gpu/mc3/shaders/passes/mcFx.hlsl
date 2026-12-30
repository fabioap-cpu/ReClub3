#include "../common/FullScreen.hlsli"

Texture2D newer : register(t1);
SamplerState linearClamp : register(s0);

cbuffer Params : register(b0) {
    float2 pixel;
    float unused;
    float aa;
    float4 reserved;
};

struct Coord {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

Coord vs(uint vertexIndex : SV_VertexID) {
    Coord vertex;
    vertex.uv = triangleUV(vertexIndex);
    vertex.position = trianglePosition(vertex.uv);
    return vertex;
}

float luma(float3 colour) {
    return dot(colour, float3(0.299, 0.587, 0.114));
}

float3 sampleFrame(float2 uv) {
    return newer.SampleLevel(linearClamp, uv, 0).rgb;
}

float4 compose(Coord vertex) : SV_TARGET {
    float2 uv = vertex.uv;
    float3 colour = sampleFrame(uv);
    if (aa > 0) {
        float3 left = sampleFrame(uv - float2(pixel.x, 0));
        float3 right = sampleFrame(uv + float2(pixel.x, 0));
        float3 above = sampleFrame(uv - float2(0, pixel.y));
        float3 below = sampleFrame(uv + float2(0, pixel.y));
        float horizontal = abs(luma(left - right));
        float vertical = abs(luma(above - below));
        float3 edge = horizontal > vertical ? left + right : above + below;
        float amount = aa * smoothstep(0.045, 0.22, horizontal + vertical) * 0.55;
        colour = lerp(colour, edge * 0.5, amount);
    }
    return float4(saturate(colour), 1);
}
