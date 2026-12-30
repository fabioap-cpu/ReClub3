    // Reconstruct clip space from the original guest viewport, extending
    // the outer half pixel only on non-point geometry.
    precise float4 pixel = screenPosition;
    pixel.w = pixel.w == 0 ? 1 : magclamp(pixel.w);
    if (surf.w == 0 && abs(pixel.x - (surf.x - 0.5)) < 1e-3) pixel.x = surf.x;
    if (surf.w == 0 && abs(pixel.y - (surf.y - 0.5)) < 1e-3) pixel.y = surf.y;
    precise float4 clip;
    clip.x = pixel.x * 2 / surf.x - 1;
    clip.y = 1 - pixel.y * 2 / surf.y;
    clip.z = pixel.z * surf.z;
    clip.xyz *= pixel.w;
    clip.w = pixel.w;

    // Both rows were projected from the same model position. Preserve the
    // original equality guard for non-finite vertex data and near-plane precision.
    precise float reversedDepth = clip.w - clip.z;
    if (all(modelPosition == modelPosition)) {
        float scale = c[58].z * surf.z;
        reversedDepth = scale * dot(modelPosition, c[103] - c[102]) + clip.w * (1 - scale - c[59].z * surf.z);
    }
    VOut result;
    result.pos = clip;
    result.pos.z = ReversedClip(reversedDepth, clip.w);
    result.d0 = saturate(baseColour);
    result.d1 = 0;
    result.b0 = float4(0, 0, 0, 1);
    result.b1 = 0;
    result.tc0 = uv0;
    result.tc1 = uv1;
    result.tc2 = uv2;
    result.tc3 = float4(0, 0, 0, 1);
    result.fogamt = fogfactor(fogDistance);
    return result;
