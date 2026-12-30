// Unlit material inputs used by the forward and deferred stages. Colour
// textures are stored in the title's encoded space. Convert before lighting.
float3 mcBaseMap(float4 base, float4 detail) {
#if defined(MC3_ROAD_LAYERS)
    return lerp(mcLinear(base.rgb), mcLinear(detail.rgb), saturate(detail.a));
#elif defined(MC3_SURFACE_TINT)
    return mcLinear(saturate(base.rgb * tfactor.rgb));
#else
    return mcLinear(base.rgb);
#endif
}

float3 mcEmissive(float4 base, float4 layer) {
#if defined(MC3_CITY_GLOW)
    return mcLinear(layer.rgb * tfactor.rgb) * saturate(base.a);
#else
    return 0;
#endif
}

float3 mcBakedIrradiance(VOut i) {
    // Prelit city geometry has authored vertex irradiance and no normal
    // maps. Keep spatial occlusion from those samples for indirect light.
    float3 lit = mcLinear(saturate(i.d0.rgb));
    float brightness = mcLuma(lit);
    float3 environment = mcLinear(fogcolor.rgb);
    return lit * (0.885 + 0.075 * brightness) + 0.032 * brightness + 0.22 * environment;
}

#if defined(MC3_PAVING)
float3 mcPavementColour(RoadField road, float4 t0, float4 t1) {
    float3 reference = mcBaseMap(t0,t1);
    if (c[3].z > 1.5 && c[3].y >= 4 && c[3].y <= 5) {
        // Keep paint and slab colour in their original places. The AGE
        // overlay may already contain the white or yellow marking.
        float marking = max(smoothstep(.35,.68,min(reference.r,min(reference.g,reference.b))),
                            smoothstep(.08,.30,min(reference.r,reference.g)-reference.b));
        return reference*(1-.15*road.wet*(1-marking));
    }
    float lightness = mcLuma(reference);
    float white = smoothstep(.245,.525,min(reference.r,min(reference.g,reference.b)));
    float yellow = smoothstep(.065,.295,min(reference.r,reference.g)-reference.b);
    float marking = max(white,yellow);
    float3 rock = reference;
    if (MC3_PROFILE == 4) {
        // Asphalt is a fresh bitumen surface. The original UVs define
        // road signs, striping, crosswalks, broad repairs and local tint.
        float3 pigment = float3(.091,.087,.081);
        float3 tint = clamp((reference+.052)/(lightness+.052),.68,1.33);
        float patch = clamp(1+(lightness-.092)*3.7,.76,1.34);
        rock = pigment*tint*patch;
        rock = lerp(rock,reference,marking);
        // Keep the contact shadow and the tyre wear in the paint.
        float3 enamel = float3(.69,.66,.58)*(.92-.19*road.wet);
        rock = lerp(rock,enamel,road.stripe);
        marking=max(marking,road.stripe);
    }
#if MC3_PROFILE == 5
    if (mcUsesBrickRelief()) {
        // The displaced original brick page supplies the clay and grout
        // colours in the same UVs as their geometry and normals.
        return mcLinear(t0.rgb)*road.tone*(1-.23*road.cavity-.14*road.reliefShadow)*(1-.19*road.wet);
    }
#endif
    if (c[3].y == 2) {
        // Preserve the cambered road's authored markings and repairs.
        // World-space aggregate and patch variation supply its detail.
        float3 aggregate = lerp(float3(.105,.100,.092),float3(.245,.224,.183),road.worn);
        float relief = clamp(.81+(lightness-.18)*.86,.68,1.14);
        rock = lerp(lerp(reference,aggregate*relief,.30),reference,marking);
    }
    float shade = road.tone * (1 - road.cavity*.68);
    float wet = 1 - road.wet*(MC3_PROFILE == 4 ? .35 : .23);
    return rock * lerp(shade*wet, 1.045 + (shade-1)*.4, marking);
}
#endif

// The albedo target is UNORM. Encode the linear reflectance to keep shadow
// gradients and dark paint precise. A is the surface's metallic fraction.
float4 MC3Reflectance(VOut i, float4 t0, float4 t1, float4 t2, float4 t3) {
#if MC3_PROFILE == 1
    float3 pigment = lerp(mcLinear(t0.rgb), mcLinear(t1.rgb), saturate(t1.a));
    return float4(mcEncoded(pigment), 0.21 * (1 - saturate(t1.a)));
#elif MC3_PROFILE == 2
    // Store the authored pane tint, independent of lighting and view.
    // The alpha tag distinguishes transmitting panes from traffic glass.
    return float4(saturate(t0.rgb * pc[0].rgb), 1.0);
#elif MC3_PROFILE == 9 || MC3_PROFILE == 10
    return float4(saturate(t0.rgb * tfactor.rgb),0.0);
#elif MC3_PROFILE == 3
    return float4(0.82, 0.83, 0.85, 0.96);
#elif defined(MC3_PAVING)
    return float4(mcEncoded(mcPavementColour(mcResolvedRoad, t0, t1)), 0.0);
#elif defined(MC3_TURF)
    return float4(mcEncoded(mcResolvedTurf.pigment), 0.0);
#elif defined(MC3_WALL)
    return float4(mcEncoded(mcWall.pigment),mcWall.glazing);
#else
    return float4(mcEncoded(mcBaseMap(t0, t1)), 0.0);
#endif
}
