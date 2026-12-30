#include "../common/Interface.hlsli"
#include "../common/Constants.hlsli"

#include "../common/VertexMath.hlsli"
struct VIn {
    float4 position : ATTR0;
    float4 colour : ATTR3;
    float4 uv0 : ATTR9;
};
#include "../common/ReversedDepth.hlsli"
VOut main(VIn i) {
    VOut outputVertex;
    float4 modelPosition = float4(i.position.xyz, 1);
    precise float4 clipPosition = mul(modelPosition, wvp);
    float3 viewPosition = mul(modelPosition, wv).xyz;
    float3 viewNormal = mul(float4(float4(0, 0, 0, 0).xyz, 0), wvn).xyz;
    float4 diffuseMaterial = i.colour, specularMaterial = mat[2], ambientMaterial = mat[1], emission = mat[3];
    float3 ambientLight = 0, diffuseLight = 0, specularLight = 0;
    float3 eye = -normalize(viewPosition);
    {
        float3 lightDirection;
        float attenuation = 1;
        lightDirection = -normalize(lt[4].xyz);
        ambientLight += attenuation * lt[2].rgb;
        float cosine = dot(viewNormal, lightDirection);
        diffuseLight += attenuation * lt[0].rgb * max(cosine, 0);
    }
    {
        float3 lightDirection;
        float attenuation = 1;
        lightDirection = -normalize(lt[11].xyz);
        ambientLight += attenuation * lt[9].rgb;
        float cosine = dot(viewNormal, lightDirection);
        diffuseLight += attenuation * lt[7].rgb * max(cosine, 0);
    }
    {
        float3 lightDirection;
        float attenuation = 1;
        lightDirection = -normalize(lt[18].xyz);
        ambientLight += attenuation * lt[16].rgb;
        float cosine = dot(viewNormal, lightDirection);
        diffuseLight += attenuation * lt[14].rgb * max(cosine, 0);
    }
    {
        float4 projected = mul(float4(i.uv0.xy, 1, 0), tm[0]);
        outputVertex.tc0 = float4(projected.xy, 0, 1);
    }

#include "../common/WorldPosition.hlsli"

    outputVertex.d0 = saturate(float4(emission.rgb + ambientMaterial.rgb * (amb.rgb + ambientLight) + diffuseMaterial.rgb * diffuseLight, diffuseMaterial.a));
    outputVertex.d1 = float4(0, 0, 0, 0);
    outputVertex.b0 = outputVertex.d0;
    outputVertex.b1 = outputVertex.d1;
    outputVertex.tc1 = float4(0, 0, 0, 1);
    outputVertex.tc2 = float4(0, 0, 0, 1);
    outputVertex.tc3 = float4(0, 0, 0, 1);
    outputVertex.fogamt = fogfactor(abs(clipPosition.z));
    return outputVertex;
}
