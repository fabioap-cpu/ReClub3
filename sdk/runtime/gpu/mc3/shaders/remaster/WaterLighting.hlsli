// Deep water, in world metres. Six bands of travelling waves share
// one phase across adjacent meshes. Filter bands smaller than a pixel.
float2 mcWaveBand(float2 metres, float2 direction, float waveNumber,
                  float amplitude, float speed, float time,float footprint) {
    float phase = dot(metres, direction) * waveNumber;
    float filter = 1 - smoothstep(.48,2.8,waveNumber*footprint);
    return direction * (amplitude * waveNumber *
                        cos(phase + 6.2831853 * speed * time / 128) * filter);
}

float3 mcWaterNormal(float3 position, float3 up) {
    float3 coordinates = position * float3(1,1,-1);
    float2 metres = float2(dot(float4(coordinates,1),worldX),
                           dot(float4(coordinates,1),worldZ));
    float seconds = waterClock.x;
    float wind = lerp(.84,1.42,smoothstep(.35,1,climate.y));
    // Long bands cross and change wavelength with the swell. Modulating
    // phase before filtering keeps the horizon from forming parallel bars.
    float2 swell = float2(sin(dot(metres,float2(.16,.27)) + seconds*.09817477),
                          sin(dot(metres,float2(-.21,.11)) - seconds*.14726216));
    float2 broken = metres + float2(1.25,1.05)*swell;
    // The water branch may cover only one pixel in a quad at a shore.
    // Estimate the projected footprint on the plane without derivatives.
    float facing=max(.035,abs(dot(up,mcUnit(position))));
    float footprint=max(abs(rays.x)*size.z,abs(rays.y)*size.w)*position.z/facing;
    float2 slopes = mcWaveBand(broken,float2(.91,.4146),1.37,.078,-58,seconds,footprint);
    slopes += mcWaveBand(metres,float2(.168,.986),1.83,.051,-67,seconds,footprint);
    slopes += mcWaveBand(broken,float2(-.410,.912),2.52,.041,-92,seconds,footprint);
    slopes += mcWaveBand(metres,float2(.625,-.781),4.21,.025,-117,seconds,footprint);
    slopes += mcWaveBand(broken,float2(.244,.970),8.43,.013,-177,seconds,footprint);
    slopes += mcWaveBand(metres,float2(-.818,.575),17.6,.005,-233,seconds,footprint);
    slopes += mcWaveBand(broken,float2(.961,-.277),36.0,.0019,-332,seconds,footprint);
    float3 tangentX = worldX.xyz * float3(1,1,-1);
    float3 tangentZ = worldZ.xyz * float3(1,1,-1);
    return mcUnit(up - wind * (tangentX*slopes.x + tangentZ*slopes.y));
}

float3 mcShadeWater(Surface surface, float3 up,float3 normal) {
    float3 reflected = reflect(-surface.v,normal);
    float3 planeReflection = reflect(-surface.v,up);
    // Keep the environment visible when a steep wave faces away from the
    // camera. Below the tangent plane its reflected ray enters the water.
    float above = smoothstep(-.18,.065,dot(reflected,up));
    float3 ray = mcUnit(lerp(planeReflection,reflected,above));
    // The local reflection plane remains visible after the surface waves
    // occupy less than a pixel. Ripples modulate the near ray, while the
    // far ray follows the geometry of the water plane.
    float cosView=saturate(dot(up,surface.v));
    float flatWeight=smoothstep(29,125,surface.distance)*(1-.32*cosView);
    float3 planarRay=mcUnit(lerp(ray,planeReflection,flatWeight));
    float surfaceRoughness=lerp(.095,.21,smoothstep(.34,1,climate.y));
    float3 light = keySource.xyz;
    float sunlight = mcShadow(keySource.w,surface.p,up,saturate(dot(up,light)));
    float3 sky = solar.x>.5
        ? mcDayEnvironment(ray,light,float3(.042,.077,.090),sunlight)
        : max(float3(.018,.035,.060),mcLinear(fogTint.rgb)*.77);
    float4 buildings = 0;
    float screenWeight=(1-smoothstep(115,230,surface.distance))*smoothstep(.12,.48,above);
    if (screenWeight>.001) {
        buildings=mcSceneReflection(surface.p+up*max(.06,surface.p.z*.0015),
                                    planarRay,false,surfaceRoughness);
        buildings.a*=screenWeight;
    }
    float4 facade = 0;
    float facadeWeight=(1-smoothstep(100,190,surface.distance))*(1-smoothstep(.76,.97,buildings.a));
    if (facadeWeight>.001) {
        facade=mcReflectedFacade(surface.p,planarRay,up,surfaceRoughness);
        facade.a*=facadeWeight;
    }
    float3 fallback = lerp(sky,facade.rgb,facade.a*.84);
    float3 mirror=lerp(fallback,buildings.rgb,buildings.a*.89);
    float fresnel=mcFresnel(.0204,saturate(dot(normal,surface.v)));
    float3 skyIrradiance=skyTint.rgb*lerp(.29,.82,solar.z);
    // Clear water absorbs red more strongly. A weak green return gives
    // depth at normal angles while the Fresnel term takes over at grazing.
    float3 absorption=exp(-float3(1.40,.56,.26)*lerp(2.4,.74,cosView));
    float3 scatter=(float3(.029,.086,.090)*absorption)*skyIrradiance;
    scatter+=float3(.003,.010,.008)*sunlight*solar.z;
    float gleam=areaGGX(normal,surface.v,light,surfaceRoughness,.014,.0204);
    float daylight = solar.x>.5 ? solar.z : 1-skyTint.a;
    float solarSpecular = gleam*1.03/(1+gleam*1.35);
    float3 sunGlint = sunTint.rgb * sunlight * daylight * solarSpecular;
    return lerp(scatter,mirror,fresnel) + sunGlint;
}
