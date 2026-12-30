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
    float4 baseColour = float4(saturate(t0.rgb * tfactor.rgb), saturate(t0.a));
    float4 t1 = tex1.Sample(smp1, (i.tc1.xy) + texsize[1].zw);
    float4 secondLayer = float4(saturate(baseColour.rgb), saturate(baseColour.a * t1.a * 2));
    float4 t2 = tex2.Sample(smp2, (i.tc2.xy) + texsize[2].zw);
    float4 thirdLayer = float4(saturate(secondLayer.rgb), saturate(secondLayer.a - t2.a));
    float4 cur = float4(saturate(thirdLayer.rgb + highlight.rgb), thirdLayer.a);

    float4 outc = float4(lerp(fogin.rgb, cur.rgb, fogin.a), cur.a);
    alphatest(outc.a);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
