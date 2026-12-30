    // Extend target-aligned triangles by the missing half pixel.
    float2 pixelPosition = (float2(clipPosition.x, -clipPosition.y) / clipPosition.w + 1) * 0.5 * surf.xy;
    if (surf.w == 0 && abs(pixelPosition.x - (surf.x - 0.5)) < 1e-3) clipPosition.x = clipPosition.w;
    if (surf.w == 0 && abs(pixelPosition.y - (surf.y - 0.5)) < 1e-3) clipPosition.y = -clipPosition.w;
    outputVertex.pos = clipPosition;
    precise float reversedDepth = dot(modelPosition, wvp._m03_m13_m23_m33 - wvp._m02_m12_m22_m32);
    outputVertex.pos.z = ReversedClip(reversedDepth, clipPosition.w);
