// Parallax occlusion in metres. The undisplaced polygon passes through
// the neutral layer. A ridge moves towards the eye and the walls of a
// crack obscure its floor at glancing angles. Screen-space gradients are
// evaluated before the variable-length ray march.
float2 mcPavingHit(float2 baseUV, float slice, float2 tangentView, float cosine,
                   float metres, float depth, float2 gx, float2 gy, float water) {
    float2 ray = tangentView * (depth / (metres * max(.125, cosine)));
    float2 gxM = gx*metres, gyM = gy*metres;
    float footprint = max(length(gxM),length(gyM));
    float pixelSpan = length(ray)*metres / max(footprint,.00025);
    float strength = smoothstep(.028,.15,cosine) * smoothstep(.18,1.12,pixelSpan);
    // Specular water lies on the tops of the smallest pores. Deeper cracks
    // are still visible. Fade before the horizon to suppress moire.
    strength *= 1.0 - .41*water;
    [branch] if (strength < .008) return baseUV;
    ray *= strength;
    // The projected major axis can be dozens of texels wide. Use a
    // conservative footprint for the probe, then filter the shaded result
    // anisotropically with the undisplaced, continuous UV gradients.
    float2 footprintUV = float2(length(gx),length(gy));
    float diameter = max(max(footprintUV.x,footprintUV.y)*.24,min(footprintUV.x,footprintUV.y));
    float lod = clamp(log2(max(1,diameter*c[3].w)),0,5);
    float reference = slice==0 ? .465 : .53;
    float nearHeight = .83;
    float farHeight = .0;
    float totalSpan = nearHeight-farHeight;
    float steps = 7.0 + 9.0*(1.0-cosine);
    float stepHeight = totalSpan/steps;
    float above = nearHeight, below = farHeight;
    float f0 = nearHeight, f1 = -1;
    [loop] for (int k=1; k<=17; ++k) {
        float h = max(0.0,nearHeight-stepHeight*k);
        float2 probe = baseUV + ray*(h-reference);
        float difference = h-rockData.SampleLevel(detailWrap,float3(probe,slice),lod).g;
        if (difference<=0) {
            below=h; f1=difference;
            break;
        }
        above=h; f0=difference;
    }
    // Bracket and refine the first hit. Linear interpolation alone breaks
    // along the thin joints of a brick or an open asphalt fissure.
    [unroll] for (int j=0; j<2; ++j) {
        float h = .5*(above+below);
        float2 probe = baseUV + ray*(h-reference);
        float difference = h-rockData.SampleLevel(detailWrap,float3(probe,slice),lod).g;
        if (difference>0) { above=h; f0=difference; }
        else { below=h; f1=difference; }
    }
    float hit = lerp(above,below,saturate(f0/max(f0-f1,.00001)));
    return baseUV + ray*(hit-reference);
}