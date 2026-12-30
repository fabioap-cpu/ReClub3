// The same additive batch contains street lamps, coloured signs, signals
// and vehicles. Shade each source using its own tint instead of deleting a
// complete draw. The RGB of a signal is not a switch for the whole batch.
#define main ShadeLampSprite
#include "../pixel/Layers_c9398cd2e38481bc.hlsl"
#undef main

float4 DaylightSprite(VOut i,bool front : SV_IsFrontFace) : SV_Target {

    float power=c[0].x;
    float3 tint=saturate(i.d0.rgb);
    float maxRGB=max(tint.r,max(tint.g,tint.b));
    float minRGB=min(tint.r,min(tint.g,tint.b));
    float saturation=(maxRGB-minRGB)/max(.001,maxRGB);
    // 1 beam, 2 vehicle lens flare, 3 source core, 4 glow around a light.
    float type=c[0].y;
    if (type==1 || type==3 || type==5) {
        float2 uv = i.tc0.xy;
        float3 lamp = tint;
        float opacity;
        if (type==3) {
            // Lens and scatter have different radii. Two smooth lobes give
            // a small visible source without the baked cross of fx_glowstar.
            float2 q = (uv-.5)/.45;
            float radius2 = dot(q,q);
            float edge = 1-smoothstep(.70,1.0,radius2);
            float spread=1-.68*smoothstep(.22,.62,saturation);
            opacity=(.76*exp2(-38*radius2)+.14*spread*exp2(-9*radius2))*edge;
            // Keep the coloured signal and sign instances of this batch.
            power=lerp(power,1,.72*smoothstep(.34,.60,saturation));
        } else if (type==5) {
            // The world strip widens along its length. Fade both ends and
            // the lateral edges to avoid a lit rectangle near the camera.
            float along=saturate(uv.y);
            float across=abs(2*uv.x-1);
            float boundary=1-smoothstep(.42,1.0,across);
            opacity=boundary*smoothstep(0,.15,along)*(1-smoothstep(.28,1,along))*.34;
            lamp*=saturate(tfactor.rgb);
            power*=saturate(tfactor.a);
        } else {
            // Projected AGE cone impostor. Keep its original footprint but
            // use a continuous falloff and a zero gradient at the edge.
            float2 q=(uv-.5)/.45;
            float radius2=dot(q,q);
            opacity=.26*exp2(-3.5*radius2)*(1-smoothstep(.45,1.0,radius2));
        }
        opacity=saturate(opacity*i.d0.a*power);
        alphatest(opacity);
        return float4(lerp(fogcolor.rgb,lamp,saturate(i.fogamt)),opacity);
    }
    float4 value=ShadeLampSprite(i,front);
    float retain=0;
    if (type>=2) {
        float colour=smoothstep(.34,.60,saturation);
        // mcGlow uses B/R=.20, G/R=.20 for tail lights, .30 for braking.
        // Leave the actual brake indication visible throughout the day.
        float3 relative=tint/max(.01,tint.r);
        bool rear=tint.r>.123 && abs(tint.b-.20*tint.r)<.006 &&
                  relative.g>=.16 && relative.g<=.34;
        float brake=smoothstep(.022,.090,relative.g-relative.b);
        if (type==2) retain=rear ? .60*brake : .55*colour;
        else retain=rear ? .58*brake : .72*colour;
    }
    value.a*=lerp(retain,1,power);
    return value;
}
