// Bake an optical column through a kilometre-scale cumulus layer for each
// view direction. The result is independent of the camera and sun, so it
// survives scene changes, day cycles and display resizes. No Xbox sky UVs.
struct SkyRaster { float4 position:SV_Position; float2 uv:TEXCOORD0; };

float4 lattice(uint4 h) {
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return float4(h >> 8) * (2.0/16777216.0) - 1.0;
}

// Value and analytic spatial derivative. Taking the derivative of the
// density field avoids noisy finite differences between sky texels.
float4 weatherNoise(float3 p) {
    int3 c = (int3)floor(p);
    float3 f = frac(p);
    float3 w = f*f*(3-2*f);
    float3 g = 6*f*(1-f);
    uint seed = asuint(c.x)*0x9E3779B1u + asuint(c.y)*0x85EBCA77u + asuint(c.z)*0xC2B2AE3Du;
    uint4 id = seed + uint4(0,0x9E3779B1u,0x85EBCA77u,0x24234428u);
    float4 a = lattice(id), b = lattice(id+0xC2B2AE3Du);
    float4 v = lerp(a,b,w.z);
    float2 y = lerp(v.xz,v.yw,w.x);
    float4 dz = b-a;
    return float4(lerp(y.x,y.y,w.y),g*float3(
        lerp(v.y-v.x,v.w-v.z,w.y),y.y-y.x,
        lerp(lerp(dz.x,dz.y,w.x),lerp(dz.z,dz.w,w.x),w.y)));
}

float4 cloudBody(float3 pointKm,float h) {
    float3 p=pointKm*float3(.81,1.02,.81)+float3(6.57,8.37,14.4);
    // Wind shear changes with altitude. Small billows erode the big banks.
    p.x+=.22*h*h;
    float4 field=weatherNoise(p);
    field+=weatherNoise(p*2.08+float3(-5.4,4.2,15.7))*float4(.47,.98,.98,.98);
    field+=weatherNoise(p*4.29+float3(14.1,17.6,-7.2))*float4(.24,.91,.91,.91);
    field+=weatherNoise(p*9.17+19.89)*float4(.116,.69,.69,.69);
    field+=weatherNoise(p*19.5-12.31)*float4(.053,.43,.43,.43);
    field.yzw*=float3(.81,1.02,.81);
    // Flat condensation level and a much deeper, tapering crown.
    float base=saturate(1-h*9.0);
    float top=saturate((h-.44)/.56);
    field.x-=.40+.74*base*base+.89*top*top;
    field.z+=(13.32*base-3.18*top)/1.88;
    return field;
}

float altitudeSpan(float y,float height) {
    // A spherical shell makes the horizon finite even for horizontal rays.
    const float radius=408;
    float b=radius*y;
    float c=height*(2*radius+height);
    return c/(sqrt(b*b+c)+b);
}
float4 BakeClouds(SkyRaster i) : SV_Target {
    float2 q=(i.uv-.5)/.496;
    float r2=dot(q,q);
    if(r2>=1) return 0;
    float3 ray=float3(2*q.x,1-r2,2*q.y)/(1+r2);
    float a=altitudeSpan(ray.y,1.16), b=altitudeSpan(ray.y,3.04);
    const int steps=40;
    float ds=(b-a)/steps;
    float3 normal=0;
    float mass=0, transmittance=1;
    [loop] for (int j=0;j<steps;++j) {
        float t=a+ds*(j+.5);
        float3 p=ray*t;
        float h=saturate((p.y+dot(p.xz,p.xz)/816-1.16)/1.88);
        float4 cloud=cloudBody(p,h);
        float optical=max(cloud.x,0)*ds;
        mass+=optical;
        float opacity=1-exp2(-optical*10.0);
        normal-=cloud.yzw*(opacity*transmittance);
        transmittance*=1-opacity;
    }
    normal*=rsqrt(.041+dot(normal,normal));
    return float4(mass,normal);
}
