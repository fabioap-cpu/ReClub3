#include "MaterialMath.hlsli"

// The game clamps its facing term per vertex. Treat that term as a coat
// mask, without trying to recover information lost at the clamp limits.
float mcCoatMask(float vertexWeight) {
    float extent = c[146].z - c[146].y;
    return extent > 1.0e-4 ? saturate((vertexWeight - c[146].y) / extent) : saturate(vertexWeight);
}

float mcNoV(VOut i) {
#if defined(MC3_VEHICLE_VIEW)
    float3 view = mcUnit(-i.viewPosition);
    float3 normal = mcUnit(i.viewNormal);
    return saturate(abs(dot(normal, view)));
#else
    return 1.0 - mcCoatMask(i.d0.a);
#endif
}

// Reconstruct the outgoing reflection ray from the camera (+Z forward)
// into the same world axes as the three vehicle lights. Each car retains
// its own ambient colour, key light and local fill. No screen-space guess.
float3 mcVehicleEnvironment(VOut i, float gloss) {
#if defined(MC3_VEHICLE_VIEW)
    float3 reflected = reflect(mcUnit(i.viewPosition), mcUnit(i.viewNormal));
    float3 objectRay = reflected.x * mcUnit(c[100].xyz)
                     + reflected.y * mcUnit(c[101].xyz)
                     + reflected.z * mcUnit(c[103].xyz);
    float3 ray = mcUnit(float3(dot(objectRay, c[134].xyz),
                               dot(objectRay, c[135].xyz),
                               dot(objectRay, c[136].xyz)));

    // The title's vehicle colours are half-range. Do not square a sum of
    // light intensities or tint a clear reflection with the body pigment.
    float3 primary = mcLinear(2.0 * c[96].rgb);
    float3 key = mcLinear(2.0 * c[97].rgb);
    float3 fill = mcLinear(2.0 * c[98].rgb);
    float3 ambient = mcLinear(2.0 * c[99].rgb);
    float3 air = mcLinear(fogcolor.rgb);
    float3 sky = max(ambient, air) + float3(0.055, 0.068, 0.084) * (primary + key + fill);
    float3 ground = 0.20 * ambient + 0.38 * air;
    float3 diffuse = lerp(ground, sky, smoothstep(-0.15, 0.60, ray.y));

    // Broad source footprints keep the selected sharp environment detail
    // stable in motion. Nearby physical bulbs are shaded independently.
    float3 alignment = float3(dot(ray, -c[108].xyz), dot(ray, -c[109].xyz), dot(ray, -c[110].xyz));
    float3 lobe = exp2((saturate(alignment) - 1.0) * gloss);
    return diffuse + primary * lobe.x + key * lobe.y + fill * lobe.z;
#else
    return 0;
#endif
}

float3 MC3Material(float3 unused, VOut i, float4 t0, float4 t1, float4 t2, float4 t3) {
#if MC3_PROFILE == 1
    // Colour layer, including the texture the game updates after damage.
    float3 pigment = lerp(mcLinear(t0.rgb), mcLinear(t1.rgb), saturate(t1.a));
    float3 irradiance = mcLinear(2.0 * i.d0.rgb);
    float3 base = pigment * (1.11 * irradiance + float3(0.007,0.008,0.010));
    float cosine = mcNoV(i);
    float fresnel = mcFresnel(0.042, cosine);
    float strength = saturate(i.d0.a * 2.0);
    // The projected environment carries fine detail and the damage texture
    // remains the authoritative coverage mask. Add the broader illumination
    // independently so that a dark mirror sample cannot erase local colour.
    float clean = 1.0 - saturate(t1.a);
    float coat = saturate(strength * (0.12 + 0.32 * strength) + 0.72 * fresnel);
    coat *= 0.68 + 0.32 * clean;
    float3 indirect = mcVehicleEnvironment(i, 38.0);
    float3 paint = base * (0.93 + 0.21 * (1.0 - cosine) - 0.14 * mcLuma(base));
    float3 body = paint * (1.0 - coat);
    float3 reflection = indirect * (fresnel * (0.36 + 0.64 * clean));
    return mcEncoded(body + reflection);
#elif MC3_PROFILE == 2
    return unused;
#else
    // Chrome trim uses just one environment image. Keep painted trim tinted.
    float reflectivity = saturate(mcLuma(t0.rgb));
    float glint = smoothstep(0.38, 0.94, reflectivity);
    float3 metal = mcLinear(saturate(t0.rgb * tfactor.rgb * i.d0.rgb * 2.0));
    return mcEncoded(metal * (0.88 + 0.53 * glint) + mcLinear(i.d1.rgb) * 0.22);
#endif
}
