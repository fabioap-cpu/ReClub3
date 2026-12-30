// The PC light list comes from actual emissive geometry for this frame.
// This pass runs after the city and vehicle geometry but before the HUD.
#define glow reflectance
#include "Lighting.hlsl"
#undef glow

Texture2D<float4> materialLighting : register(t7);
#include "SolarAtmosphere.hlsli"
#include "ShadowResponse.hlsli"

struct Vehicle {
    float4 centre;
    float4 right;
    float4 rear;
    float4 up;
    float4 wheel[4];
};

struct Emitter {
    float4 positionRange;
    float4 energy;
    float4 axisRadius;
    float4 data;           // reach, street, rear (1+braking), shadow tile
};

// For full screen passes both root CBV slots point to the same allocation.
// The first 64 bytes are the camera already declared in Lighting.hlsl.
struct FacadeCard {
    float4 centreWidth;
    float4 normalHeight;
    float4 reflectanceWindows;
};

cbuffer LocalLighting : register(b1) {
    float4 sharedCamera[4];
    Emitter sources[64];
    uint4 tiles[144];
    Vehicle cars[12];
    Projector matrices[9];
    float4 keySource;
    float4 worldX, worldZ, worldY;
    Headlamp beams[16];
    float4 skyTint;    // environment ambient colour and night factor
    float4 sunTint;    // direct light source and global colour amount
    float4 climate;    // fixture output, water, road shine, glow spread
    float4 fogTint;    // AGE air colour and extinction distance
    float4 solar;      // custom clock, altitude, daylight, powered street lamps
    float4 skyMap;     // city rotation, weather bank
    float4 atlasBounds[9];  // top left XY, tile dimension, world texel size
    float4 splitEnd;
    float4 splitBlend;
    float4 waterClock;
    float4 streetShadowFade;
    FacadeCard facades[16];
    float4 facadeCount;
    float4 airVolume; // resolved scattering extent and froxel slice extent
    float4 reflectionProbes[24];
    float4 facadeSlots[4];
    float4 captureLookup[24];
};

static const float inversePi = 0.31830988618;
#include "LightVisibility.hlsli"

// Reject a reflector behind a visible wall or vehicle. A margin accounts
// for lamps whose bulbs live slightly inside the car's bounding surface.
float emitterVisible(float3 centre, float radius) {
    if (centre.z <= depth.z) return 1.0;
    float2 uv = imageAt(centre);
    if (any(uv < 0.0) || any(uv >= 1.0)) return 1.0;
    float offset = centre.z - sampleDistance(uv);
    float gap = max(0.20, min(radius * 0.44, 0.75)) + centre.z * 0.002;
    return 1 - smoothstep(gap, 3 * gap, offset);
}

float contactVisibility(float3 p, float3 direction, float rayLength) {
    float shadow = 0;
    // Inspect a short segment only. The depth buffer stores the first
    // surface, so it cannot prove the extent of large off-camera blockers.
    float length = min(1.7, rayLength * 0.83);
    [unroll] for (int j = 0; j < 5; ++j) {
        float t = (j + 0.8) * 0.2;
        float3 next = p + direction * (t * t * length);
        float2 uv = imageAt(next);
        float gap = next.z - sampleDistance(uv);
        float thickness = 0.10 + 0.28*t + p.z * 0.006;
        float blocker = smoothstep(0.007, 0.027 + p.z*0.0007, gap) * (1-smoothstep(thickness, 2*thickness, gap));
        if (all(uv >= 0.0) && all(uv < 1.0)) shadow = max(shadow, blocker * (1.0 - t * 0.65));
    }
    return 1.0 - 0.82 * shadow;
}

// A finite area source broadens the GGX lobe at short distances. The
// height-correlated Smith term keeps reflections finite near grazing.
float areaGGX(float3 n, float3 v, float3 l, float roughness, float angularRadius, float f0) {
    float3 h = mcUnit(l + v);
    float nh = saturate(dot(n, h));
    float nv = saturate(dot(n, v));
    float nl = saturate(dot(n, l));
    float vh = saturate(dot(v, h));
    float alpha = min(1.0, roughness * roughness + angularRadius);
    float a2 = max(alpha * alpha, 0.0025);
    float d = (nh * nh) * (a2 - 1.0) + 1.0;
    float D = a2 * inversePi / max(0.000001, d*d);
    float visL = nv * sqrt(nl*nl * (1.0 - a2) + a2);
    float visV = nl * sqrt(nv*nv * (1.0 - a2) + a2);
    float G = 0.5 / max(0.0001, visL + visV);
    return D * G * mcFresnel(f0, vh) * nl;
}

float3 bulbTint(Emitter e) {
    float3 rgb = mcLinear(e.energy.rgb);
    if (e.data.y > 0) {
        // Keep the lamp's measured tint while warming its broad pool.
        float3 tungsten = float3(1.0, 0.698, 0.407);
        rgb = lerp(rgb, tungsten * max(.64, max(rgb.r, max(rgb.g, rgb.b))), 0.84);
    }
    return rgb;
}

// Integrate a short cone through the visible air. Limit both ends to the
// view ray and stop at scene depth so a foreground car occludes the shaft.
float mcSunAirTile(uint tile, float3 p);

float mcAirDensity(float3 position, float3 up) {
    float height=clamp(dot(position,up)+worldY.w,-10,42);
    return exp2(-max(0,height)*.066+min(0,height)*.032);
}

float streetHaze(Emitter e, float3 ray, float endOfRay, float3 up) {
    float3 centre = e.positionRange.xyz;
    float3 axis = e.axisRadius.xyz;
    float span = e.positionRange.w;
    float3 middle = centre + axis * (0.41 * span);
    float t = dot(middle, ray);
    float sampleStart = max(t - span * 0.62, 0.0);
    float sampleEnd = t + span*.62;
    float miss = length(middle - ray * t);
    if (sampleEnd <= sampleStart || endOfRay <= sampleStart || miss >= span) return 0;
    float support = 1.0 - smoothstep(.7 * span,span,miss);
    float stepLength = (sampleEnd - sampleStart) * 0.125;
    float volume = 0;
    [unroll] for (int k = 0; k < 8; ++k) {
        float segmentStart = sampleStart+k*stepLength;
        float visibleLength = clamp(endOfRay-segmentStart,0,stepLength);
        float3 u = (segmentStart+.5*visibleLength)*ray-centre;
        float along = dot(u, axis);
        float height = saturate(along / span);
        float radius = 0.28 + height * e.axisRadius.w * 0.95;
        float radialDistance = max(0, dot(u, u) - along*along);
        float falloff = exp2(-2.2 * radialDistance / (radius*radius));
        float3 position = centre+u;
        float density = mcAirDensity(position,up);
        float transmission = exp2(-.008*(segmentStart+.5*visibleLength)*density);
        float visibility = 1;
        if (e.data.w > 1.5 && falloff > .02) {
            uint slot = uint(clamp(e.data.w-2,0,2));
            visibility = lerp(1,mcSunAirTile(slot+1,position),streetShadowFade[slot]);
        }
        volume += visibleLength*falloff*smoothstep(-.15,.1,along)*(1-height)*(1-height)*
                  density*transmission*visibility;
    }
    return volume*support/max(span,.5);
}

struct Surface {
    float3 p;
    float3 n;
    float3 v;
    float3 albedo;
    float3 emissive;
    float occlusion;
    float metal;
    float material;
    float rough;
    float coatVariance;
    float contact;
    float distance;
};

// Estimate subpixel normal variation from valid neighbouring samples.
float mcCoatVariance(float2 uv,Surface s) {
    const float2 offsets[2]={float2(1,0),float2(0,1)};
    float variance=0;
    [unroll] for (int i=0;i<2;++i) {
        float2 tap=uv+offsets[i]*size.zw;
        float raw=depthBuffer.SampleLevel(nearestClamp,tap,0);
        float4 field=attributes.SampleLevel(nearestClamp,tap,0);
        if (mcMaterialAt(raw,field)!=s.material || abs(viewZ(raw)-s.p.z)>.035+.008*s.p.z) continue;
        variance=max(variance,1-saturate(dot(s.n,unpackNormal(field.xy))));
    }
    return min(.048,variance*.43);
}

#include "FacadeReflection.hlsli"
#include "SceneReflection.hlsli"
#include "GlassTransmission.hlsli"
float mcRoadFilm(float rough);
float mcWetAggregate(float3 p,float3 n,float3 v,float wet);
float wetGlint(float3 n, float3 v, float3 l, float rough);
#include "StreetScene.hlsli"
#include "WaterLighting.hlsli"
#include "SunScattering.hlsli"
#include "FixtureRadiance.hlsli"
#include "LocalReflections.hlsli"

float3 shadeEmitter(Surface s, Emitter e) {
    float3 delta = e.positionRange.xyz - s.p;
    float d2 = dot(delta, delta);
    float reach = e.data.x;
    bool lamp = e.data.y > 0;
    bool tail = e.data.z > 0;
    if (lamp && solar.w<.001) return 0;
    bool potentialHit = s.material > 0 && d2 < reach*reach;
    if (!lamp && !potentialHit) return 0;
    float3 tint = bulbTint(e);
    float bulbPower = saturate(e.energy.w*2.35);
    float3 radiance = tint * (lamp ? bulbPower * (0.50+climate.x*.71) : e.energy.w);
    float3 lit = 0;
    // Unverified emitters may light the street. Their authored sprites
    // still provide the halo, so do not composite a second volume.
    if (e.data.y > 1.5)
        lit += mcLampEmission(e,tint,-s.v,s.distance);
    if (!potentialHit) return lit;
    float span = sqrt(max(d2, 0.0001));
    float3 l = delta / span;
    float nl = saturate(dot(s.n, l));
    bool turf = s.material == 13 || s.material == 16;
    if (turf) nl = saturate((dot(s.n,l)+.26)/1.26);
    if (nl < .001) return lit;

    bool paint = s.material == 1;
    bool glass = s.material == 2;
    bool pavement = s.material >= 4 && s.material < 7;
    bool asphalt = s.material == 4;
    float visible = emitterVisible(e.positionRange.xyz, e.axisRadius.w);
    float intensity = lamp ? 396.0 : (tail ? 3.45 : 3.20);
    float brake = saturate(e.data.z-1.0);
    intensity *= 1.0 + brake*.85;
    float weight = saturate(1.0 - d2 / (reach*reach));
    float attenuation = weight * weight / (d2 + (lamp ? 3.2 : 0.26));
    if (lamp) {
        float along = dot(e.axisRadius.xyz, -l);
        // Soft cone, with spill into the shallow solid angle near the lamp.
        attenuation *= smoothstep(0.265, 0.79, along);
        if (e.data.w > 1.5) {
            uint slot = uint(clamp(e.data.w-2,0,2));
            float fade = slot == 0 ? streetShadowFade.x : slot == 1 ? streetShadowFade.y : streetShadowFade.z;
            visible = lerp(1,mcTile(slot+1,s.p,s.n,nl),fade);
        } else {
            visible = 1;
        }
    } else {
        // Vehicle bulbs project onto nearby surfaces. Do not light the same
        // housing through the bodywork or turn the painted car into a lamp.
        attenuation *= pavement ? 1.0 : (turf ? .72 : .16);
        if (tail) {
            float strength = length(e.axisRadius.xyz);
            float rearward = dot(e.axisRadius.xyz,-l) / max(strength,.001);
            // Soft downward spill near the bumper. The brighter return
            // follows the car as it turns and fades ahead of the lamps.
            float cone = smoothstep(-.32,.56,rearward);
            float beam = lerp(.07,1.53 + .34*climate.y,cone);
            attenuation *= lerp(1,beam,saturate(strength));
        }
    }
    if (attenuation * visible < 0.00001) return lit;
    float contact = 1;
    if (e.data.w < 0.5) contact = contactVisibility(s.p + s.n * 0.02, l, span);
    float3 power = radiance * intensity * attenuation * visible * contact;
    float angular = (lamp ? 0.18 : min(0.14, e.axisRadius.w)) / max(span, 0.25);
    float f0 = glass ? 0.055 : (paint ? 0.043 : 0.034);
    float lobes = areaGGX(s.n, s.v, l, s.rough, angular, f0);
    if (paint) {
        float coat = areaGGX(s.n,s.v,l,.145,angular,.045);
        float pigment = areaGGX(s.n,s.v,l,.38,angular,.065);
        lobes = .46*lobes + .86*coat + .29*pigment;
    }
    float3 albedo = s.albedo * (1.0 - s.metal);
    float3 diffuse = albedo * nl * inversePi * (glass ? 0.04 : (paint ? 0.51 : 1.0));
    if (s.material == 12) diffuse *= .36;
    if (turf) {
        diffuse *= 1+.43*pow(saturate(dot(-s.v,l)),4);
        lobes *= .24+.26*climate.y;
    }
    if (pavement && lamp) {
        float wet = mcRoadFilm(s.rough) * (asphalt ? 1 : .45);
        float3 roadNormal = mcUnit(lerp(s.n,sceneUp(),wet*.42));
        float coat = areaGGX(roadNormal,s.v,l,lerp(.33,.145,wet),angular,.0204);
        float aggregate=asphalt ? mcWetAggregate(s.p,s.n,s.v,wet) : 1;
        lobes += wet*aggregate*(wetGlint(s.n,s.v,l,s.rough)*2.1 + min(.85,coat)*.83);
    }
    // A broad, dim return on the ground keeps a tail lamp visible on a
    // rough patch where the narrow reflection is not aimed at the viewer.
    if (!lamp && pavement) diffuse += (tail ? 0.107 : 0.058) * nl;
    if (asphalt && tail) lobes += wetGlint(s.n,s.v,l,s.rough)*mcRoadFilm(s.rough)*.63;
    float specular = lobes * (asphalt ? 1.12 : .77);
    float3 specularColour = lerp(1, s.albedo / max(f0, 0.04), s.metal);
    float3 reflected = power * min(specular * specularColour, 6.0);
    // Keep the area highlight on a curved windscreen, with a soft rolloff
    // before bloom. Avoid clipping the lamp reflection to a featureless disk.
    if (glass || paint) {
        float peak = max(reflected.r,max(reflected.g,reflected.b));
        reflected /= 1.0 + peak*(glass ? .72 : .17);
    }
    // A broad first bounce from the pavement below a street lamp. Limit
    // it to vertical diffuse materials inside that lamp's local pool.
    float3 groundBounce = 0;
    if (lamp && (s.material == 7 || s.material == 11) && s.metal < .22) {
        float3 up = sceneUp();
        float vertical = 1-smoothstep(.22,.74,abs(dot(s.n,up)));
        float towardLamp = saturate(dot(s.n,l)+.28);
        float belowLamp = smoothstep(.7,3.8,dot(delta,up));
        // Ground bounce follows the lower wall and keeps the original
        // material visible in the lamp's pool without lifting the whole sky.
        float facingGround=saturate(.31+.69*dot(s.n,l));
        float scatter=.102*vertical*towardLamp*belowLamp*facingGround;
        groundBounce=radiance*attenuation*intensity*albedo*
                     float3(.70,.59,.46)*scatter*lerp(.16,1,visible);
    }
    return lit + power * diffuse + reflected + groundBounce;
}


// Car-local occlusion volumes are bound by the observed body pose. The
// clearance, individual tyre positions and wheel radius are in scene units.
// They cannot darken paint, walls or a second floor at a different height.
float vehicleVisibility(float3 p, float3 n, Vehicle car) {
    float3 relative = p - car.centre.xyz;
    float height = dot(relative, car.up.xyz);
    float support = (1 - smoothstep(0.10, 0.49, abs(height))) *
                    smoothstep(0.44, 0.93, dot(n, car.up.xyz));
    if (support < 0.001) return 1;
    float2 s = abs(float2(dot(relative, car.right.xyz), dot(relative, car.rear.xyz)));
    float2 extent = float2(car.centre.w, car.right.w);
    // Analytic diffuse occlusion below the chassis. The two axle lobes
    // are smooth through the centre and decay outside the car. Only
    // the shadow maps project the silhouette into the street.
    float clearance=clamp(car.rear.w,.06,.55);
    float2 q=s/max(float2(.25,.55),extent+clearance*.36);
    float belly=exp2(-2.2*q.x*q.x-1.6*q.y*q.y);
    float axle=exp2(-1.85*q.x*q.x-7.5*(q.y-.55)*(q.y-.55));
    float shadow=saturate(belly*.88+axle*.34)*(.99-clearance*.53);
    [unroll] for (int j=0; j<4; ++j) {
        float3 delta = p - car.wheel[j].xyz;
        float tyre = max(car.up.w, 0.068);
        float radius = max(car.wheel[j].w, 0.21);
        float2 local = float2(dot(delta, car.right.xyz) / (tyre * 1.45),
                              dot(delta, car.rear.xyz) / (radius * 0.64));
        float imprint = exp2(-0.85 * dot(local, local));
        shadow = max(shadow, imprint * 0.93);
    }
    return 1.0 - support * shadow;
}

struct ResolvedMaterial {
    float4 attributes : SV_Target0;
    float4 albedo : SV_Target1;
    float4 emission : SV_Target2;
};

ResolvedMaterial ResolveGBuffer(ScreenVertex v) {
    float raw = depthBuffer.SampleLevel(nearestClamp,v.uv,0);
    float4 input = attributes.SampleLevel(nearestClamp,v.uv,0);
    ResolvedMaterial result = (ResolvedMaterial)0;
    result.emission.a = 1;
    float kind = mcMaterialAt(raw,input);
    if (kind == 0) return result;
    if (kind != mcUnknownOpaque) {
        result.attributes = input;
        result.albedo = reflectance.SampleLevel(nearestClamp,v.uv,0);
        result.emission = materialLighting.SampleLevel(nearestClamp,v.uv,0);
        return result;
    }

    // One diffuse entry for every visible depth sample with no authored
    // material. The explicit ID keeps inferred data distinct from PBR.
    float3 normal = mcDepthNormal(v.uv,positionAt(v.uv,viewZ(raw)));
    normal /= max(.0001,dot(abs(normal),float3(1,1,1)));
    float2 xy = normal.z>=0 ? normal.xy :
                (1-abs(normal.yx))*(step(0,normal.xy)*2-1);
    result.attributes = float4(xy,mcUnknownOpaque+.78,raw);
    float3 shaded = mcLinear(colour.SampleLevel(nearestClamp,v.uv,0).rgb);
    result.albedo = float4(mcEncoded(shaded*.58),0);
    return result;
}

#include "DiffuseBounce.hlsli"

float4 LocalLights(ScreenVertex v) : SV_Target {
    float4 pixel = colour.SampleLevel(nearestClamp, v.uv, 0);
    uint2 tile = min(uint2(v.uv * float2(16, 9)), uint2(15, 8));
    uint4 active = tiles[tile.y * 16 + tile.x];
    uint2 mask = active.xy;
    float3 ambient = mcLinear(pixel.rgb);
    float raw = depthBuffer.SampleLevel(nearestClamp, v.uv, 0);
    float4 data = attributes.SampleLevel(nearestClamp, v.uv, 0);
    Surface s;
    s.p = positionAt(v.uv, viewZ(raw));
    s.distance = max(length(s.p), 0.001);
    s.v = -s.p / s.distance;
    s.material = mcMaterialAt(raw,data);
    if (skyMap.z>.5) return float4(ambient,s.material);
    bool fromDepth = s.material == mcUnknownOpaque && facadeCount.y<.5;
    s.n = fromDepth && s.distance<145 ? mcDepthNormal(v.uv,s.p) : unpackNormal(data.xy);
    s.rough = fromDepth ? .78 : max(.10,frac(data.z));
    float4 surfaceColour = reflectance.SampleLevel(nearestClamp, v.uv, 0);
    s.albedo = fromDepth ? ambient*.58 : mcLinear(surfaceColour.rgb);
    s.metal = fromDepth ? 0 : surfaceColour.a;
    float4 materialLight = materialLighting.SampleLevel(nearestClamp,v.uv,0);
    s.emissive = fromDepth ? 0 : mcLinear(materialLight.rgb);
    s.occlusion = fromDepth ? 1 : materialLight.a;
    const bool transmittingPane = s.material == 2 && surfaceColour.a > .5;
    if (s.material == 2) {
        s.n = dot(s.n,s.v)<0 ? -s.n : s.n;
        s.metal = 0;
        s.albedo = 0;
    }
    float4 air = mcResolveSceneAir(v.uv,-s.v,s.distance);
    const float opticalDay = solar.x*smoothstep(-.115,.11,solar.y);
    // The sky already includes atmospheric extinction. Surface radiance
    // passes through the local volume before its in-scattering is added.
    const float transmission = lerp(1,air.a,opticalDay*step(1,s.material)*step(.0000001,raw));
    // Keep near objects and material colours legible in low sun.
    float3 aerialTint = mcLinear(fogTint.rgb);
    float golden = solar.x*smoothstep(-.18,-.045,solar.y)*(1-smoothstep(.12,.55,solar.y));
    aerialTint = lerp(aerialTint,lerp(aerialTint,mcLuma(aerialTint).xxx,.32)*.68,golden);
    if (s.material == 14 && dot(sceneUp(),sceneUp()) > 0.5) {
        float3 up = sceneUp();
        float3 normal = mcWaterNormal(s.p,up);
        float3 water = mcShadeWater(s,up,normal);
        if (solar.w > .001 && any(mask))
            water += mcReflectedFixtures(s,normal,.125,mask);
        float path=max(0,s.distance-lerp(30,116,opticalDay))/max(100,fogTint.w);
        float haze=1-exp2(-path*(lerp(2.5,1.52,golden)+.7*climate.y));
        return float4(lerp(water*transmission,aerialTint,haze*(1-.65*skyTint.a))+air.rgb,pixel.a);
    }
    const bool masonry=s.material==7 || s.material==11;
    const bool road=s.material>=4 && s.material<=6;
    s.contact=0;
    s.coatVariance=0;
    if ((masonry || road || s.material==13) && s.distance<49 && s.metal<.22)
        s.contact=nearOcclusion(s.p,s.n,v.uv)*(1-smoothstep(20,49,s.distance));
    if ((s.material==1 || s.material==2 || s.material==17) && s.distance<56)
        s.coatVariance=mcCoatVariance(v.uv,s);
    ambient=sceneKey(s,ambient,transmittingPane,mcLinear(surfaceColour.rgb));
    [branch] if (road && s.rough < .37 && s.distance < 85) {
        float3 up = sceneUp();
        float3 normal = mcUnit(lerp(s.n,up,.37));
        float3 reflected = reflect(-s.v,normal);
        float wet = mcRoadFilm(s.rough);
        float reflectionWeight = wet*smoothstep(.018,.075,dot(reflected,up));
        reflectionWeight *= 1-smoothstep(40,85,s.distance);
        if (reflectionWeight > .001) {
            float4 image = s.material==4 ? float4(0,0,0,0) :
                mcSceneReflection(s.p+up*max(.06,s.p.z*.0015),reflected,false,s.rough);
            float reflectivity = mcFresnel(.0204,saturate(dot(normal,s.v)));
            float4 facade = mcReflectedFacade(s.p,reflected,up,s.rough);
            // Fade both paths across the same range and horizon angle.
            // A rough film returns one reflection, including at the screen edge.
            float3 fallback = lerp(ambient,facade.rgb,facade.a);
            float3 reflection = lerp(fallback,image.rgb,image.a);
            ambient = lerp(ambient,reflection,reflectionWeight*reflectivity*.78);
        }
    }
    float visibility = 1.0;
    if ((s.material >= 4 && s.material <= 6) || s.material == 11 || s.material == 13) {
        [loop] while (active.z) {
            uint car = firstbitlow(active.z);
            active.z &= active.z - 1;
            visibility = min(visibility, vehicleVisibility(s.p, s.n, cars[car]));
        }
    }
    float3 added = 0;
    if (solar.w<.001) active.w=0;
    [loop] while (active.w) {
        uint beam = firstbitlow(active.w);
        active.w &= active.w-1;
        added += projectBeam(s,beams[beam])*solar.w;
    }
    [loop] while (any(mask)) {
        uint index;
        if (mask.x) {
            index = firstbitlow(mask.x);
            mask.x &= mask.x - 1;
        } else {
            index = 32 + firstbitlow(mask.y);
            mask.y &= mask.y - 1;
        }
        Emitter e=sources[index];
        float brake = e.data.z>1 ? saturate(e.data.z-1) : 0;
        float agePower = max(solar.w,brake);
        if (agePower>.001) added += shadeEmitter(s,e)*agePower;
    }
    // The local environment contributes even before a screen reflection
    // finds geometry. Diffuse ground irradiance lifts the foot of walls.
    if (masonry && s.metal < .22 && s.distance < 72) {
        float3 up = sceneUp();
        float vertical = 1-smoothstep(.22,.67,abs(dot(s.n,up)));
        float nearGround = 1-smoothstep(-1.2,6.5,dot(s.p,up));
        float openness = 1-s.contact*.8;
        float3 localGround = lerp(float3(.025,.027,.039),float3(.26,.205,.149),solar.z);
        ambient += s.albedo*localGround*vertical*nearGround*openness*.18;
    }
    float3 lit=(ambient * visibility + added * lerp(0.26, 1, visibility))*transmission;
    if (solar.x>.5 && s.material>.5) {
        float path=max(0,s.distance-lerp(24,116,opticalDay))/max(100,fogTint.w);
        float extinction=1-exp2(-path*(lerp(2.5,1.52,golden)+.7*climate.y));
        lit=lerp(lit,aerialTint,extinction*(1-skyTint.a*.70));
    }
    return float4(lit + air.rgb, pixel.a);
}

// Resolve the solar reflection seeds at half resolution. Only real
// paint and glass pixels may contribute, and only on the sunlit side.
float4 SunGlints(ScreenVertex v) : SV_Target {
    const float3 L=keySource.xyz;
    float peak=0;
    [unroll] for (int j=0;j<4;++j) {
        float2 offset=float2((j&1) ? .5 : -.5,(j&2) ? .5 : -.5);
        float2 uv=v.uv+offset*size.zw;
        float z=depthBuffer.SampleLevel(nearestClamp,uv,0);
        float4 field=attributes.SampleLevel(nearestClamp,uv,0);
        float family=mcMaterialAt(z,field);
        if (family!=1 && family!=2) continue;
        float3 p=positionAt(uv,viewZ(z));
        if (p.z>35) continue;
        float3 n=unpackNormal(field.xy);
        float3 view=mcUnit(-p);
        float facing=saturate(dot(L,n));
        float angle=saturate(dot(n,mcUnit(L+view)));
        float focus=smoothstep(family==2 ? .979 : .987,.9994,angle);
        if (facing<.04 || focus<.01 || dot(view,n)<.06) continue;
        float visibility=mcShadow(keySource.w,p,n,facing);
        float3 hdr=colour.SampleLevel(nearestClamp,uv,0).rgb;
        float brightness=smoothstep(.22,.85,max(hdr.r,max(hdr.g,hdr.b)));
        float strength=focus*visibility*brightness*solar.z*
                       (1-smoothstep(12,35,p.z));
        peak=max(peak,strength);
    }
    return float4(lerp(float3(1,.87,.71),float3(1,.97,.91),saturate(solar.y))*peak,peak);
}

float3 mcSolarLens(float2 uv) {
    if (facadeCount.z<.5) return 0;
    // The thin rays come from the optical response around a bright point.
    // No ray is drawn from the sun, the HUD or an ordinary bright texture.
    float2 pixel=size.zw*clamp(size.y/720,1,2.4);
    float3 energy=solarAirMap.SampleLevel(bilinearClamp,uv,0).rgb*.66;
    [unroll] for (int i=1;i<=5;++i) {
        float2 stepUV=pixel*(1.9*i);
        float falloff=.15*exp2(-.76*i);
        energy+=falloff*(solarAirMap.SampleLevel(bilinearClamp,uv+stepUV,0).rgb+
                         solarAirMap.SampleLevel(bilinearClamp,uv-stepUV,0).rgb);
        stepUV.y=-stepUV.y;
        energy+=falloff*(solarAirMap.SampleLevel(bilinearClamp,uv+stepUV,0).rgb+
                         solarAirMap.SampleLevel(bilinearClamp,uv-stepUV,0).rgb);
    }
    return energy;
}

// Tone-map scene radiance before the game's UI. This acts on linear light
// and keeps the value of the alpha channel used by the title's composites.
float4 DisplayRadiance(ScreenVertex v) : SV_Target {
    float4 hdr = colour.SampleLevel(nearestClamp, v.uv, 0);
    // Shape the scene-linear signal before encoding for SDR. The toe
    // preserves detail above black and the shoulder rolls highlights
    // smoothly into display white, including the sun and clear coat.
    float3 scene = max(0,hdr.rgb)+mcSolarLens(v.uv);
    float luminance = mcLuma(scene);
    float day = solar.z;
    float exposure = lerp(1.015,1.10,day);
    float toe = lerp(.76,1.0,smoothstep(.001,.080,luminance));
    scene *= exposure*toe;
    float peak = max(scene.r,max(scene.g,scene.b));
    const float knee = .53;
    float tail = max(0,peak-knee);
    float mappedPeak = min(knee,peak)+tail/(1+tail/(1-knee));
    float3 mapped = scene*(mappedPeak/max(.00001,peak));

    // Apply only a small highlight desaturation. Saturated emissive
    // colours retain more chroma than neutral reflections and clouds.
    float3 chroma = mapped-mcLuma(mapped);
    float saturation = length(chroma)/max(.10,mappedPeak);
    float highlight = smoothstep(.62,1.74,peak);
    mapped -= chroma*highlight*lerp(.27,.095,saturate(saturation*1.7));
    // Soft black falloff in normalised frame coordinates, after shutter
    // and tone mapping and before the independent interface draw calls.
    // The central ellipse is unmodified at every slider position.
    float2 q=2*v.uv-1;
    float veil=saturate(skyMap.w)*smoothstep(.38,2,dot(q,q));
    return float4(mcEncoded(mapped)*(1-veil), hdr.a);
}
