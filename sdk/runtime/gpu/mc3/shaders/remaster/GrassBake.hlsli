// A 4 m seamless patch of clipped lawn. All coordinates in this function
// describe the bed itself, including where two tufts overlap. The result
// is baked once with its tangent normals and a full chain of mip levels.
// R = exposed blade, G = crown height, B = roughness, A = dry pigment.
float4 bakeTurf(float2 uv) {
    const int cells = 224;
    float2 q = uv * cells;
    int2 cell = (int2)floor(q);
    float2 f = frac(q);
    float crop = noise(uv, 17, 1439);
    float moss = noise(uv, 49, 719);
    float mulch = noise(uv, 501, 5431);
    float thatch = noise(uv, 823, 31233);
    float2 lean = offsetField(uv, 13, 1447);
    float dryness = noise(uv, 8, 4483);
    float under = .19 + crop*.24 + moss*.135 + mulch*.12 + thatch*.095;
    float highest = 0, crowded = 0, tip = 0, straw = 0;
    float pixelWidth = float(cells) / float(dimension);
    // Each tuft has three curved tapered leaves. The maximum reach stays
    // inside the neighbouring cells, including at the tile boundaries.
    [loop] for (int j=-1; j<=1; ++j) {
        [loop] for (int i=-1; i<=1; ++i) {
            int2 offset = int2(i,j);
            int2 c = (cell+offset+cells) % cells;
            uint h = bits(uint(c.x)+65537u*uint(c.y)+0x7087u);
            float2 root = float2(offset)+.12+.76*float2(h&1023u,(h>>10)&1023u)/1023.0;
            float2 d = f-root;
            if (dot(d,d)>1.21) continue;
            uint shape = bits(h+3911u);
            float2 direction = float2(shape&1023u,(shape>>10)&1023u)/511.5-1.0;
            float height = .53 + float(h>>20)*(.36/4095.0);
            [unroll] for (int leaf=0; leaf<3; ++leaf) {
                uint s = bits(h+uint(leaf)*971u);
                float2 axis = direction+lean*1.25;
                axis *= rsqrt(max(.0001,dot(axis,axis)));
                float reach = .53+.51*float(s&255u)*(1.0/255.0);
                float along = dot(d,axis)/reach;
                float t = saturate(along);
                float curve = (float((s>>8)&255u)/255-.5)*t*(1-t)*.77;
                float lateral = dot(d,float2(-axis.y,axis.x))+curve;
                float width = (.094+.063*float((s>>16)&255u)/255.0)*(1.0-.82*t);
                float sdf = max(abs(lateral)-width,abs(along-.5)*reach-.50*reach);
                float coverage = saturate(.5-sdf/pixelWidth);
                float ridge = saturate(1.0-abs(lateral)/max(width,.01));
                float crest = height*(.25+.75*t*(1.9-.94*t));
                float winner = crest*coverage;
                if (winner>highest) {
                    highest = winner;
                    tip = coverage*(.13+.44*t+.19*ridge+.24*(float(s>>24)/255.0));
                    straw = coverage*smoothstep(.86,1,float((s>>8)&255u)/255.0);
                }
                crowded += coverage;
                direction = mul(float2x2(-.373,-.9278,.9278,-.373),direction);
            }
        }
    }
    float light = .12+.21*thatch+.19*moss+.52*tip+.11*saturate(crowded*.7);
    float h = under*.64+highest*.43+.055*tip;
    float rough = .90-.25*tip-.085*mulch;
    float dry = .04+.27*dryness+.22*(1-moss)+straw*.62;
    return saturate(float4(light,h,rough,dry));
}
