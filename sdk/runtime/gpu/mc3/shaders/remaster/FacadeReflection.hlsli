// A fallback for a screen ray that misses. Intersect world-space
// facade planes collected from real city draws. The cards carry an
// approximate diffuse response and a broad grid of window emissivity.
Texture2D<float4> nativeFacadeAtlas : register(t8);
static const uint FacadeColumns=12;
static const uint FacadeTile=64;

float4 CaptureFacades(ScreenVertex v) : SV_Target {
    const uint2 pixel=uint2(v.position.xy);
    const uint2 cell=pixel/FacadeTile;
    const uint slot=cell.y*FacadeColumns+cell.x;
    const uint entry=(uint)captureLookup[slot/4][slot%4];
    if (!entry) discard;
    const FacadeCard card=facades[entry-1];
    const float3 up=worldY.xyz*float3(1,1,-1);
    const float3 normal=card.normalHeight.xyz;
    const float3 tangent=mcUnit(cross(up,normal));
    const float2 local=(float2(pixel%FacadeTile)+.5)*(2.0/FacadeTile)-1;
    const float3 p=card.centreWidth.xyz + tangent*(local.x*card.centreWidth.w) + up*(local.y*card.normalHeight.w);
    if (p.z<=depth.z) discard;
    const float2 uv=imageAt(p);
    if (any(uv<.004) || any(uv>.996)) discard;
    const float z=depthBuffer.SampleLevel(nearestClamp,uv,0);
    const float4 surface=attributes.SampleLevel(nearestClamp,uv,0);
    const float family=mcMaterialAt(z,surface);
    if (family!=7 && family!=11) discard;
    const float error=abs(dot(positionAt(uv,viewZ(z))-p,normal));
    if (error>.10+min(.21,p.z*.002)) discard;
    if (abs(dot(unpackNormal(surface.xy),normal))<.79) discard;
    const float4 pigment=reflectance.SampleLevel(nearestClamp,uv,0);
    const float3 emitted=mcLinear(materialLighting.SampleLevel(nearestClamp,uv,0).rgb);
    return float4(mcLinear(pigment.rgb),.50+saturate(mcLuma(emitted)*1.75)*.50);
}

float4 mcFacadeSample(uint index,float2 uv,float roughness,float travel) {
    if (facadeCount.w<.5) return 0;
    uint slot=(uint)facadeSlots[index/4][index%4]-1;
    if (slot>=96) return 0;
    int2 cell=int2(slot%FacadeColumns,slot/FacadeColumns)*FacadeTile;
    float2 at=(uv*.5+.5)*FacadeTile;
    float footprint=min(8,.46+roughness*roughness*12+travel*.025);
    float4 capture=0;
    float samples=0;
    const float2 disk[5]={float2(0,0),float2(.55,.22),float2(-.22,.55),
                          float2(-.55,-.22),float2(.22,-.55)};
    [unroll] for (int i=0;i<5;++i) {
        int2 atCell=clamp(int2(at+disk[i]*footprint),0,int(FacadeTile)-1);
        float4 texel=nativeFacadeAtlas.Load(int3(cell+atCell,0));
        if (texel.a<.5) continue;
        float weight=i==0 ? 2 : 1;
        capture+=texel*weight;
        samples+=weight;
    }
    capture/=max(1,samples);
    return float4(capture.rgb,max(0,capture.a-.5)*2+.001*samples);
}

float4 mcProbeReflection(float3 origin,float3 direction,float3 up,float roughness) {
    float elevation = dot(direction,up);
    // Keep architectural returns below the skyline and above the road.
    float skyline = smoothstep(-.17,.02,elevation)*(1-smoothstep(.35,.68,elevation));
    if (skyline <= .001) return 0;
    // The local-light pass uses positive view Z. The stored AGE inverse
    // view matrix uses negative view Z, including its world translation.
    float3 coordinates=origin*float3(1,1,-1);
    float3 heading=direction*float3(1,1,-1);
    float2 world = float2(dot(float4(coordinates,1),worldX),dot(float4(coordinates,1),worldZ));
    float2 ray = float2(dot(heading,worldX.xyz),dot(heading,worldZ.xyz));
    float2 above = saturate((world-reflectionProbes[0].xy)/36.0);
    uint x = ray.x>=0 ? 0 : 1;
    uint z = ray.y>=0 ? 2 : 3;
    float split = abs(ray.y)/max(.001,abs(ray.x)+abs(ray.y));
    float4 value = 0;
    float confidence = 0;
    [unroll] for (uint i=0;i<4;++i) {
        uint at = i*6;
        float4 quality = reflectionProbes[at+5];
        float spatial = ((i&1) ? above.x : 1-above.x)*((i&2) ? above.y : 1-above.y);
        float ax = quality[x]*(1-split)*spatial;
        float az = quality[z]*split*spatial;
        value += reflectionProbes[at+1+x]*ax+reflectionProbes[at+1+z]*az;
        confidence += ax+az;
    }
    value /= max(.001,confidence);
    float3 light = skyTint.rgb*lerp(.42,.78,solar.z)+sunTint.rgb*(.25*solar.z);
    float3 windows = float3(.28,.158,.066)*value.a*solar.w;
    float falloff = (.83+.17*smoothstep(.12,.48,roughness))*skyline;
    return float4(value.rgb*light+windows,confidence*falloff*.75);
}

float mcSunAirVisibility(float3 p);

float4 mcReflectedFacade(float3 origin, float3 direction, float3 up, float roughness) {
    float nearest=134,second=134;
    float4 front=0,behind=0;
    [loop] for (uint j=0;j<min(16u,uint(facadeCount.x));++j) {
        FacadeCard card=facades[j];
        float3 normal=card.normalHeight.xyz;
        float denom=dot(direction,normal);
        if (abs(denom)<.035) continue;
        float travel=dot(card.centreWidth.xyz-origin,normal)/denom;
        if (travel<.58 || travel>=second) continue;
        float3 tangent=mcUnit(cross(up,normal));
        float3 delta=origin+direction*travel-card.centreWidth.xyz;
        float2 metric=float2(dot(delta,tangent),dot(delta,up));
        float2 extent=float2(card.centreWidth.w,card.normalHeight.w);
        float2 uv=metric/max(extent,.05);
        float edge=max(abs(uv.x),abs(uv.y));
        if(edge>=1) continue;
        float fade=(1-smoothstep(.72,1,edge))*(1-smoothstep(80,134,travel));
        if (fade<.001) continue;
        float3 hit=origin+direction*travel;
        float3 facing=denom>0 ? -normal : normal;
        float exposure=saturate(dot(facing,keySource.xyz));
        float light=exposure*solar.z;
        if (light>.002 && hit.z>depth.z && keySource.w>.5) light*=mcSunAirVisibility(hit);
        float3 irradiance=skyTint.rgb*lerp(.29,.49,solar.z)+sunTint.rgb*light*.57;
        float3 diffuse = card.reflectanceWindows.rgb*irradiance;
        // The rough coats on cars and wet roads see an increasingly
        // diffuse return with distance. Keep contrast on nearby glazing.
        float2 repeated = abs(frac(metric*float2(.37,.31))-.5);
        float pane = (1-smoothstep(.17,.31,repeated.x))*(1-smoothstep(.20,.33,repeated.y));
        float blur = smoothstep(.12,.48,roughness+travel*.004);
        pane = lerp(pane,.254,blur);
        float3 windows = float3(.33,.216,.120)*pane*card.reflectanceWindows.w;
        float3 colour=diffuse+windows*solar.w;
        float4 live=mcFacadeSample(j,uv,roughness,travel);
        if (live.a>0) {
            float windowPower = max(0,live.a-.006);
            float3 reflectedLighting=irradiance+float3(.025,.027,.035);
            float3 captured=live.rgb*reflectedLighting+float3(1,.70,.46)*windowPower*solar.w*.72;
            colour=lerp(colour,captured,.86);
        }
        float4 result=float4(colour,fade*(live.a>0 ? .95 : .53));
        if (travel<nearest) {
            behind=front;
            second=nearest;
            front=result;
            nearest=travel;
        } else {
            behind=result;
            second=travel;
        }
    }
    float4 probe=mcProbeReflection(origin,direction,up,roughness);
    // Compose cards in depth order. On the edge of the first building
    // reveal the building behind it before falling back to distant sky.
    float behindWeight=behind.a*(1-front.a);
    float probeWeight=probe.a*(1-front.a-behindWeight);
    float coverage=front.a+behindWeight+probeWeight;
    return float4((front.rgb*front.a+behind.rgb*behindWeight+probe.rgb*probeWeight)/
                  max(.001,coverage),coverage);
}
