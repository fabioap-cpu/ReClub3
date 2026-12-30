#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/Sampling.hlsli"
#include "../common/Textures.hlsli"

float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 vertexColour = i.d0;
    float4 fogin = float4(fogcolor.rgb, saturate(i.fogamt));

    float4 tc0 = i.tc0;
    float2 projectedUV0 = (tc0.xy / tc0.w) + texsize[0].zw;
    float4 t0 = tex0.Sample(smp0, projectedUV0 + rtshift[0] * (ddx(projectedUV0) + ddy(projectedUV0)));
    float4 t1 = float4(0, 0, 0, 1);
    float4 t2 = float4(0, 0, 0, 1);
    float4 t3 = float4(0, 0, 0, 1);

    float3 baseColour = clamp(max(pc[0].rgb, 0), -1, 1);
    float baseAlpha = clamp(max(pc[0].a, 0), -1, 1);
    float3 layer2Colour = clamp((t0.rgb) + ((max(baseColour, 0) - 0.5) * (-1.0)), -1, 1);
    float layer2Alpha = clamp((t0.a) + ((max(baseAlpha, 0) - 0.5) * (-1.0)), -1, 1);
    float3 layer3Colour = clamp((layer2Alpha >= 0.5) ? (float3)(t0.rgb) : (float3)(pc[4].rgb), -1, 1);
    float layer3Alpha = clamp((layer2Alpha >= 0.5) ? (float)(t0.a) : (float)(pc[4].a), -1, 1);
    float4 r0 = float4(layer3Colour, layer3Alpha);

    float4 outc = float4(lerp(fogin.rgb, saturate(r0.rgb), fogin.a), saturate(r0.a));
    alphatest(outc.a);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
