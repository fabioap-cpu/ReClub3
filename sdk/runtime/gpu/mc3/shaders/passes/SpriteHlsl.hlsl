#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

[maxvertexcount(4)]
void main(point VOut vertices[1], inout TriangleStream<VOut> strip) {
    float2 halfSize = vertices[0].tc3.x * vertices[0].pos.w / surf.xy;  // in clip units, the target spans 2 across surf.xy pixels
    for (int i = 0; i < 4; i++) {
        VOut cornerVertex = vertices[0];
        float2 corner = float2(i & 1, i >> 1);
        cornerVertex.pos.x += (corner.x * 2 - 1) * halfSize.x;
        cornerVertex.pos.y -= (corner.y * 2 - 1) * halfSize.y;
        cornerVertex.tc0 = float4(corner, 0, 1);  // stage 3 drawn as stage 0 (SpriteStageZero)
        cornerVertex.tc3 = cornerVertex.tc0;
        strip.Append(cornerVertex);
    }
}
