#include "MaterialMath.hlsli"
#include "WindowRadiance.hlsli"
#if MC3_PROFILE == 7 && defined(MC3_CITY_GLOW) && defined(MC3_VIEW_POSITION)
#include "FacadeInterior.hlsli"
#endif

float3 MC3Material(float3 unused, VOut i, float4 t0, float4 t1, float4 t2, float4 t3) {
    float2 uv = i.tc0.xy + texsize[0].zw;
    float2 texel = 1.0 / max(texsize[0].xy, 1.0);
    float2 footprint = fwidth(uv) * texsize[0].xy;
    float detail = 1.0 - smoothstep(1.25, 3.8, max(footprint.x, footprint.y));
    // Keep the filter away from atlas/sky-sector boundaries.
    float2 edge = min(frac(uv), 1.0 - frac(uv)) * texsize[0].xy;
    detail *= smoothstep(1.0, 3.0, min(edge.x, edge.y));
    float3 around = (tex0.Sample(smp0, uv + float2(texel.x, 0)).rgb
                   + tex0.Sample(smp0, uv - float2(texel.x, 0)).rgb
                   + tex0.Sample(smp0, uv + float2(0, texel.y)).rgb
                   + tex0.Sample(smp0, uv - float2(0, texel.y)).rgb) * 0.25;
    float3 relief = clamp(t0.rgb - around, -0.07, 0.07) * detail;
    float3 baked = mcBakedIrradiance(i);
#if MC3_PROFILE == 8
    // Retain cloud shapes, celestial objects and colours from the selected
    // weather. The night grade recedes as the sky becomes bright.
    float3 sky = saturate(t0.rgb * tfactor.rgb * i.d0.rgb + (misc.w == 0 ? 0 : i.d1.rgb));
    float night = 1.0 - smoothstep(0.09, 0.52, mcLuma(sky));
    float3 tint = lerp(float3(1.00, 1.01, 1.025), float3(0.925, 0.978, 1.15), night);
    return saturate((sky + 0.32 * relief * i.d0.rgb) * tint);
#else
    float4 sharper = float4(saturate(t0.rgb + 0.64 * relief), t0.a);
    float3 facade = mcBaseMap(sharper, t1) * baked;
    float3 emission = mcEmissive(t0,t1);
#if MC3_PROFILE == 7 && defined(MC3_CITY_GLOW)
    emission = mcWindowRadiance(t0,t1,emission);
#endif
    float light = mcLuma(t0.rgb);
    // Emissive panes keep their light colour. The masonry and frames take
    // their tone from the lighting already interpolated over this building.
    float window = smoothstep(0.34, 0.86, light);
    float3 lit = facade * lerp(0.95, 1.27, window) + emission * 1.22;
    lit += mcLinear(t0.rgb) * float3(0.041, 0.033, 0.023) * window;
#if defined(MC3_VIEW_POSITION)
    float3 view = mcUnit(-i.viewPosition);
    float3 normal = mcUnit(cross(ddx(i.viewPosition), ddy(i.viewPosition)));
    float grazing = mcFresnel(0.035, abs(dot(view, normal)));
    lit += mcLinear(fogcolor.rgb) * (0.12 * grazing * window);
#endif
#if MC3_PROFILE == 7 && defined(MC3_CITY_GLOW) && defined(MC3_VIEW_POSITION)
    lit = mcFacadeInterior(i,t0,t1,lit);
#endif
    return mcEncoded(lit);
#endif
}
