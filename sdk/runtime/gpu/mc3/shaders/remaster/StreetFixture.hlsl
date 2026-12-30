// The pole, bracket, lens and often a traffic signal share one strip.
// These primitive IDs are valid only after the CPU verifies that strip's
// vertices and UV layout. All non-lens triangles use their original layer.
#define main ShadePost
#include "../pixel/Layers_66f7798ace2786b6.hlsl"
#undef main

#include "FixtureProfiles.hlsli"

float4 StreetFixture(VOut i, uint id : SV_PrimitiveID, bool front : SV_IsFrontFace) : SV_Target {
    uint profile = uint(c[0].x), shape;
    float2 q;
    if (!MC3FixtureUV(profile,id,i.tc0.xy,q,shape)) return ShadePost(i,front);
    // Flat glass cover with a bevel, interior reflector and fine prisms.
    // The local-light pass supplies the unbounded core radiance, direct
    // lighting and scattering. RGB uses the native inverse alpha blend.
    bool panel = shape==1;
    float edge = panel ? max(abs(q.x),abs(q.y)) : length(q);
    // The entire closed glass globe is the emitter on decorative lamps.
    float aperture = shape==2 ? .91 : 1-smoothstep(.72,1.08,edge);
    float prisms = .5+.5*cos(q.x*57.0);
    float aa = saturate(1-10*fwidth(q.x));
    float interior = aperture*(.95+.05*lerp(.5,prisms,aa));
    float3 colour = lerp(float3(.093,.088,.083),float3(1,.859,.66),interior);
    float power=saturate(c[0].y);
    float3 glass=lerp(float3(.29,.32,.35),colour,power);
    glass=lerp(glass,float3(1,.985,.897),power*aperture*.38);
    return float4(lerp(fogcolor.rgb,glass,saturate(i.fogamt)),0.0);
}
