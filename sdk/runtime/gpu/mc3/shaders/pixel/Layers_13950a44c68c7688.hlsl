#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/Sampling.hlsli"
#include "../common/Textures.hlsli"

float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 vertexColour = i.d0;
    float4 highlight = i.d1;
    if (misc.w == 0) highlight = float4(0, 0, 0, 1);
    float4 fogin = float4(fogcolor.rgb, saturate(i.fogamt));

    float4 t0 = tex0.Sample(smp0, (i.tc0.xy) + texsize[0].zw);
    float4 baseColour = float4(saturate(t0.rgb), saturate(t0.a));
    float4 t1 = tex1.Sample(smp1, (i.tc1.xy) + texsize[1].zw);
    float4 secondLayer = float4(saturate(baseColour.rgb * t1.rgb * 4), saturate(baseColour.a * t1.a * 2));
    float4 t2 = float4(1, 1, 1, 1);
    float4 tintedColour2 = float4(saturate(secondLayer.rgb * tfactor.rgb), saturate(secondLayer.a * vertexColour.a * 4));
    float4 t3 = float4(1, 1, 1, 1);
    float4 fourthLayer = float4(saturate(tintedColour2.rgb), saturate(tintedColour2.a * vertexColour.a));
    float4 cur = float4(saturate(fourthLayer.rgb + highlight.rgb), fourthLayer.a);

    float4 outc = float4(lerp(fogin.rgb, cur.rgb, fogin.a), cur.a);
    alphatest(outc.a);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
