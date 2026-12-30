#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/Sampling.hlsli"
#include "../common/Textures.hlsli"

// Reflective trim. The projected colour is tinted by the vertex and texture factor.
float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 vertexColour = i.d0;
    float4 highlight = i.d1;
    if (misc.w == 0) highlight = float4(0, 0, 0, 1);
    float4 fogin = float4(fogcolor.rgb, saturate(i.fogamt));

    float4 tc0 = i.tc0;
    float2 projectedUV0 = (tc0.xy / tc0.w) + texsize[0].zw;
    float4 t0 = tex0.Sample(smp0, projectedUV0 + rtshift[0] * (ddx(projectedUV0) + ddy(projectedUV0)));
    float4 litReflection = float4(saturate(t0.rgb * vertexColour.rgb * 2), saturate(t0.a * vertexColour.a));
    float4 t1 = float4(1, 1, 1, 1);
    float4 tintedColour = float4(saturate(litReflection.rgb * tfactor.rgb), saturate(litReflection.a * tfactor.a));
    float4 cur = float4(saturate(tintedColour.rgb + highlight.rgb), tintedColour.a);

    float4 outc = float4(lerp(fogin.rgb, cur.rgb, fogin.a), cur.a);
    alphatest(outc.a);
    outc.rgb = saturate(outc.rgb);
    return outc;
}
