#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"
#include "../common/VertexMath.hlsli"
#include "../common/ReversedDepth.hlsli"
#include "../common/VehicleMath.hlsli"

#include "../common/Skinning.hlsli"

struct Vertex {
    float4 position : ATTR0;
    float4 weights : ATTR1;
    uint packedNormal : ATTR2;
    float4 texCoord : ATTR9;
    float4 indices : ATTR13;
};

VOut main(Vertex vertex) {
    float3 inputNormal = unpackNormal(vertex.packedNormal).xyz;
    precise float3 rows = product(vertex.indices.xyz, c[105].www);
    precise float remainingWeight = c[116].z - vertex.weights.x - vertex.weights.y;
    precise float3 thirdPosition = skinPosition(vertex.position, mac_arl(rows.z));
    precise float3 secondPosition = skinPosition(vertex.position, mac_arl(rows.y));
    int firstRow = mac_arl(rows.x);
    precise float3 firstPosition = skinPosition(vertex.position, firstRow);
    precise float3 blend = product(firstPosition, vertex.weights.xxx);
    blend = product(secondPosition, vertex.weights.yyy) + blend;
    blend = product(thirdPosition, remainingWeight.xxx) + blend;
    precise float4 modelPosition = float4(blend, vertex.position.w);
    precise float3 normal = skinNormal(inputNormal, firstRow);
    precise float4 baseColour = float4(0, 0, 0, 1);
    precise float4 uv0 = float4(0, 0, 0, 1);
    precise float4 uv1 = float4(0, 0, 0, 1);
    precise float4 uv2 = float4(0, 0, 0, 1);

    precise float4 projected = projectPosition(modelPosition);
    precise float fogDistance = -projected.w;

    // Three directional contributions. The component-wise floor is part of the material.
    precise float3 illumination = max(incidentLight(lightNormal(normal)), c[106].xyz);
    precise float3 ambient = c[99].rgb;
    precise float3 firstLight = product(illumination.xxx, c[96].rgb) + ambient;
    precise float3 secondLight = product(illumination.yyy, c[97].rgb) + firstLight;
    precise float3 totalLight = product(illumination.zzz, c[98].rgb) + secondLight;
    baseColour.rgb = product(totalLight, c[107].rgb);
    uv0 = vertex.texCoord;

    precise float facing = dot(normal, c[102].xyz) + c[116].z;
    precise float weight = product(facing, c[146].w);
    baseColour.a = min(max(weight, c[146].y), c[146].z);

    // The projected normal and the clip-space position supply the reflection coordinates.
    precise float2 normalOffset = product(projectNormal(normal), c[116].ww);
    precise float2 planar = projected.xy;
    precise float reflectionScale = product(c[146].x, c[116].w);
    precise float2 reflected = product(planar, reflectionScale.xx) + normalOffset;
    uv1.xy = reflectedUV(reflected, c[112]);

    precise float4 screenPosition = projected;
    screenPosition.xyz = product(projected.xyz, c[58].xyz);
    screenPosition.xyz = product(screenPosition.xyz, ilu_rcc(projected.w).xxx) + c[59].xyz;
#include "../common/VehicleProjection.hlsli"
}
