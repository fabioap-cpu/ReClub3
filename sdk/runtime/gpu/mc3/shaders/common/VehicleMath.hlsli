// Console MAC products must be zero when either input is zero, even
// when the other input is not finite. Preserve the operation order.
float product(float a, float b) { return a == 0 || b == 0 ? 0 : a*b; }
float2 product(float2 a, float2 b) { return (a == 0 || b == 0) ? (float2)0 : a*b; }
float3 product(float3 a, float3 b) { return (a == 0 || b == 0) ? (float3)0 : a*b; }

float4 unpackNormal(uint packedNormal) {
    int3 v = int3(int(packedNormal << 21) >> 21, int(packedNormal << 10) >> 21, int(packedNormal) >> 22);
    return float4(max(float3(v) / float3(1023, 1023, 511), -1), 1);
}

float4 applyDisplacement(float4 position, float4 encoded) {
    precise float index = product(encoded.w, c[116].x);
    precise float3 delta = encoded.xyz - c[116].yyy;
    float scale = c[clamp(mac_arl(index) + 118, 0, 191)].w;
    precise float3 shifted = product(scale.xxx, delta) + position.xyz;
    return float4(shifted, c[116].z);
}

float3 lightNormal(float3 normal) {
    return float3(dot(normal, c[134].xyz), dot(normal, c[135].xyz), dot(normal, c[136].xyz));
}

float3 incidentLight(float3 normal) {
    return float3(dot(normal, -c[108].xyz), dot(normal, -c[109].xyz), dot(normal, -c[110].xyz));
}

float4 projectPosition(float4 position) {
    return float4(dot(position, c[100]), dot(position, c[101]), dot(position, c[102]), dot(position, c[103]));
}

float2 projectNormal(float3 normal) {
    return float2(dot(normal, c[100].xyz), dot(normal, c[101].xyz));
}

float2 reflectedUV(float2 projection, float4 transform) {
    return product(projection, transform.xy) + transform.zw;
}
