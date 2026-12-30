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
    float4 t2 = float4(0, 0, 0, 1);
    float4 t3 = float4(0, 0, 0, 1);

    float3 baseColour = clamp(t0.rgb * pc[0].rgb, -1, 1);
    float baseAlpha = clamp(t0.a * pc[0].a, -1, 1);
    float3 layer2Colour = clamp((baseColour * vertexColour.rgb) * 2, -1, 1);
    float layer2Alpha = clamp((baseAlpha * vertexColour.a) * 2, -1, 1);
    float layer3Alpha = clamp(t1.a * vertexColour.a, -1, 1);
    float3 layer3Colour = clamp((max(layer3Alpha, 0) * t1.rgb) + (layer2Colour * (1 - saturate(layer3Alpha))), -1, 1);
    float layer4Alpha = clamp((max(layer3Alpha, 0) * t1.a) + (layer2Alpha * (1 - saturate(layer3Alpha))), -1, 1);
    float4 r0 = float4(layer3Colour, layer4Alpha);

    float4 outc = float4(lerp(fogin.rgb, saturate(r0.rgb), fogin.a), saturate(r0.a));
    alphatest(outc.a);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
