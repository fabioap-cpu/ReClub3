// Emission from finite street fixtures. The closest point on the camera
// ray determines the apparent size, including a subpixel minimum for a
// distant lens. Test depth at the lens and integrate the air only up to the
// nearest visible surface. No halo or cone texture participates.
float3 mcLampEmission(Emitter light, float3 tint, float3 ray, float endOfRay) {
    float3 position = light.positionRange.xyz;
    float t = dot(position, ray);
    float intensity = saturate(light.energy.w*2.35);
    // The shared half-resolution atmosphere owns street scattering.
    float3 air = airVolume.x<1 ? tint*streetHaze(light,ray,endOfRay,sceneUp())*(.62+.67*climate.y) : 0;
    // A fixture can cross the camera near plane while its beam remains
    // in the frame and can still be integrated against scene depth.
    if (t <= .01 || position.z <= .01) return intensity*air;
    float3 offset = position - ray*t;
    float3 right=mcUnit(cross(ray,abs(ray.y)<.96 ? float3(0,1,0) : float3(1,0,0)));
    float3 verticalRay=cross(right,ray);
    float2 xy=float2(dot(offset,right),dot(offset,verticalRay));
    // The projected centre can move across one pole or railing texel
    // between frames. Filter visibility across the finite lens footprint.
    float spacing = max(.085,position.z*abs(rays.x)*size.z);
    float3 horizontal = float3(spacing,0,0);
    float3 vertical = float3(0,spacing*.7,0);
    float visibility = .40*emitterVisible(position,.46) +
        .15*(emitterVisible(position-horizontal,.46)+emitterVisible(position+horizontal,.46)+
             emitterVisible(position-vertical,.46)+emitterVisible(position+vertical,.46));
    float sourceGate = visibility*smoothstep(.01,.26,position.z)*
                       smoothstep(-.75,-.10,endOfRay-t);
    float facing = smoothstep(-.1,.38,dot(-ray,light.axisRadius.xyz));
    float pixelSpan = max(.008, t*abs(rays.x)*size.z);
    float halfWidth = max(.30,pixelSpan*.61);
    float halfHeight = max(.071,pixelSpan*.56);
    float2 uv = xy/float2(halfWidth,halfHeight);
    float core = exp2(-2.01*dot(uv,uv)) * (.42+.58*facing);
    float apparent = min(1.0, .13/max(pixelSpan,.01));
    float d2 = dot(offset,offset);
    float inner = exp2(-d2 / (.071 + .000037*t*t));
    float outer = exp2(-d2 / (.64 + .00018*t*t));
    // The thin optical penumbra follows the lamp's apparent solid angle.
    float falloff = rcp(1+.0017*t*t);
    float3 bulb = lerp(tint,1,.41)*core*3.1*apparent;
    float3 scatter = tint*(inner*.30+outer*.065)*sqrt(falloff);
    // The verified lens is already present in the opaque scene. A
    // retained source uses an analytic core only when its mesh is absent.
    float lensCoverage=(light.data.y<2.5 || light.data.y>4.5) ? .72 : 0;
    return intensity*(air+sourceGate*(bulb*lensCoverage+scatter));
}

// Street-light pools use the same physical position as the lens. With a
// grazing view on wet asphalt a rough micro-surface returns a longer lobe
// along the street than across it.
float mcRoadFilm(float rough) {
    return 1-smoothstep(.19,.37,rough);
}

// Fine aggregate modulates an existing reflection only. Estimate the
// footprint of the pixel on the road and taper detail before it aliases.
float mcWetAggregate(float3 p,float3 n,float3 v,float wet) {
    float footprint=max(abs(rays.x)*size.z,abs(rays.y)*size.w)*p.z/
                    max(.12,abs(dot(n,v)));
    float fade=(1-smoothstep(.018,.056,footprint))*wet;
    if (fade<.001) return 1;

    float4 position=float4(p.xy,-p.z,1);
    float2 world=float2(dot(position,worldX),dot(position,worldZ));
    float2 grain=world*24;
    float wave=sin(dot(grain,float2(4.21,-1.37))+1.1*sin(grain.y*2.52));
    float crossed=sin(dot(grain,float2(.91,3.54))+.7*sin(grain.x*1.77));
    return 1+fade*.29*wave*crossed;
}

float wetGlint(float3 n, float3 v, float3 l, float rough) {
    float3 up = sceneUp();
    if (dot(n,up)<.54 || rough>.65) return 0;
    float3 right = mcUnit(cross(v,up));
    float3 forward = mcUnit(cross(up,right));
    float3 flat = mcUnit(lerp(n,up,.52));
    float3 h = mcUnit(l+v);
    float3 d = h-flat;
    float2 q = float2(dot(d,right),dot(d,forward));
    float width = .038 + .19*rough*rough;
    float length = .155 + .54*rough*rough;
    float2 slope = q / float2(width,length);
    float F = mcFresnel(.026,dot(v,h));
    float stain = exp2(-1.3*dot(slope,slope)) * saturate(1.1 - rough*1.52);
    return stain * F * .083 / max(.035,width*length);
}
