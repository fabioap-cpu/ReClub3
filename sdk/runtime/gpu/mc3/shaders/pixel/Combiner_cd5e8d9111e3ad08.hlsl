#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/Sampling.hlsli"
#include "../common/Textures.hlsli"

float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 vertexColour = i.d0;
    float4 fogin = float4(fogcolor.rgb, saturate(i.fogamt));

    float4 tc0 = i.tc0;
    float4 t0 = tex0.Sample(smp0, (tc0.xy / tc0.w) + texsize[0].zw);
    float2 duv1 = sbyte(t0.bgr, 0, 256, 127).xy;
    float4 t1 = tex1.Sample(smp1, (i.tc1.xy + float2(dot(bumpmat[1].xz, duv1), dot(bumpmat[1].yw, duv1))) + texsize[1].zw);
    float4 t2 = float4(0, 0, 0, 1);
    float4 t3 = float4(0, 0, 0, 1);

    float3 baseColour = clamp(t1.rgb * vertexColour.rgb, -1, 1);
    float baseAlpha = clamp(t1.a * vertexColour.a, -1, 1);

    float4 outc;
    outc.rgb = max(float3(0, 0, 0), 0) + lerp(max(baseColour, 0), max(float3(0, 0, 0), 0), max(float3(0, 0, 0), 0));
    outc.a = max(baseAlpha, 0);
    alphatest(outc.a);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
