// A transparent texel on the vinyl sheet contributes neither colour
// nor depth. Preserve the lighting and coverage of all visible decals.
#define main SampleVinyl
#include "../pixel/Layers_3fbc3b199e7efd50.hlsl"
#undef main

float4 PaintDecal(VOut i,bool front : SV_IsFrontFace) : SV_Target {
    float4 ink=SampleVinyl(i,front);
    clip(ink.a-.5/255.0);
    return ink;
}
