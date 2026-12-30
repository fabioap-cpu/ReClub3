// Bake an original material layout into physically independent 4K maps.
// HLSL creates all pores, grains and fired-clay variations at output scale.
struct BrickPixel { float4 position : SV_Position; float2 uv : TEXCOORD0; };
cbuffer BrickBake : register(b0) {
    float2 sourceTexel;
    float polarity;
    uint channel;
    uint kind;
};
Texture2D<float4> brickSource : register(t0);
SamplerState brickWrap : register(s4);

uint brickHash(uint h) {
    h ^= h>>16;
    h *= 0x7feb352du;
    h ^= h>>15;
    h *= 0x846ca68bu;
    return h^(h>>16);
}

float brickRandom(int2 p,int period,uint seed) {
    uint2 wrapped = uint2(p)&uint(period-1);
    return float(brickHash(wrapped.x+65537u*wrapped.y+seed)>>8)/16777216.0;
}

float brickNoise(float2 uv,int period,uint seed) {
    float2 grid=uv*period;
    int2 cell=int2(floor(grid));
    float2 f=frac(grid);
    f=f*f*(3-2*f);
    float a=lerp(brickRandom(cell,period,seed),brickRandom(cell+int2(1,0),period,seed),f.x);
    float b=lerp(brickRandom(cell+int2(0,1),period,seed),brickRandom(cell+1,period,seed),f.x);
    return lerp(a,b,f.y);
}

float3 brickSourceAt(float2 uv) { return brickSource.SampleLevel(brickWrap,uv,0).rgb; }
float brickY(float3 rgb) { return dot(rgb,float3(.2126,.7152,.0722)); }
float3 brickLinear(float3 c) { return lerp(c/12.92,pow((c+.055)/1.055,2.4),step(.04045,c)); }
float3 brickEncode(float3 c) { return lerp(c*12.92,1.055*pow(c,1./2.4)-.055,step(.0031308,c)); }

float4 BakeBrickMaterial(BrickPixel v) : SV_Target {
    float2 uv=v.uv;
    float3 baseRGB=brickSourceAt(uv);
    float3 nearby=brickSourceAt(uv+float2(1.7*sourceTexel.x,0));
    nearby+=brickSourceAt(uv-float2(1.7*sourceTexel.x,0));
    nearby+=brickSourceAt(uv+float2(0,1.7*sourceTexel.y));
    nearby+=brickSourceAt(uv-float2(0,1.7*sourceTexel.y));
    float joint = smoothstep(.018,.096,polarity*brickY(baseRGB-.25*nearby));
    float fine = brickNoise(uv,1024,913u);
    float sand = brickNoise(uv,512,12392u);
    float broad = brickNoise(uv,128,38912u);
    float clay = brickNoise(uv,32,7717u);
    float pores = smoothstep(.63,.91,brickNoise(uv,2048,437u))*smoothstep(.20,.80,sand);
    if (kind >= 4) {
        // Keep the source pattern in the same UVs. Microstructure is
        // evaluated at 4K. Paint gets little relief and smoother response.
        float3 pigment = brickLinear(baseRGB);
        float white = smoothstep(.40,.67,min(pigment.r,min(pigment.g,pigment.b)));
        float yellow = smoothstep(.08,.30,min(pigment.r,pigment.g)-pigment.b);
        float paint = kind==4 ? max(white,yellow) : 0;
        float crack = kind==5 ? smoothstep(.035,.12,brickY(.25*nearby-baseRGB)) : 0;
        float grain = (fine-.5)*.49+(sand-.5)*.27+(broad-.5)*.12-.29*pores;
        float height = .57+grain*(1-.82*paint)-.43*crack;
        float roughness = (kind==4 ? .81 : kind==5 ? .78 : .84) + .13*grain+.07*crack;
        roughness = lerp(roughness,.58,paint);
        if (channel!=0) return float4(saturate(height),roughness,saturate(.6*crack+.25*pores),1);
        return float4(brickEncode(saturate(pigment*(1+grain*(1-.85*paint)*.44))),1);
    }
    float recess = .77*joint+(.095*pores+.038*(1-broad))*(1-joint);
    float height = clamp(.88-recess+.045*(fine-.5),.09,.98);
    float rough = clamp(lerp(.61,.86,joint)+.085*(sand-.5)+.055*pores,.45,.95);
    float cavity = saturate(.86*joint+.22*pores);
    if (channel!=0) return float4(height,rough,cavity,1);
    // Keep the laid brick colours, add fired-clay variation and the
    // mineral inclusions that distinguish mortar from a painted line.
    float3 hue = lerp(float3(1.065,.995,.933),float3(.97,1.0,1.025),joint);
    float tone = .88+.16*clay+.14*(fine-.5)+.16*(sand-.5)-.24*pores;
    float3 pigment=brickLinear(baseRGB)*hue*tone;
    return float4(brickEncode(saturate(pigment)),1);
}

float4 BakeBrickMip(BrickPixel v) : SV_Target {
    int2 at=2*int2(v.position.xy);
    float4 a=brickSource.Load(int3(at,0));
    float4 b=brickSource.Load(int3(at+int2(1,0),0));
    float4 c=brickSource.Load(int3(at+int2(0,1),0));
    float4 d=brickSource.Load(int3(at+int2(1,1),0));
    if (channel!=0) return .25*(a+b+c+d);
    return float4(brickEncode(.25*(brickLinear(a.rgb)+brickLinear(b.rgb)+
                                  brickLinear(c.rgb)+brickLinear(d.rgb))),1);
}
