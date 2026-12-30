// Traffic glass shares the opaque body atlas, UV seams and draw call. Keep the
// stock alpha, texture factor, fog and test. There is no separate glass pass.
#if defined(MC3_GBUFFER)
#define MC3Surface mcBodySurface
#endif
#include "MaterialMath.hlsli"
#if defined(MC3_GBUFFER)
#undef MC3Surface
#endif

#if defined(MC3_TRAFFIC_VIEW)
bool mcTrafficPane(VOut i) {
    // The local bounds exclude tyres, mirrors, grille and lower trim. The
    // windscreen and backlight reuse the same dark patch in each model.
    // The title fades cars with inverse source alpha. Preserve the whole
    // original pass during a fade, including any overlapping panes.
    if (tfactor.a != 0.0) return false;
    float3 p = i.trafficPosition;
    int2 texel = int2(floor((i.tc0.xy / i.tc0.w + texsize[0].zw) * float2(256,128)));
#if MC3_PROFILE == 9
    bool cabin = abs(p.x) <= 0.94 && p.y >= 1.14 && p.y <= 1.78 && p.z >= -1.50 && p.z <= 2.51;
    bool frontSide = all(texel >= int2(172,36)) && all(texel < int2(250,62));
    bool commonPane = all(texel >= int2(73,103)) && all(texel < int2(224,126));
#else
    bool cabin = abs(p.x) <= 0.84 && p.y >= 0.91 && p.y <= 1.45 && p.z >= -1.0 && p.z <= 1.78;
    bool frontSide = all(texel >= int2(80,37)) && all(texel < int2(201,60));
    bool commonPane = all(texel >= int2(2,76)) && all(texel < int2(44,128));
#endif
    if (!cabin || !(frontSide || commonPane)) return false;
    // A black sample from an averaged mip is ambiguous at a distance.
    return all(tex0.Load(int3(texel, 0)).rgb == 0.0);
}

// The three lights and ambient term are the ones used by the body VS.
// Transform the view reflection into their world space. Keep the halo broad
// enough to survive distant traffic without a permanently bright specular rim.
float3 mcTrafficEnvironment(float3 reflected) {
    float3 objectRay = reflected.x * mcUnit(c[100].xyz)
                     + reflected.y * mcUnit(c[101].xyz)
                     + reflected.z * mcUnit(c[103].xyz);
    float3 ray = mcUnit(float3(dot(objectRay, c[134].xyz),
                               dot(objectRay, c[135].xyz),
                               dot(objectRay, c[136].xyz)));
    float3 ambient = mcLinear(c[99].rgb);
    float3 haze = mcLinear(fogcolor.rgb);
    float3 light0 = mcLinear(c[96].rgb);
    float3 light1 = mcLinear(c[97].rgb);
    float3 light2 = mcLinear(c[98].rgb);
    float3 sky = max(haze, ambient + 0.14 * (light0 + light1 + light2));
    float3 road = 0.14 * ambient + 0.30 * haze;
    float3 environment = lerp(road, sky, smoothstep(-0.15, 0.54, ray.y));
    float3 glints = light0 * pow(saturate(dot(ray, -c[108].xyz)), 24.0)
                  + light1 * pow(saturate(dot(ray, -c[109].xyz)), 24.0)
                  + light2 * pow(saturate(dot(ray, -c[110].xyz)), 24.0);
    return environment + 0.72 * glints;
}

#if defined(MC3_GBUFFER)
float4 MC3Surface(VOut i) {
    if (tfactor.a != 0) return 0;
    float4 surface = mcBodySurface(i);
    surface.z = mcTrafficPane(i) ? 2.14 : 17.38;
    return surface;
}
#endif
#endif

float3 MC3Material(float3 original, VOut i, float4 t0, float4 t1, float4 t2, float4 t3) {
#if defined(MC3_TRAFFIC_VIEW)
    if (!mcTrafficPane(i)) return original;
    float3 normal = mcUnit(i.viewNormal);
    float3 incident = mcUnit(i.viewPosition);
    float incidence = saturate(abs(dot(incident, normal)));
    float fresnel = mcFresnel(0.043, incidence);
    float3 reflected = mcTrafficEnvironment(reflect(incident, normal));
    float3 tint = mcLinear(c[99].rgb) * float3(0.017, 0.024, 0.029);
    // Fade back to the original at the trim and as the filtered texture
    // starts to contain the bodywork. Never change coverage or opacity.
    float interior = 1.0 - smoothstep(0.04, 0.38, max(t0.r, max(t0.g, t0.b)));
    float3 glass = mcEncoded(tint + reflected * (0.018 + 0.70 * fresnel));
    return lerp(original, glass, interior);
#else
    return original;
#endif
}
