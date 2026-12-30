#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/Sampling.hlsli"
#include "../common/Textures.hlsli"

float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 vertexColour = i.d0;
    float4 highlight = i.d1;
    if (misc.w == 0) highlight = float4(0, 0, 0, 1);
    float4 fogin = float4(fogcolor.rgb, saturate(i.fogamt));

    float4 cur = float4(saturate(vertexColour.rgb + highlight.rgb), vertexColour.a);

    float4 outc = float4(lerp(fogin.rgb, cur.rgb, fogin.a), cur.a);
    outc.rgb = saturate(outc.rgb);
    int4 b = (int4)round(saturate(outc) * 255.0);
    float4 delta = float4((b << 24) >> 24) / 255.0;
    outc = max(-delta, 0.0);
    return outc;
}
