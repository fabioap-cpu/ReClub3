#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"
#include "../common/VertexMath.hlsli"
#include "../common/ReversedDepth.hlsli"
#include "../common/VehicleMath.hlsli"

struct Vertex {
    float4 position : ATTR0;
    uint packedNormal : ATTR2;
    float4 displacement : ATTR3;
    float4 texCoord : ATTR9;
};

VOut main(Vertex vertex) {
    float3 normal = unpackNormal(vertex.packedNormal).xyz;
    precise float4 modelPosition = applyDisplacement(vertex.position, vertex.displacement);
    precise float4 baseColour = float4(0, 0, 0, 1);
    precise float4 uv0 = float4(0, 0, 0, 1);
    precise float4 uv1 = float4(0, 0, 0, 1);
    precise float4 uv2 = float4(0, 0, 0, 1);

    precise float4 projected = projectPosition(modelPosition);
    precise float fogDistance = -projected.w;
    uv0 = vertex.texCoord;

    precise float4 screenPosition = projected;
    screenPosition.xyz = product(projected.xyz, c[58].xyz);
    screenPosition.xyz = product(screenPosition.xyz, ilu_rcc(projected.w).xxx) + c[59].xyz;
#include "../common/VehicleProjection.hlsli"
}
