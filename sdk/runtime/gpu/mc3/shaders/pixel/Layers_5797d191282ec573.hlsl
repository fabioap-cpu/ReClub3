#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/Sampling.hlsli"
#include "../common/Textures.hlsli"

float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 tc0 = i.tc0, tc1 = i.tc1, tc2 = i.tc2, tc3 = i.tc3;
    float4 v0 = i.d0, v1 = i.d1;
    if (misc.w == 0) v1 = float4(0, 0, 0, 1);
    float4 fogin = float4(fogcolor.rgb, saturate(i.fogamt));
    float4 cur = v0, tmp = 0;
    float4 t0 = tex0.Sample(smp0, (tc0.xy) / texsize[0].xy + texsize[0].zw + rtshift[0] * (ddx((tc0.xy) / texsize[0].xy + texsize[0].zw) + ddy((tc0.xy) / texsize[0].xy + texsize[0].zw)));

    {
        float3 c3 = saturate((cur).rgb * (t0).rgb);
        float c1 = saturate((cur).a * (t0).a);
        cur = float4(c3, c1);
    }
    cur.rgb = saturate(cur.rgb + v1.rgb);

    float4 outc = float4(lerp(fogin.rgb, cur.rgb, fogin.a), cur.a);
    alphatest(outc.a);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
