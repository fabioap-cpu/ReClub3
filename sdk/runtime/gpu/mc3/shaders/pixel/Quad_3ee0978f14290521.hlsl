#include "../common/QuadInterface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/Sampling.hlsli"
#include "../common/Textures.hlsli"
float4 unstretch(float4 t, float4 e) {
    float2 d = e.zw - e.xy, g = float2(ddx(e.x), ddy(e.y));
    return t + (d.x ? d.x / g.x * ddx(t) : 0) + (d.y ? d.y / g.y * ddy(t) : 0);
}

float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 vertexColour = i.d0;
    float4 fogin = float4(fogcolor.rgb, saturate(i.fogamt));

    float4 tc0 = unstretch(i.tc0, i.e), tc1 = unstretch(i.tc1, i.e), tc2 = unstretch(i.tc2, i.e), tc3 = unstretch(i.tc3, i.e);
    float2 projectedUV0 = (tc0.xy / tc0.w) / texsize[0].xy + texsize[0].zw;
    float4 t0 = spreadtap(tex0, smp0, projectedUV0 + rtshift[0] * (ddx(projectedUV0) + ddy(projectedUV0)), spread[0], 1);
    float4 t1 = tex1.Sample(smp1, (tc1.xy / tc1.w) / texsize[1].xy + texsize[1].zw);
    float4 t2 = float4(0, 0, 0, 1);
    float4 t3 = float4(0, 0, 0, 1);

    float3 baseColour = clamp((t1.rgb) + (pc[0].rgb * (-1.0)), -1, 1);
    float baseAlpha = clamp((t1.a) + (pc[0].a * (-1.0)), -1, 1);
    float3 layer2Colour = clamp((pc[2].rgb * baseColour) * 4, -1, 1);
    float layer2Alpha = clamp((pc[2].a * baseAlpha) * 4, -1, 1);
    float3 layer3Colour = clamp(((pc[4].rgb * baseColour) + layer2Colour) * 4, -1, 1);
    float layer3Alpha = clamp(((pc[4].a * baseAlpha) + layer2Alpha) * 4, -1, 1);
    float3 layer4Colour = clamp((pc[6].rgb * baseColour) + layer3Colour, -1, 1);
    float layer4Alpha = clamp((pc[6].a * baseAlpha) + layer3Alpha, -1, 1);
    float layer5Alpha = clamp((layer4Alpha) + (layer4Colour.b), -1, 1);
    float3 layer5Colour = clamp((pc[10].rgb * layer4Colour) * 4, -1, 1);
    float layer6Alpha = clamp((pc[10].a * layer5Alpha) * 4, -1, 1);
    float3 layer6Colour = clamp((pc[12].rgb * (1 - saturate(layer5Colour))) * 4, -1, 1);
    float layer7Alpha = clamp((pc[12].a * (1 - saturate(layer6Alpha))) * 4, -1, 1);
    float3 layer7Colour = clamp((layer6Colour * pc[14].rgb) * 4, -1, 1);
    float layer8Alpha = clamp((layer7Alpha * pc[14].a) * 4, -1, 1);

    float4 outc;
    outc.rgb = max(float3(0, 0, 0), 0) + lerp(max(float3(0, 0, 0), 0), max(t0.rgb, 0), max(layer8Alpha, 0));
    outc.a = max(layer8Alpha, 0);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
