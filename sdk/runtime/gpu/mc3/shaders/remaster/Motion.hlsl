// Depth-aware finite shutter. Velocity and light come from this frame,
// so camera cuts and disocclusions cannot leave a previous image behind.
struct ScreenVertex { float4 position : SV_Position; float2 uv : TEXCOORD0; };
struct Mapping { float4 x, y, z; };
struct VehicleMotion { float4 centre, right, rear, up; Mapping prior; };
cbuffer Exposure : register(b0) {
    float4 cameraRay, projectionZ, priorRay;
    float4 exposure;  // image size, shutter/frame duration, max span in pixels
    Mapping camera;
    uint4 carTiles[36];
    VehicleMotion vehicle[12];
};

Texture2D<float4> radiance : register(t0);
Texture2D<float4> vectors : register(t1);
Texture2D<float> depthMap : register(t2);
Texture2D<float4> materials : register(t3);
SamplerState linearClamp : register(s0);
SamplerState pointClamp : register(s1);

float3 previousView(float3 p,Mapping m) {
    return float3(dot(m.x,float4(p,1)),dot(m.y,float4(p,1)),dot(m.z,float4(p,1)));
}

// Each vehicle is matched by its rigid pose and dimensions in world space.
// Skin, lights and tyre surfaces can share a pose. Exclude road and pavement
// in the bounding volume, including the shadow directly below each car.
float4 Velocity(ScreenVertex v) : SV_Target {
    const float raw = depthMap.SampleLevel(pointClamp,v.uv,0);
    const float z = min(projectionZ.x/max(raw+projectionZ.y,.000001),8192);
    float3 p = float3(v.uv*cameraRay.xy + cameraRay.zw,1)*z;
    float3 old = previousView(p,camera);
    float4 geom = materials.SampleLevel(pointClamp,v.uv,0);
    uint material = abs(geom.w-raw)<max(.0000002,.0016*raw) ? uint(floor(geom.z)) : 0u;
    bool car = (material>=1 && material<=3) || material==12;
    bool moving = false;
    [branch] if (z<155 && (car || material==0)) {
        uint2 tile=min(uint2(v.uv*float2(16,9)),uint2(15,8));
        uint bits=carTiles[tile.y*4u+(tile.x>>2u)][tile.x&3u];
        [loop] while (bits) {
            uint index=firstbitlow(bits);
            bits&=bits-1;
            VehicleMotion obj=vehicle[index];
            float3 q=p-obj.centre.xyz;
            float altitude=dot(obj.up.xyz,q);
            float extension = car?.25:.07;
            if (altitude<(car?-.035:.037) || altitude>2.75 ||
                abs(dot(q,obj.right.xyz))>obj.centre.w+extension ||
                abs(dot(q,obj.rear.xyz))>obj.right.w+extension) continue;
            old=previousView(p,obj.prior);
            moving=true;
            break;
        }
    }
    // Preserve untracked vehicle pixels rather than treating a passing car
    // as stationary architecture. Respect off-centre and changing FOV.
    if ((car && !moving) || old.z<=.12) return float4(0,0,z,car?1:0);
    float2 priorUV=(old.xy/old.z-priorRay.zw)/priorRay.xy;
    float2 pixels=(v.uv-priorUV)*exposure.xy*exposure.z;
    // Keep detail on nearby geometry made from individual grass blades.
    // Far ground still uses the normal camera shutter.
    if (material==13) pixels*=lerp(.51,1,smoothstep(8,21,z));
    float magnitude=length(pixels);
    float span=moving ? exposure.w*.73 : exposure.w;
    // A soft maximum is less distracting on drive-bys than a hard clamp.
    pixels *= smoothstep(.36,1.28,magnitude)*rsqrt(1+dot(pixels,pixels)/(span*span));
    return float4(pixels,z,moving?1.0:0.0);
}

// Integrate HDR samples across a symmetric shutter. Depth, projected
// velocity and object membership reject taps beyond a silhouette. This is
// independent of the bloom/streak intensity and runs before any HUD glyph.
float4 Shutter(ScreenVertex v) : SV_Target {
    float4 centre=radiance.SampleLevel(pointClamp,v.uv,0);
    float4 vel=vectors.SampleLevel(pointClamp,v.uv,0);
    float speed=length(vel.xy);
    [branch] if (speed<.44) return centre;
    const int taps=min(12,max(2,int(ceil(.53*speed))));
    float3 sum=centre.rgb;
    float weight=1;
    float2 delta=vel.xy/exposure.xy;
    float depthSlope=1/max(.12,vel.z);
    [loop] for (int j=1; j<=taps; ++j) {
        float t=float(j)/(float(taps)+.41);
        float envelope=1.0-.65*t*t*t;
        [unroll] for (int direction=-1; direction<=1; direction+=2) {
            float2 uv=v.uv+delta*(.5*direction*t);
            float4 sampleMotion=vectors.SampleLevel(pointClamp,uv,0);
            float error=abs(sampleMotion.z-vel.z)*depthSlope;
            float compatible=1-smoothstep(.04,.18,error);
            float mismatch=length(sampleMotion.xy-vel.xy);
            compatible*=1-smoothstep(.12*speed+1.35,.72*speed+3.1,mismatch);
            compatible*=1-.995*abs(vel.a-sampleMotion.a);
            float amount=compatible*envelope;
            float3 lit=radiance.SampleLevel(linearClamp,uv,0).rgb;
            sum+=lit*amount;
            weight+=amount;
        }
    }
    return float4(sum/weight,centre.a);
}
