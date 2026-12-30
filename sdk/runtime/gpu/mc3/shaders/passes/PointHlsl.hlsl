#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

[maxvertexcount(4)]
void main(point VOut vertices[1], inout TriangleStream<VOut> strip) {
    float2 halfPixel = vertices[0].pos.w / surf.xy;  // in clip units, the target spans 2 across surf.xy pixels
    // a target is read half a host pixel back (surf.w host pixels per console pixel): left and top reach that far
    float2 back = (0.5 - 1e-3) * 2 * halfPixel / surf.w;
    for (int i = 0; i < 4; i++) {
        VOut cornerVertex = vertices[0];
        cornerVertex.pos.x += (i & 1) ? halfPixel.x : -halfPixel.x - back.x;
        cornerVertex.pos.y += (i & 2) ? -halfPixel.y : halfPixel.y + back.y;
        strip.Append(cornerVertex);
    }
}
