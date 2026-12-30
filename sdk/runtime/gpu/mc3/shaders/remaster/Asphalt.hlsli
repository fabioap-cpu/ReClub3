// Hash cells in the surface coordinate system, independent of resolution. Filter the grain out
// when a cell becomes smaller than a pixel, including at grazing angles.
float mcAggregate(float2 grid, float seed) {
    float2 cell = floor(grid);
    float2 f = frac(grid);
    f = f * f * (3.0 - 2.0 * f);
    uint2 index = asuint(int2(cell));
    uint4 hash = (index.x + uint4(0, 1, 0, 1)) * 0x9E3779B1u
               + (index.y + uint4(0, 0, 1, 1)) * 0x85EBCA77u + uint(seed);
    hash = (hash ^ (hash >> 16)) * 0x7FEB352Du;
    hash = (hash ^ (hash >> 15)) * 0x846CA68Bu;
    float4 value = float4(hash >> 9) * (1.0 / 8388608.0) - 0.5;
    float2 pair = lerp(value.xz, value.yw, f.x);
    return lerp(pair.x, pair.y, f.y);
}

float mcDetailWeight(float2 grid) {
    float footprint = max(length(ddx(grid)), length(ddy(grid)));
    return 1.0 - smoothstep(0.35, 1.20, footprint);
}

#if defined(MC3_VIEW_POSITION)
// Build the surface gradient from the actual perspective-correct position
// of the triangle and the sampled height. No pre-authored tangents required.
float3 mcBumpNormal(float3 position, float height, float3 view) {
    float3 px = ddx(position);
    float3 py = ddy(position);
    float3 normal = mcUnit(cross(px, py));
    if (dot(normal, view) < 0.0) normal = -normal;
    float3 u = cross(py, normal);
    float3 v = cross(normal, px);
    float determinant = dot(px, u);
    float3 gradient = ddx(height) * u + ddy(height) * v;
    float invDet = sign(determinant) / max(abs(determinant), 1.0e-9);
    float3 slope = gradient * invDet;
    return mcUnit(normal - slope * rsqrt(1.0 + 8.0 * dot(slope, slope)));
}
#endif

#if defined(MC3_VIEW_POSITION) && ((MC3_PROFILE >= 4 && MC3_PROFILE <= 6) || MC3_PROFILE == 13)
Texture2DArray<float4> rockData : register(t4);
Texture2DArray<float2> rockNormal : register(t5);
SamplerState detailWrap : register(s4);

#include "Parallax.hlsli"

struct RoadField {
    float rough, wet, cavity, tone, stripe, worn;
    float reliefShadow;
    float3 normal;
    float2 tileUV;
};

// A single ray intersection supplies the colour, normals and reflectance.
static RoadField mcResolvedRoad;

float3 mcGround(VOut i) {
    float4 p = float4(i.viewPosition,1);
    float3 world = float3(dot(p,c[0]),dot(p,c[2]),dot(p,c[1]));
    return dot(c[0].xyz,c[0].xyz) > .95 ? world : float3(i.tc0.x*5,0,i.tc0.y*5);
}

#if MC3_PROFILE == 13
#define MC3_TURF 1
#include "GrassField.hlsli"
#else
#define MC3_PAVING 1

// Integrate a periodic paint interval across the whole pixel. Sampling
// only its centre loses broken lines on shallow views of the road.
float mcStripeIntegral(float v,float duty) {
    return floor(v)*duty+min(frac(v),duty);
}
float mcStripeCoverage(float centre,float width,float footprint) {
    float span=max(.00001,footprint);
    float start=centre+.5*(width-span);
    return saturate((mcStripeIntegral(start+span,width)-mcStripeIntegral(start,width))/span);
}

float mcLanePaint(VOut i,float wear,float rough) {
#if MC3_PROFILE == 4
    float2 st=i.tc0.xy/i.tc0.w;
    float2 footprint=fwidth(st);
    // In the reviewed AGE pages U runs along the lane. The original
    // dashes begin at x=48, y=0 and x=48, y=64 on a 128 square.
    float lengthMask=mcStripeCoverage(st.x-63.f/128.f,.235,footprint.x);
    float stripeMask=mcStripeCoverage(st.y*2-1.45/64.,.043,footprint.y*2);
    float intact=saturate(.91+wear*.28+(rough-.5)*.51);
    return c[8].x==1 ? lengthMask*stripeMask*intact : 0;
#else
    return 0;
#endif
}

#if MC3_PROFILE == 5
#include "BrickRelief.hlsli"
#endif

RoadField mcRoadField(VOut i) {
#if MC3_PROFILE == 5
    if (mcUsesBrickRelief()) return mcBrickField(i);
#endif
    const bool freeway = c[3].y == 2;
    const bool asphalt = MC3_PROFILE == 4 || freeway;
    const bool kerb = MC3_PROFILE == 6;
    float layer = asphalt ? 0 : (kerb ? 3 : 2);
    float metres = asphalt ? 8 : (kerb ? 3 : 5);
    float3 world = mcGround(i);
    float3 outward = mcUnit(-i.viewPosition);
    float3 face = mcUnit(cross(ddx(i.viewPosition),ddy(i.viewPosition)));
    if (dot(face,outward) < 0) face = -face;
    float3 u = c[0].xyz;
    float3 v = c[1].xyz;
    float2 p = world.xz;
    // A vertical kerbstone side has no horizontal footprint. Use its
    // dominant plane while keeping the same physical grain size.
    if (!asphalt && abs(dot(face,c[2].xyz)) < 0.62) {
        if (abs(dot(face,u)) > abs(dot(face,v))) { u=c[2].xyz; p.x=world.y; }
        else { v=c[2].xyz; p.y=world.y; }
    }

    float damp = mcAggregate(p*.34,427.0);
    float wear = mcAggregate(p*1.52,99.0);
    float2 motion = float2(mcAggregate(p*.071,3913.0),mcAggregate(p*.092,563.0));
    float2 address = p/metres + motion*(asphalt?.18:.012);
    float2 dx = ddx(address), dy = ddy(address);
    float cosine = saturate(dot(face,outward));
    float3 alongPlane = outward - face*cosine;
    float2 tangentView = float2(dot(u,alongPlane),dot(v,alongPlane));
    float depth = freeway ? .0028 : (asphalt ? .0045 : (kerb ? .014 : .008));
    // AGE's clear-weather bank is 0.28. Treat it as dry ground so the
    // wet lobe only builds as enough water collects between the grains.
    float rain = smoothstep(.40,1.0,c[3].x);
    float2 hit = mcPavingHit(address,layer,tangentView,cosine,metres,depth,dx,dy,rain);
    float3 uv = float3(hit,layer);
    float4 field = rockData.SampleGrad(detailWrap,uv,dx,dy);
    float2 n0 = 2*rockNormal.SampleGrad(detailWrap,uv,dx,dy)-1;
    // A second physical scale breaks up visible repetition of the
    // aggregate. Rotate its normal back before combining the gradients.
    float2 b = float2(-p.y,p.x)/metres * 0.384 + float2(.28,.65);
    float2 bx = ddx(b), by = ddy(b);
    b += float2(address.y-hit.y,hit.x-address.x)*.384;
    float4 field2 = rockData.SampleGrad(detailWrap,float3(b,layer),bx,by);
    float2 ns = 2*rockNormal.SampleGrad(detailWrap,float3(b,layer),bx,by)-1;
    float2 slope = n0 + float2(ns.y,-ns.x)*.44;
    // World-space drainage adds broad depressions independently of the
    // grain. Sharp but filtered transitions leave dry islands between pools.
    float2 drainageSpace=p*float2(.24,.43)+motion*1.65;
    float drainage=mcAggregate(drainageSpace,1939)*mcDetailWeight(drainageSpace);
    float dirt=mcAggregate(p*1.15,3271)*mcDetailWeight(p*1.15);
    float depression=field.a*.48+field2.a*.14+damp*.34+drainage*.66+wear*.09;
    float standing=smoothstep(.39-rain*.12,.58-rain*.15,depression);
    // Dampness follows the drainage of the road. Clear nights keep a dry
    // aggregate shoulder, with a thin film in the lower parts of worn lanes.
    float night = c[7].z > .5 ? 1-smoothstep(-.072,.020,c[7].w) : step(.5,c[4].w)*(1-step(1.5,c[4].w));
    float settled=smoothstep(.35,.52,depression+.16*damp)*night;
    float rainFilm=rain*(.24+.19*depression+.82*standing);
    float film=saturate(.018+rainFilm+(asphalt ? .83 : .24)*settled*(1-rain));
    float high = saturate(1.0 - 4.5*max(0,field.g-.48));
    float wet = saturate(film * (.83+.17*high));
    if (kerb) wet *= .48;
    RoadField outp = (RoadField)0;
    float grain = field.r + (field2.r-(asphalt?.47:.51))*.61;
    float rough = field.b + (field2.b-.57)*.32;
    outp.cavity = saturate((.431-field.g)*3.2 + (.384-field2.g)*2.1);
    outp.rough = clamp(lerp(rough*1.06, .105+.048*rough, wet) + .21*outp.cavity, .135, .88);
    outp.tone=clamp(1+(grain-(asphalt?.47:.51))*2.07+wear*.13+damp*.19+dirt*.17,.19,1.88);
    outp.wet = wet;
    outp.worn = saturate(.50+.94*damp+.58*wear);
    if (asphalt) {
        // Fade fine mineral grains before they are smaller than a pixel.
        float2 chips=p*96;
        float2 fines=p*213;
        float aggregate=mcAggregate(chips,813)*mcDetailWeight(chips);
        float binder=mcAggregate(fines,417)*mcDetailWeight(fines);
        outp.tone=lerp(1,outp.tone,.54)*(1+(aggregate*.28+binder*.16)*(1-.68*wet));
        outp.rough=clamp(outp.rough+.082*aggregate*(1-wet),.135,.91);
    }
    outp.stripe = mcLanePaint(i,wear,grain);
    outp.rough = lerp(outp.rough,.59-.28*wet,outp.stripe);
    float amplitude = asphalt ? .96-.41*outp.stripe : 1.04;
    float3 ds = u*slope.x + v*slope.y;
    ds = (ds - face*dot(face,ds))*amplitude;
    // Limit the broader height layer on continuous surfaces so the
    // physically fine grain does not produce metre-wide raised edges.
    float bevel = field.g*(asphalt ? .0035 : .003) +
                  field2.g*(kerb ? .006 : .0025) + damp*.005;
    float3 geometry = mcBumpNormal(i.viewPosition,bevel,outward);
    outp.normal=mcUnit(lerp(face,geometry,.63-.33*wet)+ds*(1-.88*wet));
    return outp;
}
#endif
#endif
