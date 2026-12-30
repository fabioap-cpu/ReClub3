// View-space directions and actual facade planes share the same camera
// transform. Refraction preserves the cabin already composited by the
// transparent draw, while the reflected ray samples the world.
float3 mcShadeCarPane(Surface s, float3 cabin, float3 tint, float3 environment,
                      float3 up, float noV, float day) {
    float pathLength = rsqrt(1.0 - (1.0 - noV * noV) / (1.52 * 1.52));
    // Treat tint as absorption through both panes. Fresnel already
    // removes the light that the two interfaces reflect.
    float3 absorption=lerp(float3(.79,.68,.59),float3(.22,.18,.16),day);
    float3 transmission=exp(-absorption*pathLength);
    transmission *= lerp(.84,1.0,saturate(mcLuma(tint)*2.0));

    float fresnel = mcFresnel(.042, noV);
    float pane = 2.0 * fresnel / (1.0 + fresnel);
    if (dot(up,up)>.5 && facadeCount.x>0) {
        float3 ray = reflect(-s.v,s.n);
        float4 city = mcReflectedFacade(s.p,ray,up,sqrt(.10*.10+s.coatVariance));
        environment = lerp(environment,city.rgb,saturate(city.a*.92));
    }
    // The cockpit is baked for the original dusk lighting. Lift the
    // actual transmitted detail under midday fill, preserving dark trim.
    float3 interior = cabin*(1+1.35*day/(1+12*mcLuma(cabin)));
    if (s.distance<31) {
        float3 direction = reflect(-s.v,s.n);
        float4 hit = mcSceneReflection(s.p+s.n*.045,direction,true,sqrt(.09*.09+s.coatVariance));
        float weight = hit.a*(1-smoothstep(17,31,s.distance));
        environment = lerp(environment,hit.rgb,weight*.76);
    }
    float3 radiance = environment * lerp(.39,.50,day);
    return interior*transmission*(1-pane) + radiance*pane;
}