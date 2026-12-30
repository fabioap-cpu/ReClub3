// The C++ image census in StreetFinishes.h selects the wall construction.
// No screen-space placement. Opening bounds, the plaster and reflected
// light are tied to the same triangles that supply the shading normal.
#if defined(MC3_GBUFFER) && defined(MC3_VIEW_POSITION) && (MC3_PROFILE == 7 || MC3_PROFILE == 11)
#define MC3_WALL 1
struct WallSample {
    float3 pigment;
    float3 normal;
    float glazing, roughness;
    float3 radiance;
    float coverage;
};
static WallSample mcWall;

float mcRect(float2 p, float2 size, float2 aa) {
    float2 w=saturate(.5+(size-abs(p))/aa);
    return w.x*w.y;
}
float mcWindowSeed(float2 address) {
    uint2 v=asuint(int2(floor(address)));
    uint z=(v.x*0x85ebca77u)^(v.y*0xc2b2ae3du);
    z=(z^(z>>16))*0x7feb352du;
    z=(z^(z>>15))*0x846ca68bu;
    return float((z^(z>>16))>>8)/16777216.;
}

// The upper and lower courses in the AGE mesh use opposing V directions.
// Recess the frame and blinds along the sightline and project the sill
// and cooling unit out over the surrounding masonry.
void mcHotel(inout WallSample wall, VOut i,float2 uv,bool upper) {
    float2 st=float2(uv.x,upper?uv.y:2-uv.y);
    float2 px=max(.0002,fwidth(st));
    float3 pos=i.viewPosition;
    float3 eye=mcUnit(-pos);
    float3 vertical=c[2].xyz;
    float3 right=mcUnit(cross(vertical,wall.normal));
    float2 stepIn=float2(dot(right,eye),-dot(vertical,eye))/max(.24,dot(eye,wall.normal));
    stepIn.x*=sign(dot(ddx(pos)*ddx(uv.x)+ddy(pos)*ddy(uv.x),right));
    // Stagger every other course and filter the mortar when individual
    // courses cover less than a pixel.
    float2 pitch=float2(15,35);
    float2 unit=st*pitch;
    unit.x+=frac(floor(unit.y)*.5);
    float2 joint=abs(frac(unit)-.5);
    float stone=mcRect(joint,float2(.482,.452),max(.01,pitch*px));
    float gain=1-smoothstep(.72,1.52,px.y*pitch.y);
    float tone=mcWindowSeed(unit)-.5;
    float soil=mcAggregate(st*2.7,3411.);
    float oxide=mcAggregate(st*5.7,821.);
    float edge=lerp(.87,stone,gain);
    float3 terra=float3(.132,.049,.029)*(.96+.29*soil+.15*oxide);
    terra+=gain*tone*float3(.074,.029,.017);
    float3 grout=float3(.19,.132,.096)*(.86+.4*soil);
    float3 masonry=lerp(grout,terra,edge);
    float2 modules=float2(st.x*1.72+.5,st.y);
    float2 aa=px*float2(1.72,1);
    float2 cell=floor(modules);
    float2 centre=frac(modules)-float2(.5,.505);
    float shade=mcWindowSeed(cell+19.5);
    float weather=mcWindowSeed(cell+27.);
    float2 inset=centre-stepIn*float2(.062,.044);
    float opening=mcRect(centre,float2(.237,.215),aa);
    float trim=mcRect(centre,float2(.26,.237),aa);
    float window=mcRect(inset,float2(.211,.194),aa)*opening;
    float2 pane=inset+float2(0,.01);
    float top=mcRect(pane+float2(0,.101),float2(.185,.080),aa);
    float lower=mcRect(pane-float2(0,.105),float2(.185,.089),aa);
    float glazing=saturate(top+lower)*window;
    float2 blind=inset-stepIn*.031;
    float slats=1-smoothstep(.6,1.25,aa.y*24);
    float venetian=lerp(.62,smoothstep(.18,.37,frac(blind.y*24)),slats);
    float curtain=saturate(.5+(.21-.34*shade-blind.y)/aa.y);
    float3 room=lerp(float3(.009,.013,.019),float3(.049,.051,.056),shade);
    room*=lerp(1,1.05+venetian,curtain*.69);
    float lamp=step(.73,weather)*smoothstep(.17,.55,shade);
    float3 windowGlow=float3(.265,.147,.072)*lamp*(.25+.75*curtain)*(.73+.27*venetian);
    float ledge=mcRect(centre-float2(0,.237),float2(.273,.026),aa);
    float overhang=mcRect(centre-float2(.024,.298),float2(.25,.044),aa);
    float3 base=masonry*(1-.46*overhang)*(.66+.34*smoothstep(.01,.21,st.y));
    base=lerp(base,float3(.21,.173,.129),trim);
    base=lerp(base,float3(.017,.014,.013),opening);
    base=lerp(base,float3(.119,.111,.094),window);
    base=lerp(base,room,glazing);
    base=lerp(base,float3(.28,.244,.193),ledge);
    // Air-conditioning cabinets sit below selected sills. The punched
    // vents fade into a single dark grille in the distant mip footprint.
    float2 ac=centre-float2(-.024,.282)+stepIn*float2(.066,.043);
    float box=mcRect(ac,float2(.172,.092),aa)*step(.40,weather);
    float grate=mcRect(ac+float2(.027,0),float2(.106,.066),aa);
    float fin=lerp(.54,smoothstep(.18,.42,frac(ac.x*42)),1-smoothstep(.3,1,aa.x*42));
    float dial=mcRect(ac-float2(.124,.016),float2(.013,.029),aa);
    float3 cabinet=float3(.35,.344,.302)*(1-.32*smoothstep(-.075,.07,ac.y));
    cabinet=lerp(cabinet,float3(.031,.035,.037)+.11*fin,grate);
    base=lerp(base,cabinet*(1-.52*dial),box);
    float relief=.008*edge+.004*tone*gain-.022*window+.034*ledge+.062*box;
    wall.pigment=base;
    wall.glazing=glazing*(1-box);
    wall.normal=mcBumpNormal(pos,relief,eye);
    wall.roughness=lerp(.84-.31*box,.19,wall.glazing);
    wall.coverage=1;
    wall.radiance=windowGlow*wall.glazing;
}

// Secondary finishes reuse the authored shop signs and window masks.
// This includes the two blind panels and the narrow office bay on the
// opposite side of the road. Only vertical faces receive these treatments.
WallSample mcWallField(VOut i,float3 original) {
    WallSample result;
    result.pigment=original;
    result.radiance=0;
    result.coverage=0;
    result.glazing=0;
    result.roughness=MC3_PROFILE==7?.65:.78;
    float3 pos=i.viewPosition;
    float3 eye=mcUnit(-pos);
    float3 plane=mcUnit(cross(ddx(pos),ddy(pos)));
    if(dot(plane,eye)<0)plane=-plane;
    result.normal=plane;
    float2 uv=i.tc0.xy/i.tc0.w;
    float finish=c[8].x;
    bool valid=dot(c[2].xyz,c[2].xyz)>.95;
    float vertical=1-smoothstep(.04,.21,abs(dot(plane,c[2].xyz)));
    [branch] if(finish>=2 && finish<=3) {
        mcHotel(result,i,uv,finish==2);
    } else if (finish==4) {
        float4 p=float4(pos,1);
        float3 w=float3(dot(p,c[0]),dot(p,c[2]),dot(p,c[1]));
        float2 wall=float2(w.x+w.z,w.y);
        float dust=mcAggregate(wall*.44,873.)+.4*mcAggregate(wall*1.63,154.);
        float sand=mcAggregate(wall*10.0,752.);
        float2 panels=abs(frac(wall/float2(2.42,3.54))-.5);
        float2 footprint=max(fwidth(wall)/float2(2.42,3.54),.0008);
        float seam=1-mcRect(panels,float2(.495,.497),footprint);
        result.pigment=original*(.92+.25*dust+.17*sand-.26*seam);
        result.normal=mcBumpNormal(pos,.003*sand+.006*dust-.008*seam,eye);
        result.coverage=.68;
    } else if(finish>=5 && finish<=8) {
        float2 tile=frac(uv);
        float2 footprint=max(fwidth(uv),.0003);
        float glass=1-smoothstep(.007,.041,mcLuma(original));
        float shade=mcWindowSeed(uv);
        float separator=0;
        if(finish<=6) {
            float2 count=float2(finish==5?4:2,2);
            float2 d=abs(frac(uv*count)-.5);
            separator=1-mcRect(d,float2(.475,.47),footprint*count);
            glass*=1-separator;
        }
        // Keep lettering and posters independent from the display glass.
        if (finish==7) glass*=smoothstep(.40,.56,tile.y);
        if (finish==8) glass*=1-smoothstep(.34,.50,tile.y);
        float3 glazing=float3(.023,.037,.048)*(.64+.92*shade);
        float3 diffuse=original*(.91+.14*shade);
        diffuse=lerp(diffuse,float3(.21,.22,.215),separator*.41);
        result.pigment=lerp(diffuse,glazing,glass);
        result.glazing=glass;
        result.roughness=lerp(.69,.17,glass);
        result.normal=mcBumpNormal(pos,.009*separator-.014*glass,eye);
    }
    if (finish>=2 && valid) {
        // Fine mineral grains on the actual wall plane. Keep the original
        // pattern, the windows and their independently authored emission.
        float4 p=float4(pos,1);
        float3 metres=float3(dot(p,c[0]),dot(p,c[2]),dot(p,c[1]));
        float2 wall=float2(metres.x+metres.z,metres.y);
        float2 fine=wall*31;
        float2 grains=wall*8.5;
        float grit=mcAggregate(fine,1177)*mcDetailWeight(fine);
        float weather=mcAggregate(grains,815)*mcDetailWeight(grains);
        float hard=vertical*(1-result.glazing);
        float2 runoffSpace=wall*float2(2.35,.24);
        float runoff=mcAggregate(runoffSpace,2813)*mcDetailWeight(runoffSpace);
        float mineral=smoothstep(.11,.38,weather);
        float relief=(.0028*grit+.0050*weather+.0013*runoff)*hard;
        result.pigment*=1+hard*(.19*grit+.16*weather-.16*runoff);
        result.pigment=lerp(result.pigment,result.pigment*float3(1.07,1.025,.94),
                            hard*mineral*.52);
        float3 bump=mcBumpNormal(pos,relief,eye);
        result.normal=mcUnit(result.normal+bump-plane);
        result.roughness=saturate(result.roughness+hard*(.09*grit+.06*weather));
    }
    float coverage=valid?vertical:0;
    result.pigment=lerp(original,result.pigment,coverage);
    result.normal=mcUnit(lerp(plane,result.normal,coverage));
    result.glazing*=coverage;
    result.coverage*=coverage;
    return result;
}
#endif
