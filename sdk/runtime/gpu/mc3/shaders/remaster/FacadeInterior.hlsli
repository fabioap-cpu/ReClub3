// Remaster only. This file is included after WindowRadiance.hlsli in the
// two-layer facade PS. Code zero is an unverified wall or a non-window.

// Packed l,t,r,b in level-zero texels. Zero marks an unused rectangle.
static const uint4 mcRoomBounds[114] = {
    uint4(0u, 0u, 0u, 0u), // 0
    uint4(0x4B310609u, 0x4B65063Du, 0u, 0u), // 1
    uint4(0x4E221502u, 0x4E741555u, 0x66215502u, 0x66745555u), // 2
    uint4(0x67792606u, 0u, 0u, 0u), // 3
    uint4(0x56320D07u, 0x567F0D48u, 0u, 0u), // 4
    uint4(0x614F1601u, 0u, 0u, 0u), // 5
    uint4(0x31361403u, 0x317F144Eu, 0x73365402u, 0x737F544Eu), // 6
    uint4(0x784A1713u, 0x597D074Du, 0u, 0u), // 7
    uint4(0x6B36220Bu, 0x6B772249u, 0u, 0u), // 8
    uint4(0x703D1B11u, 0x507C224Eu, 0u, 0u), // 9
    uint4(0x4A74090Cu, 0u, 0u, 0u), // 10
    uint4(0x6054282Au, 0u, 0u, 0u), // 11
    uint4(0x7476100Au, 0u, 0u, 0u), // 12
    uint4(0x31640E2Eu, 0x6264452Du, 0u, 0u), // 13
    uint4(0x5E5E2522u, 0u, 0u, 0u), // 14
    uint4(0x727F3115u, 0u, 0u, 0u), // 15
    uint4(0x696E2508u, 0u, 0u, 0u), // 16
    uint4(0x5B231B02u, 0u, 0u, 0u), // 17
    uint4(0x7D7E2D02u, 0u, 0u, 0u), // 18
    uint4(0x552B120Du, 0x55501232u, 0x55731257u, 0u), // 19
    uint4(0x60700E11u, 0u, 0u, 0u), // 20
    uint4(0x64260B03u, 0x7E7E1B2Bu, 0u, 0u), // 21
    uint4(0x296E0513u, 0x7A6C5415u, 0u, 0u), // 22
    uint4(0x446C1015u, 0x5F6A4917u, 0u, 0u), // 23
    uint4(0x75721204u, 0u, 0u, 0u), // 24
    uint4(0x4D571428u, 0u, 0u, 0u), // 25
    uint4(0x50390A0Au, 0x50760A47u, 0x7A365E06u, 0x7A785E48u), // 26
    uint4(0x7037100Bu, 0x70731048u, 0u, 0u), // 27
    uint4(0x6072170Eu, 0u, 0u, 0u), // 28
    uint4(0x4E7F1909u, 0u, 0u, 0u), // 29
    uint4(0x591C0F02u, 0x596E0F53u, 0x404D0C22u, 0u), // 30
    uint4(0x6F7E0403u, 0u, 0u, 0u), // 31
    uint4(0x28690317u, 0x7D694517u, 0u, 0u), // 32
    uint4(0x387E0801u, 0x787E4201u, 0u, 0u), // 33
    uint4(0x4D791A07u, 0x64795607u, 0u, 0u), // 34
    uint4(0x4C610D06u, 0x7E675603u, 0u, 0u), // 35
    uint4(0x541F0C01u, 0x4F5C0926u, 0x547F0C63u, 0u), // 36
    uint4(0x414F0406u, 0x647B0E5Cu, 0x644F4406u, 0u), // 37
    uint4(0x331E0501u, 0x3C710821u, 0x5D714702u, 0u), // 38
    uint4(0x7074110Fu, 0u, 0u, 0u), // 39
    uint4(0x2F2D0D0Eu, 0x2F700D51u, 0x712D470Fu, 0x716E4751u), // 40
    uint4(0x74331109u, 0x74661140u, 0u, 0u), // 41
    uint4(0x4B24190Au, 0x474C1634u, 0x4B77195Cu, 0u), // 42
    uint4(0x5E7F2109u, 0u, 0u, 0u), // 43
    uint4(0x4E261310u, 0x4252072Eu, 0x4E6F1359u, 0u), // 44
    uint4(0x4260141Du, 0x5E61491Du, 0u, 0u), // 45
    uint4(0x381D0504u, 0x3856052Eu, 0x387D0563u, 0x7C7B4905u), // 46
    uint4(0x6051090Cu, 0x7D790454u, 0u, 0u), // 47
    uint4(0x4A2F1D0Bu, 0x4A751D50u, 0u, 0u), // 48
    uint4(0x2E1F1B11u, 0x2E4F1B31u, 0x2E6E1B60u, 0u), // 49
    uint4(0x58300A08u, 0x587A1935u, 0x7D7B6209u, 0u), // 50
    uint4(0x6B3E0502u, 0x6B7D0542u, 0u, 0u), // 51
    uint4(0x3E290401u, 0x4A39042Cu, 0x4A5F103Du, 0u), // 52
    uint4(0x2D3C070Bu, 0x2D590C4Du, 0x2D780C6Bu, 0u), // 53
    uint4(0x2D77190Cu, 0u, 0u, 0u), // 54
    uint4(0x3341060Du, 0x33780642u, 0u, 0u), // 55
    uint4(0x2A4C1312u, 0u, 0u, 0u), // 56
    uint4(0x386E175Au, 0u, 0u, 0u), // 57
    uint4(0x394D0908u, 0x39790957u, 0u, 0u), // 58
    uint4(0x3B761B0Au, 0u, 0u, 0u), // 59
    uint4(0x362D1B10u, 0x2D701B4Au, 0u, 0u), // 60
    uint4(0x3A1C0E0Cu, 0x3A380E27u, 0x3D7C0344u, 0u), // 61
    uint4(0x2C24070Cu, 0x2C55092Bu, 0x2C74075Cu, 0u), // 62
    uint4(0x237F0112u, 0u, 0u, 0u), // 63
    uint4(0x2221150Fu, 0x22411534u, 0x38212B0Fu, 0x38412B34u), // 64
    uint4(0x2F3A101Eu, 0u, 0u, 0u), // 65
    uint4(0x2A7C0C04u, 0x3C7D2B02u, 0u, 0u), // 66
    uint4(0x30361009u, 0x3D6F0151u, 0u, 0u), // 67
    uint4(0x2C791548u, 0u, 0u, 0u), // 68
    uint4(0x28240C1Au, 0x28400C30u, 0x28560C4Du, 0x287E0C74u), // 69
    uint4(0x332B0E0Du, 0x336C084Du, 0u, 0u), // 70
    uint4(0x384F152Fu, 0x387A155Au, 0u, 0u), // 71
    uint4(0x342F0C10u, 0x3A7E0243u, 0u, 0u), // 72
    uint4(0x3B5D0515u, 0x3B7B0563u, 0u, 0u), // 73
    uint4(0x2F7C1236u, 0u, 0u, 0u), // 74
    uint4(0x37340A06u, 0u, 0u, 0u), // 75
    uint4(0x38560509u, 0u, 0u, 0u), // 76
    uint4(0x94A34D7Fu, 0u, 0u, 0u), // 77
    uint4(0x1D3D0304u, 0u, 0u, 0u), // 78
    uint4(0x290F1303u, 0x291F1313u, 0u, 0u), // 79
    uint4(0x391F0307u, 0x393C0324u, 0u, 0u), // 80
    uint4(0x3B3E1F01u, 0u, 0u, 0u), // 81
    uint4(0x281A050Cu, 0x28330526u, 0u, 0u), // 82
    uint4(0x2F2F1412u, 0u, 0u, 0u), // 83
    uint4(0x12110304u, 0x12260318u, 0x36112504u, 0x36262518u), // 84
    uint4(0x283F0201u, 0u, 0u, 0u), // 85
    uint4(0x3334160Eu, 0u, 0u, 0u), // 86
    uint4(0x2D3E050Fu, 0u, 0u, 0u), // 87
    uint4(0x34351A0Cu, 0u, 0u, 0u), // 88
    uint4(0x2C140503u, 0x2C2A0518u, 0x2C3E052Du, 0u), // 89
    uint4(0x221A0D0Du, 0x22390D2Du, 0u, 0u), // 90
    uint4(0x382F1B10u, 0u, 0u, 0u), // 91
    uint4(0x342E1011u, 0u, 0u, 0u), // 92
    uint4(0x311D0E03u, 0x313D0E23u, 0u, 0u), // 93
    uint4(0x3F18140Cu, 0x3F331428u, 0u, 0u), // 94
    uint4(0x1F1A040Eu, 0x1F37042Bu, 0u, 0u), // 95
    uint4(0x1E280B17u, 0u, 0u, 0u), // 96
    uint4(0x3C180504u, 0x3F3F021Eu, 0u, 0u), // 97
    uint4(0x36340A21u, 0u, 0u, 0u), // 98
    uint4(0x281D1008u, 0x283A1027u, 0u, 0u), // 99
    uint4(0x281A0D0Fu, 0x28310D27u, 0u, 0u), // 100
    uint4(0x3A3A0706u, 0u, 0u, 0u), // 101
    uint4(0x38251914u, 0x383F192Eu, 0u, 0u), // 102
    uint4(0x1E260B1Au, 0u, 0u, 0u), // 103
    uint4(0x3E1A1D02u, 0u, 0u, 0u), // 104
    uint4(0x232A0916u, 0u, 0u, 0u), // 105
    uint4(0u, 0u, 0u, 0u), // 106
    uint4(0x26230404u, 0u, 0u, 0u), // 107
    uint4(0u, 0u, 0u, 0u), // 108
    uint4(0x303A0407u, 0u, 0u, 0u), // 109
    uint4(0x1C3F0508u, 0x3E3F2203u, 0u, 0u), // 110
    uint4(0x2B2B0818u, 0u, 0u, 0u), // 111
    uint4(0x2D1A110Cu, 0x2D331124u, 0u, 0u), // 112
    uint4(0x342B1115u, 0u, 0u, 0u), // 113
};

// An opening can contain several smaller panes. Texture alpha is retained
// as a fixed outer mask for wrought iron, vertical dividers and frames.
float4 mcOpening(uint layoutId, float2 position)
{
    uint4 boxes = mcRoomBounds[layoutId];
    float4 bounds = 0;
    [unroll] for (int i=0; i<4; ++i) {
        uint code = boxes[i];
        float4 b = float4((code.xxxx >> uint4(0,8,16,24)) & 255u);
        if (all(position >= b.xy) && all(position < b.zw)) bounds = b;
    }
    return bounds;
}

float mcLargest(float3 colour) { return max(colour.r,max(colour.g,colour.b)); }

// The secondary is either an 8x8 bank of different occupancy states, a
// curtain, or the real shop interior. Never march into the neighbour's tile.
float2 mcRoomUV(float2 uv, float2 offset, uint kind)
{
    float grid = kind == 1 ? 8.0 : 1.0;
    float2 edge = 0.63 / texsize[1].xy;
    float2 corner = floor(uv*grid)/grid;
    return clamp(uv+offset,corner+edge,corner+rcp(grid)-edge);
}

// A room starts behind the glass. The face at z==depth is the back
// wall. The other four faces share one metric frame in the direction
// of world up, including for mirrored UVs and rotated texture islands.
float mcRoomProfile(float2 local, float2 size, float z, float depth, float wall,
                    float ceiling, float floorFacing, float2 occupancy, float pixelSize)
{
    float width = size.x;
    float height = size.y;
    float aa = clamp(pixelSize,.018,.25);
    float aboveFloor = local.y + .5*height;
    float toCeiling = .5*height-local.y;
    float toSide = .5*width-abs(local.x);
    float corner = smoothstep(0,.15+aa,min(min(aboveFloor,toCeiling),toSide));
    float ledge = 1.0-smoothstep(.04,.09+aa,abs(aboveFloor-.13));
    float recess = smoothstep(.015,.095+aa,abs(toCeiling-.29));

    // Window maps have distinct lit and unlit cells. Use their actual cell
    // coordinates for the positions of internal partitions, never screen XY.
    float unit = frac(dot(occupancy,float2(.3703,.2341))+.261);
    float shift = (unit-.5)*.51*width;
    float recessWidth = min(.43,.29*width);
    float partition = 1.0-smoothstep(recessWidth-aa,recessWidth+aa,abs(local.x-shift));
    float heightLimit = 1.0-smoothstep(min(height*.81,2.1)-aa,min(height*.81,2.1)+aa,aboveFloor);
    float back = (.7+.33*corner)*(1.0-.33*partition*heightLimit)*(.88+.12*recess);
    back *= 1.0-.23*ledge;

    // Break the room into ceiling panels measured in metres. Only the
    // diffuse energy already present in that window drives a bright panel.
    float count = clamp(round(width/2.5),1,4);
    float spacing = width/count;
    float x = abs(frac((local.x+.5*width)/spacing)-.5)*spacing;
    float rz = abs(z-depth*(.47+.13*unit));
    float2 panelEdge = float2(x,rz)-min(float2(.47,.31),float2(.33*spacing,.21*depth));
    float panel = 1.0-smoothstep(-aa,aa,max(panelEdge.x,panelEdge.y));
    float joins = 1.0-smoothstep(0,.021+aa,abs(frac(z/1.18)-.5)*1.18);
    float sides = (.80+.27*saturate(z/depth))*(1.0-.16*joins-.27*ledge);
    float roof = (.87 + .98*panel)*(1.0-.13*joins);
    float returns = lerp(sides,roof,ceiling)*(1.0-.22*floorFacing);
    return lerp(back,returns,wall);
}

float3 mcFacadeInterior(VOut i, float4 t0, float4 t1, float3 lit)
{
    float4 worldY = c[2];
    uint key = (uint)c[7].x; // packed lighting class and opening from FacadeLayout.h
    uint kind = key >> 7;
    uint index = key & 127u;
    [branch] if (index == 0 || index >= 114 || kind == 0 || kind > 3 ||
                 dot(worldY.xyz,worldY.xyz) < .95) return lit;

    float2 uv = i.tc0.xy + texsize[0].zw;
    float2 uv1 = i.tc1.xy + texsize[1].zw;
    float3 pos = i.viewPosition;
    // Compute derivatives before selecting an individual aperture. Interpolate
    // both address sets as the game does, including flipped or rotated UVs.
    float2 dx = ddx(uv), dy = ddy(uv);
    float2 dx1 = ddx(uv1), dy1 = ddy(uv1);
    float3 px = ddx(pos), py = ddy(pos);
    float determinant = dx.x*dy.y - dx.y*dy.x;
    float distanceToEye = length(pos);
    float lamp = mcLargest(saturate(t1.rgb*tfactor.rgb));
    [branch] if (abs(determinant) < 1e-12 || t0.a <= .16 || lamp <= .045 ||
                 distanceToEye > 235.0) return lit;

    float2 texel = frac(uv)*texsize[0].xy;
    float4 box = mcOpening(index,texel);
    float2 span = (box.zw-box.xy)/texsize[0].xy;
    [branch] if (any(span <= 0.0)) return lit;
    float2 aperture = (texel-box.xy)/(box.zw-box.xy);

    // Invert the local Jacobian. Tangent lengths are the actual world
    // metres per unit of UV. No screen-space constant sets the room size.
    float3 tangent = (dy.y*px - dx.y*py)/determinant;
    float3 vertical = (dx.x*py - dy.x*px)/determinant;
    float2 metres = float2(length(tangent),length(vertical))*span;
    float3 axisU = mcUnit(tangent), axisV = mcUnit(vertical);
    float3 n = mcUnit(cross(axisU,axisV));
    float3 eyeRay = mcUnit(pos);
    float face = abs(dot(eyeRay,n));
    float up = abs(dot(worldY.xyz,n));
    [branch] if (up > .32 || abs(dot(axisU,axisV)) > .21 || face <= .12 ||
                 any(metres < .26) || any(metres > 17.0)) return lit;
    float2 spanPixels = span / max(abs(dx)+abs(dy),1e-7);
    float visibility = smoothstep(3,14,min(spanPixels.x,spanPixels.y));
    visibility *= (1.0-smoothstep(70,235,distanceToEye)) * smoothstep(.12,.34,face);
    // Mips can merge several small windows and their bars. The original
    // top level always has veto power over a lit texel on the masonry.
    float mask = tex0.SampleLevel(smp0,uv,0).a;
    float gate = smoothstep(.16,.71,min(t0.a,mask)) * smoothstep(.045,.23,lamp);
    [branch] if (gate * visibility <= 0) return lit;

    // Ray-box intersection in metres behind the actual pane. Extents are
    // tied to the measured opening. Room depth and reveal are authored
    // assumptions. A blind sits just inside the glass.
    float2 slope = float2(dot(eyeRay,axisU),dot(eyeRay,axisV))/face;
    float narrow = min(metres.x,metres.y);
    float reveal = clamp(.068*narrow,.055,.16);
    float roomDepth = kind == 2 ? .22 : clamp(1.22*narrow,1.12,3.8);
    float2 margin = kind == 2 ? float2(.015,.015) : min(.175*metres,float2(.4,.30));
    float2 distanceToFrame = (slope >= 0 ? 1.0-aperture : aperture)*metres;
    float2 travel = (distanceToFrame+margin) / max(abs(slope),1e-5);
    float z = min(roomDepth,min(travel.x,travel.y));
    float3 hit = float3((aperture-.5)*metres+slope*z,z);
    float wall = 1.0-smoothstep(roomDepth-.12,roomDepth,z);
    float side = smoothstep(-.085,.085,travel.y-travel.x);
    float2 upInRoom = float2(dot(axisU,worldY.xyz),dot(axisV,worldY.xyz));
    float2 wallDirection = float2(side,1.0-side)*sign(slope);
    float ceiling = saturate(dot(upInRoom,wallDirection));
    float floorLight = saturate(-dot(upInRoom,wallDirection));

    // The projected back uses the photographed room or its luminous tile.
    // The side returns receive a smaller, softer sample of that same room.
    float2 projected = .5 + hit.xy/(metres+2.0*margin);
    float2 shift = (projected-aperture)*span;
    float2 dU = (dy.y*dx1-dx.y*dy1)/determinant;
    float2 dV = (dx.x*dy1-dy.x*dx1)/determinant;
    float2 offset = shift.x*dU + shift.y*dV;
    float amount = kind == 2 ? .5 : (kind == 1 ? .54 : .69);
    // A small number of shop meshes turn the light map on its side.
    // These photographs were stored bottom-up. Only correct an unambiguous
    // quarter turn or inversion. Grids and fabric keep their authored axes.
    bool turned = false;
    if (kind == 3) {
        float2 rightU = dU * span.x/metres.x;
        float2 rightV = dV * span.y/metres.y;
        float2 upUV = upInRoom.x*rightU + upInRoom.y*rightV;
        float2 sideUV = upInRoom.y*rightU - upInRoom.x*rightV;
        if (abs(upUV.x)>max(.02,5*abs(upUV.y)) &&
            abs(sideUV.y)>max(.02,5*abs(sideUV.x))) {
            uv1=uv1.yx; offset=offset.yx; dx1=dx1.yx; dy1=dy1.yx;
            upUV=upUV.yx;
            turned=true;
        }
        if (upUV.y < -max(.02,5*abs(upUV.x))) {
            uv1.y=-uv1.y; offset.y=-offset.y; dx1.y=-dx1.y; dy1.y=-dy1.y;
            turned=true;
        }
    }
    float2 sampleUV = mcRoomUV(uv1,offset*amount,kind);
    float footprint = 1.0 + wall*1.12;
    float3 behind = tex1.SampleGrad(smp1,sampleUV,dx1*footprint,dy1*footprint).rgb;
    float3 projectedLamp = saturate(behind*tfactor.rgb);

    // Carry the existing exposure and tint. The occupancy map controls
    // emission. A side wall is lit only by the light in its own room.
    float3 source = 1.22*mcWindowRadiance(t0,t1,mcEmissive(t0,t1));
    float energy = mcLargest(source);
    float3 oldLamp = mcLinear(saturate(t1.rgb*tfactor.rgb));
    float3 radiance = mcLinear(projectedLamp) * energy / max(1e-6,mcLargest(oldLamp));
    if (turned) {
        radiance = 1.22*mcWindowRadiance(t0,float4(behind,1),mcLinear(projectedLamp)*saturate(t0.a));
    }
    float2 nearEdge = min(aperture,1.0-aperture)*metres;
    float clearance = min(nearEdge.x,nearEdge.y);
    float revealAO = smoothstep(0,reveal,clearance);
    float edgeLight = .72+.28*revealAO;
    float wallLight = lerp(1.0,.55+.13*ceiling-.12*floorLight+.18*z/roomDepth,wall);
    float3 interior = lerp(source*1.08,radiance,kind == 2 ? .4 : (turned ? .99 : .78))*edgeLight*wallLight;
    // Secondary window grids encode occupancy but have only a few texels
    // per room. Recover structure on the intersected wall, not on the pane.
    if (kind == 1) {
        float2 rightInRoom = float2(upInRoom.y,-upInRoom.x);
        float2 local = float2(dot(hit.xy,rightInRoom),dot(hit.xy,upInRoom));
        float2 size = float2(dot(metres+2.0*margin,abs(rightInRoom)),
                             dot(metres+2.0*margin,abs(upInRoom)));
        float surface = mcRoomProfile(local,size,z,roomDepth,wall,ceiling,floorLight,
                                      floor(uv1*8.0),max(length(px),length(py)));
        float profile = smoothstep(5,16,min(spanPixels.x,spanPixels.y));
        interior *= lerp(1.0,surface,profile);
    }
    // Anti-aliased reveal near the frame follows the ray, not the camera.
    float2 entry = distanceToFrame / max(abs(slope),1e-5);
    float visible = smoothstep(0,reveal,min(entry.x,entry.y));
    interior *= .42 + .58*visible;
    // Narrow glass reflection and a bright bevel stay locked to the
    // foreground, while the room moves. No extra light on unoccupied cells.
    float reflection = mcFresnel(.041,face);
    float trim = (1.0-revealAO)*smoothstep(0,.36*reveal,clearance);
    float3 glass = mcLinear(saturate(fogcolor.rgb)) + source*.27;
    interior = interior*(1.0-.35*reflection) + glass*(reflection+.31*trim);
    // Protect existing highlights and the occupancy of darker panes.
    float budget = min(energy*1.34+.012, max(.92,energy));
    if (turned) budget=max(budget,min(.85,energy*1.6+.12));
    interior *= min(1.0,budget/max(1e-6,mcLargest(interior)));
    float3 result = max(0,lit + (interior-source)*(gate*visibility));
    return result;
}
