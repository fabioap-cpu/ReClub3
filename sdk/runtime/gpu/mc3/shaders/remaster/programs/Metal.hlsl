MaterialInputs mcReadSurface(VOut i, float3 highlight) {
    MaterialInputs m = (MaterialInputs)0;
    m.t0 = tex0.Sample(smp0, mcTargetUV(i.tc0, texsize[0].zw, rtshift[0]));
    m.t1 = 1;
    float3 lit = saturate(m.t0.rgb * i.d0.rgb * 2);
    m.colour = saturate(saturate(lit * tfactor.rgb) + highlight);
    m.opacity = saturate(saturate(m.t0.a * i.d0.a) * tfactor.a);
    return m;
}
