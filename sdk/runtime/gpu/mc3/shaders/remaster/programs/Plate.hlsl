// The D0F2E vertex program outputs opaque d0.a. Preserve its fog, highlight
// gate and original coverage even when an owner changes the plate texture.
MaterialInputs mcReadSurface(VOut i, float3 highlight) {
    MaterialInputs m = (MaterialInputs)0;
    m.t0 = tex0.Sample(smp0, mcProjectedUV(i.tc0, texsize[0].zw));
    m.colour = saturate(saturate(m.t0.rgb * i.d0.rgb * 2.0) + highlight);
    m.opacity = saturate(i.d0.a);
    return m;
}
