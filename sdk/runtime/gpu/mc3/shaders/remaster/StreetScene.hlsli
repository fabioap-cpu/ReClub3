float3 sceneUp() {
    float3 up = worldY.xyz * float3(1,1,-1);
    return dot(up,up) > 0.5 ? up : float3(0,1,0);
}

// The same radiance distribution seen through the windscreen is reflected
// in the clear coat. The XBE's live rear and side captures still contribute
// nearby traffic and shop fronts, which a distant skydome cannot describe.
float3 mcWorldRay(float3 v) {
    v.z=-v.z;
    return mcUnit(float3(dot(v,worldX.xyz),dot(v,worldY.xyz),dot(v,worldZ.xyz)));
}

float3 mcDayEnvironment(float3 reflected,float3 light,float3 ground,float visibility) {
    float3 ray=mcWorldRay(reflected);
    float3 sun=mcWorldRay(light);
    float3 air=mcAirRadiance(ray,sun,solar.y,skyMap.y,skyMap.x);
    float high=smoothstep(.00,.38,ray.y);
    // Occlusion of the reflected solar disc is local to the body panel.
    // Sky diffuse remains visible even on the side facing away from the sun.
    float lit=1-(1-visibility)*smoothstep(.93,1,dot(ray,sun));
    return lerp(ground*.39,air*lit,high);
}

// Finite solar disc and height-correlated masking for varnish. Keep this
// lobe independent of the broad pigment and local street reflections.
float mcSolarVarnish(float3 n,float3 v,float3 l,float variance) {
    float3 h=mcUnit(v+l);
    float nh=saturate(dot(n,h));
    float nv=saturate(dot(n,v));
    float nl=saturate(dot(n,l));
    float alpha=sqrt(.042*.042+variance);
    float a2=alpha*alpha;
    float denominator=nh*nh*(a2-1)+1;
    float distribution=a2*inversePi/max(.000001,denominator*denominator);
    float masking=.5/max(.001,nv*sqrt(nl*nl*(1-a2)+a2)+nl*sqrt(nv*nv*(1-a2)+a2));
    return distribution*masking*mcFresnel(.045,dot(v,h))*nl;
}

float3 mcDayPaint(Surface s,float3 baked,float3 sky,float3 coatEnvironment,
                  float3 key,float3 bounce,float3 L,float vis,float noV) {
    // Decode the half-range dye while retaining the damage, vinyl and
    // pearlescent layers carried by the original per-car atlas.
    float clean=saturate(s.metal/.21);
    float3 dye=s.albedo*(1+clean*1.69)/(1+clean*1.69*s.albedo);
    float F=mcFresnel(.042,noV);
    float3 base=dye*(bounce*1.14+key*.69)*(1-.91*F);
    float3 flakes=lerp(.095,dye,.84)*(.25+.49*clean);
    float metallic=areaGGX(s.n,s.v,L,.385,.026,.29);
    float varnish=mcSolarVarnish(s.n,s.v,L,s.coatVariance);
    float broadCoat=areaGGX(s.n,s.v,L,.235,.025,.045);
    float3 returnLight=coatEnvironment*F*(.56+.25*clean);
    float glint=varnish/(1+.24*varnish);
    float3 sunlight=sunTint.rgb*vis*(flakes*min(1.7,metallic)+glint*1.72+
                                    min(1.6,broadCoat)*.42);
    // Metallic pigment glows under broad soft illumination, while the
    // dielectric top coat remains neutral and sharp on glancing panels.
    float3 diffuseSky=sky*flakes*(.17+.28*F);
    float3 nearby=baked*(.14+.26*F);
    return base+returnLight+sunlight+diffuseSky+nearby;
}

// A directional source, the sky dome and a warm return from the city.
// Primary shading works on diffuse reflectance before the game's UI.
float3 sceneKey(Surface s, float3 baked, bool transmittingPane, float3 paneTint) {
    if (s.material < 0.5) return baked;
    float3 L = keySource.xyz;
    float3 up = sceneUp();
    float nl = saturate(dot(s.n,L));
    float noV = saturate(dot(s.n,s.v));
    float height = saturate(dot(s.n,up) * 0.5 + 0.5);
    float3 ambient = lerp(float3(0.084,0.067,0.058),float3(0.161,0.189,0.238),height);
    ambient *= clamp(skyTint.rgb/.52,.34,1.43) * lerp(1.42,.84,skyTint.w);
    float3 skylight = sunTint.rgb * lerp(float3(1.1,1.05,1.0),float3(.60,.71,.90),skyTint.w);
    float humidity = smoothstep(.3,1,climate.y);
    skylight *= lerp(1,.58,humidity);
    float vis = mcShadow(keySource.w, s.p, s.n, nl);
    float3 direct = skylight * (vis*nl);
    float day = solar.z;
    // The daylight key is resolved per surface from its actual orientation
    // and light-space depth. Cool sky fills the shadows, the ground bounces
    // warm indirect light back onto sill plates and vertical walls.
    float twilight = solar.x*smoothstep(-.12,.06,solar.y)*(1-smoothstep(.13,.62,solar.y));
    float3 ground = lerp(float3(.19,.156,.121),float3(.22,.172,.137),twilight);
    float3 dome = float3(.32,.43,.57)*skyTint.rgb/.75;
    dome = lerp(dome,max(dome,float3(.17,.195,.23)),twilight*.72);
    // A broad bright horizon gives sun-facing walls indirect light
    // even when a nearby object blocks the direct solar disc.
    float3 horizontalSun=L-up*dot(L,up);
    float facingHorizon=max(0,dot(s.n,mcUnit(horizontalSun)));
    float3 horizonFill=mcSkyTransmittance(max(.04,solar.y),skyMap.y)*
                       float3(.129,.087,.052)*facingHorizon*twilight*(1-.65*humidity);
    float3 irradiance=lerp(ground,dome,height)+horizonFill;
    // Allow a little coloured return into cavities. Apply this only to
    // indirect diffuse light, keeping the direct BRDF and emission intact.
    float occlusion=saturate(s.occlusion);
    float3 colouredReturn=occlusion+(1-occlusion)*occlusion*s.albedo*.52;
    ambient = lerp(ambient,irradiance,day)*colouredReturn*(1-.59*s.contact);
    if ((s.material==4 || s.material==5 || s.material==7 || s.material==11 || s.material==17) &&
        s.distance<110 && facadeCount.x>.5) {
        float3 intoStreet=mcUnit(s.n+up*.22);
        float4 reflectedFill=mcProbeReflection(s.p,intoStreet,up,.73);
        ambient+=reflectedFill.rgb*reflectedFill.a*(1-.75*s.contact)*
                 lerp(.38,.47,day)*(1-smoothstep(75,110,s.distance));
    }
    // The disk can be bright in the sky while its illuminance on the
    // surface stays low. Match the world-space direction used by clouds.
    float3 moon=mcMoonDirection(solar.x>.5 ? solar.y : -.62);
    float3 lunarView=float3(dot(float3(worldX.x,worldY.x,worldZ.x),moon),
                           dot(float3(worldX.y,worldY.y,worldZ.y),moon),
                          -dot(float3(worldX.z,worldY.z,worldZ.z),moon));
    float moonFacing=saturate(dot(s.n,lunarView));
    float lunarNight=skyTint.a*(1-day)*(1-.66*humidity);
    float3 moonBounce=float3(.017,.024,.039)*mcSkyTransmittance(moon.y,skyMap.y)*
                      moonFacing*lunarNight*vis;
    float3 allLight = ambient + direct + moonBounce;
    float3 reflected = reflect(-s.v,s.n);
    float rayHeight = dot(reflected,up);
    float horizon = exp2(-abs(rayHeight)*4.0);
    float3 env = float3(0.038,0.052,0.088) + float3(0.13,0.105,0.079)*horizon;
    float3 openSky = lerp(float3(.65,.75,.86),float3(.091,.278,.56),saturate(rayHeight*1.67));
    openSky = lerp(ground,openSky,smoothstep(-.16,.22,rayHeight));
    // The solar disc uses the BRDF below. Only broad skylight belongs here.
    env = lerp(env,openSky,day);
    float fresnel = mcFresnel(0.035,noV);
    bool road = s.material >= 4 && s.material <= 6;
    bool building = s.material == 7 || s.material == 11;
    bool car = s.material == 1;
    float3 keyLight = s.albedo * (1-s.metal) * allLight;
    if ((car || s.material==2) && day>.001)
        env=lerp(env,mcDayEnvironment(reflected,L,ground,vis),day);
    if (s.material == 2) {
        if (transmittingPane) {
            float solarGlint = min(.8,areaGGX(s.n,s.v,L,sqrt(.11*.11+s.coatVariance),.004,.042));
            return mcShadeCarPane(s,baked,paneTint,env,up,noV,day) +
                   skylight*vis*solarGlint*.15*day;
        }
        float pane=2*fresnel/(1+fresnel);
        float3 transmitted=baked*float3(.93,.975,.98)*(1-pane);
        float3 mirror=env*(pane*.49+.006);
        // Small solar reflection over the cabin. The sky map already
        // contains the sun, so keep the secondary microfacet lobe narrow.
        float gleam=areaGGX(s.n,s.v,L,sqrt(.071*.071+s.coatVariance),.004,.041);
        return lerp(baked+env*fresnel*.31,transmitted+mirror+skylight*vis*min(1.45,gleam)*.19,day);
    }
    if (s.material == 16) {
        // Thin leaf cuticle transmits warm light and scatters it across the
        // back of the crown. Bark remains comparatively opaque and rough.
        float leaf=1-smoothstep(.57,.84,s.rough);
        float wrap=saturate((dot(s.n,L)+.34)/1.34);
        float edgeLight=pow(saturate(dot(-s.v,L)),3)*leaf;
        float3 scatter=s.albedo*skylight*vis*(.47*wrap+.43*edgeLight);
        float3 fill=s.albedo*(ambient+moonBounce)*lerp(1,1.32,leaf);
        return baked*lerp(.54,.18,day)+fill+scatter*lerp(.37,1,day);
    }
    if (s.material == 17) {
        // The atlas supplies body colour and trim. Dark plastics keep a
        // broad weak lobe while painted panels return the local street.
        float pigment=mcLuma(s.albedo);
        float coat=smoothstep(.018,.19,pigment);
        float4 city=mcReflectedFacade(s.p,reflected,up,.36);
        float3 reflectedStreet=lerp(env,city.rgb,city.a*coat);
        float finish=lerp(.49,.24,coat);
        float shine=areaGGX(s.n,s.v,L,sqrt(finish*finish+s.coatVariance),.05,.042);
        float3 paint=s.albedo*(ambient*.84+direct*.75);
        return baked*lerp(.72,.39,day)+paint+reflectedStreet*fresnel*(.20+.57*coat)+
            skylight*vis*min(1.0,shine)*coat*lerp(.19,.62,day);
    }
    if (s.material == 13) {
        // The clipped blades return diffuse skylight on both sides. A
        // narrow forward lobe belongs to the thin cuticle even on dry turf.
        float wrap = saturate((dot(s.n,L)+.34)/1.34);
        float forward = pow(saturate(dot(-s.v,L)),4);
        float3 transmitted = skylight*vis*forward*(.20+.22*wrap);
        float3 leaf = s.albedo*(ambient*lerp(1.14,.47+.41*vis,day)+skylight*vis*wrap*.76+transmitted);
        float sheen = areaGGX(s.n,s.v,L,s.rough,.075,.025);
        float moisture = smoothstep(.3,1,climate.y);
        float edge=saturate(1-dot(s.n,up));
        float grazing=pow(1-saturate(dot(s.n,s.v)),3);
        float3 cuticle=lerp(float3(.22,.28,.12),float3(.46,.51,.26),day)*
                       edge*grazing*s.occlusion*mcLuma(s.albedo);
        return leaf + baked*lerp(.31,.084,day) + cuticle +
               skylight*vis*min(sheen,.19)*(.26+.31*moisture);
    }
    if (road) {
        // Preserve the difference written by skid marks, wet reflections
        // and decals above the base material without relighting the HUD.
        float3 bounce = max(0,baked - s.albedo*0.39);
        // Keep fissures and porous aggregate legible even when the direct
        // sun is nearly vertical. Occlusion only modulates indirect light.
        float cavity=lerp(1,pow(saturate(s.occlusion),1.34),day);
        float3 diffuseRoad=s.albedo*(1-s.metal)*(ambient*cavity+direct+moonBounce);
        float3 roadLight=diffuseRoad*lerp(.55,1.12,day)+
                         baked*lerp(.24,.16,day)+bounce*lerp(.79,.30,day)*cavity;
        float3 reflection = env * fresnel * (1-s.rough) * (1-s.rough);
        float spec = areaGGX(s.n,s.v,L,s.rough,0.050,0.03);
        // Rough dry aggregate returns a broad highlight. Rain gathers
        // in smoother patches, which resolve a stronger solar reflection.
        float film = mcRoadFilm(s.rough);
        // Dry aggregate gives a broad sheen. Rain adds a narrower return
        // aligned to the road plane but still follows its camber and normals.
        float3 filmNormal=mcUnit(lerp(s.n,up,.34*film));
        float wetHighlight=areaGGX(filmNormal,s.v,L,lerp(.36,.19,film),.018,.027);
        float aggregateReturn=spec*lerp(.60,1.56,day);
        float filmReturn=wetHighlight*film*1.57;
        float lobe=aggregateReturn+filmReturn;
        float sunReturn=lobe/(1+lobe*lerp(.79,1.48,twilight));
        float sunPower=smoothstep(-.075,.20,solar.y)*day;
        return roadLight+reflection*(.50+.33*film)+skylight*vis*sunReturn*sunPower;
    }
    if (car) {
        float3 coatEnvironment = env;
        float nearCoat = 1-smoothstep(24,49,s.distance);
        if (nearCoat > .001) {
            float baseRoughness=lerp(.087,.25,saturate((s.rough-.20)*2));
            float clearRoughness=sqrt(baseRoughness*baseRoughness+s.coatVariance);
            float4 viewHit = mcSceneReflection(s.p+s.n*max(.04,s.p.z*.002),reflected,true,clearRoughness);
            if (viewHit.a < .9 && facadeCount.x>0) {
                float4 city = mcReflectedFacade(s.p,reflected,up,clearRoughness);
                coatEnvironment = lerp(env,city.rgb,saturate(city.a*nearCoat*1.14));
            }
            float clarity = 1-smoothstep(.22,.62,s.rough);
            // The same Fresnel coat uses the nearest available incident
            // radiance. Local light highlights remain independent.
            coatEnvironment = lerp(coatEnvironment,viewHit.rgb,viewHit.a*clarity*nearCoat*.82);
        }
        float glint = areaGGX(s.n,s.v,L,sqrt(.18*.18+s.coatVariance),.045,.044);
        float transmission=1-mcFresnel(.042,noV);
        float3 paintedBase=(baked*.72+keyLight*.36)*transmission;
        // Street reflections supply the clear coat. The rough pigment
        // also receives a broad return along the surrounding townscape.
        float3 streetReturn=0;
        if (day<.98 && nearCoat>.01) {
            float3 aboveStreet=mcUnit(lerp(reflected,up,.19));
            float4 district=mcProbeReflection(s.p,aboveStreet,up,.49);
            float horizonWeight=1-smoothstep(.16,.68,dot(reflected,up));
            streetReturn=max(0,district.rgb)*district.a*horizonWeight*nearCoat;
        }
        float3 pearl=lerp(.034,s.albedo,.52)*streetReturn*.76;
        float3 coat=coatEnvironment*(.047+fresnel*1.04)+streetReturn*(.052+.22*fresnel);
        float3 dusk=paintedBase+pearl+coat+skylight*vis*min(glint,1.2)*.65;
        if (day<.001) return dusk;
        return lerp(dusk,mcDayPaint(s,baked,env,coatEnvironment,direct,ambient,L,vis,noV),day);
    }
    if (building) {
        float3 diffuse = s.albedo * (0.51*ambient+0.52*direct);
        float3 emissive = s.emissive;
        float3 prelit = max(0,baked-emissive);
        // Vertical masonry receives warm irradiance from the ground and
        // cool sky on protruding ledges. Keep the two responses directional.
        float side=1-abs(dot(s.n,up));
        float low=saturate(dot(-s.n,up)*.75+.25);
        float3 streetBounce=ground*(.11+.28*low)*side*s.occlusion;
        float3 dayWall=s.albedo*(ambient+direct*.93+streetBounce)*.90+
                       prelit*.12+emissive*.32;
        if (s.metal>.002 && day>.001) {
            // In the facade family reflectance.a records the measured
            // pane coverage. The remainder is frame or unfinished wall.
            float3 cityMirror=mcDayEnvironment(reflected,L,ground,vis);
            float reflectivity=2*fresnel/(1+fresnel);
            float3 glass=s.albedo*(ambient+.14*direct)+cityMirror*reflectivity*.78;
            glass+=baked*.16;
            dayWall=lerp(dayWall,glass,s.metal);
        }
        float3 nightWall=max(baked*.68,prelit*.68+emissive*.83)+diffuse+s.albedo*moonBounce;
        return lerp(nightWall,dayWall,day);
    }
    return baked;
}

float beamEnvelope(float3 delta, float3 dir, float distanceLimit, float width, float height, float3 up) {
    float z = dot(delta,dir);
    if (z <= 0.12 || z >= distanceLimit) return 0;
    float3 right = mcUnit(cross(up,dir));
    float3 y = cross(dir,right);
    float2 radial = float2(dot(delta,right),dot(delta,y));
    float2 q = radial / max(0.01, float2(width,height)*z);
    // Soft elliptical cut-off, with a gentler fall-off near the asphalt.
    float falloff = exp2(-1.9 * dot(q,q)) * (1 - smoothstep(0.73,1.25,dot(q,q)));
    float fade = 1 - smoothstep(0.58,1,z/distanceLimit);
    return falloff * fade * smoothstep(0.9,1.8,z);
}

float3 projectBeam(Surface s, Headlamp beam) {
    if (s.material < 0.5) return 0;
    float3 dir = beam.axisWidth.xyz;
    float3 delta = s.p - beam.centreRange.xyz;
    if (dot(delta,dir) < 0.85) return 0;
    float3 up = sceneUp();
    float narrow = beamEnvelope(delta, dir, beam.centreRange.w, beam.axisWidth.w, beam.tintHeight.w, up);
    float wide = beamEnvelope(delta, beam.spillRange.xyz, beam.spillRange.w, beam.shape.x, beam.shape.y, up);
    if (narrow+wide < .001) return 0;
    float distance2 = max(dot(delta,delta), 1);
    float3 l = -delta * rsqrt(distance2);
    float nl = saturate(dot(s.n,l));
    bool road = s.material >= 4 && s.material <= 6;
    float cosine = road ? max(nl,0.023) : nl;
    if (s.material==13) cosine = saturate((dot(s.n,l)+.21)/1.21);
    if (cosine < .001) return 0;
    float visible = mcShadow(beam.shape.w, s.p, s.n, nl);
    if (beam.shape.w < 0.5)
        visible *= contactVisibility(s.p+s.n*0.025,l,sqrt(distance2));
    float3 tint = lerp(mcLinear(beam.tintHeight.rgb),float3(.88,.94,1),.29);
    float core = narrow * 720 + wide * 115;
    float3 power = tint * (beam.shape.z * core / (distance2 + 5.0)) * visible;
    float3 diffuse = s.albedo * (1-s.metal) * cosine * inversePi;
    float angular = 0.15*rsqrt(distance2);
    float spec = areaGGX(s.n,s.v,l,s.rough,angular,0.04);
    if (s.material==4 && s.rough<.37) {
        float wet=mcRoadFilm(s.rough);
        float3 filmNormal=mcUnit(lerp(s.n,up,.39*wet));
        // The beam illuminates surfaces farther ahead. Its source is also
        // reflected by the local water film, including at a grazing angle.
        float filmReturn=wetGlint(filmNormal,s.v,l,s.rough);
        float finiteEmitter=areaGGX(filmNormal,s.v,l,.17,angular,.0204);
        float aggregate=mcWetAggregate(s.p,s.n,s.v,wet);
        spec += wet*aggregate*(4.15*filmReturn+1.24*finiteEmitter);
    }
    // The projected lobe should illuminate the road and light up blockers
    // without bleaching the rear face of the nearest car.
    if (s.material == 2) diffuse = 0;
    if (s.material == 12) {
        // Reflective plate film returns a narrow cone toward the following
        // vehicle's headlamps. Ink stays dark because the return is tinted.
        float returnCone=smoothstep(.92,.999,saturate(dot(l,s.v)));
        diffuse *= .21+.92*returnCone;
        spec *= .24;
    }
    float gain = road ? 1 : (s.material==13 ? .85 : (s.material==1 ? .18 : .35));
    return power * gain * (diffuse + min(.46,spec)*.75);
}
