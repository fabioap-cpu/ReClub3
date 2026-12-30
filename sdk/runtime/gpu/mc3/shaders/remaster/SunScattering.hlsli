// Integrate single scattering through the volume in front of this
// pixel. The same geometry that shadows the road blocks the sun here.
float mcSunAirTile(uint tile, float3 p) {
    Projector light = matrices[tile];
    float4 slot = atlasBounds[tile];
    if (slot.z < 1) return 1;
    float4 position = float4(p,1);
    float4 clip = float4(dot(position,light.row0),dot(position,light.row1),
                        dot(position,light.row2),dot(position,light.row3));
    if (clip.w <= .001) return 1;
    float3 q = clip.xyz/clip.w;
    float edge = max(abs(q.x),abs(q.y));
    if (edge >= 1 || q.z <= 0 || q.z >= 1) return 1;
    float2 samplePoint = (.5+float2(.5,-.5)*q.xy)*slot.z-.5;
    float2 base = floor(samplePoint);
    float2 f = frac(samplePoint);
    float bias = length(light.row2.xyz)*max(.035,slot.w*.78);
    float visibility = 0;
    [unroll] for (int y=0;y<2;++y) {
        [unroll] for (int x=0;x<2;++x) {
            float2 uv = slot.xy+clamp(base+float2(x,y),0,slot.z-1);
            float z = shadowAtlas.Load(int3(uv,0));
            float weight = (x ? f.x : 1-f.x)*(y ? f.y : 1-f.y);
            visibility += weight*smoothstep(-.00024,.00024,z+bias-q.z);
        }
    }
    return lerp(visibility,1,smoothstep(.95,1,edge));
}

float mcSunAirVisibility(float3 p) {
    if (p.z >= splitEnd.w) return 1;
    uint split = p.z < splitEnd.x ? 0 : p.z < splitEnd.y ? 1 : p.z < splitEnd.z ? 2 : 3;
    float visibility = mcSunAirTile(split == 0 ? 0 : split+5,p);
    if (p.z <= splitBlend[split]) return visibility;
    float next = split < 3 ? mcSunAirTile(split+6,p) : 1;
    return lerp(visibility,next,smoothstep(splitBlend[split],splitEnd[split],p.z));
}

static const float mcSolarAirRange = 116.0;
Texture2D<float4> solarAirMap : register(t5);
Texture2D<float4> froxelAirMap : register(t9);

// The atlas contains contiguous XY slices. Quadratic spacing assigns
// shorter steps to nearby lamps, where a cell covers more of the view.
int mcFroxelCount() {
    return solar.z>.20 ? 32 : 24;
}
float mcFroxelBoundary(int slice) {
    float x=float(slice)/mcFroxelCount();
    return mcSolarAirRange*x*(.20+.80*x);
}

float3 mcMoonView(float3 moon) {
    return float3(dot(float3(worldX.x,worldY.x,worldZ.x),moon),
                  dot(float3(worldX.y,worldY.y,worldZ.y),moon),
                 -dot(float3(worldX.z,worldY.z,worldZ.z),moon));
}

// Integrate the narrow Gaussian over a slice instead of sampling only
// its centre. Otherwise a moving lamp can fall between adjacent slices.
float mcFroxelErf(float x) {
    float q=min(16,x*x);
    return sign(x)*sqrt(saturate(1-exp(-q*(1.27324+.147*q)/(1+.147*q))));
}

float3 mcFroxelStreet(float2 uv,float3 position,float3 raySlope,float halfSlice,float density) {
    if (solar.w<.001) return 0;
    uint2 tile=min(uint2(uv*float2(16,9)),uint2(15,8));
    uint2 active=tiles[tile.y*16+tile.x].xy;
    float3 sum=0;
    [loop] while (any(active)) {
        uint index;
        if (active.x) {
            index=firstbitlow(active.x);
            active.x&=active.x-1;
        } else {
            index=32+firstbitlow(active.y);
            active.y&=active.y-1;
        }
        Emitter lamp=sources[index];
        if (lamp.data.y<1.5) continue;
        float3 axis=lamp.axisRadius.xyz;
        float3 delta=position-lamp.positionRange.xyz;
        float centreAlong=dot(delta,axis);
        float axialRate=dot(raySlope,axis);
        float span=lamp.positionRange.w;
        float begin=-halfSlice,end=halfSlice;
        // Intersect the ray interval with the finite cone before integrating.
        // Clamping only to the whole slice could reject its lit subsection.
        if (abs(axialRate)>.00001) {
            float a=(-.15-centreAlong)/axialRate,b=(span-centreAlong)/axialRate;
            begin=max(begin,min(a,b));
            end=min(end,max(a,b));
        } else if (centreAlong<-.15 || centreAlong>=span) continue;
        if (end<=begin) continue;

        float3 radial=delta-axis*centreAlong;
        float3 radialRate=raySlope-axis*axialRate;
        float radialRate2=dot(radialRate,radialRate);
        float intersection=-dot(radial,radialRate)/max(.000001,radialRate2);
        float closest=clamp(intersection,begin,end);
        float3 at=position+raySlope*closest;
        float along=centreAlong+axialRate*closest;
        float spread=saturate(along/span);
        float radius=.28+spread*lamp.axisRadius.w*.95;
        // Prefilter sub-cell beams using the projected cell footprint. Keep
        // their integrated energy as the filter widens with distance.
        float2 footprint=at.z*abs(rays.xy)/airVolume.zw;
        float variance=dot(footprint,footprint)*.092;
        float filteredRadius=sqrt(radius*radius+variance);
        float energyCompensation=radius*radius/(filteredRadius*filteredRadius);
        radius=filteredRadius;
        float3 closestRadial=radial+radialRate*closest;
        if (dot(closestRadial,closestRadial)>radius*radius*3.10) continue;

        float width=sqrt(radialRate2*2.2)/radius;
        float gaussian;
        if (width*halfSlice<.10) {
            gaussian=exp2(-3.17*dot(closestRadial,closestRadial)/(radius*radius))*(end-begin)/(2*halfSlice);
        } else {
            float3 perpendicular=radial+radialRate*intersection;
            float peak=exp2(-3.17*dot(perpendicular,perpendicular)/(radius*radius));
            float upper=mcFroxelErf(width*(end-intersection));
            float lower=mcFroxelErf(width*(begin-intersection));
            gaussian=peak*(upper-lower)*.443113/(width*halfSlice);
        }
        float shadow=1;
        if (lamp.data.w>1.5) {
            uint slot=uint(clamp(lamp.data.w-2,0,2));
            shadow=lerp(1,mcSunAirTile(slot+1,at),streetShadowFade[slot]);
        }
        // Keep the density sample inside the surviving interval at either
        // cap, even when the peak of the Gaussian lies outside it.
        float sampleAlong=centreAlong+axialRate*lerp(closest,(begin+end)*.5,.20);
        float edge=smoothstep(-.15,.10,sampleAlong)*(1-saturate(sampleAlong/span));
        float cone=gaussian*edge*edge*energyCompensation;
        sum+=bulbTint(lamp)*cone*shadow*saturate(lamp.energy.w*2.35)/max(.5,span);
    }
    return sum*density*(.63+.62*climate.y)*solar.w;
}

float3 mcSolarScattering(float3 ray,float3 up,float day,float weather) {
    float3 sun=mcUnit(keySource.xyz);
    float elevation=dot(sun,up);
    // The ephemeris supplies daylight; the actual light direction
    // determines air mass and the angular spread of the aureole.
    float horizon=1-smoothstep(.12,.55,elevation);
    float alignment=clamp(dot(ray,sun),-1,1);
    // Two aerosol lobes model haze and a distinctly directional shaft.
    // Normalize the Henyey–Greenstein phase by 4pi, and bound the peak
    // over the finite disc so looking at the sun cannot wash out the frame.
    float broad=.118/(1.36-1.20*alignment);
    float g=.84;
    float forward=(1-g*g)*pow(max(.050,1+g*g-2*g*alignment),-1.5)*.07958;
    float phase= .028*(1+alignment*alignment)+broad*.35+forward*.84;
    float overhead=smoothstep(-.025,.082,elevation);
    float3 tint=lerp(float3(1,.87,.71),float3(1,.98,.93),smoothstep(.06,.48,elevation));
    return tint*mcSkyTransmittance(elevation,skyMap.y)*
           (phase*day*overhead*lerp(.0029,.0080,horizon)*(1-.81*weather));
}

float mcSliceSunVisibility(float3 position,float3 slope,float span) {
    if (keySource.w<=.5) return 1;
    // Gauss–Legendre integration resolves a lit gap between two blockers
    // without frame-varying noise or temporal trails in the solar volume.
    float3 offset=slope*(span*.38729833);
    return (5*mcSunAirVisibility(position-offset)+8*mcSunAirVisibility(position)+
            5*mcSunAirVisibility(position+offset))/18;
}

float4 FroxelLighting(ScreenVertex v) : SV_Target {
    const int slice=int(v.position.y/airVolume.w);
    const float2 uv=float2(v.position.x,fmod(v.position.y,airVolume.w))/airVolume.zw;
    float begin=mcFroxelBoundary(slice),end=mcFroxelBoundary(slice+1);
    float z=(begin+end)*.5;
    float3 position=positionAt(uv,z);
    float3 ray=mcUnit(position);
    float3 up=sceneUp();
    float density=mcAirDensity(position,up);
    float3 lighting=mcFroxelStreet(uv,position,position/z,(end-begin)*.5,density);
    float day=solar.x>.5 ? smoothstep(-.115,.11,solar.y) : 1-skyTint.a;
    float elevation=solar.x>.5 ? solar.y : .21;
    float horizon=1-smoothstep(.15,.80,elevation);
    float weather=smoothstep(.40,.98,climate.y);
    float3 sunlight=mcSolarScattering(ray,up,day,weather);
    if (max(sunlight.r,max(sunlight.g,sunlight.b))>.00001)
        lighting+=sunlight*density*mcSliceSunVisibility(position,position/z,end-begin);
    float night=skyTint.a*(1-day);
    if (night>.001) {
        float3 moon=mcMoonDirection(solar.x>.5 ? solar.y : -.62);
        float angle=dot(ray,mcMoonView(moon));
        lighting+=float3(.43,.58,.84)*mcSkyTransmittance(moon.y,skyMap.y)*
                  (mcAtmospherePhase(angle,.47)*density*night*.00073*(1-.64*weather));
    }
    // Use the same extinction for the scatter integral and the surface.
    float daylightExtinction=density*lerp(.00145,.00255,horizon)*(1+.43*weather);
    float extinction=lerp(density*lerp(.009,.013,horizon),daylightExtinction,day);
    return float4(lighting,extinction);
}

float4 mcIntegrateFroxels(float2 uv,float3 ray,float distance) {
    const float2 sliceSize=airVolume.zw;
    const float2 texel=clamp(uv*sliceSize,.5,sliceSize-.5);
    float hitZ=min(mcSolarAirRange,distance*ray.z);
    const float rayScale=rcp(max(.2,ray.z));
    float3 scatter=0;
    float optical=0;
    const int sliceCount=mcFroxelCount();
    [loop] for (int slice=0;slice<sliceCount;++slice) {
        float nearZ=mcFroxelBoundary(slice);
        if (nearZ>=hitZ) break;
        float length=(min(hitZ,mcFroxelBoundary(slice+1))-nearZ)*rayScale;
        float2 at=(texel+float2(0,float(slice)*sliceSize.y))/(sliceSize*float2(1,sliceCount));
        float4 medium=froxelAirMap.SampleLevel(bilinearClamp,at,0);
        float extinction=medium.a*length;
        // Integrate a homogeneous slice using Beer–Lambert attenuation.
        float through=exp(-optical);
        float path=extinction>.001 ? length*(1-exp(-extinction))/extinction : length;
        scatter+=medium.rgb*(through*path);
        optical+=extinction;
    }
    return float4(scatter/(1+.53*max(scatter.r,max(scatter.g,scatter.b))),exp(-optical));
}

float3 mcSunInTheAir(float3 ray,float distance,int steps) {
    float altitude = solar.y;
    float daylight = smoothstep(-.115,.11,altitude);
    if (daylight <= .001 || distance < .5) return 0;
    float horizon = 1-smoothstep(.15,.80,altitude);
    float reach = min(mcSolarAirRange,distance);
    float3 up = sceneUp();
    float cloud = smoothstep(.40,.98,climate.y);
    float3 sunlight = mcSolarScattering(ray,up,daylight,cloud);
    if (max(sunlight.r,max(sunlight.g,sunlight.b))<=.00001) return 0;
    float opticalDepth = 0, integral = 0;
    float stepSize = reach/steps;
    [loop] for (int stepIndex=0; stepIndex<steps; ++stepIndex) {
        float d = (stepIndex+.5)*stepSize;
        float3 position = ray*d;
        float density = mcAirDensity(position,up);
        float extinction = density*lerp(.009,.013,horizon)*stepSize;
        float through = exp(-(opticalDepth+.5*extinction));
        float visibility = keySource.w > .5 ? mcSunAirVisibility(position) : 1;
        integral += through*density*stepSize*visibility;
        opticalDepth += extinction;
    }
    float3 scatter=integral*sunlight;
    return scatter/(1+.53*max(scatter.r,max(scatter.g,scatter.b)));
}

float mcAirDepth(float distance) {
    return log2(1+min(mcSolarAirRange,distance));
}

float4 mcSceneAir(float2 uv,float3 ray,float distance,int steps) {
    if (airVolume.z>=1) return mcIntegrateFroxels(uv,ray,distance);
    float3 scatter = solar.x>.5 ? mcSunInTheAir(ray,distance,steps) : 0;
    if (solar.w <= .001) return float4(scatter,1);
    uint2 tile = min(uint2(uv*float2(16,9)),uint2(15,8));
    uint2 active = tiles[tile.y*16+tile.x].xy;
    float3 lampScatter = 0;
    float3 up = sceneUp();
    [loop] while (any(active)) {
        uint index;
        if (active.x) {
            index = firstbitlow(active.x);
            active.x &= active.x-1;
        } else {
            index = 32+firstbitlow(active.y);
            active.y &= active.y-1;
        }
        Emitter emitter = sources[index];
        if (emitter.data.y < 1.5) continue;
        float haze = streetHaze(emitter,ray,distance,up);
        lampScatter += bulbTint(emitter)*haze*saturate(emitter.energy.w*2.35);
    }
    return float4(scatter+lampScatter*(.62+.67*climate.y)*solar.w,1);
}

float4 SolarVolume(ScreenVertex v) : SV_Target {
    float3 receiver = positionAt(v.uv,sampleDistance(v.uv));
    float distance = max(length(receiver),.001);
    return mcSceneAir(v.uv,receiver/distance,distance,20);
}

float4 mcResolveSceneAir(float2 uv,float3 ray,float distance) {
    if (airVolume.x < 1) return float4(0,0,0,1);
    float z = mcAirDepth(distance);
    float2 at = uv*airVolume.xy-.5;
    float2 fraction = frac(at);
    float2 first = floor(at);
    float4 scatter = 0;
    float confidence = 0;
    [unroll] for (int j=0;j<2;++j) {
        [unroll] for (int i=0;i<2;++i) {
            float2 pixel = clamp(first+float2(i,j),0,airVolume.xy-1);
            float4 sampleValue = solarAirMap.Load(int3(pixel,0));
            float weight = (i ? fraction.x : 1-fraction.x)*(j ? fraction.y : 1-fraction.y);
            const float2 tapUV=(pixel+.5)/airVolume.xy;
            const float tapDistance=length(positionAt(tapUV,sampleDistance(tapUV)));
            weight *= 1-smoothstep(.030,.18,abs(mcAirDepth(tapDistance)-z));
            scatter += sampleValue*weight;
            confidence += weight;
        }
    }
    // A thin foreground silhouette may have no depth-compatible low
    // resolution tap. Trace that edge pixel to its own opaque distance.
    float4 filtered=scatter/max(.001,confidence);
    if (confidence>=.35) return filtered;
    // Fade between paths at partial coverage so a thin foreground edge
    // cannot switch the entire beam between two different integrations.
    float4 traced=mcSceneAir(uv,ray,distance,20);
    return lerp(traced,filtered,smoothstep(.04,.35,confidence));
}
