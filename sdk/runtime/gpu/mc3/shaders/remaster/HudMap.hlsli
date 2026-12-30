// MC3 Remaster. Render once per original level-zero identity. Every coordinate
// in this file is in the source atlas. Camera, heading and the race markers
// remain the game's draw-time transforms. The playback shader uses the same UV.
float4 mcRadarCubic(float4 a,float4 b,float4 c,float4 d,float t) {
    return b+0.5*t*((c-a)+t*((2*a-5*b+4*c-d)+t*(3*(b-c)+d-a)));
}

float4 mcRadarSample(float2 p) {
    return atlas.SampleLevel(atlasClamp,p/texels,0);
}

// Interpolate the painted street chart in the original encoded colour space.
// A bounded reconstruction recovers narrow lines without light overshoot or
// colour from outside the four texels that straddle the sample.
float4 mcRadarChart(float2 p,bool icon) {
    float2 samplePoint=p-0.5;
    int2 cell=int2(floor(samplePoint));
    float2 f=samplePoint-float2(cell);
    float4 row[4];
    float4 lo=1, hi=0;
    [unroll] for (int j=0;j<4;++j) {
        float4 t[4];
        [unroll] for (int k=0;k<4;++k) {
            int2 at=clamp(cell+int2(k-1,j-1),int2(0,0),int2(texels)-1);
            t[k]=atlas.Load(int3(at,0));
        }
        row[j]=mcRadarCubic(t[0],t[1],t[2],t[3],f.x);
        if (j==1 || j==2) {
            lo=min(lo,min(t[1],t[2]));
            hi=max(hi,max(t[1],t[2]));
        }
    }
    float4 v=mcRadarCubic(row[0],row[1],row[2],row[3],f.y);
    float4 around=0.25*(mcRadarSample(p+float2(-0.75,0))+mcRadarSample(p+float2(0.75,0))+
                        mcRadarSample(p+float2(0,-0.75))+mcRadarSample(p+float2(0,0.75)));
    float4 sharpened=clamp(v+0.52*(v-around),lo,hi);
    if (icon) {
        // Preserve the internal detail of the flag and control glyphs.
        sharpened.a=lerp(sharpened.a,smoothstep(0.21,0.79,sharpened.a),
                         0.64*smoothstep(0.25,0.8,hi.a-lo.a));
    } else {
        // The rotating road layer uses destination-alpha blending and rejects
        // zero source alpha. Preserve that boundary even on diagonal roads.
        sharpened.a=mcRadarSample(p).a;
    }
    return sharpened;
}

float mcRadarCircle(float radius,float distanceToCentre) {
    float w=0.62/max(float(scale),1.0);
    return 1.0-smoothstep(radius-w,radius+w,distanceToCentre);
}

// P8 gold and green variants have identical registration. The alpha-only
// pass uses the top disc. Sample the authored opacity falloff inside the rim.
float4 mcRadarDisc(float2 p) {
    float2 centre=float2(192.446,59.555);
    float2 d=p-centre;
    float r=length(d);
    float4 original=mcRadarSample(centre+d*min(1.0,49.5/max(0.001,r)));
    return float4(original.rgb,original.a*mcRadarCircle(51.04,r));
}

// Estimate a local tangent from derivatives of the continuous, sampled
// source. Moving along a road averages BC block boundaries without washing
// out its two edges. Curves and junctions keep their native registration.
float mcRadarY(float3 c) { return dot(c,float3(.25,.5,.25)); }
float mcRadarDifference(float2 p, float2 d) {
    return mcRadarY(mcRadarSample(p+d).rgb-mcRadarSample(p-d).rgb);
}
float4 mcRadarStreets(float2 p) {
    float4 ink=mcRadarChart(p,false);
    float2 grad=float2(mcRadarDifference(p,float2(.83,0)),
                       mcRadarDifference(p,float2(0,.83)));
    float2 diag=float2(mcRadarDifference(p,float2(.68,.68)),
                       mcRadarDifference(p,float2(.68,-.68)));
    grad+=.5*float2(diag.x+diag.y,diag.x-diag.y);
    float mag=length(grad);
    float2 tangent=float2(-grad.y,grad.x)/max(.0001,mag);
    float3 close=mcRadarSample(p+tangent*.57).rgb+mcRadarSample(p-tangent*.57).rgb;
    float3 farPair=mcRadarSample(p+tangent*1.14).rgb+mcRadarSample(p-tangent*1.14).rgb;
    float3 guides=.34*close+.16*farPair;
    float direction=smoothstep(.04,.38,mag);
    float3 filtered=lerp(ink.rgb,guides,.58*direction);
    float y=mcRadarY(filtered);
    float tint=max(abs(filtered.r-filtered.g),abs(filtered.b-filtered.g));
    float monochrome=1-smoothstep(.032,.107,tint);
    // Grey avenues and bright freeways in the four city charts use
    // different painted levels. Reconstruct their contours independently.
    float w=max(.014,.22*mag/float(scale));
    float grey=smoothstep(.347-w,.347+w,y);
    float express=smoothstep(.673-w,.673+w,y);
    float a=lerp(clamp(y,.105,.188),clamp(y,.476,.548),grey);
    float b=lerp(clamp(y,.470,.555),clamp(y,.787,.855),express);
    float target=lerp(a,b,smoothstep(.475,.55,y));
    float coverage=monochrome*direction*smoothstep(.116,.205,y)*(1-smoothstep(.784,.881,y));
    float3 colour=lerp(ink.rgb,filtered+target-y,coverage);
    return float4(saturate(colour),ink.a);
}

float mcRadarBox(float2 p,float2 r) {
    float2 d=abs(p)-r;
    return length(max(d,0))+min(max(d.x,d.y),0);
}

float4 mcRadarBadge(float2 p,float4 bezel) {
    // The north tab is part of the rotating bezel, not the player pointer.
    // The atlas is viewed from the back by the HUD's camera, so the N has
    // a reversed diagonal here. Its colour follows the live P8 palette.
    float2 d=p-float2(194.25,242.6);
    float radius=length(float2(d.x,max(d.y-2.86,0)*1.30));
    float outer=mcRadarCircle(12.05,max(radius,11.45-d.y));
    float inner=mcRadarCircle(9.92,max(radius,10.58-d.y));
    float4 trim=mcRadarSample(float2(194.5,253.5));
    trim.rgb*=lerp(.59,1.07,smoothstep(-9,8,d.x));
    float4 enamel=lerp(mcRadarSample(float2(192.5,244.5)),
                       mcRadarSample(float2(194.5,251.5)),saturate(d.y/10));
    float2 q=p-float2(194.5,247.97);
    float vertical=mcRadarBox(float2(abs(q.x)-4.5,q.y),float2(.91,2.52));
    float slash=max(abs(q.y+.485*q.x)-.84,max(abs(q.x)-4.51,abs(q.y)-2.52));
    float n=mcRadarCircle(0,min(slash,vertical));
    float4 letter=mcRadarSample(float2(189.5,248.5));
    float4 badge=lerp(trim,lerp(enamel,letter,n),inner);
    return lerp(bezel,badge,outer);
}

float4 mcRadarBezel(float2 p) {
    float2 centre=float2(193.237,187.895);
    float2 d=p-centre;
    float r=length(d);
    bool badge=p.y>240 && abs(d.x)<15;
    if (r>61 && !badge) return 0;
    float4 glass=mcRadarSample(centre);
    if (r<49) return glass;
    float2 dir=d/r;
    float4 stripe=lerp(mcRadarSample(float2(245.5,188.5)),mcRadarSample(float2(247.5,188.5)),
                       smoothstep(52.0,53.8,r));
    // The compressed metal ring contains a broad directional reflection.
    // Use its own light and dark palette values continuously around the rim.
    float4 dim=mcRadarSample(float2(193.5,130.5));
    float4 bright=mcRadarSample(float2(171.5,241.5));
    float4 lip=mcRadarSample(float2(138.5,188.5));
    float factor=saturate(.5+dot(dir,float2(-.237,.44)));
    float4 rim=lerp(dim,bright,factor*factor);
    float4 metal=lerp(lip,rim,smoothstep(54.97,56.56,r));
    float highlight=1-smoothstep(.1,1.03,abs(r-57.69));
    metal.rgb+=highlight*(.027+.073*factor);
    metal=lerp(metal,lip*.79,smoothstep(58.40,59.80,r));
    metal.a=lip.a;
    float ri=length(p-float2(193.26,188.22));
    float4 band=lerp(metal,stripe,mcRadarCircle(54.27,ri));
    float4 surface=lerp(band,glass,mcRadarCircle(50.90,ri));
    float4 result=surface*mcRadarCircle(59.83,r);
    return badge ? mcRadarBadge(p,result) : result;
}

float4 BakeMap(Input v):SV_Target {
    const float2 p=v.uv*texels;
    if (kind==40) return mcRadarStreets(p);
    if (kind==41) {
        if (p.x>=136 && p.y<116) return mcRadarDisc(p);
        if (p.x>=130 && p.y>=123) return mcRadarBezel(p);
        if (p.x>=97 && p.x<=129 && p.y>=97 && p.y<=129)
            return float4(1,1,1,mcRadarCircle(3.945,length(p-float2(111.87,110.925))));
        return mcRadarChart(p,true);
    }
    return mcRadarSample(p);
}
