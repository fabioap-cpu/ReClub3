    precise float4 pixel = screenPosition;
    // w 0 is screen space; clamped to 2^-64 its clip coordinates near 1e-20 lose draws on AMD, w 1 draws the same
    pixel.w = pixel.w == 0 ? 1 : magclamp(pixel.w);
    precise float4 clipPosition;
    // full screen passes drawn half a pixel up-left for the console's integer pixel centers stop half a pixel short
    // of the far edges on D3D12's, which upscaled leaves the last host columns and rows undrawn
    // surf.w set: a point, which stays put since pulled out it would leave the target
    outputVertex.e.xy = pixel.xy;
    if (surf.w == 0 && abs(pixel.x - (surf.x - 0.5)) < 1e-3) pixel.x = surf.x;
    if (surf.w == 0 && abs(pixel.y - (surf.y - 0.5)) < 1e-3) pixel.y = surf.y;
    outputVertex.e.zw = pixel.xy;
    clipPosition.x = pixel.x * 2 / surf.x - 1;
    clipPosition.y = 1 - pixel.y * 2 / surf.y;
    clipPosition.z = pixel.z * surf.z;
    clipPosition.xyz *= pixel.w;
    clipPosition.w = pixel.w;
    // w - z of one vector's dp4s as one dot keeps the near plane's offset; then the viewport's z scale and offset
    precise float reversedDepth = clipPosition.w - clipPosition.z;
    outputVertex.pos = clipPosition;
    outputVertex.pos.z = ReversedClip(reversedDepth, clipPosition.w);
