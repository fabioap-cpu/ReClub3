// Intrinsic coordinates are the local horizontal and forward axes of
// the game's triangle. The rasteriser keeps the original pose and depth.
float4 GpsPointerCoverage(float4 paint,float2 unit) {
    float3 edge=float3(.5*(1+unit.y)+unit.x,.5*(1+unit.y)-unit.x,1-unit.y);
    float3 sx=ddx(edge), sy=ddy(edge);
    float3 px=edge*rsqrt(max(sx*sx+sy*sy,1.e-10));
    float d=min(min(px.x,px.y),px.z);
    // Stay inside the original triangle, even on a split-screen viewport.
    paint.a*=smoothstep(0,1.22,d);
    return paint;
}