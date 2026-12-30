// Both the skydome and the vehicle/building reflection lobes sample the
// same optical columns. Rotate the hemisphere into the city's cloud bank.
Texture2D<float4> mcOpticalColumns : register(t6);
SamplerState mcSkySampler : register(s4);

float2 mcCloudTurn(float2 v,float city) {
    // Multiples of 90 degrees keep the optical path and derivatives exact.
    return city<.5 ? v : city<1.5 ? float2(v.y,-v.x) :
           city<2.5 ? -v : float2(-v.y,v.x);
}
float2 mcCloudUV(float3 world) {
    return .5+.496*world.xz/(1+abs(world.y));
}
// Upper ambient is weak in deep night. Upward urban light is attenuated
// by distance and primarily lifts cloud bases, with the local lamp tint.
float3 mcNightCloudLight(float city, float baseExposure, float urbanVisibility) {
    float3 upperAmbient = float3(.0032,.0042,.0074);
    float3 urbanLight = lerp(float3(.018,.009,.004),float3(.010,.010,.016),saturate(city/3));
    return upperAmbient + urbanLight*saturate(baseExposure)*saturate(urbanVisibility);
}

// World-space orbit for the game's 24-hour cycle. The gibbous phase is
// fixed for this weather setup. Disk radius is .265 degrees.
float3 mcMoonDirection(float sunAltitude) {
    float arc=saturate(-sunAltitude);
    return mcUnit(float3(.97,.17+.14*arc,-.28+.07*arc));
}

float mcMoonBasin(float2 p,float2 centre,float radius) {
    float2 q=(p-centre)/radius;
    return exp2(-1.72*dot(q,q));
}

// A shared atmospheric column for both celestial sources. The added
// aerosol term is nearly neutral and is stronger in damp conditions.
float3 mcSkyTransmittance(float elevation,float weather) {
    float altitude=saturate(elevation);
    float airMass=rcp(.12+.88*altitude);
    float3 optical=float3(.034,.051,.080)+saturate(weather*.5)*.032;
    return exp(-airMass*optical);
}

float mcAtmospherePhase(float angle,float anisotropy) {
    float mie=(1-anisotropy*anisotropy)*
              pow(max(.1,1+anisotropy*anisotropy-2*anisotropy*angle),-1.5);
    return .075*(1+angle*angle)+.112*mie;
}

float3 mcMoonRadiance(float3 direction,float elevation,float weather) {
    float night=1-smoothstep(-.17,-.045,elevation);
    if (night<.001 || direction.y<0) return 0;
    float3 moon=mcMoonDirection(elevation);
    float alignment=dot(direction,moon);
    if (alignment<.988) return 0;
    float3 transmission=mcSkyTransmittance(moon.y,weather);
    float haze=(.0032+.004*weather)*exp2(-(1-alignment)*2200);
    float3 radiance=float3(.64,.77,1.0)*haze;
    if (alignment>.999987) {
        float3 east=mcUnit(cross(float3(0,1,0),moon));
        float3 north=cross(moon,east);
        float2 p=float2(dot(direction,east),dot(direction,north))/.004625;
        float radius2=dot(p,p);
        float edge=1-smoothstep(.72,1.20,radius2);
        float3 normal=float3(p,sqrt(saturate(1-radius2)));
        float incidence=saturate(dot(normal,float3(.49,.12,.864)));
        float phase=incidence/max(.27,incidence+normal.z);
        float basins=.42*mcMoonBasin(p,float2(-.37,.32),.39)+
                     .48*mcMoonBasin(p,float2(.25,.37),.42)+
                     .36*mcMoonBasin(p,float2(.47,.02),.32)+
                     .25*mcMoonBasin(p,float2(-.49,-.18),.28);
        float crater=mcMoonBasin(p,float2(-.22,-.51),.052);
        float streak=.5+.5*sin(p.x*64+p.y*49+2*sin(p.y*79));
        float terrain=saturate(.91-.66*basins+.14*crater+.034*streak);
        float3 lunar=float3(1,.966,.896)*terrain*phase*4.05;
        radiance+=lunar*edge;
    }
    return radiance*transmission*night;
}

float3 mcAirRadiance(float3 direction,float3 key,float elevation,float weather,float city,bool opticalClouds) {
    float daylight=smoothstep(-.19,.40,elevation);
    float twilight=smoothstep(-.26,-.04,elevation)*(1-smoothstep(.025,.61,elevation));
    float highSun=smoothstep(-.08,.04,elevation);
    float overcast=saturate(weather*.64), rain=saturate(weather-1);
    float towards=saturate(dot(direction,key));
    float h=max(0,direction.y);
    float phase=pow(towards,7);
    float3 horizon=lerp(float3(.018,.014,.025),float3(.45,.61,.794),daylight);
    float3 zenith=lerp(float3(.003,.005,.014),float3(.024,.121,.349),daylight);
    float3 mist=lerp(float3(.014,.019,.036),float3(.30,.39,.49),daylight);
    zenith=lerp(zenith,mist,.75*overcast);
    horizon=lerp(horizon,mist,.55*overcast);
    float3 sunsetHorizon = lerp(float3(.35,.25,.24),float3(.74,.49,.30),
                                smoothstep(.20,1,phase));
    horizon=lerp(horizon,sunsetHorizon,twilight*(1-.41*overcast));
    zenith+=twilight*float3(.053,.056,.073);
    float3 sky=lerp(horizon,zenith,1-exp2(-6.5*h));
    float3 sun=lerp(float3(1,.61,.34),float3(1,.955,.850),smoothstep(-.012,.38,elevation));
    float angle=max(0,1-towards);
    float3 direct=sun*mcSkyTransmittance(max(.015,elevation),weather);
    float3 beam=lerp(float3(.054,.066,.099),direct,highSun)*(1-.93*overcast)*(1-.48*rain);
    float disc=1-smoothstep(.000027,.000065,angle);
    float halo=.026*exp2(-47*angle)+.21*exp2(-625*angle);
    sky+=beam*(halo+disc*1.72)+horizon*(.09*exp2(-12*h)+.036*phase);
    sky+=mcMoonRadiance(direction,elevation,weather);

    if (!opticalClouds) return sky;

    float3 ray=direction, lightDir=key;
    ray.xz=mcCloudTurn(ray.xz,city);
    lightDir.xz=mcCloudTurn(lightDir.xz,city);
    float2 uv=mcCloudUV(ray);
    float4 sheet=mcOpticalColumns.SampleLevel(mcSkySampler,uv,0);
    float mass=max(0,sheet.x);
    float3 slope=sheet.yzw;
    float3 sideways=lightDir-ray*towards;
    float3 nearRay=mcUnit(ray+.047*sideways);
    float3 farRay=mcUnit(ray+.125*sideways);
    float nearMass=mcOpticalColumns.SampleLevel(mcSkySampler,mcCloudUV(nearRay),0).x;
    float farMass=mcOpticalColumns.SampleLevel(mcSkySampler,mcCloudUV(farRay),0).x;
    float shadow=exp2(-(.71*nearMass+.29*farMass)*4.3);
    float sunward=saturate(dot(slope,lightDir)*.66+.39);
    float ambient=saturate(.38+.31*slope.y+.31*exp2(-2*mass));
    float rim=exp2(-mass*5.5)*(.24+.75*phase);
    float3 cloud=lerp(float3(.012,.014,.025),float3(.199,.276,.402),daylight);
    cloud*=.55+.72*ambient;
    cloud+=twilight*float3(.152,.069,.061)*(.58+.42*ambient);
    cloud+=beam*(.045+.72*sunward*(.26+.74*shadow)+.46*rim+.21*phase*shadow);
    // Warm forward-scattering fringes, cooler bases, deep rain clouds.
    cloud+=beam*highSun*(.12+.26*shadow)*saturate(.56+slope.y);
    cloud=lerp(cloud,mist,.13+.18*overcast);
    cloud*=1-.56*rain;
    float alpha=1-exp2(-mass*(8.4+4*rain));
    float veil=overcast*(.36+.44*rain);
    float3 layer=lerp(sky,cloud,alpha);
    float3 stratus=mist*(.73+.33*shadow+.14*ambient)*(1-.27*rain);
    layer=lerp(layer,stratus,veil*(1-.36*alpha));
    float night = 1-smoothstep(-.215,-.075,elevation);
    float3 darkCloud = mcNightCloudLight(city,.72,exp2(-h*4));
    layer = lerp(layer,lerp(sky,darkCloud,alpha),night);
    float fade=smoothstep(.013,.19,h);
    return lerp(horizon,layer,fade)+beam*disc*(1-fade)*(1-.96*alpha);
}

float3 mcAirRadiance(float3 direction,float3 key,float elevation,float weather,float city) {
    return mcAirRadiance(direction,key,elevation,weather,city,true);
}

// Compress the bright fringe into the title's UNORM colour attachment.
// The reflection pass receives the original linear radiance instead.
float3 mcSkyDisplay(float3 sky) {
    float value=max(sky.r,max(sky.g,sky.b));
    float tail=max(0,value-.60);
    return mcEncoded(max(0,sky)*min(1,(.60+tail/(1+tail*2.52))/max(.0001,value)));
}
