#include "Varyings.hlsli"
#include "../../common/VertexMath.hlsli"
#include "../../common/ReversedDepth.hlsli"
#include "../../common/VehicleMath.hlsli"

struct VehicleVertex {
    float4 position : ATTR0;
    uint normal : ATTR2;
    float4 displacement : ATTR3;
    float4 primary : ATTR9;
};

float4 mcVehicleClip(float4 model, float4 projected) {
    precise float4 pixel = projected;
    pixel.xyz = product(projected.xyz, c[58].xyz);
    pixel.xyz = product(pixel.xyz, ilu_rcc(projected.w).xxx) + c[59].xyz;
    pixel.w = pixel.w == 0 ? 1 : magclamp(pixel.w);
    if (surf.w == 0 && abs(pixel.x - (surf.x - 0.5)) < 1e-3) pixel.x = surf.x;
    if (surf.w == 0 && abs(pixel.y - (surf.y - 0.5)) < 1e-3) pixel.y = surf.y;

    precise float4 clip = float4(pixel.x * 2 / surf.x - 1, 1 - pixel.y * 2 / surf.y, pixel.z * surf.z, pixel.w);
    clip.xyz *= pixel.w;
    precise float depth = clip.w - clip.z;
    if (all(model == model)) {
        float scale = c[58].z * surf.z;
        depth = scale * dot(model, c[103] - c[102]) + clip.w * (1 - scale - c[59].z * surf.z);
    }
    float4 outputPosition = clip;
    outputPosition.z = ReversedClip(depth, clip.w);
    return outputPosition;
}

VOut main(VehicleVertex vertex) {
    float3 normal = unpackNormal(vertex.normal).xyz;
    precise float4 model = applyDisplacement(vertex.position, vertex.displacement);
    precise float4 projected = projectPosition(model);

    // The light basis, packed colour, damage displacement and coat strength
    // are inputs. Reflection and transmission remain per-pixel decisions.
#if defined(MC3_TRAFFIC_VIEW)
    precise float3 worldNormal;
    worldNormal.x = dot(normal, c[134].xyz);
    worldNormal.z = dot(normal, c[136].xyz);
    worldNormal.y = dot(normal, c[135].xyz);
#else
    precise float3 worldNormal = lightNormal(normal);
#endif
    precise float3 impact = max(incidentLight(worldNormal), c[106].xyz);
    precise float3 first = product(impact.xxx, c[96].rgb) + c[99].rgb;
    precise float3 second = product(impact.yyy, c[97].rgb) + first;
    precise float3 total = product(impact.zzz, c[98].rgb) + second;
    precise float3 colour = product(total, c[107].rgb);

    VOut result;
    result.d1 = 0;
    result.b0 = float4(0,0,0,1);
    result.b1 = 0;
    result.tc0 = vertex.primary;
    result.tc1 = float4(0,0,0,1);
    result.tc2 = float4(0,0,0,1);
    result.tc3 = float4(0,0,0,1);
#if defined(MC3_TRAFFIC_VIEW)
    result.d0 = saturate(float4(colour, 1));
    result.fogamt = fogfactor(-projected.x);
    result.trafficPosition = vertex.position.xyz;
#else
    precise float facing = dot(normal, c[102].xyz) + c[116].z;
    precise float weight = product(facing, c[146].w);
    precise float alpha = min(max(weight, c[146].y), c[146].z);
    result.d0 = saturate(float4(colour, alpha));
    result.fogamt = fogfactor(-projected.w);
    precise float2 normalOffset = product(projectNormal(normal), c[116].ww);
    precise float reflectionScale = product(c[146].x, c[116].w);
    precise float2 reflected = product(projected.xy, reflectionScale.xx) + normalOffset;
#if defined(MC3_BODY_PAINT)
    precise float2 baseUV = product(projected.xy, c[117].zz) + normalOffset;
    precise float2 paintUV = reflectedUV(baseUV, c[112]);
    result.tc0 = float4(paintUV, 0, 1);
    result.tc1 = vertex.primary;
    precise float2 coatUV = reflectedUV(reflected, c[112]);
    result.tc2.xy = coatUV;
#else
    precise float2 glassUV = reflectedUV(reflected, c[112]);
    result.tc1.xy = glassUV;
#endif
#endif
    result.pos = mcVehicleClip(model, projected);
    float3 right = c[100].xyz;
    float3 up = c[101].xyz;
    float3 forward = c[103].xyz;
    float3 scale2 = float3(dot(right, right), dot(up, up), dot(forward, forward));
    float3 inverseScale = rsqrt(max(scale2, 1.0e-12));
    result.viewPosition = projected.xyw * inverseScale;
    result.viewNormal = float3(dot(normal, right), dot(normal, up), dot(normal, forward)) * inverseScale;
    return result;
}
