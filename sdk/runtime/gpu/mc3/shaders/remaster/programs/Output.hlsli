// Preserve the eight 8-bit alpha comparisons, including equality at the
// rounded threshold. Rejected fragments never write to any render target.
void mcTestCoverage(float opacity) {
    int test = (int)misc.y;
    int sampleValue = (int)round(opacity * 255);
    int threshold = (int)misc.x;
    bool accepted = test == 0 ? false :
                    test == 1 ? sampleValue <  threshold :
                    test == 2 ? sampleValue == threshold :
                    test == 3 ? sampleValue <= threshold :
                    test == 4 ? sampleValue >  threshold :
                    test == 5 ? sampleValue != threshold :
                    test == 6 ? sampleValue >= threshold : true;
    if (!accepted) discard;
}

float4 mcShade(VOut i, out MaterialInputs m) {
    float3 highlight = mcHighlights(i);
    float4 fog = float4(fogcolor.rgb, saturate(i.fogamt));
    m = mcReadSurface(i, highlight);
#if defined(MC3_PAVING)
    mcResolvedRoad = mcRoadField(i);
    if (c[3].z > 1.5 && c[3].y >= 4 && c[3].y <= 5) {
#if defined(MC3_ROAD_LAYERS)
        float2 uv = mcProjectedUV(i.tc0,texsize[0].zw);
#else
        float2 uv = i.tc0.xy+texsize[0].zw;
#endif
        m.t0.rgb = tex2.Sample(detailWrap,uv).rgb;
        float3 physical = tex3.Sample(detailWrap,uv).rgb;
        float height = physical.r * (c[3].y == 4 ? .0025 : .004);
        float3 eye = mcUnit(-i.viewPosition);
        float3 baseNormal = mcBumpNormal(i.viewPosition,0,eye);
        float3 bumped = mcBumpNormal(i.viewPosition,height,eye);
        mcResolvedRoad.normal = mcUnit(lerp(baseNormal,mcResolvedRoad.normal,.33) + bumped-baseNormal);
        mcResolvedRoad.cavity = physical.b;
        mcResolvedRoad.rough = lerp(physical.g,.30+.23*physical.b,mcResolvedRoad.wet);
    }
#if MC3_PROFILE == 5
    if (mcUsesBrickRelief()) {
        float2 uv = mcBrickUV(i);
        float2 dx=ddx(uv), dy=ddy(uv);
        m.t0.rgb = c[3].z>1.5 ?
            tex2.SampleGrad(detailWrap,mcResolvedRoad.tileUV,dx,dy).rgb :
            tex0.SampleGrad(smp0,mcResolvedRoad.tileUV,dx,dy).rgb;
    }
#endif
#elif defined(MC3_TURF)
    mcResolvedTurf = mcTurfField(i,m.t0);
#endif
    float3 light = MC3Material(m.colour, i, m.t0, m.t1, m.t2, m.t3);
#if defined(MC3_WALL)
    mcWall=mcWallField(i,mcBaseMap(m.t0,m.t1));
    if (c[3].z > 1.5 && c[3].y == 6) {
        float2 uv = i.tc0.xy+texsize[0].zw;
        float3 physical = tex3.Sample(smp0,uv).rgb;
        mcWall.pigment = mcLinear(tex2.Sample(smp0,uv).rgb);
        mcWall.normal = mcBumpNormal(i.viewPosition,physical.r*.003,mcUnit(-i.viewPosition));
        mcWall.roughness = physical.g;
        mcWall.coverage = 1;
    }
    float3 wallLight=mcWall.pigment*mcBakedIrradiance(i)+mcWall.radiance;
    light=lerp(light,mcEncoded(wallLight),mcWall.coverage);
#endif
#if defined(MC3_SKY_VIEW)
    if (skyClock.z>.5) fog.a=1;
#endif
    float4 shaded = float4(lerp(fog.rgb, light, fog.a), m.opacity);
    mcTestCoverage(shaded.a);
    shaded.rgb = saturate(shaded.rgb);
    return shaded;
}

#if defined(MC3_GBUFFER)
struct MaterialTargets {
    float4 colour : SV_Target0;
    float4 surface : SV_Target1;
#if defined(MC3_PHYSICAL_MATERIALS) && MC3_PHYSICAL_MATERIALS
    float4 reflectance : SV_Target2;
    float4 materialLight : SV_Target3;
#endif
};

MaterialTargets main(VOut i, bool front : SV_IsFrontFace) {
    MaterialTargets result;
    MaterialInputs m;
    result.colour = mcShade(i, m);
    result.surface = MC3Surface(i);
#if MC3_PROFILE == 16
    // Mixed-alpha leaf edges retain the AGE coverage and must not relight
    // the background with the foliage normal.
    if (m.opacity < .68) result.surface = 0;
#endif
#if defined(MC3_PHYSICAL_MATERIALS) && MC3_PHYSICAL_MATERIALS
    float4 empty = float4(0,0,0,0);
    float3 emission = mcEmissive(m.t0,m.t1);
    float occlusion = 1;
#if defined(MC3_WALL)
    emission = lerp(emission,mcWall.radiance,mcWall.coverage);
#elif defined(MC3_PAVING)
    occlusion = saturate(1-.28*mcResolvedRoad.cavity-.26*mcResolvedRoad.reliefShadow);
#endif
    result.materialLight = float4(saturate(mcEncoded(emission)),occlusion);
#if MC3_PROFILE == 16
    result.materialLight.a = lerp(.88,1.0,mcPlantLeaf);
#endif
    result.reflectance = MC3Reflectance(i, m.t0, MC3_TEXTURE_COUNT > 1 ? m.t1 : empty,
                                        MC3_TEXTURE_COUNT > 2 ? m.t2 : empty, empty);
#if MC3_PROFILE == 16
    result.reflectance = float4(mcEncoded(mcPlantPigment),0);
#endif
#if defined(MC3_VIEW_POSITION)
    // Developer capture only. Record unwrapped coordinates and the image
    // fingerprint to identify the real material at a point in the city.
    if (c[8].y == 61417.0) {
        uint2 key=uint2(c[8].zw);
        result.reflectance=float4(key.x&255,key.x>>8,key.y&255,key.y>>8)/255.;
        result.surface.xy=i.tc0.xy/i.tc0.w;
    }
#endif
#if defined(MC3_TRAFFIC_VIEW)
    if (result.surface.z == 0) result.reflectance = empty;
#endif
#endif
    return result;
}
#else
float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {
    MaterialInputs m;
    return mcShade(i, m);
}
#endif
