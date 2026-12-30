// Dedicated road reflections. Hardware Z decreases with distance.
#include "Lighting.hlsl"

Texture2D<float2> coarseDepth : register(t5);
Texture2D<float2> middleDepth : register(t7);
Texture2D<float4> fineDepth : register(t8);
cbuffer ReflectionFrame : register(b1) {
    float4 cameraConstants[4];
    float4 currentX,currentZ,currentY;
    float4 previousX,previousZ,previousY;
    float4 previousRays;
    float4 historyState; // extent, validity, frame index
};

bool inside(float2 uv) { return all(uv>0) && all(uv<1); }

uint family(float raw,float4 surface) {
    return raw>0 && abs(raw-surface.w)<max(.0000002,.0016*raw) ?
           uint(floor(surface.z)) : 0u;
}

float2 ReflectionDepthBase(ScreenVertex v) : SV_Target {
    int2 base=int2(v.position.xy)*2;
    float2 interval=float2(0,1);
    [unroll] for (int y=0;y<2;++y) {
        [unroll] for (int x=0;x<2;++x) {
            int2 at=min(base+int2(x,y),int2(size.xy)-1);
            float z=depthBuffer.Load(int3(at,0));
            interval=float2(max(interval.x,z),min(interval.y,z));
        }
    }
    return interval;
}

// The same reduction builds each following level. The source extent is
// odd at some resolutions, so the final cell includes the partial block.
float2 ReflectionDepthReduce(ScreenVertex v) : SV_Target {
    uint w,h;
    fineDepth.GetDimensions(w,h);
    int2 base=int2(v.position.xy)*2;
    float2 interval=float2(0,1);
    [unroll] for (int y=0;y<2;++y) {
        [unroll] for (int x=0;x<2;++x) {
            int2 at=min(base+int2(x,y),int2(w,h)-1);
            float2 z=fineDepth.Load(int3(at,0)).xy;
            interval=float2(max(interval.x,z.x),min(interval.y,z.y));
        }
    }
    return interval;
}

float nearestDepth(int2 cell,int level) {
    if (level==3) return coarseDepth.Load(int3(cell,0)).x;
    if (level==2) return middleDepth.Load(int3(cell,0)).x;
    if (level==1) return fineDepth.Load(int3(cell,0)).x;
    return depthBuffer.Load(int3(cell,0));
}

float3 worldPoint(float3 p) {
    float4 age=float4(p.xy,-p.z,1);
    return float3(dot(age,currentX),dot(age,currentY),dot(age,currentZ));
}
float3 previousPoint(float3 world) {
    float3 delta=world-float3(previousX.w,previousY.w,previousZ.w);
    return (delta.x*previousX.xyz+delta.y*previousY.xyz+delta.z*previousZ.xyz)*float3(1,1,-1);
}

float4 traceSpecular(float3 origin,float3 direction) {
    if (origin.z<=depth.z) return 0;
    float distance=direction.z<-.001 ? min(92,(origin.z-depth.z-.05)/-direction.z) : 92;
    if (distance<.28) return 0;
    float3 end=origin+direction*distance;
    float2 first=imageAt(origin), delta=imageAt(end)-first;
    float2 pixelDelta=delta*size.xy;
    float stepBias=.06/max(1,max(abs(pixelDelta.x),abs(pixelDelta.y)));
    if (!inside(first) || max(abs(pixelDelta.x),abs(pixelDelta.y))<1) return 0;
    // Inverse Z is linear along the projected segment. Traverse tile
    // boundaries in projected space and descend only across possible hits.
    float inverseFirst=rcp(origin.z), inverseEnd=rcp(end.z);
    float t=stepBias;
    int level=3;
    [loop] for (int i=0;i<80 && t<1;++i) {
        float2 uv=first+t*delta;
        if (!inside(uv)) break;
        float stride=float(1<<level);
        int2 cell=int2(floor(uv*size.xy/stride));
        float2 boundary=(float2(cell)+step(0,pixelDelta))*stride*size.zw;
        float2 dt=float2(abs(delta.x)>.000001 ? (boundary.x-uv.x)/delta.x : 2,
                         abs(delta.y)>.000001 ? (boundary.y-uv.y)/delta.y : 2);
        float next=min(1,t+max(stepBias,min(dt.x,dt.y)));
        float front=nearestDepth(cell,level);
        float za=rcp(lerp(inverseFirst,inverseEnd,t));
        float zb=rcp(lerp(inverseFirst,inverseEnd,next));
        if (front>0 && max(za,zb)>=viewZ(front)-.025) {
            if (level>0) { --level; continue; }
            float z=viewZ(front);
            float separation=min(abs(z-za),abs(z-zb));
            if ((z-za)*(z-zb)<=0) separation=0;
            uint kind=family(front,attributes.Load(int3(cell,0)));
            if (kind!=0 && kind!=4 && kind!=5 && kind!=6 && kind!=8 && kind!=14 &&
                separation<.16+.006*z) {
                float2 hit=(float2(cell)+.5)*size.zw;
                float2 edge=min(hit,1-hit);
                float trust=smoothstep(.002,.07,min(edge.x,edge.y))*
                            (1-smoothstep(.10,.16+.006*z,separation));
                if (kind<=3 || kind==12 || kind==17) trust=-trust;
                return float4(max(0,colour.Load(int3(cell,0)).rgb),trust);
            }
        }
        t=next+stepBias;
        level=min(3,level+1);
    }
    return 0;
}

float hashReflection(float2 uv) {
    return frac(52.9829189*frac(dot(uv,float2(.06711056,.00583715))));
}

float4 ReflectionTrace(ScreenVertex v) : SV_Target {
    float raw=depthBuffer.SampleLevel(nearestClamp,v.uv,0);
    float4 field=attributes.SampleLevel(nearestClamp,v.uv,0);
    if (family(raw,field)!=4) return 0;
    float rough=frac(field.z);
    float z=viewZ(raw);
    if (rough>=.37 || z>=83) return 0;

    float sightFade=1-smoothstep(48,83,z);
    float3 p=positionAt(v.uv,z);
    float3 up=currentY.xyz*float3(1,1,-1);
    float3 normal=mcUnit(lerp(unpackNormal(field.xy),up,.56));
    if (dot(normal,up)<.58) return 0;
    float3 view=mcUnit(-p);
    float phase=historyState.w;
    float2 samplePoint=frac(float2(hashReflection(v.position.xy),
                                   hashReflection(v.position.yx+19.7))+
                            phase*float2(.75487767,.56984029));
    float radial=min(.105,rough*rough*.83*sqrt(samplePoint.y/max(.12,1-samplePoint.y)));
    float3 tangent=mcUnit(cross(normal,abs(normal.z)<.92 ? float3(0,0,1) : float3(1,0,0)));
    float3 bitangent=cross(normal,tangent);
    float angle=6.2831853*samplePoint.x;
    float3 microNormal=mcUnit(normal+radial*(cos(angle)*tangent+sin(angle)*bitangent));
    float3 ray=reflect(-view,microNormal);
    if (dot(ray,up)<.014) return 0;
    float4 hit=traceSpecular(p+normal*max(.052,z*.0018),ray);
    hit.a*=sightFade*(1-smoothstep(.20,.37,rough));
    return hit;
}

float4 ReflectionTemporal(ScreenVertex v) : SV_Target {
    float4 current=colour.SampleLevel(nearestClamp,v.uv,0);
    if (abs(current.a)<.001) return 0;
    float z=viewZ(depthBuffer.SampleLevel(nearestClamp,v.uv,0));
    // Vehicle hits can move independently of the receiving road. Use the
    // current hit while its reflected motion has no reliable reprojection.
    if (historyState.z<.5 || current.a<0) return float4(current.rgb,current.a<0 ? -z : z);
    float3 old=previousPoint(worldPoint(positionAt(v.uv,z)));
    if (old.z<=.12) return float4(current.rgb,z);
    float2 prior=(old.xy/old.z-previousRays.zw)/previousRays.xy;
    if (!inside(prior)) return float4(current.rgb,z);
    float4 history=glow.SampleLevel(nearestClamp,prior,0);
    if (history.a<=0 || abs(history.a-old.z)>.10+.014*old.z) return float4(current.rgb,z);

    float3 lo=current.rgb, hi=current.rgb;
    float3 normal=unpackNormal(attributes.SampleLevel(nearestClamp,v.uv,0).xy);
    const float2 offsets[4]={float2(1,0),float2(-1,0),float2(0,1),float2(0,-1)};
    [unroll] for (int i=0;i<4;++i) {
        float2 uv=v.uv+offsets[i]/historyState.xy;
        if (!inside(uv)) continue;
        float d=depthBuffer.SampleLevel(nearestClamp,uv,0);
        float4 field=attributes.SampleLevel(nearestClamp,uv,0);
        if (family(d,field)!=4 || abs(viewZ(d)-z)>.15+.036*z ||
            dot(normal,unpackNormal(field.xy))<.82) continue;
        float4 tap=colour.SampleLevel(nearestClamp,uv,0);
        if (tap.a<=0) continue;
        lo=min(lo,tap.rgb);
        hi=max(hi,tap.rgb);
    }
    float3 margin=.013+.12*(hi-lo);
    float3 clipped=clamp(history.rgb,lo-margin,hi+margin);
    float change=length(history.rgb-clipped);
    float keep=.81*(1-smoothstep(.03,.24,change));
    return float4(lerp(current.rgb,clipped,keep),z);
}

float4 ReflectionComposite(ScreenVertex v) : SV_Target {
    float4 base=colour.SampleLevel(nearestClamp,v.uv,0);
    float raw=depthBuffer.SampleLevel(nearestClamp,v.uv,0);
    float4 field=attributes.SampleLevel(nearestClamp,v.uv,0);
    if (family(raw,field)!=4 || frac(field.z)>=.37) return base;
    float z=viewZ(raw);
    float2 at=v.uv*historyState.xy-.5;
    float2 blend=frac(at);
    float3 normal=unpackNormal(field.xy);
    float3 reflection=0;
    float confidence=0;
    [unroll] for (int y=0;y<2;++y) {
        [unroll] for (int x=0;x<2;++x) {
            float2 pixel=clamp(floor(at)+float2(x,y),0,historyState.xy-1);
            float2 uv=(pixel+.5)/historyState.xy;
            float4 sampleHit=glow.Load(int3(pixel,0));
            float trust=abs(fineDepth.Load(int3(pixel,0)).a);
            float d=depthBuffer.SampleLevel(nearestClamp,uv,0);
            float4 a=attributes.SampleLevel(nearestClamp,uv,0);
            if (family(d,a)!=4) continue;
            float weight=(x ? blend.x : 1-blend.x)*(y ? blend.y : 1-blend.y)*trust;
            weight*=(1-smoothstep(.06+.01*z,.20+.04*z,abs(abs(sampleHit.a)-z)))*
                    smoothstep(.70,.93,dot(normal,unpackNormal(a.xy)));
            reflection+=sampleHit.rgb*weight;
            confidence+=weight;
        }
    }
    float3 view=mcUnit(-positionAt(v.uv,z));
    float grazing=pow(1-saturate(dot(view,normal)),5);
    float fresnel=.022+.978*grazing;
    float3 returnLight=reflection/(1+.38*max(reflection.r,max(reflection.g,reflection.b)));
    return float4(base.rgb+returnLight*(.52*fresnel),base.a);
}
