// Traffic uses INV_SRC_ALPHA/SRC_ALPHA. Keep the title's fade factor.
MaterialInputs mcReadSurface(VOut i, float3 highlight) {
    MaterialInputs m = (MaterialInputs)0;
    m.t0 = tex0.Sample(smp0, mcProjectedUV(i.tc0, texsize[0].zw));
    m.t1 = 1;
    float3 lit = saturate(m.t0.rgb * i.d0.rgb * 2);
    float3 tinted = saturate(lit * tfactor.rgb);
    m.opacity = saturate(tfactor.a);
    m.colour = saturate(tinted + highlight);
    return m;
}
