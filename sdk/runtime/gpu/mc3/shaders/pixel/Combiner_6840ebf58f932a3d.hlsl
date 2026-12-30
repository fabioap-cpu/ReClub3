#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/Sampling.hlsli"
#include "../common/Textures.hlsli"

// Paint. Projected base, indexed colour layer and second reflection target.
float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 vertexColour = i.d0;
    float4 fogin = float4(fogcolor.rgb, saturate(i.fogamt));

    float4 tc0 = i.tc0;
    float2 projectedUV0 = (tc0.xy / tc0.w) + texsize[0].zw;
    float4 t0 = tex0.Sample(smp0, projectedUV0 + rtshift[0] * (ddx(projectedUV0) + ddy(projectedUV0)));
    float4 tc1 = i.tc1;
    float4 t1 = tex1.Sample(smp1, (tc1.xy / tc1.w) + texsize[1].zw);
    float4 tc2 = i.tc2;
    float2 projectedUV2 = (tc2.xy / tc2.w) + texsize[2].zw;
    float4 t2 = tex2.Sample(smp2, projectedUV2 + rtshift[2] * (ddx(projectedUV2) + ddy(projectedUV2)));
    float4 t3 = float4(0, 0, 0, 1);

    float3 baseColour = clamp((max(t1.aaa, 0) * t1.rgb) + (t0.rgb * (1 - saturate(t1.aaa))), -1, 1);
    float3 litPaint = clamp((baseColour * vertexColour.rgb) * 2, -1, 1);
    float3 coat = clamp(t2.rgb, -1, 1);
    float coatWeight = clamp((t2.a * vertexColour.a) * 2, -1, 1);
    float3 coatedColour = clamp((max(coatWeight, 0) * coat) + (litPaint * (1 - saturate(coatWeight))), -1, 1);
    float opacity = clamp(coatWeight, -1, 1);
    float4 r0 = float4(coatedColour, opacity);

    float4 outc = float4(lerp(fogin.rgb, saturate(r0.rgb), fogin.a), saturate(r0.a));
    alphatest(outc.a);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
