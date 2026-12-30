#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/Sampling.hlsli"
#include "../common/Textures.hlsli"

// Badge. The atlas supplies coverage for the reflected colour.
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
    if (t0.a == 0) discard;

    float3 litReflection = clamp((t1.rgb * vertexColour.rgb) * 2, -1, 1);
    float3 badgeColour = clamp(litReflection * pc[2].rgb, -1, 1);
    float coverage = clamp((t0.a * vertexColour.a) * 2, -1, 1);
    float4 r0 = float4(badgeColour, coverage);

    float4 outc = float4(lerp(fogin.rgb, saturate(r0.rgb), fogin.a), saturate(r0.a));
    alphatest(outc.a);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
