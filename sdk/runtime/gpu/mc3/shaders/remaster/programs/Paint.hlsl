// Pigment from the environment, damage/decal layer and reflected clearcoat.
MaterialInputs mcReadSurface(VOut i, float3 highlight) {
    MaterialInputs m;
    m.t0 = tex0.Sample(smp0, mcTargetUV(i.tc0, texsize[0].zw, rtshift[0]));
    m.t1 = tex1.Sample(smp1, mcProjectedUV(i.tc1, texsize[1].zw));
    m.t2 = float4(0,0,0,0);
    m.t3 = float4(0,0,0,1);

    float3 pigment = mcBlendLayer(m.t0.rgb, m.t1.rgb, m.t1.a);
    float3 lit = clamp(pigment * i.d0.rgb * 2, -1, 1);
    float weight = clamp(i.d0.a * 2, -1, 1);
    m.colour = saturate(mcBlendLayer(lit, clamp(m.t2.rgb, -1, 1), weight));
    m.opacity = saturate(clamp(weight, -1, 1));
    return m;
}
