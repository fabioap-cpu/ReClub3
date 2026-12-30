#include "MaterialMath.hlsli"

// The original alpha atlas owns every branch and leaf silhouette. Use
// procedural texture scale only inside its covered texels.
float3 MC3Material(float3 original,VOut i,float4 t0,float4 t1,float4 t2,float4 t3) {
    float2 uv=i.tc0.xy+texsize[0].zw;
    float3 base=mcBaseMap(t0,t1);
    float chlorophyll=base.g-max(base.r*.93,base.b);
    mcPlantLeaf=smoothstep(.001,.043,chlorophyll);
    float2 vein=uv*float2(81,124);
    float2 bark=uv*float2(141,39);
    float leafGrain=mcAggregate(vein,852)*mcDetailWeight(vein);
    float barkGrain=mcAggregate(bark,9341)*mcDetailWeight(bark);
    float grain=lerp(barkGrain,leafGrain,mcPlantLeaf);
    mcPlantPigment=base*(1+grain*lerp(.44,.31,mcPlantLeaf));
    mcPlantNormal=mcBumpNormal(i.viewPosition,grain*lerp(.008,.016,mcPlantLeaf),mcUnit(-i.viewPosition));
    // Preserve the AGE light gradients before the local light pass.
    return original*(1+.21*grain);
}
