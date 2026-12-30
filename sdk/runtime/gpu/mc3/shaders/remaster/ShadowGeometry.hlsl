// b0 is the original draw's immutable VC upload for vehicle shaders.
// Fixed transforms use the original DC upload rebound from b1 to b0.
// The light projector is shared by every draw in a shadow tile.
cbuffer ShadowSource : register(b0) { float4 c[192]; };
cbuffer ShadowProjector : register(b1) {
    float4 rows[4];
    float4 rays;
};

int mac_arl(float v) { return (int)floor(v + 1e-3); }
#include "../common/VehicleMath.hlsli"

float4 fromView(float3 view) {
    float4 p = float4(view, 1);
    return float4(dot(p, rows[0]), dot(p, rows[1]), dot(p, rows[2]), dot(p, rows[3]));
}

// Work in homogeneous coordinates. This also handles vertices on the eye
// plane and keeps object scale when a wheel's local transform is scaled.
float4 fromModel(float4 model) {
    precise float4 q = projectPosition(model);
    precise float2 uvW = float2(q.x + q.w, q.w - q.y) * 0.5;
    precise float2 xy = uvW * rays.xy + q.ww * rays.zw;
    return fromView(float3(xy, q.w));
}

float4 ShadowVehicle(float4 position : ATTR0, float4 displacement : ATTR3) : SV_Position {
    // Exactly the same per-vertex damage lookup as paint, metal and traffic.
    return fromModel(applyDisplacement(position, displacement));
}

float4 ShadowRigid(float4 position : ATTR0) : SV_Position {
    return fromModel(position);
}

float4 ShadowBuilding(float4 position : ATTR0) : SV_Position {
    // DrawConstants has transposed wv at c44 and wvp at c35. Projected W
    // provides the positive distance used by the local lighting shader.
    float4 p = float4(position.xyz, 1);
    return fromView(float3(dot(p, c[44]), dot(p, c[45]), dot(p, c[38])));
}
