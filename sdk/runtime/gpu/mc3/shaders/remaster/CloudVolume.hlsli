// Kilometres in world space. A broad weather field places individual
// cumulus towers, with fine erosion applied through their full depth.
float mcCloudHash(uint n) {
    n ^= n >> 16;
    n *= 0x7feb352du;
    n ^= n >> 15;
    n *= 0x846ca68bu;
    return float((n ^ (n >> 16)) >> 8) * (1.0 / 16777216.0);
}

float mcVolumeNoise(float3 position) {
    int3 cell = int3(floor(position));
    float3 f = frac(position);
    float3 t = f*f*(3-2*f);
    const uint x = 0x9E3779B1u, y = 0x85EBCA77u, z = 0xC2B2AE3Du;
    uint id = uint(cell.x)*x + uint(cell.y)*y + uint(cell.z)*z;
    float low = lerp(lerp(mcCloudHash(id),mcCloudHash(id+x),t.x),
                     lerp(mcCloudHash(id+z),mcCloudHash(id+z+x),t.x),t.z);
    id += y;
    float high = lerp(lerp(mcCloudHash(id),mcCloudHash(id+x),t.x),
                      lerp(mcCloudHash(id+z),mcCloudHash(id+z+x),t.x),t.z);
    return lerp(low, high, t.y);
}

float mcCloudHeight(float3 position) {
    return (position.y + dot(position.xz,position.xz)/816 - 1.18) / 2.15;
}

float mcCloudEnvelope(float3 position, float weather) {
    float altitude = mcCloudHeight(position);
    if (altitude <= 0 || altitude >= 1) return 0;
    float3 p = position + float3(2.9,1.7,-8.6);
    float2 world = position.xz;
    float coastalGap = smoothstep(4.5,9.0,length(world));
    float twilightOpening = 1-smoothstep(.15,1.31,weather);
    if (coastalGap < .002 && twilightOpening > .995) return 0;
    float2 address = p.xz / 4.65;
    int2 cell = int2(floor(address));
    uint seed = uint(cell.x)*0x9E3779B1u + uint(cell.y)*0xC2B2AE3Du;
    float variation = mcCloudHash(seed+73u);
    float clearWeather = 1-smoothstep(.15,1.31,weather);
    if (variation < .70*clearWeather) return 0;
    float2 placement = float2(mcCloudHash(seed+105u),mcCloudHash(seed+211u));
    float2 local = (frac(address)-lerp(.42,.58,placement))*2;
    float spin = mcCloudHash(seed+313u)*6.2831853;
    float2 axis = float2(cos(spin),sin(spin));
    float2 side = float2(-axis.y,axis.x);
    float2 q = float2(dot(local,axis),dot(local,side));

    // Small shear-stretched banks, with locally raised billows. Keep the
    // horizon broad and open through the clear coastal weather bank.
    float scale = lerp(.76,1.02,variation);
    float cloudBase = lerp(.28,.48,placement.y);
    float halfHeight = lerp(.11,.22,variation);
    float3 head = float3(q/(float2(.60,.34)*scale), (altitude-cloudBase)/halfHeight);
    float3 lobe = float3((q-float2(.225,.065))/(float2(.38,.24)*scale),
                         (altitude-cloudBase-.045)/(.70*halfHeight));
    float3 flank = float3((q+float2(.245,.077))/(float2(.32,.23)*scale),
                          (altitude-cloudBase+.035)/(.79*halfHeight));
    float body = 1-min(dot(head,head),min(dot(lobe,lobe),dot(flank,flank)));
    float2 rim = abs(frac(address)-.5);
    float footprint = 1-smoothstep(.454,.499,max(rim.x,rim.y));
    float base = smoothstep(.015,.22,altitude);
    float rain = smoothstep(.44,1.65,weather);
    if (body < -.19 && rain < .002) return 0;
    float folds = mcVolumeNoise(p*float3(2.68,2.1,2.68));
    float brokenEdge = mcVolumeNoise(p*float3(5.25,4.0,5.25)+11.3);
    float cumulus = max(0,body+(folds-.53)*.92+(brokenEdge-.50)*.29)*base*footprint;
    cumulus *= lerp(coastalGap,1,1-clearWeather)*1.24;
    float deck = mcVolumeNoise(p*float3(.62,.54,.62));
    float stratus = max(0,deck-.37)*base*(1-smoothstep(.32,.76,altitude))*.59;
    return cumulus+stratus*rain;
}

float mcCloudShell(float height, float rayUp, float altitude) {
    float c = (altitude-height)*(816+altitude+height);
    float b = (408+height)*rayUp;
    return c/(sqrt(max(0,b*b+c))+b);
}

float3 mcVolumeSky(float3 direction, float3 origin, float3 sun,
                   float elevation, float weather, float city, float rayOffset) {
    float3 background = mcAirRadiance(direction,sun,elevation,weather,city,false);
    if (direction.y < .009) return background;
    origin.xz = mcCloudTurn(origin.xz,city);
    direction.xz = mcCloudTurn(direction.xz,city);
    sun.xz = mcCloudTurn(sun.xz,city);
    float height = clamp(origin.y,-.25,.95);
    origin.y = height;
    float begin = mcCloudShell(height,direction.y,1.18);
    float end = min(42,mcCloudShell(height,direction.y,3.33));
    if (end <= begin) return background;

    float daylight = smoothstep(-.19,.4,elevation);
    float sunset = smoothstep(-.26,-.04,elevation)*(1-smoothstep(.04,.40,elevation));
    float rain = saturate(weather-1);
    float sunPower = smoothstep(-.09,.10,elevation);
    float3 sunColour=lerp(float3(1.09,.57,.34),float3(1.17,1.13,1.07),smoothstep(-.03,.44,elevation));
    sunColour*=mcSkyTransmittance(max(.015,elevation),weather);
    float night = 1-smoothstep(-.215,-.075,elevation);
    float3 moon=mcMoonDirection(elevation);
    moon.xz=mcCloudTurn(moon.xz,city);
    float lunarPhase=pow(saturate(dot(direction,moon)),14)*night*(1-.65*rain);
    float3 lunarCloud=float3(.024,.033,.052)*mcSkyTransmittance(moon.y,weather);
    float3 skyFill = lerp(float3(.015,.018,.030),float3(.295,.374,.48),daylight);
    skyFill += sunset*float3(.115,.055,.045);
    float3 twilightBounce = sunset*float3(.042,.020,.008);
    float alignment = saturate(dot(direction,sun));
    float phase = .52 + .69*pow(alignment,6) + .37*pow(alignment,22);
    // Keep scattered light and remaining transmission separately so thick
    // clouds obscure the sun while wisps retain a bright silver lining.
    float3 radiance = 0;
    float transmission = 1;
    const int steps = int(clamp(ceil((end-begin)/.18),30,74));
    float stepLength = (end-begin)/steps;
    [loop] for (int stepIndex=0; stepIndex<steps; ++stepIndex) {
        float distance = begin+(stepIndex+rayOffset)*stepLength;
        float3 position = origin+direction*distance;
        float density = mcCloudEnvelope(position,weather);
        [branch] if (density > .018) {
            float erosion = mcVolumeNoise(position*5.6+17.1);
            float detail = mcVolumeNoise(position*13.8-8.9);
            density = max(0,density-(1-erosion)*.22-(1-detail)*.07);
            float opacity = 1-exp2(-density*stepLength*(7.1+3.0*rain));
            float sunDepth = mcCloudEnvelope(position+sun*.22,weather)*.24
                           + mcCloudEnvelope(position+sun*.58,weather)*.48
                           + mcCloudEnvelope(position+sun*1.13,weather)*.65;
            float sunTransmission = exp2(-sunDepth*4.6);
            float cloudHeight = saturate(mcCloudHeight(position));
            float ambient = lerp(.63,1.31,cloudHeight);
            float3 scatter = skyFill*ambient*(1-.37*rain) + twilightBounce*(1-.57*ambient);
            float distanceKm = length(position.xz);
            float cityVisibility = 1/(1+.075*distanceKm*distanceKm);
            float illuminatedBase = exp2(-3.2*cloudHeight-density*.28);
            scatter = lerp(scatter,mcNightCloudLight(city,illuminatedBase,cityVisibility),night);
            scatter += lunarCloud*lunarPhase*
                       lerp(.20,1,cloudHeight)*exp2(-1.55*density);
            scatter += sunColour*phase*sunPower*(1-.67*rain)*
                       (sunTransmission*.84+.135*exp2(-sunDepth*1.32));
            radiance += transmission*opacity*scatter;
            transmission *= 1-opacity;
            if (transmission < .012) break;
        }
    }
    float visibility = smoothstep(.010,.108,direction.y);
    return lerp(background, radiance+background*transmission, visibility);
}
