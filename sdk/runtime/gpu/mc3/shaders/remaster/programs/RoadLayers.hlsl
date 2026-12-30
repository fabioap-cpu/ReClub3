// The projected detail texture affects colour only. Coverage comes from
// the base road layer and the diffuse vertex alpha at the hit point.
MaterialInputs mcReadSurface(VOut i, float3 highlight) {
    MaterialInputs m;
    m.t0 = tex0.Sample(smp0, mcProjectedUV(i.tc0, texsize[0].zw));
    m.t1 = tex1.Sample(smp1, mcProjectedUV(i.tc1, texsize[1].zw));
    m.t2 = float4(0,0,0,1);
    m.t3 = float4(0,0,0,1);

    float3 base = clamp(m.t0.rgb * i.d0.rgb, -1, 1);
    float3 detail = clamp(m.t1.rgb * i.d0.rgb, -1, 1);
    float weight = clamp(m.t1.a * i.d0.a, -1, 1);
    m.colour = saturate(mcBlendLayer(base, detail, weight));
    m.opacity = saturate(clamp(m.t0.a * i.d0.a, -1, 1));
    return m;
}
