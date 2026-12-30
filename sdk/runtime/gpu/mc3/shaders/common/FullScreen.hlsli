// One oversized triangle covers the target without a diagonal seam.
struct FullScreenVertex {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

float2 triangleUV(uint vertexIndex) {
    return float2((vertexIndex << 1) & 2, vertexIndex & 2);
}

float4 trianglePosition(float2 uv) {
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
