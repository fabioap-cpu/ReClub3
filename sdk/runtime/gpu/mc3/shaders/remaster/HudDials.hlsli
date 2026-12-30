// The source atlases use bottom-up artwork. All dimensions below are in
// authored texels. The title still supplies UVs, rotations, clipping and tint.
// The three entry kinds are 21 (speed), 22 (engine and gears), 23 (nitrous).
float mcDialCoverage(float distance) {
    // Smooth only the edge, with enough coverage for subsequent minification.
    return saturate(0.5 - distance * min(float(scale), 3.4));
}

float mcDialBox(float2 p, float2 halfExtent, float corner) {
    float2 d = abs(p) - halfExtent + corner;
    return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - corner;
}

float mcDialLine(float2 p, float2 a, float2 b, float radius) {
    float2 u = b - a;
    return length((p-a) - u * saturate(dot(p-a, u) / dot(u,u))) - radius;
}

float mcDialArc(float2 p, float r, float halfWidth) {
    return abs(length(p) - r) - halfWidth;
}

// Bold counters on both gauges. A common digit is drawn in a 6 x 7 cell.
// These curves are separate from the much larger slanted gear numerals.
float mcDialDigit(float2 p, int digit) {
    float2 q = p;
    if (digit == 0) {
        q.x *= 1.15;
        return abs(mcDialBox(q, float2(2.42, 2.71), 2.00)) - 0.82;
    }
    if (digit == 1) {
        return min(mcDialBox(q - float2(0.59, 0), float2(.94, 3.50), .17),
                   mcDialLine(q, float2(-1.75, 1.39), float2(.46, 2.80), .75));
    }
    if (digit == 2) {
        float arc = abs(mcDialBox(q-float2(0,1.51),float2(1.95,1.27),1.25))-.79;
        arc = max(arc, min(-q.x + .68, 1.63-q.y));
        float diagonal = mcDialLine(q, float2(1.56, .68), float2(-2.01,-2.62), .84);
        return min(min(arc, diagonal),mcDialBox(q+float2(0,2.77),float2(2.85,.74),.17));
    }
    if (digit == 3) {
        float lobes = abs(mcDialBox(float2(q.x,abs(q.y)-1.51),float2(1.99,1.29),1.22))-.73;
        lobes = max(lobes, min(1.91-abs(q.y),-.35-q.x));
        return min(lobes, mcDialBox(q-float2(.36,0),float2(1.57,.65),.23));
    }
    if (digit == 4) {
        float bar = mcDialBox(q-float2(1.18,0),float2(.85,3.55),.15);
        float base = mcDialBox(q+float2(0,1.02),float2(3.0,.73),.15);
        return min(min(bar, base),mcDialLine(q,float2(-2.08,-.80),float2(1.06,2.72),.78));
    }
    if (digit == 5) {
        float bar = mcDialBox(q-float2(0,2.78),float2(2.57,.70),.15);
        float stem = mcDialBox(q+float2(1.78,-1.69),float2(.80,1.70),.15);
        float bottom = abs(mcDialBox(q+float2(.05,1.07),float2(2.01,1.69),1.42))-.77;
        bottom = max(bottom,min(q.y+1.12,-1.0-q.x));
        return min(min(bar,stem),bottom);
    }
    if (digit == 6) {
        float counter = abs(mcDialBox(q+float2(-.15,1.22),float2(1.96,1.57),1.47))-.78;
        float top = abs(mcDialBox(q,float2(2.04,2.76),1.96))-.79;
        return min(counter, max(top,min(q.x+.34,1.92-q.y)));
    }
    return min(mcDialBox(q-float2(0,2.77),float2(2.73,.72),.14),
               mcDialLine(q,float2(1.88,2.56),float2(-.87,-2.71),.85));
}

float4 mcDialNeedle(float2 p, bool speed) {
    // A black pointer with an amber pin on the large gauge. White with a
    // dark outline and a punched centre on the smaller one.
    float2 q = p - (speed ? float2(120.0,13.03) : float2(110.05,12.05));
    float stem = (speed ? 1.79 : 1.86) - max(q.y, 0.0) * (speed ? .031 : .042);
    float shaft = max(abs(q.x)-stem, max(-8.0-q.y, q.y-(speed ? 39.9 : 23.8)));
    float radius = length(q);
    float pin = radius - (speed ? 4.12 : 3.32);
    float shape = min(shaft,pin);
    if (speed) {
        float amber = mcDialCoverage(radius-1.70);
        return float4(float3(1,.698,0)*amber,mcDialCoverage(shape));
    }
    float core = mcDialCoverage(shape+.49) * mcDialCoverage(.86-radius);
    return float4(lerp(.135,1.0,core).xxx,mcDialCoverage(shape));
}

// The nitrous background and fill share a centreline. The fill has a
// slightly wider stroke. The third, segmented variant retains its gaps.
float4 mcDialNitrous(float2 p, float4 source) {
    if (p.x > 139.0) return source;
    int column = p.x < 46 ? 0 : (p.x < 93 ? 1 : 2);
    p.x -= 47.0 * column;
    float2 centre = column == 1 ? float2(-200.7484, 98.7233) : float2(-200.318,98.741);
    float radius = column == 1 ? 241.242 : 240.84;
    float width = column == 1 ? 1.747 : (column == 2 ? 1.607 : 1.533);
    float band = mcDialArc(p-centre,radius,width);
    float tip = max(16.33-p.y,p.y-228.02);
    band = max(band,max(tip,abs(p.x-27.51) - .24 - (p.y-16.30)*.53));
    if (column == 2) {
        float k = clamp(round((p.y-57.5)/43.0),0,3);
        band = max(band, 1.46 - abs(p.y-57.5-43*k));
    }
    return float4(1,1,1,mcDialCoverage(band));
}

// The selector advances in 21 x 19 cells: R, N, 1, 2 / 3, 4, 5, 6 / 7.
// The seven uses a neighbouring row. The original neutral is an open arch.
float4 mcDialGear(float2 p, float4 source) {
    if (p.x < 42.5) {
        float2 delta = p - float2(20.90,106.90);
        float r = length(delta);
        float ring = mcDialCoverage(r - 19.35);
        if (r > 20) return 0;
        float3 metal = float3(.141,.145,.137) + .038 * saturate((delta.y-delta.x)*.04);
        float warm = .91 + .068 * sin((delta.y-delta.x)*.21);
        float4 gold = lerp(float4(1,.697,0,1)*warm,source, .42 * saturate((15.5-r)*.73));
        return lerp(float4(metal,ring),gold,mcDialCoverage(r-15.63));
    }
    int column = clamp(int((p.x-43.0)/21.0),0,3);
    int row = p.y < 90.0 ? 2 : (p.y < 109.0 ? 1 : 0);
    if (row == 2 && column != 3) return source;
    int glyph = row == 2 ? 7 : row * 4 + column - 1;
    float2 q = p - float2(53.45 + column*20.52,119.78 - row*19.0);
    q.x -= .341*q.y;
    if (glyph == 1) q.x += .30;
    float x = 6.05, y = 5.94;
    float top = mcDialBox(q-float2(0,y),float2(6.11,.99),.94);
    float mid = mcDialBox(q,float2(6.08,1.04),.91);
    float base = mcDialBox(q+float2(0,y),float2(6.11,.99),.94);
    float left = mcDialBox(q+float2(x,0),float2(1.47,6.18),1.27);
    float right = mcDialBox(q-float2(x,0),float2(1.47,6.18),1.27);
    float shape;
    if (glyph == -1) {
        float diagonal=mcDialLine(q,float2(.20,-.35),float2(4.23,-5.51),1.31);
        shape = min(min(top,mid),min(diagonal,min(left,max(right,-q.y))));
    } else if (glyph == 0) shape=min(top,min(left,right));
    else if (glyph == 1) shape=mcDialBox(q,float2(1.52,6.24),1.37);
    else if (glyph == 2) shape=min(min(top,min(mid,base)),min(max(left,q.y),max(right,-q.y)));
    else if (glyph == 3) shape=min(min(top,min(mid,base)),right);
    else if (glyph == 4) shape=min(mid,min(max(left,-q.y),right));
    else if (glyph == 5) shape=min(min(top,min(mid,base)),min(max(left,-q.y),max(right,q.y)));
    else if (glyph == 6) shape=min(min(top,min(mid,base)),min(left,max(right,q.y)));
    else shape=min(top,right);
    return float4(0,0,0,mcDialCoverage(shape));
}

// Metallic bezels retain their authored, asymmetric highlights. The outer
// edge and the transition to the painted scale are evaluated analytically.
float4 mcDialBezel(float2 d, float r, float outer, float4 source) {
    float2 n = d / max(r, .01);
    float edge = mcDialCoverage(r - outer);
    if (kind == 21) {
        // The highlight crosses a broad piece of polished metal on the
        // lower right. The opposite side has a see-through ring.
        float wide = mcDialCoverage(max(-d.x - 1.0, d.y - .254 * d.x));
        float highlight = pow(saturate(dot(n,float2(-.76,.65))),5.0);
        float bevel = exp2(-1.33*(r-52.46)*(r-52.46));
        float lip = .038 + (.358 + .290*highlight)*bevel;
        float3 rim = lerp(lip.xxx, source.rgb, .24);
        float chrome = .125 + .143*exp2(-.68*(r-49.16)*(r-49.16));
        float3 broad = lerp(chrome.xxx,source.rgb,.43);
        float glint = exp2(-.092*(d.y-9.16)*(d.y-9.16) - .39*(r-51.2)*(r-51.2));
        broad += .22 * glint;
        float4 steel = float4(lerp(rim,broad,wide),edge*max(wide,mcDialCoverage(51.34-r)));
        return lerp(source,steel,smoothstep(47.19,48.33,r));
    }
    float sheen = pow(saturate(dot(n,float2(.88,-.47))),2.1);
    float level = .061 + .356 * smoothstep(34.15,36.98,r);
    level += (.14 + .39*sheen) * smoothstep(35.9,38.67,r);
    float3 rim = lerp(level.xxx, source.rgb, .30);
    return float4(rim,edge);
}
// Black M/H lettering on the original miles scale.
float mcDialUnits(float2 p) {
    float2 q = p - float2(45.03,20.98);
    float m = min(mcDialBox(float2(abs(q.x)-3.24,q.y),float2(.81,3.54),.12),
                  mcDialLine(float2(abs(q.x),q.y),float2(.18,-1.62),float2(3.12,2.52),.80));
    float slash = mcDialLine(p,float2(50.74,18.12),float2(54.97,24.61),.83);
    q = p - float2(60.34,20.97);
    float h = min(mcDialBox(float2(abs(q.x)-2.57,q.y),float2(.81,3.46),.13),
                  mcDialBox(q,float2(2.69,.75),.1));
    return min(min(m,h),slash);
}

float4 mcDialMphLabel(float2 p, float4 face) {
    int index;
    float2 c;
    if (p.y > 77) {
        if (p.x < 54) {index=3;c=float2(42.47,84.83);}
        else {index=4;c=float2(67.4,84.93);}
    } else if (p.y > 60) {
        if (p.x < 52) {index=2;c=float2(25.71,68.79);}
        else {index=5;c=float2(77.39,69.91);}
    } else if (p.y > 42) {
        if (p.x < 52) {index=1;c=float2(23.61,48.87);}
        else {index=6;c=float2(82.31,51.42);}
    } else {
        if (p.x < 52) {index=0;c=float2(31.11,34.09);}
        else {index=7;c=float2(73.53,33.80);}
    }
    int places = index == 0 ? 1 : (index < 4 ? 2 : 3);
    float2 q = p-c;
    if (abs(q.y) > 5.15 || abs(q.x) > places*3.25 + 1.24) return face;
    int cell = clamp(int(floor(q.x/6.47 + .5*places)),0,places-1);
    int number = index*25;
    int display = places-cell == 3 ? 1 : (places-cell == 2 ? (number/10)%10 : number%10);
    float2 digit = float2(q.x-(cell-.5*(places-1))*6.47,q.y);
    float stroke = mcDialDigit(digit, display);
    float intensity = lerp(.814,1.0,saturate((p.y-p.x+32)*.029));
    float4 outline = float4(.231,.159,.0,.231);
    float back = mcDialCoverage(stroke-1.24);
    float4 print = float4(intensity,intensity,intensity,1);
    return lerp(lerp(face, outline, back), print, mcDialCoverage(stroke));
}

float4 mcDialSpeed(float2 p, float4 source) {
    if (p.x > 111) return p.y < 60 ? mcDialNeedle(p,true) : source;
    float2 d = p-float2(55.18,56.07);
    float r = length(d);
    if (r > 54.45) return 0;
    float4 metal = mcDialBezel(d,r,53.94,source);
    float2 axis = p-float2(54.17,55.86);
    float dial = length(axis);
    if (dial > 47.74) return metal;
    float fade = smoothstep(-17.7,1.7,p.y-p.x);
    float level = lerp(.837,1.0,fade);
    level *= .9845 - .531 * smoothstep(38.9,46,dial);
    float4 face = float4(1,.698,0,1) * level;
    float2 centre = p-float2(52.13,55.90);
    float arc=mcDialArc(centre,15.14,2.37);
    arc=max(arc,-centre.y-.82*abs(centre.x));
    if (centre.x>0) arc=max(arc,1.12-abs(centre.y));
    float amber = centre.x>0 && centre.y<0 ? .329 : .57+.12*fade;
    face=lerp(face,float4(1,.698,0,1)*amber,mcDialCoverage(arc));
    // Zero through 175, 25 mph major divisions and 5 mph subdivisions.
    float turn = atan2(axis.y,axis.x) * 57.29578;
    turn += turn < -85 ? 360 : 0;
    float division = (224.65-turn)*(35.0/264.6);
    float marks = round(division);
    if (marks>=0 && marks<=35 && dial>38.4) {
        bool major = int(marks)%5 == 0;
        float halfWidth = major ? .72 : .34;
        float tick = max(abs(division-marks)*5.77-halfWidth,
                         abs(dial-(major ? 42.14 : 43.83))-(major ? 2.45 : 1.22));
        face = lerp(face,float4(.037,.027,0,1),mcDialCoverage(tick)*(major?.84:.40));
    }
    face=mcDialMphLabel(p,face);
    if (p.y<27) face=lerp(face,float4(0,0,0,1),mcDialCoverage(mcDialUnits(p)));
    if (abs(p.y-36.5)<2.05 && abs(p.x-53.2)<9.55) face=source;
    return lerp(metal,face,mcDialCoverage(dial-47.16));
}

// The three block letters have the same baseline as the source RPM label.
float mcDialRPMText(float2 p) {
    float2 r = p-float2(32.75,15.92);
    float2 a = p-float2(40.13,15.92);
    float2 m = p-float2(47.50,15.92);
    float rLoop = abs(mcDialBox(r-float2(-.2,.89),float2(2.46,1.30),.81))-.72;
    float pLoop = abs(mcDialBox(a-float2(-.1,.89),float2(2.49,1.30),.81))-.72;
    float legs = min(mcDialBox(r+float2(2.64,0),float2(.76,2.77),.16),
                     mcDialBox(a+float2(2.59,0),float2(.76,2.77),.16));
    float diagonal = mcDialLine(r,float2(.14,-.38),float2(2.19,-2.16),.81);
    float mStem = mcDialBox(float2(abs(m.x)-2.94,m.y),float2(.76,2.78),.12);
    float mLeg = mcDialLine(float2(abs(m.x),m.y),float2(.15,-1.47),float2(2.63,2.01),.81);
    return min(min(legs,diagonal),min(min(pLoop,rLoop),min(mStem,mLeg)));
}

float4 mcDialEngine(float2 p, float4 source) {
    if (p.y > 89 || (p.x < 42.5 && p.y>81) || (p.x>104 && p.y>73.5))
        return mcDialGear(p,source);
    if (p.x > 82) return p.y<39 ? mcDialNeedle(p,false) : source;
    float2 d = p-float2(39.37,39.70);
    float r = length(d);
    if (r > 39.46) return 0;
    float4 bezel = mcDialBezel(d,r,38.91,source);
    if (r > 34.81) return bezel;
    float fade = smoothstep(4,28,d.x) * exp2(-d.y*d.y*.002);
    float4 face = float4((.202*fade).xxx,.796);
    float2 axis = p - float2(38.91,39.52);
    float degrees = atan2(axis.y,axis.x)*57.29578;
    degrees += degrees < -90 ? 360 : 0;
    float arc = mcDialArc(axis,14.67,1.15);
    arc = max(arc,-axis.y-.89*abs(axis.x));
    if (axis.x > 0) arc=max(arc,.95-abs(axis.y));
    float4 gold = float4(1,.697,0,1)*lerp(.793,.956,saturate(.49+axis.x*.052));
    float4 red = float4(.955,.047,.048,.796);
    face = lerp(face,axis.x>0 && axis.y<0 ? red : gold,mcDialCoverage(arc));
    // The short ticks and the seven longer strokes use separate pitches.
    float turn = (224.5-degrees)*(51.0/264.6);
    float index = round(turn);
    if (index>=0 && index<=51 && r>27) {
        float tick=max(abs(turn-index)*2.87-.34,abs(r-31.86)-1.44);
        face=lerp(face,float4(.727,.509,0,.719),mcDialCoverage(tick));
        float n = round(turn/8.5);
        float mark=max(abs(turn-8.5*n)*2.87-.55,abs(r-30.71)-2.59);
        face=lerp(face,float4(.80,.80,.80,.796),mcDialCoverage(mark));
    }
    float etching = smoothstep(29.85,30.96,r) * (1.0 - smoothstep(33.03,34.22,r));
    face.a *= 1.0 - .255 * etching;
    face.a *= 1.0 - .111 * mcDialCoverage(abs(length(axis)-14.68)-1.88);
    if (r<30 && r>15) {
        int number = clamp(int(round(turn/8.5)),0,6);
        float2 at = number==0 ? float2(22.54,23.44) :
                    number==1 ? float2(15.09,39.55) :
                    number==2 ? float2(22.34,56.59) :
                    number==3 ? float2(40.45,62.51) :
                    number==4 ? float2(57.48,55.55) :
                    number==5 ? float2(60.62,39.54) : float2(55.74,23.52);
        float glyph=mcDialDigit((p-at)*float2(.846,.993),number);
        if (p.y<20.0) glyph=mcDialRPMText(p);
        face=lerp(face,float4((.867+.133*fade).xxx,.796),mcDialCoverage(glyph));
    }
    return lerp(bezel,face,mcDialCoverage(r-34.42));
}

float4 BakeDials(Input v) : SV_Target {
    float2 p = v.uv * texels;
    float4 source = atlas.SampleLevel(atlasClamp,v.uv,0);
    if (kind == 21) return mcDialSpeed(p,source);
    if (kind == 22) return mcDialEngine(p,source);
    if (kind == 23) return mcDialNitrous(p,source);
    return source;
}
