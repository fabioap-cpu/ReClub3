// Instanced, tapered, depth-writing blades. Roots are fixed to cells on
// the original ground triangles in world space. No camera-facing sprites.
cbuffer Lawn : register(b0) {
    float4 rays, depth;
    float4 axisX, axisZ, axisY;
    float4 weather; // humidity, inverse width, inverse height, fade end
};

struct Tuft {
    float3 root : ATTR0;
    uint seed : ATTR1;
};
struct Blade {
    float4 clip : SV_Position;
    float3 tint : COLOR0;
    float3 normal : TEXCOORD0;
    float rough : TEXCOORD1;
    float exposure : TEXCOORD2;
};

uint mixBits(uint h) {
    h ^= h>>16;
    h *= 0x7feb352du;
    h ^= h>>15;
    h *= 0x846ca68bu;
    return h^(h>>16);
}

Blade GrassVertex(Tuft root,uint vid : SV_VertexID) {
    // Three bent leaves, each a tapered strip. The shared ends are
    // repeated to break the strip without an index buffer. Pattern and
    // tip direction are stable under both camera and lighting motion.
    uint blade=min((vid+1)/7,2u);
    int slot=clamp(int(vid)-int(blade)*7,0,4);
    uint random = mixBits((root.seed&0x00ffffffu)+blade*97499u);
    float growth = float((root.seed>>24)&127u)/127.0;
    uint choice=mixBits(random+52291u);
    float2 azimuth=float2(random&1023u,(random>>10)&1023u)*(2.0/1023)-1;
    azimuth*=rsqrt(dot(azimuth,azimuth)+.0001);
    float3 X=axisX.xyz*float3(1,1,-1);
    float3 Z=axisZ.xyz*float3(1,1,-1);
    float3 up=axisY.xyz*float3(1,1,-1);
    float3 along=azimuth.x*X+azimuth.y*Z;
    float3 across=azimuth.x*Z-azimuth.y*X;
    float seed=float(choice&65535u)/65535;
    float phase=float(random>>20)/4095;
    float limit=weather.w*(.61+.39*float(root.seed&1023u)/1023);
    float fade=1-smoothstep(limit*.64,limit,length(root.root));
    float t=slot==4?1:(slot>=2?.56:0);
    float side=slot==4?0:((slot&1)==0?-1:1);
    // Close tufts have a mix of short leaves and longer seedling blades.
    // Vary height and thickness independently to break the uniform bed.
    float tall=smoothstep(.70,.98,seed);
    float height=(lerp(.052,.185,growth)*lerp(.72,1.33,seed)+.072*tall)*fade;
    float lean=height*(.18+.88*phase);
    float width=(.0048+.0071*phase)*lerp(.82,1.18,growth)*(1-.84*t)*sqrt(fade);
    float3 p=root.root+along*((seed-.5)*.02);
    p+=along*(lean*t*(.24+.76*t))+across*(width*side);
    p+=up*(height*(t*(1.12-.12*t))-.006*(1-t));
    float3 normal=normalize(up+along*(1.06-.7*t)+across*side*.53);
    // Warm dry stems and darker, cooler lower blades share the same
    // chlorophyll distribution as the relief on the ground.
    float straw = saturate(.06+.36*float(choice>>16)/65535+.42*(1-growth)+
                           ((root.seed&0x80000000u)!=0 ? .31 : 0));
    float3 pigment=lerp(float3(.045,.091,.022),float3(.216,.171,.065),straw);
    float level=lerp(.15+.23*phase,1.55+.81*seed,t*t*.43+t*.57);
    Blade result;
    result.normal=normal;
    result.tint=pigment*level*(1-.18*weather.x);
    result.rough=.77+.106*phase-.23*weather.x;
    result.exposure=lerp(.65,1,t);
    float2 q=(p.xy-rays.zw*p.z)/rays.xy;
    result.clip=float4(q*float2(2,-2)+float2(-p.z,p.z),depth.x-depth.y*p.z,p.z);
    return result;
}

struct TurfOutput {
    float4 colour : SV_Target0;
    float4 surface : SV_Target1;
    float4 reflectance : SV_Target2;
    float4 materialLight : SV_Target3;
};

TurfOutput GrassPixel(Blade i) {
    float3 n = normalize(i.normal);
    n /= max(dot(abs(n),float3(1,1,1)),.0001);
    float2 oct = n.z>=0 ? n.xy : (1-abs(n.yx))*(step(0,n.xy)*2-1);
    float3 raw = 1.055*pow(max(i.tint,.00314),1.0/2.4)-.055;
    float3 indirect = saturate(i.tint*float3(.224,.244,.268));
    float3 encoded = lerp(12.92*indirect,1.055*pow(indirect,1.0/2.4)-.055,step(.0031308,indirect));
    TurfOutput o;
    o.colour = float4(encoded,0);
    o.surface = float4(oct,13+i.rough,i.clip.z);
    o.reflectance = float4(raw,0);
    o.materialLight = float4(0,0,0,i.exposure);
    return o;
}
