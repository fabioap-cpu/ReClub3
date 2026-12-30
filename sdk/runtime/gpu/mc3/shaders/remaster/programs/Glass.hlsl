// Keep the pane texture and the original blend coverage. The legacy
// screen-projected reflection is replaced in the scene lighting pass.
MaterialInputs mcReadSurface(VOut i, float3 highlight) {
    MaterialInputs m;
    m.t0 = tex0.Sample(smp0, mcProjectedUV(i.tc0, texsize[0].zw));
    m.t1 = float4(0,0,0,0);
    m.t2 = float4(0,0,0,1);
    m.t3 = float4(0,0,0,1);
    m.colour = saturate(m.t0.rgb * pc[0].rgb * i.d0.rgb * 2.0);
    m.opacity = saturate(clamp(m.t0.a * pc[0].a, -1, 1));
    return m;
}
