#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/Sampling.hlsli"
#include "../common/Textures.hlsli"

// Spec and Spep. The highlight is additive. The output alpha is zero.
float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 vertexColour = i.d0;
    float4 fogin = float4(fogcolor.rgb, saturate(i.fogamt));

    float4 tc0 = i.tc0;
    float4 t0 = tex0.Sample(smp0, (tc0.xy / tc0.w) + texsize[0].zw);
    float4 tc1 = i.tc1;
    float4 t1 = tex1.Sample(smp1, (tc1.xy / tc1.w) + texsize[1].zw);
    float4 t2 = float4(0, 0, 0, 1);
    float4 t3 = float4(0, 0, 0, 1);

    float3 baseColour = clamp(t0.rgb * vertexColour.rgb, -1, 1);
    float baseOpacity = clamp(t0.a * vertexColour.a, -1, 1);
    float3 specularColour = clamp(t1.rgb * vertexColour.rgb, -1, 1);
    float specularOpacity = clamp(t1.a * vertexColour.a, -1, 1);
    float3 scaledBase = clamp(baseColour * pc[4].rgb, -1, 1);
    float scaledOpacity = clamp(baseOpacity * pc[4].a, -1, 1);
    float highlightWeight = clamp(t1.a * pc[6].a, -1, 1);
    float3 highlightedColour = clamp((highlightWeight * specularColour) + scaledBase, -1, 1);
    float opacity = clamp(0.0, -1, 1);
    float4 r0 = float4(highlightedColour, opacity);

    float4 outc = float4(lerp(fogin.rgb, saturate(r0.rgb), fogin.a), saturate(r0.a));
    alphatest(outc.a);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
