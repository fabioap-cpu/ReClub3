// The same two-layer mesh draws the black stroke and then each driver's
// colour. The HUD supplies its WVP and tint, including rotations and scale.
#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"
#include "../common/ReversedDepth.hlsli"
#include "../common/Textures.hlsli"
#include "GpsPointerShape.hlsli"

struct GpsVertex {
    float4 position : ATTR0;
    float4 colour : ATTR3;
    float4 uv0 : ATTR9;
};
struct GpsOutput {
    float4 pos : SV_Position;
    float4 tint : COLOR0;
    float2 unit : TEXCOORD0;
};

GpsOutput GpsPointerVertex(GpsVertex i) {
    GpsOutput outputVertex;
    float4 modelPosition=float4(i.position.xyz,1);
    precise float4 clipPosition=mul(modelPosition,wvp);
#include "../common/WorldPosition.hlsli"
    outputVertex.tint=saturate(i.colour)*tfactor;
    outputVertex.unit=i.position.xz/float2(.7,1.1);
    return outputVertex;
}

float4 GpsPointer(GpsOutput i) : SV_Target {
    return GpsPointerCoverage(i.tint,i.unit);
}

// The golden navigation indicator is a separate, opaque 3D strip. Keep the
// title's face lighting and palette, including dark recesses and the bright
// rim. Reconstruct the satin sweep from the source's centre and two sides
// instead of stretching a row of sixteen quantised texels across a facet.
float4 GpsArrow(VOut i) : SV_Target {
    float2 uv=i.tc0.xy+texsize[0].zw;
    float4 material=tex0.Sample(smp0,uv);
    float3 lit=saturate(i.d0.rgb);
    float3 body=saturate(material.rgb*lit);
    float band=smoothstep(.170,.239,uv.y)*(1-smoothstep(.491,.577,uv.y));
    float3 middle=tex0.SampleLevel(smp0,float2(.53125,.40625),0).rgb;
    float3 side=tex0.SampleLevel(smp0,float2(.03125,.40625),0).rgb;
    float t=saturate(abs(uv.x-.53125)*2);
    float3 sweep=lerp(middle,side,smoothstep(0,1,t));
    float3 gold=lerp(body,saturate(lit*sweep),band);
    // Warm polished bevel. Fine highlights fade when a facet gets too small.
    float fade=saturate(1-4*fwidth(uv.x));
    float streak=1-smoothstep(.018,.19,abs(uv.x-.307));
    float edge=smoothstep(.63,.79,material.r);
    float brightness=saturate(dot(lit,float3(.3,.6,.1)));
    float3 reflection=float3(1,.83,.44)*(.085*fade*streak*band+.11*edge)*brightness;
    float3 colour=saturate(gold*1.075+reflection);
    if (misc.w!=0) colour=saturate(colour+i.d1.rgb);
    return float4(lerp(fogcolor.rgb,colour,saturate(i.fogamt)),saturate(i.d0.a*material.a));
}
