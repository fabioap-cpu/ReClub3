// A street fixture is a world-space light, even when its mesh has
// left the camera frustum. The light collector retains verified fixtures
// briefly outside view. Reflect the emitter itself on rough wet surfaces.
float3 mcReflectedFixture(Surface surface, Emitter emitter, float3 normal, float roughness) {
    if (emitter.data.y < 1.5 || solar.w < .001) return 0;
    float3 offset = emitter.positionRange.xyz-surface.p;
    float distance2 = dot(offset,offset);
    float reach = emitter.data.x;
    if (distance2 >= reach*reach || distance2 < .36) return 0;
    float3 light = offset*rsqrt(distance2);
    float alignment = saturate(dot(normal,light));
    if (alignment < .002) return 0;
    float window = saturate(1-distance2/(reach*reach));
    float cone = smoothstep(.16,.76,dot(-light,emitter.axisRadius.xyz));
    float falloff = window*window*cone/(distance2+3.2);
    float angular = .14*rsqrt(distance2);
    float fresnel = areaGGX(normal,surface.v,light,roughness,angular,.0204);
    float intensity = min(1.35, fresnel)*falloff*solar.w*saturate(emitter.energy.w*1.65);
    return bulbTint(emitter)*intensity*94;
}

float3 mcReflectedFixtures(Surface surface, float3 normal, float roughness, uint2 mask) {
    float3 value = 0;
    [loop] while (any(mask)) {
        uint index;
        if (mask.x) {
            index = firstbitlow(mask.x);
            mask.x &= mask.x-1;
        } else {
            index = 32+firstbitlow(mask.y);
            mask.y &= mask.y-1;
        }
        value += mcReflectedFixture(surface,sources[index],normal,roughness);
    }
    return value/(1+.85*mcLuma(value));
}
