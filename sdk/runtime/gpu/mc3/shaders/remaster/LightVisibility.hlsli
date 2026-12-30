// The directional key occupies four ranges. Perspective street and
// headlamp projectors have their own tiles, without directional blending.
float mcTile(uint tile, float3 p, float3 n, float nl) {
    float4 slot = atlasBounds[tile];
    bool parallel = slot.w>0;
    float offset = parallel ? clamp(slot.w*.74,.003,.19) : .012;
    float4 pos = float4(p + n*offset*(1.2 - .7*nl),1);
    Projector light = matrices[tile];
    float w = dot(pos,light.row3);
    if (w <= 0.001) return 1;
    float3 q = float3(dot(pos,light.row0),dot(pos,light.row1),dot(pos,light.row2))/w;
    float edge = max(abs(q.x),abs(q.y));
    if (edge >= 1 || q.z <= 0 || q.z >= 1) return 1;
    float bias = parallel ? slot.w*(.30+.68*(1-nl))*length(light.row2.xyz) :
                            clamp((.00022 + .00035 * (1-nl)) / w,.000009,.0008);
    float2 origin = slot.xy;
    float2 centre = (.5 + float2(.5,-.5)*q.xy)*slot.z - .5;
    float2 base = floor(centre);
    float2 f = frac(centre);
    float occluded = 0;
    // Tent PCF, blended over fractional texels for a stable moving car.
    [unroll] for (int j=-1; j<=2; ++j) {
        float y = 2 - abs(j - f.y);
        [unroll] for (int i=-1; i<=2; ++i) {
            float2 uv = clamp(base + float2(i,j),0,slot.z-1) + origin;
            float z = shadowAtlas.Load(int3(uv,0));
            float weight = y * (2 - abs(i - f.x));
            occluded += weight * saturate((q.z-bias-z)*48000);
        }
    }
    float fade = parallel ? smoothstep(.986,1,edge) : smoothstep(.81,1,edge);
    return 1 - (occluded*.0625)*(1-fade);
}

float mcShadow(float tileNumber, float3 p, float3 n, float nl) {
    if (tileNumber<.5) return 1;
    if (tileNumber>1.5) return mcTile((uint)tileNumber-1,p,n,nl);
    // Shadow splits refer to view depth, independent of screen position.
    // In the overlap both projectors see the same point in world space.
    if (p.z>=splitEnd.w) return 1;
    uint split = p.z<splitEnd.x ? 0 : p.z<splitEnd.y ? 1 : p.z<splitEnd.z ? 2 : 3;
    float a=mcTile(split==0 ? 0 : split+5,p,n,nl);
    if(p.z<=splitBlend[split])return a;
    float b=1;
    if(split<3)b=mcTile(split+6,p,n,nl);
    return lerp(a,b,smoothstep(splitBlend[split],splitEnd[split],p.z));
}
