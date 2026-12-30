// The root bed is evaluated at one physical location for the base pass,
// micro-surface normals, the reflectance target and the local lights.
struct TurfField {
    float3 pigment;
    float3 normal;
    float rough, cover;
};

static TurfField mcResolvedTurf;

// The paths and memorial plaques are authored in the level UVs. These
// bounds come from the corresponding texture pages in the AGE banks.
// Do not derive grass coverage from general RGB thresholds.
float turfFootprint(float layout, float2 uv, float ragged) {
    float2 tile = frac(uv);
    if (layout == 2) { // San Diego, worn path across the middle of the tile
        return smoothstep(.292,.390,abs(tile.y-.488)+ragged*.06);
    }
    if (layout == 3) { // Sand at the upper edge
        return smoothstep(.22,.46,tile.y+ragged*.048);
    }
    if (layout == 5) { // Atlanta, two slabs in a 256-square lawn
        float2 p = tile*256;
        float dx = abs(abs(p.x-128)-65.0)-34.5;
        float dy = abs(p.y-210.5)-18.5;
        return smoothstep(-1,4,max(dx,dy));
    }
    return 1;
}

TurfField mcTurfField(VOut i, float4 original) {
    float3 view = mcUnit(-i.viewPosition);
    float3 face = mcUnit(cross(ddx(i.viewPosition),ddy(i.viewPosition)));
    if (dot(face,view)<0) face = -face;
    float3 axisX = c[0].xyz;
    float3 axisZ = c[1].xyz;
    float3 axisY = c[2].xyz;
    float2 world = mcGround(i).xz;
    float layout = c[7].y;
    float wet = saturate((c[3].x-.22)*1.28);
    float vigour = mcAggregate(world*.48,897.0);
    float clump = mcAggregate(world*4.5,651.0);
    float distant = smoothstep(5.5,26,length(i.viewPosition));
    clump *= lerp(.85,.42,distant);
    float tuft = mcAggregate(world*13.9,547.0)*mcDetailWeight(world*13.9);
    float ragged = .87*clump+.55*tuft;
    float cover = turfFootprint(layout,i.tc0.xy,ragged);
    // The hedge and its crown can share a page. No roots on vertical faces.
    float level = dot(axisY,face);
    cover *= smoothstep(.47,.80,abs(level));
    float noV = saturate(dot(face,view));
    float3 planar = view-face*noV;
    float2 v = float2(dot(planar,axisX),dot(planar,axisZ));
    float2 bend = float2(mcAggregate(world*.42,993.0),mcAggregate(world*.51,4391.0));
    float2 uv = world*.25+bend*.049;
    float2 gx = ddx(uv), gy = ddy(uv);
    float2 hit = mcPavingHit(uv,4,v,noV,4,.048*cover,gx,gy,.17*wet);
    float3 address = float3(hit,4);
    float4 bed = rockData.SampleGrad(detailWrap,address,gx,gy);
    float2 tangent = 2*rockNormal.SampleGrad(detailWrap,address,gx,gy)-1;
    // A second, differently oriented sample supplies clippings and
    // disorganised dry blades. Reorient the derivative into the first frame.
    float2 fine = float2(-uv.y,uv.x)*.438 + float2(.439,.198);
    float2 fx=ddx(fine), fy=ddy(fine);
    fine += float2(uv.y-hit.y,hit.x-uv.x)*.438;
    float4 detail = rockData.SampleGrad(detailWrap,float3(fine,4),fx,fy);
    float2 fineSlope = 2*rockNormal.SampleGrad(detailWrap,float3(fine,4),fx,fy)-1;
    float2 slope = tangent + float2(fineSlope.y,-fineSlope.x)*.48;
    float3 crease = slope.x*axisX+slope.y*axisZ;
    crease -= face*dot(face,crease);
    float height = .009*clump+.004*tuft+.006*detail.g;
    float3 crown = mcBumpNormal(i.viewPosition,height,view);

    // From cool chlorophyll at the roots to yellow-green tips. The extra
    // pheophytin tone in Tokyo follows the warmer, drier original ground.
    float straw = saturate(bed.a*1.28+vigour*.51+clump*.16+detail.a*.53-.32);
    if (layout==4) straw = saturate(straw+.39);
    float tips = saturate((bed.r-.48)*1.38 + (detail.r-.50)*.93+
                          (bed.g-.49)*.58 + clump*.47 + tuft*.59 + .51);
    float3 deep = lerp(float3(.021,.048,.016),float3(.077,.078,.027),straw);
    float3 fresh = lerp(float3(.115,.173,.042),float3(.214,.165,.065),straw);
    float3 leaf = lerp(deep,fresh,tips);
    // Mown verges still expose soil through thinner patches. The
    // low-frequency breakup must be stable when the blade mesh fades.
    float open = saturate(.53+vigour*.76+clump*.86+tuft*.63);
    float worn = smoothstep(.15,.55,straw)*smoothstep(.59,.87,detail.a*.73+.27*bed.a);
    leaf = lerp(leaf,float3(.118,.099,.063),.37*worn);
    leaf *= (.78+open*.33)*(1-.20*wet);
    float contact=smoothstep(.18,.62,bed.g+.18*open);
    leaf *= (.60+.40*contact)*(.78+.36*vigour+.21*clump);
    float3 ground = mcLinear(original.rgb);
    float3 earth = ground*(.69+.66*detail.g+.38*tuft);
    if (layout == 5) earth = ground;
    TurfField result;
    result.pigment = lerp(earth,leaf,cover);
    result.normal = mcUnit(lerp(face,crown,.64*cover)+crease*cover*.85);
    result.rough = lerp(.69,clamp(bed.b-.26*wet+.04*clump,.38,.93),cover);
    result.cover = cover;
    return result;
}
