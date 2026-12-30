MaterialInputs mcReadSurface(VOut i, float3 highlight) {
    MaterialInputs m = (MaterialInputs)0;
    m.t0 = tex0.Sample(smp0, i.tc0.xy + texsize[0].zw);
    float3 diffuse = saturate(m.t0.rgb * i.d0.rgb);
    m.t1 = tex1.Sample(smp1, i.tc1.xy + texsize[1].zw);
    m.t2 = 1;
    float3 tint = saturate(m.t1.rgb * tfactor.rgb);
    float3 composite = saturate(diffuse + tint * saturate(m.t0.a));
    m.colour = saturate(composite + highlight);
    m.opacity = saturate(m.t0.a);
    return m;
}
