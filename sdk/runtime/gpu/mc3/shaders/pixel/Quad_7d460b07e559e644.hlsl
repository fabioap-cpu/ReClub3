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
    float4 highlight = i.d1;
    if (misc.w == 0) highlight = float4(0, 0, 0, 1);
    float4 fogin = float4(fogcolor.rgb, saturate(i.fogamt));

    float4 tc0 = unstretch(i.tc0, i.e), tc1 = unstretch(i.tc1, i.e), tc2 = unstretch(i.tc2, i.e), tc3 = unstretch(i.tc3, i.e);
    float4 t0 = tex0.Sample(smp0, (tc0.xy) / texsize[0].xy + texsize[0].zw);
    float4 baseColour = float4(saturate(t0.rgb), saturate(t0.a));
    float4 cur = float4(saturate(baseColour.rgb + highlight.rgb), baseColour.a);

    float4 outc = float4(lerp(fogin.rgb, cur.rgb, fogin.a), cur.a);
    alphatest(outc.a);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
