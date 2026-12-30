// Filter radiance within the same depth layer. Respect silhouettes when
// the growing footprint reaches foreground traffic or a wall edge.
float3 mcReflectionRadiance(float2 uv, float3 p, float material, float roughness, float travel) {
    float3 centre=mcLinear(colour.SampleLevel(nearestClamp,uv,0).rgb);
    if (material==7 || material==11)
        centre=max(centre,mcLinear(materialLighting.SampleLevel(nearestClamp,uv,0).rgb)*solar.w);
    float radius=clamp(roughness*roughness*(6+travel*.32),0,3.8);
    if (radius<.65) return centre;

    float3 normal=unpackNormal(attributes.SampleLevel(nearestClamp,uv,0).xy);
    float3 radiance=centre;
    float total=1;
    [unroll] for (int j=0;j<4;++j) {
        float2 side=float2((j&1) ? 1 : -1,(j&2) ? 1 : -1);
        float2 tap=uv+side*size.zw*radius;
        if (any(tap<=0) || any(tap>=1)) continue;
        float z=depthBuffer.SampleLevel(nearestClamp,tap,0);
        float4 field=attributes.SampleLevel(nearestClamp,tap,0);
        if (mcMaterialAt(z,field)!=material) continue;
        float3 tapPoint=positionAt(tap,viewZ(z));
        float distance=abs(dot(tapPoint-p,normal));
        float normalMatch=saturate(dot(normal,unpackNormal(field.xy)));
        float weight=(1-smoothstep(.04+p.z*.001,.18+p.z*.003,distance))*
                     smoothstep(.60,.94,normalMatch)*.47;
        float3 sampleColour=mcLinear(colour.SampleLevel(nearestClamp,tap,0).rgb);
        if (material==7 || material==11)
            sampleColour=max(sampleColour,mcLinear(materialLighting.SampleLevel(nearestClamp,tap,0).rgb)*solar.w);
        radiance+=sampleColour*weight;
        total+=weight;
    }
    return radiance/total;
}

// Try a short reflection ray against visible geometry. At screen edges,
// on sky or at a depth discontinuity, the atmosphere supplies the return.
float4 mcSceneReflection(float3 origin,float3 direction,bool coat,float roughness) {
    float start = max(.18,origin.z*.003);
    float stepLength = start;
    float previous = 0;
    [loop] for (int step = 0; step < 16; ++step) {
        float3 next = origin + direction * stepLength;
        float2 uv = imageAt(next);
        if (next.z <= depth.z || any(uv <= 0) || any(uv >= 1) || stepLength >= 110) break;
        float gap = next.z - sampleDistance(uv);
        if (gap > 0) {
            if (previous == 0) break;
            float a = previous, b = stepLength;
            [unroll] for (int refine = 0; refine < 4; ++refine) {
                float middle = (a+b)*.5;
                float3 samplePoint = origin + direction*middle;
                if (samplePoint.z < sampleDistance(imageAt(samplePoint))) a=middle;
                else b=middle;
            }
            float3 hit = origin + direction*b;
            uv = imageAt(hit);
            float raw = depthBuffer.SampleLevel(nearestClamp,uv,0);
            float material = mcMaterialAt(raw,attributes.SampleLevel(nearestClamp,uv,0));
            float separation = abs(hit.z-viewZ(raw));
            float2 edge = min(uv,1-uv);
            float visibility = smoothstep(.007,.085,min(edge.x,edge.y));
            visibility *= 1-smoothstep(.07+hit.z*.002,.24+hit.z*.013,separation);
            if (material == 0 || material == 8 || material == 14) return 0;
            if (!coat && material >= 4 && material <= 6) return 0;
            if (coat) {
                // Very short hits against the same car are self reflections.
                // Keep hits on asphalt and other cars at normal distances.
                float clearance = material <= 3 ? 1.35 : .18;
                visibility *= smoothstep(clearance,clearance+.8,b);
            }
            if (visibility<.001) return 0;
            float3 hitPoint=positionAt(uv,viewZ(raw));
            return float4(mcReflectionRadiance(uv,hitPoint,material,roughness,b),
                          visibility*(1-smoothstep(62,110,b)));
        }
        previous = stepLength;
        stepLength = stepLength*1.35+.10;
    }
    return 0;
}


