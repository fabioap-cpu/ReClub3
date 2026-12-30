// Window-specific exposure for the named two-layer facade material.
// T0.a is authored coverage. UV1 chooses the interior and its lights, and
// the game supplies the current tint/intensity in tfactor. Keep the scene
// response, opacity, normal and reflectance separate from this light source.
#if MC3_PROFILE == 7 && defined(MC3_CITY_GLOW)
float3 mcWindowRadiance(float4 wall, float4 room, float3 source) {
    // At 128x128 the opaque double door is the only one of the reviewed
    // wall textures with opaque alpha in the upper-left corner.
    if (all(texsize[0].xy == float2(128,128)) && tex0.Load(int3(0,0,0)).a > 0.999)
        return source;

    float3 lamp = saturate(room.rgb * tfactor.rgb);
    float peak = max(lamp.r, max(lamp.g,lamp.b));
    float interior = smoothstep(0.055, 0.24, peak);
    float pane = smoothstep(0.08, 0.52, wall.a);
    float night = 1.0 - smoothstep(0.13, 0.47, mcLuma(fogcolor.rgb));
    float shoulder = 1.0 - smoothstep(0.36, 0.84, peak);
    float gain = 1.70 * interior * pane * night * shoulder;
    return source * (1.0 + gain);
}
#endif
