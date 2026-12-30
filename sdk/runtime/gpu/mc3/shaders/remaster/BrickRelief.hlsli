// UV-aligned relief for reviewed clay and interlocking-paver pages.
bool mcUsesBrickRelief() {
    return c[3].y == 1 || c[3].y == 3;
}

float2 mcBrickUV(VOut i) {
#if defined(MC3_ROAD_LAYERS)
    return mcProjectedUV(i.tc0,texsize[0].zw);
#else
    return i.tc0.xy+texsize[0].zw;
#endif
}

float mcBrickHeight(float2 uv,float lod,float2 texel,float polarity) {
    if (c[3].z > 1.5) return tex3.SampleLevel(detailWrap,uv,lod).r;
    // Identify grout by local contrast so the colour of an entire brick
    // or a stain across it does not determine the height of the tile.
    float centre = mcLuma(tex0.SampleLevel(smp0,uv,lod).rgb);
    float side = mcLuma(tex0.SampleLevel(smp0,uv+float2(1.7*texel.x,0),lod).rgb);
    side += mcLuma(tex0.SampleLevel(smp0,uv-float2(1.7*texel.x,0),lod).rgb);
    side += mcLuma(tex0.SampleLevel(smp0,uv+float2(0,1.7*texel.y),lod).rgb);
    side += mcLuma(tex0.SampleLevel(smp0,uv-float2(0,1.7*texel.y),lod).rgb);
    float joint = smoothstep(.020,.103,polarity*(centre-.25*side));
    return .94-.79*joint;
}

RoadField mcBrickField(VOut i) {
    float2 uv = mcBrickUV(i);
    float3 px = ddx(i.viewPosition), py = ddy(i.viewPosition);
    float2 ux = ddx(uv), uy = ddy(uv);
    float3 view = mcUnit(-i.viewPosition);
    float3 face = mcUnit(cross(px,py));
    face = dot(face,view)<0 ? -face : face;
    float3 x = cross(py,face), y = cross(face,px);
    float det = dot(px,x);
    float inverse = sign(det)/max(abs(det),1e-8);
    float3 gradU = (x*ux.x+y*uy.x)*inverse;
    float3 gradV = (x*ux.y+y*uy.y)*inverse;
    bool baked = c[3].z > 1.5;
    float2 texels = baked ? c[3].ww : max(1,texsize[0].xy);
    float2 texel = rcp(texels);
    float footprint = max(length(ux*texels),length(uy*texels));
    float distance = length(i.viewPosition);
    float patternFootprint = max(length(ux*texsize[0].xy),length(uy*texsize[0].xy));
    float filter = (1-smoothstep(.86,2.25,patternFootprint))*(1-smoothstep(15,35,distance));
    float lod = clamp(log2(max(.7,footprint)),0,baked ? log2(c[3].w) : 5);
    float2 stepUV=texel*max(1,exp2(lod));
    float polarity = c[3].y==3 ? -1 : 1;
    const float depth = c[3].y == 3 ? .022 : .027;
    float2 direction = float2(dot(view,gradU),dot(view,gradV));
    float cosine = saturate(dot(face,view));
    float2 offset = clamp(direction*depth/max(.21,cosine),-.055,.055)*filter;
    float lo = 1, hi = 1;
    if (filter>.001) {
        int samples = (int)lerp(19,10,cosine);
        [loop] for (int step=1;step<=samples;++step) {
            float h = 1-float(step)/samples;
            if (h <= mcBrickHeight(uv+offset*(h-1),lod,texel,polarity)) { lo=h;break; }
            hi=h;
        }
        [unroll] for (int refine=0;refine<3;++refine) {
            float h = .5*(lo+hi);
            if (h <= mcBrickHeight(uv+offset*(h-1),lod,texel,polarity)) lo=h;
            else hi=h;
        }
    }
    float2 hit = uv+offset*(.5*(lo+hi)-1);
    float h = mcBrickHeight(hit,lod,texel,polarity);
    float hu = mcBrickHeight(hit+float2(stepUV.x*.75,0),lod,texel,polarity) -
               mcBrickHeight(hit-float2(stepUV.x*.75,0),lod,texel,polarity);
    float hv = mcBrickHeight(hit+float2(0,stepUV.y*.75),lod,texel,polarity) -
               mcBrickHeight(hit-float2(0,stepUV.y*.75),lod,texel,polarity);
    float3 slope = (gradU*hu/stepUV.x+gradV*hv/stepUV.y)*(depth*filter*.6667);
    float2 metres = mcGround(i).xz;
    float grain = mcAggregate(metres*102.0,629.0)*mcDetailWeight(metres*102.0);
    float rain=smoothstep(.40,1,c[3].x);
    float2 drainageSpace=metres*.61;
    float drainage=mcAggregate(drainageSpace,7982)*mcDetailWeight(drainageSpace);
    float wet=rain*saturate(.31+.55*(1-h)+drainage*.77);
    RoadField outp = (RoadField)0;
    outp.cavity = saturate((.94-h)*1.25);
    outp.rough = lerp(.62+.16*outp.cavity+grain*.07,.30+.2*outp.cavity,wet);
    outp.wet = wet;
    outp.tone = 1+grain*.21;
    if (baked) {
        float4 physical=tex3.SampleGrad(detailWrap,hit,ux,uy);
        outp.cavity=physical.b;
        outp.rough=lerp(physical.g,.30+.23*physical.b,wet);
        outp.tone=1;
    }
    // Trace short rays from the displaced grout toward the sun.
    float3 key=mcUnit(c[0].xyz*c[4].x+c[2].xyz*c[4].y+c[1].xyz*c[4].z);
    float elevation=dot(face,key);
    if (baked && elevation>.13 && c[7].z>.5 && c[7].w>0 && h<.90 && filter>.06) {
        float2 keyUV=float2(dot(gradU,key),dot(gradV,key))*depth/elevation;
        float blocker=0;
        [unroll] for (int i=1;i<=5;++i) {
            float climb=(1-h)*float(i)/5;
            float obstruction=mcBrickHeight(hit+keyUV*climb,lod,texel,polarity)-h-climb;
            blocker=max(blocker,smoothstep(.018,.19,obstruction));
        }
        outp.reliefShadow=blocker*filter*(1-wet*.27);
    }
    outp.normal = mcUnit(face-slope*rsqrt(1+dot(slope,slope)));
    outp.tileUV = hit;
    return outp;
}
