// Bake five seamless measured-scale materials on the GPU at scene start.
// PavingBase returns diffuse multiplier / height / dry roughness / water
// retention. PavingNormal converts the same height into tangent-space XY.
// All frequencies are integer periods to keep seams out of the mip chain.
struct Input { float4 position : SV_Position; float2 uv : TEXCOORD0; };
cbuffer Bake : register(b0) {
    uint layer;
    uint dimension;
    float metres;
    float depthInMetres;
};
Texture2DArray<float4> source : register(t0);

uint bits(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
float randomAt(int2 p, int period, uint seed) {
    int2 cell = (p + period*8) % period;
    return (bits(uint(cell.x) + 65537u*uint(cell.y) + seed) >> 8) * (1.0/16777216.0);
}
float noise(float2 uv, int count, uint seed) {
    float2 q = uv*count;
    int2 c = (int2)floor(q);
    float2 t = frac(q);
    t = t*t*(3.0-2.0*t);
    float u = lerp(randomAt(c,count,seed),randomAt(c+int2(1,0),count,seed),t.x);
    float v = lerp(randomAt(c+int2(0,1),count,seed),randomAt(c+1,count,seed),t.x);
    return lerp(u,v,t.y);
}
float2 offsetField(float2 p, int count, uint seed) {
    return float2(noise(p,count,seed),noise(p,count,seed+29387u))-0.5;
}

// F1 and F2 of a jittered lattice. F2-F1 is continuous across cell
// boundaries. The seed of the winner varies the mineral grain and colour.
float3 stone(float2 uv, int count, uint seed) {
    float2 q=uv*count;
    int2 cell=(int2)floor(q);
    float2 f=frac(q);
    float first=10, second=10, id=0;
    [unroll] for (int j=-1;j<=1;++j)
    [unroll] for (int i=-1;i<=1;++i) {
        int2 d=int2(i,j);
        float2 r=float2(randomAt(cell+d,count,seed),randomAt(cell+d,count,seed+3781u));
        float2 v=d+0.07+0.86*r-f;
        float dist=dot(v,v);
        second=min(second,max(first,dist));
        id=dist<first ? r.x : id;
        first=min(first,dist);
    }
    return float3(sqrt(first),sqrt(second)-sqrt(first),id);
}

float4 bitumen(float2 uv) {
    float2 warp = offsetField(uv,9,21u)*0.064 + offsetField(uv,31,375u)*0.016
                + offsetField(uv,119,629u)*0.0045 + offsetField(uv,391,11239u)*0.0016;
    float macro = noise(uv,4,3839u);
    float wear = noise(uv + warp*0.21,17,739u);
    float grit = noise(uv,106,1087u);
    float chips = noise(uv,294,217u);
    float pores = noise(uv,1307,1231u);
    float spark = noise(uv,2819,389u);
    float3 gravel = stone(uv,654,7373u);
    float aggregate = smoothstep(.032,.21,gravel.y) * (1-smoothstep(.22,.62,gravel.x));
    float stoneTone = (gravel.z - .28)*aggregate;
    float3 cell = stone(uv+warp,6,91333u);
    float3 fractured = stone(uv+warp*0.78,14,8201u);
    float damage = smoothstep(.37,.68,wear*.52+macro*.31+grit*.17);
    // Asphalt cracks die out between stressed patches. Closed cellular
    // borders read as paving blocks when the parallax magnifies the joins.
    float breakage = smoothstep(.31,.67,noise(uv+warp*.74,27,5153u));
    float crackMask = damage*breakage;
    float width = .004 + .012*damage + .005*chips;
    float crack = (1-smoothstep(.002,width,cell.y)) * crackMask;
    float branch = (1-smoothstep(.002,.016,fractured.y)) * crackMask * (1-smoothstep(.02,.16,cell.y));
    crack=max(crack,branch*.72);
    float split = (1-smoothstep(.005,.047,cell.y))*crackMask;
    float seam = smoothstep(.80,.84,noise(uv+warp*.45,3,4711u));
    float fresh = smoothstep(.64,.86,noise(uv+warp*.09,8,833u)) * (1-split);
    float voids = smoothstep(.76,.94,pores)*smoothstep(.41,.70,chips);
    float grade = (macro-.5)*.11 + (wear-.5)*.16 + (grit-.5)*.20;
    float grain = .18*(gravel.z-.5)+.37*stoneTone+.32*(chips-.5)+.26*(pores-.5)+.22*(spark-.5);
    float tone = .45 + grade + grain - seam*.092 - fresh*.095;
    tone *= (1 - .86*crack)*(1-.24*split)*(1-.45*voids);
    float h = .46 + .08*(wear-.5)+.08*(grit-.5)+.06*(chips-.5)+.032*(pores-.5)
              + .072*aggregate + .024*(spark-.5) - .073*voids - .30*crack - .09*split + seam*.075;
    float rough = .61 + .17*(wear-.5) + .18*(chips-.5) + .13*(grit-.5)
                + .16*split + .16*voids - .12*fresh - .068*aggregate;
    float basin = noise(uv+warp*.35,5,953u)*.45 + noise(uv,13,5431u)*.29 +
                  noise(uv,41,433u)*.13 + (1-grit)*.08 + pores*.05;
    return saturate(float4(tone,h,rough,basin));
}

// Fired pavers, brushed cement and compact kerbstone. The AGE layout still
// defines the construction joints, edge markings, grates and cut stones.
// The independent physical map describes the surface between those joints.
float4 masonry(float2 uv, uint kind) {
    float a = noise(uv,4,37u);
    float b = noise(uv,22,7331u);
    float c = noise(uv,136,911u);
    float d = noise(uv,722,371u);
    float e = noise(uv,2101,17u);
    float pit = smoothstep(.70,.89,d) * smoothstep(.31,.77,c);
    float2 warp = .011*offsetField(uv,29,519u)+.002*offsetField(uv,164,971u);
    float groove = noise(float2(uv.x*2,uv.y*29),59,1183u)-.5;
    float chip = (1-smoothstep(.0,.06,stone(uv+warp,19,891u).y))*smoothstep(.51,.81,b);
    bool clay = kind==1;
    bool curb = kind==3;
    float sand = .12*(a-.5)+.16*(b-.5)+.20*(c-.5)+.26*(d-.5)+.19*(e-.5);
    float tone = .51+sand-(clay?.17:.31)*pit - .19*chip + (curb?.12:.033)*groove;
    float level = .53 + .11*(c-.5) + .042*(d-.5) + .034*(e-.5) -
                  (clay?.045:.115)*pit + (curb?.04:.018)*groove - .14*chip;
    float rough = (clay?.47:(curb?.70:.63))+.21*(b-.5)+.19*(d-.5)+.09*chip+.08*pit;
    float absorb = .27*a+.46*b+.19*c+.08*d;
    // Concrete uses the joints in the authored base map. The same
    // material also covers poured slabs and ramps, so do not stamp a
    // second set of square joints into its relief.
    if (!clay && !curb) return saturate(float4(tone,level,rough,absorb));
    float2 cellCount = clay ? float2(16,32) : float2(4,1);
    float2 coords = (uv+warp*.032)*cellCount;
    if (clay) coords.x += .5*(floor(coords.y)-2*floor(.5*coords.y));
    float2 distance = (.5 - abs(frac(coords)-.5))/cellCount;
    float width = curb ? distance.x : min(distance.x,distance.y);
    float grout = 1-smoothstep(clay?.00033:.00019,clay?.0011:.00078,width);
    float edge = 1-smoothstep(.00054, clay?.0022:.0018,width);
    float crevice = saturate(grout*.78+edge*.22);
    level -= crevice*(clay?.41:.345);
    tone *= 1 - (clay?.63:.5)*crevice;
    rough += .16*edge;
    absorb += .32*grout;
    return saturate(float4(tone,level,rough,absorb));
}
#include "GrassBake.hlsli"

float4 PavingBase(Input v) : SV_Target {
    [branch] if (layer==4) return bakeTurf(v.uv);
    [branch] if (layer==0) return bitumen(v.uv);
    return masonry(v.uv,layer);
}

float4 tap(int2 p) {
    int2 i = p & (int(dimension)-1);
    return source.Load(int4(i,0,0));
}
float4 PavingNormal(Input v) : SV_Target {
    int2 p = (int2)v.position.xy;
    float dx = tap(p+int2(1,0)).g-tap(p-int2(1,0)).g;
    float dy = tap(p+int2(0,1)).g-tap(p-int2(0,1)).g;
    float2 slope = float2(dx,dy)*(dimension*depthInMetres/(2*metres));
    float3 normal = normalize(float3(-slope,1));
    return float4(normal.xy*.5+.5,0,1);
}

float4 PavingLevel(Input v) : SV_Target {
    int2 p = 2*(int2)v.position.xy;
    return .25*(tap(p)+tap(p+int2(1,0))+tap(p+int2(0,1))+tap(p+1));
}
