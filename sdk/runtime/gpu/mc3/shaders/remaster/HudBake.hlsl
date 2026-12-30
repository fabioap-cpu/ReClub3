// Generate each high-resolution atlas once. AGE still chooses the glyphs,
// transformations, current gauge values, race state and map heading.
struct Input { float4 position : SV_Position; float2 uv : TEXCOORD0; };
Texture2D<float4> atlas : register(t0);
SamplerState atlasClamp : register(s0);
cbuffer HudBake : register(b0) {
    uint kind;
    uint scale;
    float2 texels;
};
#include "HudDials.hlsli"
#include "HudMap.hlsli"
#include "HudLettering.hlsli"
#include "HudType.hlsli"
