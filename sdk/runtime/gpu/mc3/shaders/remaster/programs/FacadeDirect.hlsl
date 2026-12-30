MaterialInputs mcReadSurface(VOut i, float3 highlight) {
    MaterialInputs m = (MaterialInputs)0;
    m.t0 = tex0.Sample(smp0, i.tc0.xy + texsize[0].zw);
    m.colour = saturate(saturate(m.t0.rgb * i.d0.rgb) + highlight);
    m.opacity = saturate(m.t0.a * i.d0.a);
    return m;
}
