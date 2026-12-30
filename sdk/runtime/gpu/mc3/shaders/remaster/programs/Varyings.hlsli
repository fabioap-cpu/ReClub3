// Shared inputs of the Remaster material programs. Attribute order also
// permits the two standalone pixel passes to keep their existing vertices.
struct VOut {
    float4 pos : SV_Position;
    float4 d0 : COLOR0;
    float4 d1 : COLOR1;
    float4 b0 : COLOR2;
    float4 b1 : COLOR3;
    float4 tc0 : TEXCOORD0;
    float4 tc1 : TEXCOORD1;
    float4 tc2 : TEXCOORD2;
    float4 tc3 : TEXCOORD3;
    float fogamt : TEXCOORD4;
#if defined(MC3_VIEW_POSITION) || defined(MC3_VEHICLE_VIEW)
    float3 viewPosition : TEXCOORD5;
#endif
#if defined(MC3_VEHICLE_VIEW)
    float3 viewNormal : TEXCOORD6;
#endif
#if defined(MC3_TRAFFIC_VIEW)
    float3 trafficPosition : TEXCOORD7;
#endif
};
#include "../../common/Constants.hlsli"
