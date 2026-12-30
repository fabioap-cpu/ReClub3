#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"
#include "../common/VertexMath.hlsli"
#include "../common/ReversedDepth.hlsli"
#include "../common/VehicleMath.hlsli"

struct Vertex {
    float4 position : ATTR0;
    uint packedNormal : ATTR2;
    float4 colour : ATTR3;
    float4 texCoord : ATTR9;
};

VOut main(Vertex vertex) {
    float3 normal = unpackNormal(vertex.packedNormal).xyz;
    precise float4 modelPosition = vertex.position;
    precise float4 baseColour = float4(0, 0, 0, 1);
    precise float4 uv0 = float4(0, 0, 0, 1);
    precise float4 uv1 = float4(0, 0, 0, 1);
    precise float4 uv2 = float4(0, 0, 0, 1);

    precise float4 projected = projectPosition(modelPosition);
    precise float fogDistance = -projected.x;
    uv0 = vertex.texCoord;

    // The projected normal and the clip-space position supply the reflection coordinates.
    precise float2 normalOffset = product(projectNormal(normal), c[116].ww);
    baseColour = vertex.colour;
    precise float2 planar = product(projected.xy, ilu_rcc(projected.z).xx);
    precise float reflectionScale = product(c[146].x, c[116].w);
    precise float2 reflected = product(planar, reflectionScale.xx) + normalOffset;
    uv1.xy = reflectedUV(reflected, c[112]);

    precise float4 screenPosition = projected;
    screenPosition.xyz = product(projected.xyz, c[58].xyz);
    screenPosition.xyz = product(screenPosition.xyz, ilu_rcc(projected.w).xxx) + c[59].xyz;
#include "../common/VehicleProjection.hlsli"
}
