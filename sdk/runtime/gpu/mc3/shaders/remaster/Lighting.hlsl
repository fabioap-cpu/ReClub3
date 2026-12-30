// MC3 Remaster. Scene lighting runs before the title downsamples colour
// for speed blur and before it draws the HUD. Coordinates use +Z forward.
#include "MaterialMath.hlsli"

struct ScreenVertex {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

ScreenVertex Triangle(uint id : SV_VertexID) {
    ScreenVertex v;
    v.uv = float2((id << 1) & 2, id & 2);
    v.position = float4(v.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return v;
}

Texture2D<float4> colour : register(t0);
Texture2D<float> depthBuffer : register(t1);
Texture2D<float4> attributes : register(t2);
Texture2D<float4> glow : register(t3);
SamplerState bilinearClamp : register(s0);
SamplerState nearestClamp : register(s1);

cbuffer Scene : register(b0) {
    float4 rays;         // view ray XY = uv * rays.xy + rays.zw
    float4 depth;        // view Z = depth.x / (device depth + depth.y)
    float4 size;         // render width, height, reciprocal width and height
    float4 atmosphere;   // title fog colour and Remaster intensity
};

float viewZ(float hardwareZ) {
    return min(depth.x / max(hardwareZ + depth.y, 0.000001), 8192.0);
}
float3 positionAt(float2 uv, float distanceZ) {
    return float3(uv * rays.xy + rays.zw, 1) * distanceZ;
}
float2 imageAt(float3 p) {
    return (p.xy / max(p.z, 0.001) - rays.zw) / rays.xy;
}
float3 unpackNormal(float2 encoded) {
    float3 n = float3(encoded, 1.0 - abs(encoded.x) - abs(encoded.y));
    n.xy -= (step(0, n.xy) * 2.0 - 1.0) * saturate(-n.z);
    return mcUnit(n);
}

// Work at quarter resolution, with a soft knee. Neutral bright surfaces
// contribute less than small saturated signs, signal lights and lamp cores.
float3 brightSample(float2 uv) {
    float3 rgb = colour.SampleLevel(bilinearClamp, uv, 0).rgb;
    float peak = max(rgb.r, max(rgb.g, rgb.b));
    float chroma = peak - min(rgb.r, min(rgb.g, rgb.b));
    float hot = smoothstep(0.54, 0.98, peak);
    float3 source = mcLinear(rgb);
    return source * hot * (0.72 + 0.95 * chroma);
}
float4 Highlights(ScreenVertex v) : SV_Target {
    float2 d = size.zw * 1.15;
    float3 sum = brightSample(v.uv);
    sum += brightSample(v.uv + float2( d.x,  d.y));
    sum += brightSample(v.uv + float2(-d.x,  d.y));
    sum += brightSample(v.uv + float2( d.x, -d.y));
    sum += brightSample(v.uv + float2(-d.x, -d.y));
    return float4(sum * 0.20, 1);
}
float4 Scatter(ScreenVertex v) : SV_Target {
    uint w, h;
    colour.GetDimensions(w, h);
    float2 px = 1.0 / float2(w, h);
    float3 c0 = colour.SampleLevel(bilinearClamp, v.uv, 0).rgb * 0.16;
    static const float2 disk[8] = {
        float2(1,0), float2(.707,.707), float2(0,1), float2(-.707,.707),
        float2(-1,0), float2(-.707,-.707), float2(0,-1), float2(.707,-.707)
    };
    [unroll] for (int j=0; j<8; ++j) {
        float2 offset = disk[j] * px;
        c0 += colour.SampleLevel(bilinearClamp, v.uv + offset * 1.35, 0).rgb * 0.071;
        c0 += colour.SampleLevel(bilinearClamp, v.uv + offset * 3.9, 0).rgb * 0.034;
    }
    return float4(c0, 1);
}

float sampleDistance(float2 uv) {
    return viewZ(depthBuffer.SampleLevel(nearestClamp, uv, 0));
}

static const float mcUnknownOpaque = 15.0;
float mcMaterialAt(float raw,float4 surface) {
    if (surface.z >= 1 && abs(raw-surface.w)<max(.00000020,raw*.0016))
        return floor(surface.z);
    // Geometry can still be resolved without an authored material. Keep
    // this as a distinct diffuse class and exclude sky/empty depth.
    return raw > 0 ? mcUnknownOpaque : 0;
}

float3 mcDepthNormal(float2 uv,float3 centre) {
    float2 dx = float2(size.z,0);
    float2 dy = float2(0,size.w);
    float left = sampleDistance(uv-dx), right = sampleDistance(uv+dx);
    float top = sampleDistance(uv-dy), bottom = sampleDistance(uv+dy);
    // Use the nearest-depth neighbour at silhouettes rather than mixing
    // the car's edge with a road or building behind it.
    float3 x = abs(left-centre.z)<abs(right-centre.z) ?
        centre-positionAt(uv-dx,left) : positionAt(uv+dx,right)-centre;
    float3 y = abs(top-centre.z)<abs(bottom-centre.z) ?
        centre-positionAt(uv-dy,top) : positionAt(uv+dy,bottom)-centre;
    float3 normal = mcUnit(cross(x,y));
    return dot(normal,centre)>0 ? -normal : normal;
}

float nearOcclusion(float3 position, float3 normal, float2 uv) {
    // Each direction contributes only its highest blocker. This avoids
    // counting a long wall repeatedly as multiple layers of occlusion.
    static const float2 directions[4] = {
        float2(1,0),float2(0,1),float2(.707107,.707107),float2(-.707107,.707107)
    };
    float2 radius=min(1.85/(abs(rays.xy)*position.z),.082);
    float occlusion=0;
    [unroll] for (int axis=0;axis<4;++axis) {
        [unroll] for (int side=-1;side<=1;side+=2) {
            float horizon=0;
            [unroll] for (int step=0;step<2;++step) {
                const float2 tap=uv+directions[axis]*radius*(side*(step ? .80 : .26));
                if (any(tap<=0) || any(tap>=1)) continue;
                float3 delta=positionAt(tap,sampleDistance(tap))-position;
                float distance2=dot(delta,delta);
                float above=dot(delta,normal)*rsqrt(distance2+.0025);
                float support=(1-smoothstep(.15,3.10,distance2))*smoothstep(.004,.045,distance2);
                horizon=max(horizon,saturate((above-.09)*1.32)*support);
            }
            occlusion+=horizon*(2-horizon);
        }
    }
    return saturate(occlusion*.155);
}

// Short reverse-Z reflection rays. Search in view space and refine the
// first visible crossing. An edge hit or a depth discontinuity must fade
// into the existing environment reflection, not replace it with black.
float4 traceScene(float3 p, float3 direction, float roughness) {
    float bias = max(0.06, p.z * 0.006);
    float stepLength = bias * 1.6;
    float start = 0.0;
    float4 reflection = 0;
    [loop] for (int stepIndex = 0; stepIndex < 22; ++stepIndex) {
        float3 next = p + direction * stepLength;
        if (next.z < depth.z || stepLength >= 125.0) break;
        float2 uv = imageAt(next);
        if (any(uv <= 0.0) || any(uv >= 1.0)) break;
        float gap = next.z - sampleDistance(uv);
        if (gap > 0) {
            if (start == 0.0 && gap > bias) break;
            float a = start, b = stepLength;
            [unroll] for (uint j = 0; j < 5; ++j) {
                float mid = (a + b) * 0.5;
                float3 test = p + direction * mid;
                if (test.z < sampleDistance(imageAt(test))) a = mid;
                else b = mid;
            }
            float3 hit = p + direction * b;
            uv = imageAt(hit);
            float thickness = 0.13 + hit.z * 0.053;
            float error = abs(hit.z - sampleDistance(uv));
            float2 border = min(uv, 1.0 - uv);
            float fade = smoothstep(0.0, 0.055, min(border.x, border.y));
            fade *= (1.0 - smoothstep(thickness * 0.3, thickness, error));
            fade *= smoothstep(bias, 3.5 * bias, b) * (1.0 - smoothstep(60.0, 125.0, b));
            float spread = (1.2 + 5.2 * saturate(b / hit.z)) * roughness * roughness;
            float2 dx = float2(spread * size.z, 0);
            float2 dy = float2(0, spread * size.w * 1.8);
            float3 sceneLight = mcLinear(colour.SampleLevel(bilinearClamp, uv, 0).rgb) * .32;
            sceneLight += mcLinear(colour.SampleLevel(bilinearClamp, uv + dx, 0).rgb) * .17;
            sceneLight += mcLinear(colour.SampleLevel(bilinearClamp, uv - dx, 0).rgb) * .17;
            sceneLight += mcLinear(colour.SampleLevel(bilinearClamp, uv + dy, 0).rgb) * .17;
            sceneLight += mcLinear(colour.SampleLevel(bilinearClamp, uv - dy, 0).rgb) * .17;
            float3 lightHalo = glow.SampleLevel(bilinearClamp, uv, 0).rgb;
            reflection = float4(sceneLight + lightHalo * (0.50 + roughness), fade);
            break;
        }
        start = stepLength;
        stepLength = stepLength * 1.27 + 0.07;
    }
    return reflection;
}

// Half resolution stores the radiance *difference*, not the scene. The
// underlying full resolution diffuse texture is never downsampled.
float4 Indirect(ScreenVertex v) : SV_Target {
    float raw = depthBuffer.SampleLevel(nearestClamp, v.uv, 0);
    float4 attributesAtPixel = attributes.SampleLevel(nearestClamp, v.uv, 0);
    float distanceZ = viewZ(raw);
    float4 result = float4(0, 0, 0, distanceZ);
    float material = mcMaterialAt(raw,attributesAtPixel);
    if (material == 0 || distanceZ > 155.0) return result;
    bool fromDepth = material==mcUnknownOpaque;
    float3 p = positionAt(v.uv, distanceZ);
    float3 normal = fromDepth ? mcDepthNormal(v.uv,p) : unpackNormal(attributesAtPixel.xy);
    float3 incident = mcUnit(p);
    float noV = saturate(dot(normal, -incident));
    float roughness = frac(attributesAtPixel.z);
    bool road = material == 4;
    bool coat = material == 1 || material == 2;
    float3 source = mcLinear(colour.SampleLevel(nearestClamp, v.uv, 0).rgb);
    float visibility = 1.0 - smoothstep(50, 155, distanceZ);
    float contact = nearOcclusion(p, normal, v.uv);
    float3 change = -source * min(0.58, contact * (fromDepth ? .42 : (coat ? .72 : 1.12)));
    if (road) {
        float3 bounced = reflect(incident, normal);
        float4 hit = traceScene(p + normal * (0.018 + distanceZ * 0.0014), bounced, roughness);
        float fresnel = mcFresnel(road ? 0.038 : 0.052, noV);
        float strength = road ? 0.15 + 0.45 * fresnel : 0.09 + 0.53 * fresnel;
        float lobe = saturate(1.0 - roughness * 0.88);
        float3 reflected = hit.rgb * (road ? 1.08 : 0.96);
        change += (reflected - source * 0.39) * strength * lobe * hit.a * (1.0 - contact * 0.55);
    }
    result.rgb = change * visibility;
    return result;
}

// Preserve edges at kerbs and car silhouettes when recovering the lower
// resolution lighting. Reject samples from the opposite side of an edge.
float3 filteredLight(float2 uv, float distanceZ) {
    uint w, h;
    attributes.GetDimensions(w, h);
    float2 dim = float2(w, h);
    float2 pointInHalf = uv * dim - 0.5;
    float2 cell = floor(pointInHalf);
    float2 part = frac(pointInHalf);
    float3 sum = 0;
    float covered = 0;
    [unroll] for (int k = 0; k < 4; ++k) {
        float2 offset = float2(k & 1, k >> 1);
        float2 at = (cell + offset + 0.5) / dim;
        float4 tap = attributes.SampleLevel(nearestClamp, at, 0);
        float2 weights = 1.0 - abs(part - offset);
        float match = 1.0 - smoothstep(0.005, 0.055, abs(tap.a - distanceZ) / max(distanceZ, 0.1));
        float weight = weights.x * weights.y * match;
        sum += weight * tap.rgb;
        covered += weight;
    }
    return sum / max(0.25, covered);
}

float4 Composite(ScreenVertex v) : SV_Target {
    float4 pixel = colour.SampleLevel(nearestClamp, v.uv, 0);
    float3 original = mcLinear(pixel.rgb);
    float distanceZ = sampleDistance(v.uv);
    float3 scatter = glow.SampleLevel(bilinearClamp, v.uv, 0).rgb;
    float3 light = max(0, original + filteredLight(v.uv, distanceZ));
    float3 air = saturate(atmosphere.rgb);
    float night = 1.0 - smoothstep(0.27, 0.66, mcLuma(air));
    float horizon = saturate(1.0 - abs(v.uv.y * rays.y + rays.w) * 2.0);
    float volume = (1.0 - exp2(-min(distanceZ, 550.0) * 0.0105)) * (0.25 + 0.75 * horizon);
    float3 mist = lerp(air, float3(0.47, 0.395, 0.345), 0.54 * night);
    light = lerp(light, mcLinear(mist), volume * (0.042 + night * 0.084));
    light += scatter * (0.058 + 0.322 * night);
    float brightness = mcLuma(light);
    float strength = night * (1.0 - smoothstep(0.14, 0.64, brightness));
    float3 tone = lerp(float3(0.975, 1.0, 1.022), float3(1.082, 1.026, 0.954),
                       smoothstep(0.006, 0.18, brightness));
    light *= lerp(1, tone, strength);
    light = lerp(mcLuma(light).xxx, light, 1.0 + 0.035 * strength);
    // Soft shoulder on highlights only. Preserve the title's alpha because
    // the speed blur and subsequent emissive passes also consume this RT.
    float3 highlight = max(light - 0.72, 0);
    light = min(0.72, light) + highlight / (1.0 + 2.8 * highlight);
    return float4(lerp(pixel.rgb, mcEncoded(light), atmosphere.a), pixel.a);
}
