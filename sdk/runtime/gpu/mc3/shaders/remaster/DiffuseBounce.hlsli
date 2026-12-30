// One diffuse bounce from the visible scene. Sample the already lit HDR
// image, with surface normals and depth rejecting unrelated neighbours.
Texture2D<float4> diffuseBounce : register(t5);

bool mcDiffuseSurface(float family) {
    return family>=1 && family!=2 && family!=3 && family!=8 &&
           family!=9 && family!=10 && family!=12 && family!=14;
}

float4 DiffuseBounce(ScreenVertex v) : SV_Target {
    const float raw = depthBuffer.SampleLevel(nearestClamp,v.uv,0);
    const float4 material = attributes.SampleLevel(nearestClamp,v.uv,0);
    const float family = mcMaterialAt(raw,material);
    const float z = viewZ(raw);
    const float depthKey = log2(1+z);
    if (!mcDiffuseSurface(family) || z>=72) return float4(0,0,0,depthKey);
    const float3 p = positionAt(v.uv,z);
    const float3 normal = unpackNormal(material.xy);
    // Near samples restore coloured contact. Wider samples pick up the
    // adjacent ground, window banks and the return from opposite walls.
    const float2 extent=min(float2(.19,.20),4.6/(abs(rays.xy)*z));
    const float2 disk[12] = {
        float2(.23,.05),float2(-.14,.24),float2(-.20,-.26),float2(.26,-.27),
        float2(.55,.18),float2(.14,.57),float2(-.60,.13),float2(-.09,-.60),
        float2(.79,-.52),float2(.48,.81),float2(-.83,.47),float2(-.62,-.69)
    };
    float3 irradiance = 0;
    [loop] for (int j=0;j<12;++j) {
        float2 uv=v.uv+disk[j]*extent;
        if (any(uv<0) || any(uv>=1)) continue;
        float hitDepth=depthBuffer.SampleLevel(nearestClamp,uv,0);
        if (hitDepth<=0) continue;
        float3 delta=positionAt(uv,viewZ(hitDepth))-p;
        float radius2=dot(delta,delta);
        if (radius2<.023 || radius2>26) continue;
        float3 ray=delta*rsqrt(radius2);
        float receiver=saturate(dot(normal,ray)-.055);
        if (receiver<=0) continue;
        float4 donor=attributes.SampleLevel(nearestClamp,uv,0);
        const float donorFamily=mcMaterialAt(hitDepth,donor);
        if (!mcDiffuseSurface(donorFamily) || donorFamily==mcUnknownOpaque) continue;
        const float3 donorNormal=unpackNormal(donor.xy);
        float facing=saturate(dot(donorNormal,-ray)-.055);
        float support=saturate(1-radius2/26);
        float weight=receiver*facing*support*support/(.63+radius2*.65);
        float3 radiance=max(0,colour.SampleLevel(nearestClamp,uv,0).rgb);
        // Keep real neon and lamp colours, with a bound for hot highlights
        // sampled on small triangles at the edge of a strip.
        if (donorFamily==7 || donorFamily==11) {
            float3 emitted=mcLinear(materialLighting.SampleLevel(nearestClamp,uv,0).rgb);
            // Treat the emissive mask separately from reflected incident
            // radiance. Keep a shoulder on small bright windows.
            radiance=max(radiance,emitted*solar.w*1.35);
        }
        irradiance+=radiance*weight/(1+.64*mcLuma(radiance));
    }
    return float4(irradiance*lerp(1.38,1.15,solar.z)*(1-smoothstep(42,72,z)),depthKey);
}

float4 ApplyDiffuseBounce(ScreenVertex v) : SV_Target {
    float4 image=colour.SampleLevel(nearestClamp,v.uv,0);
    const float raw=depthBuffer.SampleLevel(nearestClamp,v.uv,0);
    float4 field=attributes.SampleLevel(nearestClamp,v.uv,0);
    if (!mcDiffuseSurface(mcMaterialAt(raw,field))) return image;
    const float z=viewZ(raw);
    if (z>=72) return image;
    const float3 receiverNormal=unpackNormal(field.xy);
    uint width,height;
    diffuseBounce.GetDimensions(width,height);
    float2 at=v.uv*float2(width,height)-.5;
    float2 first=floor(at);
    float2 f=frac(at);
    float key=log2(1+z);
    float3 sum=0;
    float weights=0;
    [unroll] for (int y=0;y<2;++y) {
        [unroll] for (int x=0;x<2;++x) {
            float2 tap=clamp(first+float2(x,y),0,float2(width,height)-1);
            float4 sampleValue=diffuseBounce.Load(int3(tap,0));
            float weight=(x ? f.x : 1-f.x)*(y ? f.y : 1-f.y);
            const float2 uv=(tap+.5)/float2(width,height);
            const float4 nearby=attributes.SampleLevel(nearestClamp,uv,0);
            weight*=smoothstep(.59,.96,dot(receiverNormal,unpackNormal(nearby.xy)));
            weight*=1-smoothstep(.014,.092,abs(sampleValue.a-key));
            sum+=sampleValue.rgb*weight;
            weights+=weight;
        }
    }
    float4 pigment=reflectance.SampleLevel(nearestClamp,v.uv,0);
    float3 albedo=mcLinear(pigment.rgb)*(1-saturate(pigment.a));
    float3 bounce=sum*albedo/max(.25,weights);
    // Limit repeated energy at the boundary between the native and the
    // original transport, particularly on very bright cream façades.
    float limit=lerp(.092,.205,solar.z);
    bounce/=1+mcLuma(bounce)/limit;
    return float4(image.rgb+bounce,image.a);
}
