// Reconstruct the contour of an AGE glyph from its local coverage.
// Sample only the player's atlas. Never operate on a screen-space image.
// The same procedure works for the pale fill and its separate dark outline.
float4 glyphTap(int2 coord)
{
    int2 last = int2(texels) - 1;
    float4 ink = atlas.Load(int3(clamp(coord, int2(0,0), last), 0));
    // No tint may bleed in from unused palette entries in transparent texels.
    return float4(ink.rgb * ink.a, ink.a);
}

float4 glyphBasis(float t)
{
    // Interpolating cubic with finite support of two input texels.
    float2 s = float2(t, 1-t);
    float2 lobes = -.5 * s * s.yx * s.yx;
    float2 centre = 1 - s * s * (2.5 - 1.5 * s);
    return float4(lobes.x, centre.x, centre.y, lobes.y);
}

float4 glyphDerivative(float t)
{
    return float4(-.5 + t*(2-1.5*t), t*(4.5*t-5),
                   .5 + t*(4-4.5*t), t*(1.5*t-1));
}

float4 glyphContour(float2 p)
{
    float2 pos = p - .5;
    int2 cell = int2(floor(pos));
    float2 t = frac(pos);
    float4 wx = glyphBasis(t.x), wy = glyphBasis(t.y);
    float4 dx = glyphDerivative(t.x), dy = glyphDerivative(t.y);

    float4 colour = 0, bilinear = 0;
    float2 slope = 0;
    float low = 1, high = 0, plateau = 0;
    [unroll] for (int j = 0; j < 4; ++j) {
        float4 row = 0;
        float gradient = 0;
        [unroll] for (int i = 0; i < 4; ++i) {
            float4 sampleInk = glyphTap(cell + int2(i,j) - 1);
            row += sampleInk * wx[i];
            gradient += sampleInk.w * dx[i];
            plateau = max(plateau, sampleInk.w);
            if (i>=1 && i<=2 && j>=1 && j<=2) {
                high = max(high, sampleInk.w);
                low = min(low, sampleInk.w);
                bilinear += sampleInk * ((i==1 ? 1-t.x : t.x) * (j==1 ? 1-t.y : t.y));
            }
        }
        colour += wy[j] * row;
        slope += float2(wy[j] * gradient,dy[j] * row.a);
    }

    // Reject ringing outside a stroke. Tighten broad ink transitions using
    // the local coverage gradient, but leave isolated hairlines and accents.
    float a = clamp(colour.a,low,high);
    float strength = length(slope);
    float confidence = smoothstep(.19,.62,high-low) * smoothstep(.26,.64,strength);
    float midpoint = .5 * plateau;
    float width = max(.13*plateau,.86*strength / max(float(scale),1.0));
    float coverage = plateau * smoothstep(-width,width,a-midpoint);
    a = lerp(a,clamp(coverage,low,high),confidence * .83);

    float4 straight = colour.a > .16 ? colour : bilinear;
    float3 ink = saturate(straight.rgb / max(straight.a,1.e-5));
    return float4(ink,a);
}

float4 BakeLettering(Input v) : SV_Target {
    return glyphContour(v.uv * texels);
}
