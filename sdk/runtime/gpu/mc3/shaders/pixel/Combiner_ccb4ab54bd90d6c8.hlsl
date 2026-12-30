#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/Sampling.hlsli"
#include "../common/Textures.hlsli"

float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 vertexColour = i.d0;
    float4 fogin = float4(fogcolor.rgb, saturate(i.fogamt));

    float4 tc0 = i.tc0;
    float4 t0 = tex0.Sample(smp0, (tc0.xy / tc0.w) + texsize[0].zw);
    float4 tc1 = i.tc1;
    float2 projectedUV1 = (tc1.xy / tc1.w) + texsize[1].zw;
    float4 t1 = tex1.Sample(smp1, projectedUV1 + rtshift[1] * (ddx(projectedUV1) + ddy(projectedUV1)));
    float4 tc2 = i.tc2;
    float2 projectedUV2 = (tc2.xy / tc2.w) + texsize[2].zw;
    float4 t2 = tex2.Sample(smp2, projectedUV2 + rtshift[2] * (ddx(projectedUV2) + ddy(projectedUV2)));
    float4 t3 = float4(0, 0, 0, 1);

    float3 baseColour = clamp((t0.rgb * vertexColour.rgb) * 2, -1, 1);
    float baseAlpha = clamp((t0.a) * 2, -1, 1);
    float3 layer2Colour = clamp(t1.rgb * pc[4].rgb, -1, 1);
    float layer2Alpha = clamp(t1.a * pc[4].a, -1, 1);
    float3 layer3Colour = clamp((layer2Colour * baseAlpha) + baseColour, -1, 1);
    float layer3Alpha = clamp(t2.a * vertexColour.a, -1, 1);
    float3 layer4Colour = clamp((max(layer3Alpha, 0) * t2.rgb) + (layer3Colour * (1 - saturate(layer3Alpha))), -1, 1);
    float4 r0 = float4(layer4Colour, layer3Alpha);

    float4 outc = float4(lerp(fogin.rgb, saturate(r0.rgb), fogin.a), saturate(r0.a));
    alphatest(outc.a);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
