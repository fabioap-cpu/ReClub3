// Roads, building facades and the sky can share sampling while having
// different light response and different vertex requirements.
MaterialInputs mcReadSurface(VOut i, float3 highlight) {
    MaterialInputs m = (MaterialInputs)0;
    m.t0 = tex0.Sample(smp0, i.tc0.xy + texsize[0].zw);
    m.t1 = 1;
    float4 diffuse = float4(saturate(i.d0.rgb * m.t0.rgb), saturate(i.d0.a * m.t0.a));
    float4 lit = float4(saturate(diffuse.rgb * tfactor.rgb), saturate(diffuse.a * tfactor.a));
    m.colour = saturate(lit.rgb + highlight);
    m.opacity = lit.a;
    return m;
}
