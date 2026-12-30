#include "../common/QuadInterface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/Sampling.hlsli"
#include "../common/Textures.hlsli"
float4 unstretch(float4 t, float4 e) {
    float2 d = e.zw - e.xy, g = float2(ddx(e.x), ddy(e.y));
    return t + (d.x ? d.x / g.x * ddx(t) : 0) + (d.y ? d.y / g.y * ddy(t) : 0);
}

float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 tc0 = unstretch(i.tc0, i.e), tc1 = unstretch(i.tc1, i.e), tc2 = unstretch(i.tc2, i.e), tc3 = unstretch(i.tc3, i.e);
    float4 v0 = i.d0, v1 = i.d1;
    if (misc.w == 0) v1 = float4(0, 0, 0, 1);
    float4 fogin = float4(fogcolor.rgb, saturate(i.fogamt));
    float4 t0 = tex0.Sample(smp0, (tc0.xy / tc0.w) / texsize[0].xy + texsize[0].zw + rtshift[0] * (ddx((tc0.xy / tc0.w) / texsize[0].xy + texsize[0].zw) + ddy((tc0.xy / tc0.w) / texsize[0].xy + texsize[0].zw)));
    float4 t1 = tex1.Sample(smp1, (tc1.xy / tc1.w) / texsize[1].xy + texsize[1].zw);
    float4 t2 = float4(0,0,0,1);
    float4 t3 = float4(0,0,0,1);

    float4 r0 = float4(0, 0, 0, t0.a), r1 = 0;

    {
        float3 msc = clamp((float3)((t1.rgb * (1 - saturate(float4(0,0,0,0).rgb))) + (pc[0].rgb * (2 * max(float4(0,0,0,0).rgb, 0) - 1))), -1, 1);
        float msa = clamp((float)((t1.a * (1 - saturate(float4(0,0,0,0).a))) + (pc[0].a * (2 * max(float4(0,0,0,0).a, 0) - 1))), -1, 1);
        r0.rgb = msc;
        r0.a = msa;
    }

    {
        float3 abc = clamp((float3)((pc[2].rgb * r0.rgb) * 4), -1, 1);
        float aba = clamp((float)((pc[2].a * r0.a) * 4), -1, 1);
        r1.rgb = abc;
        r1.a = aba;
    }

    {
        float3 msc = clamp((float3)(((pc[4].rgb * r0.rgb) + ((1 - saturate(float4(0,0,0,0).rgb)) * r1.rgb)) * 4), -1, 1);
        float msa = clamp((float)(((pc[4].a * r0.a) + ((1 - saturate(float4(0,0,0,0).a)) * r1.a)) * 4), -1, 1);
        r1.rgb = msc;
        r1.a = msa;
    }

    {
        float3 msc = clamp((float3)((pc[6].rgb * r0.rgb) + ((1 - saturate(float4(0,0,0,0).rgb)) * r1.rgb)), -1, 1);
        float msa = clamp((float)((pc[6].a * r0.a) + ((1 - saturate(float4(0,0,0,0).a)) * r1.a)), -1, 1);
        r1.rgb = msc;
        r1.a = msa;
    }

    {
        float msa = clamp((float)((r1.a * (1 - saturate(float4(0,0,0,0).a))) + (r1.b * (1 - saturate(float4(0,0,0,0).a)))), -1, 1);
        r1.a = msa;
    }

    {
        float3 abc = clamp((float3)((pc[10].rgb * r1.rgb) * 4), -1, 1);
        float aba = clamp((float)((pc[10].a * r1.a) * 4), -1, 1);
        r1.rgb = abc;
        r1.a = aba;
    }

    {
        float3 abc = clamp((float3)((pc[12].rgb * (1 - saturate(r1.rgb))) * 4), -1, 1);
        float aba = clamp((float)((pc[12].a * (1 - saturate(r1.a))) * 4), -1, 1);
        r1.rgb = abc;
        r1.a = aba;
    }

    {
        float3 abc = clamp((float3)((r1.rgb * pc[14].rgb) * 4), -1, 1);
        float aba = clamp((float)((r1.a * pc[14].a) * 4), -1, 1);
        r1.rgb = abc;
        r1.a = aba;
    }
    float4 outc;
    outc.rgb = max(float4(0,0,0,0).rgb, 0) + lerp(max(float4(0,0,0,0).rgb, 0), max(t0.rgb, 0), max(r1.aaa, 0));
    outc.a = max(r1.a, 0);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
