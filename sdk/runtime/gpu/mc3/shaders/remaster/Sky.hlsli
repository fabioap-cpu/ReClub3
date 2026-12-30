#include "MaterialMath.hlsli"

cbuffer SkyEnvironment : register(b0) {
    // Camera-to-world rows, in the same X, Z, Y order as the road.
    float4 worldX, worldZ, worldY, paving;
    // XYZ from the selected AGE environment, W is the table's enum.
    float4 skySource;         // world direction towards the source, hour
    float4 skySourceColour;   // directional colour, weather
    float4 skyAmbient;        // ambient colour, city (-1 if unavailable)
    float4 skyClock;          // shared city/turf fields, enabled, solar altitude
};

#if defined(MC3_SKY_VIEW)
float3 mcDomeRay(float3 view)
{
    // Eye space in this material retains the title's negative forward Z.
    float3 axes = float3(dot(worldX.xyz,view), dot(worldY.xyz,view), dot(worldZ.xyz,view));
    return mcUnit(dot(worldX.xyz,worldX.xyz) > .95 ? axes : mul((float3x3)wv,view));
}

// A continuous world-space density field. The mesh has four unrelated
// texture coordinates at its sector boundaries. Never tile noise in UV.
float mcVapour(float2 p)
{
    int2 cell = (int2)floor(p);
    uint4 id = (asuint(cell.x) + uint4(0,1,0,1)) * 0x9E3779B1u
             + (asuint(cell.y) + uint4(0,0,1,1)) * 0x85EBCA77u;
    id ^= id >> 16;
    id *= 0x7FEB352Du;
    id ^= id >> 15;
    float4 n = float4(id >> 8) * (2.0 / 16777216.0) - 1.0;
    float2 w = frac(p);
    w = w*w*(3.0-2.0*w);
    float2 row = lerp(n.xz,n.yw,w.x);
    return lerp(row.x,row.y,w.y);
}

float2 mcCloudOctave(float2 p)
{
    // Rotate between octaves to break the alignment of the lattice.
    return float2(1.63*p.x-1.23*p.y,1.23*p.x+1.63*p.y)+float2(7.7,13.4);
}

float mcCloudDensity(float2 p, float footprint)
{
    float2 q = mcCloudOctave(p);
    float2 r = mcCloudOctave(q);
    float2 s = mcCloudOctave(r);
    float2 t = mcCloudOctave(s);
    float2 filterWeight = 1.0 - smoothstep(.34,.95,footprint * float2(8.5,17.4));
    return .52*mcVapour(p) + .27*mcVapour(q) + .15*mcVapour(r)
           + dot(float2(.091,.054)*filterWeight,float2(mcVapour(s),mcVapour(t)));
}

#include "SolarAtmosphere.hlsli"
#include "CloudVolume.hlsli"

float3 mcDomeSample(float2 uv)
{
    float2 guard = .5 / texsize[0].xy;
    return tex0.SampleLevel(smp0,clamp(uv,guard,1.0-guard),0).rgb;
}

// Absorption and in-scattering for one layer of the cloud column. The base
// colour stays tied to the local painted cloud. Its illuminated face is
// controlled by the incident light and by the density towards that light.
float3 mcCloudLayer(float3 behind, float3 mist, float3 direct, float optical,
                    float shadow, float rim, float slope)
{
    float transmission = exp2(-optical);
    float sun = exp2(-shadow);
    float3 scatter = mist*(.66 + .42*sun) + direct*(.13 + .84*rim + .54*slope)*sun;
    return lerp(scatter,behind,transmission);
}

float3 mcCloudColumn(float3 sky, float3 raw, float3 ray, float2 uv)
{
    float night = (skySource.w == 1) ? 1.0 : 0.0;
    float overcast = (skySourceColour.w >= 1) ? 1.0 : 0.0;
    float rain = (skySourceColour.w == 2) ? 1.0 : 0.0;
    float3 sun = mcUnit(skySource.xyz);
    float3 key = max(skySourceColour.xyz,0.0);
    float3 ambient = max(skyAmbient.xyz,0.0);

    // Low-frequency data from the real cloud bank. Exclude the painted
    // horizon and lights, and only use shifted reads inside one sector.
    float2 border = min(uv,1.0-uv);
    float guard = smoothstep(0,.045,border.x)*smoothstep(0,.075,border.y);
    float3 upper = mcDomeSample(uv+float2(-.008,.036));
    float3 lower = mcDomeSample(uv+float2(.009,-.036));
    float3 sides = .5*(mcDomeSample(uv+float2(.024,.009)) + mcDomeSample(uv-float2(.024,.009)));
    float3 surround = lerp(raw,.25*(upper+lower)+.5*sides,guard);
    float c = mcLuma(raw);
    float local = c - mcLuma(surround);
    float ridge = saturate(abs(local)*11.0 + abs(mcLuma(upper-lower))*3.8*guard);
    float height = saturate(ray.y);
    float band = smoothstep(.011,.105,uv.y)*(1.0-smoothstep(.86,1.0,uv.y));
    float body = smoothstep(.035,.145,c)*(1.0-smoothstep(.84,.99,c));
    float support = body*band;

    // Project the eye ray onto two curved decks of vapour. A higher sheet
    // of wisps and the thicker near bank share the low-frequency weather,
    // with an independent curl and no screen-locked animation.
    float2 low = ray.xz*(5.2/(.24+.84*height));
    float2 high = float2(.8*ray.x-.6*ray.z,.6*ray.x+.8*ray.z)*(9.4/(.42+height));
    // The local AGE bank fixes the orientation across cameras and LODs.
    // Avoid reusing one procedural cloud formation for unrelated skylines.
    float2 drift = 9.2*sun.xz + skyAmbient.w*float2(6.14,3.54) +
                   skySourceColour.w*float2(-2.2,5.7);
    low += drift;
    high -= drift.yx;
    float footprint = max(length(ddx(low)),length(ddy(low)));
    float2 warp = float2(mcVapour(low*.57),mcVapour(low*.57+18.7));
    low += .36*warp;
    high += .28*warp;
    float nearField = mcCloudDensity(low,footprint);
    float farField = mcCloudDensity(high+9.1,footprint);
    float2 sunward = (sun.xz - ray.xz*sun.y) * (.27/(.42+sun.y));
    float shadowField = .65*mcVapour(low+sunward)+.35*mcVapour(mcCloudOctave(low+sunward));
    float2 fibre = mcCloudOctave(mcCloudOctave(low)) + 1.08*warp;
    float fine = .65*mcVapour(fibre) + .35*mcVapour(mcCloudOctave(fibre));
    fine *= (1.0-.33*overcast)*(1.0-smoothstep(.33,1.0,footprint*4.25));

    // Curl the light scattered by vapour, leaving the skyline and the
    // positions of the painted lights unchanged. This breaks up DXT blocks
    // without replacing fine edges with a blur of the entire panorama.
    float2 curl = float2(fine-nearField, fine+farField);
    float3 painted = sky;
    float3 sampled = mcDomeSample(uv + float2(.0043,.0075)*curl);
    float3 colourRatio = clamp(sampled / max(.05,raw),.76,1.24);
    sky *= lerp(1.0,colourRatio,.63*support*guard);
    float3 hue = clamp(raw/max(.11,c),.62,1.44);

    // Coverage comes from both sides of each authored contrast edge. Thin
    // clear-sky clouds receive light at their rims. Overcast banks attenuate
    // the same source through a greater optical depth.
    float coverage = saturate(.16 + .28*overcast + .14*rain + .33*ridge + .12*night);
    float density = smoothstep(.13,.81,coverage + .77*nearField - 1.12*local + .18*fine);
    float wisps = smoothstep(.16,.88,coverage + .62*farField + .83*local - .13*fine);
    float shadow = smoothstep(.2,.87,coverage + .65*shadowField);
    float slope = saturate(.51 + 1.27*(nearField-shadowField) + 1.68*local);
    float forward = saturate(.5 + .5*dot(ray,sun));
    float phase = .07 + .24*forward*forward + .69*pow(forward,10);
    float rim = saturate(.17 + .52*ridge + 3.18*max(local,0.0));
    float pathLength = .84 + .36/(.34+height);
    float optical = pathLength*density*(.82 + .44*overcast + .24*rain);

    float3 base = mcLinear(saturate(sky));
    float broad = saturate(mcLuma(surround));
    float3 dye = lerp(float3(1,1,1),float3(.88,.965,1.16),night);
    float3 veil = ambient * lerp(float3(.083,.099,.131),float3(.014,.019,.033),night);
    veil *= lerp(1.0,hue,.56);
    float3 air = veil * (.36 + .64*saturate(1.0-height*1.35));
    // The scattering source takes both its spectrum and available energy
    // from AGE and the local panorama. It never places a light disc.
    float3 radiance = base * dye * (1.07 + .64*night + .51*local) + air;
    float3 mist = radiance * (.86 + .29*nearField + .11*fine) + veil * (.34+.64*broad);
    float3 direct = key * (.13 + .83*phase) * (.58+.85*broad)
                  * lerp(.30,.16,night) * (1.0-.33*overcast) * lerp(1.0,hue,.31);
    radiance = mcCloudLayer(radiance,mist,direct,pathLength*.54*wisps,
                             .6*shadow+.32*optical,rim,1-slope);
    radiance = mcCloudLayer(radiance,mist,direct,optical,1.67*shadow,rim,slope);
    // Carve the underside, then scatter a small amount back through the
    // intervening air. Attenuation increases towards the lower horizon.
    radiance *= 1.0 + (.17+.12*ridge)*nearField + .09*farField + (.065+.11*ridge)*fine;
    radiance += air*(.16+.2*rain);
    float peak = max(radiance.x,max(radiance.y,radiance.z));
    float shoulder = max(0.0,peak-.72);
    radiance *= (.72 + shoulder/(1.0+shoulder*3.8))/max(.72,peak);
    return lerp(painted,mcEncoded(radiance),support);
}
#endif

float3 MC3Material(float3 unused, VOut i, float4 t0, float4 t1, float4 t2, float4 t3)
{
    float3 sky = saturate(t0.rgb * tfactor.rgb * i.d0.rgb + (misc.w == 0 ? 0 : i.d1.rgb));
#if defined(MC3_SKY_VIEW)
    float3 ray = mcDomeRay(i.viewPosition);
    if (skyClock.z > .5) {
        float3 eyeKm = float3(worldX.w,worldY.w,worldZ.w) * .001;
        // A fixed interleaved pattern removes coherent marching bands.
        // Keep it independent of the frame number to avoid sky flicker.
        float rayOffset = .10 + .80*frac(52.9829189*frac(dot(floor(i.pos.xy),float2(.06711056,.00583715))));
        return mcSkyDisplay(mcVolumeSky(ray,eyeKm,mcUnit(skySource.xyz),skyClock.w,
                                        skySourceColour.w,skyAmbient.w,rayOffset));
    }
    float2 uv = i.tc0.xy + texsize[0].zw;
    if (skyAmbient.w >= 0.0 && dot(skySource.xyz,skySource.xyz) > .95)
        return mcCloudColumn(sky,t0.rgb,ray,uv);
#endif
    return sky;
}
