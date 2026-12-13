#pragma once

#include <string>

namespace Shaders {

inline constexpr const char* kOverlayHLSL_Part1 = R"HLSL(
cbuffer FrameCB : register(b0) {
    float2 uScreenSize;
    float  uTime;
    float  uOpacity;

    float  uDpiScale;
    float  uFrostHeight;
    float  uGarlandEnabled;
    float  uMonitorSeed;

    float  uSnowStyle;
    float  uSnowShape;
    float  uBlurDirX;
    float  uBlurDirY;

    float  uCornerFrost;
    float  uHasMeltMap;
    float  uWeatherGust;
    float  uCornerWide;
};

static const float2 kQuadCorner[6] = {
    float2(-1.0, -1.0),
    float2( 1.0, -1.0),
    float2(-1.0,  1.0),
    float2(-1.0,  1.0),
    float2( 1.0, -1.0),
    float2( 1.0,  1.0)
};

static const float2 kQuadUV[6] = {
    float2(0.0, 0.0),
    float2(1.0, 0.0),
    float2(0.0, 1.0),
    float2(0.0, 1.0),
    float2(1.0, 0.0),
    float2(1.0, 1.0)
};

float2 PixelToNDC(float2 px) {
    float2 ndc = (px / uScreenSize) * 2.0 - 1.0;
    ndc.y = -ndc.y;
    return ndc;
}

float sdSegment(float2 p, float2 a, float2 b) {
    float2 pa = p - a;
    float2 ba = b - a;
    float h = saturate(dot(pa, ba) / max(dot(ba, ba), 1e-6));
    return length(pa - ba * h);
}

float sminPoly(float a, float b, float k) {
    float h = saturate(0.5 + 0.5 * (b - a) / max(k, 1e-5));
    return lerp(b, a, h) - k * h * (1.0 - h);
}

float sdTaperedSegment(float2 p, float2 a, float2 b, float ra, float rb) {
    float2 pa = p - a;
    float2 ba = b - a;
    float h = saturate(dot(pa, ba) / max(dot(ba, ba), 1e-6));
    return length(pa - ba * h) - lerp(ra, rb, h);
}

// Mirror a 30 degree wedge into six identical arms.
float2 snowWedge(float2 p) {
    p = abs(p);
    const float2 normal = float2(-0.5, 0.8660254);
    return abs(p - 2.0 * max(dot(p, normal), 0.0) * normal);
}

float sdSnowShapeClassic(float2 p, float seed, float radius) {
    float2 q = snowWedge(p);
    float2 branchDir = float2(0.5, 0.8660254);
    float width = lerp(0.044, 0.062, frac(seed * 13.7));
    float d = sdTaperedSegment(q, float2(0, 0), float2(0.90, 0), width, width * 0.62);

    // Keep the gaps between branches open even on small, distant crystals.
    float split = lerp(0.41, 0.56, frac(seed * 7.3));
    float branchLen = lerp(0.20, 0.33, frac(seed * 11.9));
    float2 root = float2(split, 0);
    d = min(d, sdTaperedSegment(q, root, root + branchDir * branchLen, width, width * 0.54));

    // Let the finer structures grow in gradually as a burst opens.
    float detail = smoothstep(7.5, 12.5, radius);
    if (seed < 0.28) {
        float2 tip = abs(q - float2(0.74, 0));
        float plate = dot(tip, float2(0.55, 0.835)) - 0.097 * detail;
        d = min(d, plate);
    } else {
        float2 fork = float2(split + 0.23, 0);
        float2 end = fork + branchDir * (0.18 * detail);
        d = min(d, sdTaperedSegment(q, fork, end, width * 0.74, width * 0.45));
    }
    if (seed > 0.60) {
        float hub = abs(q.x - lerp(0.07, 0.23, detail)) - lerp(0.07, 0.032, detail);
        d = min(d, hub);
    } else {
        d = min(d, q.x - lerp(0.09, 0.18, seed));
    }
    return d;
}

float sdSnowShapeOrganic(float2 p) {
    float r = length(p);
    float2 q = snowWedge(p.yx);

    float dHub  = r - 0.158;
    float dArm  = sdTaperedSegment(q, float2(0.0, 0.0), float2(0.835, 0.0), 0.051, 0.030);
    float dTine = sdTaperedSegment(q, float2(0.490, 0.024), float2(0.630, 0.248), 0.058, 0.024);

    float d = sminPoly(dHub, dArm, 0.120);
    d = sminPoly(d, dTine, 0.145);
    return d;
}

float sdSnowShapeGeometric(float2 p) {
    const float2 v = float2(0.3746066, -0.9271839);
    const float strokeR  = 0.075;
    const float spokeLen = 0.735;
    const float brStart  = 0.315;
    const float brLen    = 0.540;
    const float subOff   = 0.315;
    const float subLen   = 0.305;
    const float detStart = 0.298;
    const float detLen   = 0.752;

    const float2 rotCS[3] = {
        float2( 1.0,  0.0),
        float2(-0.5,  0.8660254),
        float2(-0.5, -0.8660254)
    };

    float d = 1e6;
    [unroll]
    for (int k = 0; k < 3; ++k) {
        float c = rotCS[k].x;
        float s = rotCS[k].y;
        float2 q = float2(p.x * c + p.y * s, -p.x * s + p.y * c);

        d = min(d, sdSegment(q, float2(0.0, 0.0), float2(spokeLen, 0.0)));
        float2 b0 = float2(brStart, 0.0);
        float2 b1 = b0 + v * brLen;
        d = min(d, sdSegment(q, b0, b1));
        float2 s0 = b0 + v * subOff;
        float2 s1 = s0 + float2(subLen, 0.0);
        d = min(d, sdSegment(q, s0, s1));
        d = min(d, sdSegment(q, v * detStart, v * detLen));
    }
    return d - strokeR;
}

float snowProjection(float tiltCos) {
    return sqrt(0.36 + 0.64 * tiltCos * tiltCos);
}

// The same crystal can be drifting, caught in a gust, or thrown by a click.
float4 shadeCrystal(float2 p, float radius, float tiltCos, int shapeIdx, float seed, float alpha, float3 light) {
    float d;
    if (shapeIdx == 1) {
        d = sdSnowShapeOrganic(p);
    } else if (shapeIdx == 2) {
        d = sdSnowShapeGeometric(p);
    } else {
        d = sdSnowShapeClassic(p, seed, radius);
    }

    // Work in screen pixels so the tips survive rotation and foreshortening.
    float px = radius * sqrt(snowProjection(tiltCos));
    float dist = d * px - max(0.0, 0.42 - 0.043 * px);
    float coverage = 1.0 - smoothstep(-0.67, 0.67, dist);
    float rim = (1.0 - smoothstep(0.0, 0.94, dist)) * 0.34;
    float glint = 1.0 - smoothstep(0.0, 0.16, abs(abs(tiltCos) - (0.50 + 0.34 * seed)));
    float3 col = lerp(float3(0.79, 0.88, 0.96), float3(1.0, 1.0, 1.0), saturate(coverage + 0.3 * glint));
    col = saturate(col + (light - max(light.r, max(light.g, light.b))) * 0.34);

    float a = saturate(alpha * uOpacity * (0.94 + 0.15 * glint));
    float edge = rim * (1.0 - coverage);
    return float4(col * coverage + float3(0.31, 0.44, 0.59) * edge, coverage + edge) * a;
}

float hash11(float p) {
    p = frac(p * 0.1031);
    p *= p + 33.33;
    p *= p + p;
    return frac(p);
}

float hash21(float2 p) {
    float3 p3 = frac(float3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.x + p3.y) * p3.z);
}

float3 hash32(float2 p) {
    float3 p3 = frac(float3(p.xyx) * float3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yxz + 33.33);
    return frac((p3.xxy + p3.yzz) * p3.zyx);
}

float softSparkle(float2 coord, float seed, float scale, float density, float speed, float extraPhase) {
    float2 p = coord * scale;
    float2 base = floor(p - 0.5);
    float2 seedOff = frac(float2(seed * 0.371, seed * 0.719)) * 127.0;
    float thresh = 1.0 - density;
    float acc = 0.0;

    [unroll]
    for (int dy = 0; dy <= 1; ++dy) {
        [unroll]
        for (int dx = 0; dx <= 1; ++dx) {
            float2 cell = base + float2((float)dx, (float)dy);
            float3 h = hash32(cell + seedOff);
            if (h.z > thresh) {
                float2 center = cell + 0.15 + h.xy * 0.70;
                float2 diff = p - center;
                float r2 = dot(diff, diff);
                if (r2 < 0.36) {
                    float r = sqrt(r2);
                    float sizeScale = lerp(0.72, 1.18, frac(h.z * 37.3));
                    float rn = r / sizeScale;
                    float edgeFade = 1.0 - smoothstep(0.28, 0.60, r);
                    float core = exp(-rn * rn * 46.0);
                    float halo = exp(-rn * rn * 13.0);
                    float shape = (core * 0.65 + halo * 0.35) * edgeFade;

                    float phase = h.z * 62.8318 + h.x * 19.3 + extraPhase;
                    float rate = speed * lerp(0.75, 1.30, h.y);
                    float twinkle = pow(0.5 + 0.5 * sin(uTime * rate + phase), 4.0);
                    acc = max(acc, shape * twinkle);
                }
            }
        }
    }
    return acc;
}

float valueNoise(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + float2(1.0, 0.0));
    float c = hash21(i + float2(0.0, 1.0));
    float d = hash21(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

// A continuous profile in logical coordinates, anchored to the ledge.
float ridgeNoise(float x) {
    float a = floor(x);
    return lerp(hash11(a), hash11(a + 1.0), smoothstep(0.0, 1.0, frac(x)));
}

float fbm3(float2 p) {
    float v = 0.0;
    float amp = 0.5;
    float2x2 rot = float2x2(0.80, -0.60, 0.60, 0.80);
    for (int k = 0; k < 3; ++k) {
        v += amp * valueNoise(p);
        p = mul(rot, p) * 2.07 + float2(17.3, 9.1);
        amp *= 0.5;
    }
    return v;
}
)HLSL";

inline constexpr const char* kOverlayHLSL_Part1_Snow = R"HLSL(
struct SnowInstance {
    float2 pos;
    float  radius;
    float  rotation;

    float2 vel;
    float  blurAmount;
    float  streakScale;

    float  alpha;
    float  style;
    float  twinklePhase;
    float  depth;

    float3 lightCol;
    float  tiltCos;
};

StructuredBuffer<SnowInstance> gSnow : register(t0);

struct VS_SnowOut {
    float4 pos          : SV_Position;
    float2 uv           : TEXCOORD0;
    float  alpha        : TEXCOORD1;
    float  style        : TEXCOORD2;
    float  twinklePhase : TEXCOORD3;
    float  radius       : TEXCOORD4;
    float  blurAmount   : TEXCOORD5;
    float  halfSeg      : TEXCOORD6;
    float  depth        : TEXCOORD7;
    float3 lightCol     : TEXCOORD8;
    float  tiltCos      : TEXCOORD9;
};

VS_SnowOut VS_Snow(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    SnowInstance s = gSnow[iid];
    float2 corner = kQuadCorner[vid];
    float safeR = max(s.radius, 0.75);

    float2 worldPx;
    float2 localUV;
    float halfSeg = 0.0;

    if (s.streakScale > 0.0005) {
        float speed = length(s.vel);
        float2 dir = (speed > 1.0) ? (s.vel / speed) : float2(0.0, 1.0);
        float2 perp = float2(-dir.y, dir.x);
        float halfLen = min(speed * s.streakScale, safeR * 1.55 + 6.5 * uDpiScale);
        float extentX = safeR + halfLen;
        float extentY = safeR;
        worldPx = s.pos + dir * (corner.x * extentX) + perp * (corner.y * extentY);
        localUV = float2(corner.x * (extentX / safeR), corner.y);
        halfSeg = halfLen / safeR;
    } else {
        float squashY = snowProjection(s.tiltCos);
        float2 squashed = float2(corner.x, corner.y * squashY);
        float c = cos(s.rotation);
        float sn = sin(s.rotation);
        float2 rotCorner = float2(squashed.x * c - squashed.y * sn, squashed.x * sn + squashed.y * c);
        worldPx = s.pos + rotCorner * safeR;
        localUV = corner;
    }

    VS_SnowOut o;
    o.pos = float4(PixelToNDC(worldPx), 0.0, 1.0);
    o.uv = localUV;
    o.alpha = s.alpha;
    o.style = s.style;
    o.twinklePhase = s.twinklePhase;
    o.radius = safeR;
    o.blurAmount = s.blurAmount;
    o.halfSeg = halfSeg;
    o.depth = s.depth;
    o.lightCol = s.lightCol;
    o.tiltCos = s.tiltCos;
    return o;
}

float4 PS_Snow(VS_SnowOut i) : SV_Target {
    int mode = (int)(uSnowStyle + 0.5);

    if (mode == 2) {
        float r = length(i.uv);
        if (r > 1.0) discard;

        float aa = max(fwidth(r), 0.95 / max(i.radius, 1.25));
        float dotMask = 1.0 - smoothstep(0.82 - aa, 0.82 + aa * 0.9, r);
        float rimContour = (1.0 - smoothstep(0.76, 1.0, r)) * smoothstep(0.55, 0.88, r) * 0.34;
        if (dotMask <= 0.002 && rimContour <= 0.002) discard;

        float twinkle = 0.92 + 0.08 * sin(uTime * 2.2 + i.twinklePhase);
        float3 coreCol = lerp(float3(0.95, 0.98, 1.0), float3(1.0, 1.0, 1.0), i.depth);
        coreCol = saturate(coreCol + i.lightCol * 0.32);
        float3 rimCol = float3(0.42, 0.58, 0.76);

        float mainA = saturate(dotMask * i.alpha * twinkle * uOpacity);
        float rimA = saturate(rimContour * i.alpha * uOpacity);

        float3 outRGB = coreCol * mainA + rimCol * rimA * (1.0 - mainA);
        float outA = mainA + rimA * (1.0 - mainA);
        return float4(outRGB, outA);
    }

    bool storm = mode == 1;
    int shapeIdx = storm ? 0 : (int)(uSnowShape + 0.5);
    bool crystal = storm ? i.style >= 0.92 : i.style >= (shapeIdx == 0 ? 0.38 : 0.14);
    float seed = frac(i.style * 23.17);
    if (crystal) {
        return shadeCrystal(i.uv, i.radius, i.tiltCos, shapeIdx, seed, i.alpha, i.lightCol);
    }

    float2 p = i.uv;
    p.x -= clamp(p.x, -i.halfSeg, i.halfSeg);
    float r = length(p);
    if (r > 1.0) discard;

    // Fine grains in the distance, irregular aggregates nearer the viewer.
    float focus = smoothstep(0.14, 0.65, i.depth) * (1.0 - i.blurAmount);
    float aa = 0.65 / max(i.radius, 1.0);
    float soft = aa + lerp(0.30, 0.10, focus);
    float dist = r - lerp(0.24, 0.45, seed);
    if (i.style >= (storm ? 0.34 : 0.14)) {
        float2 offset = float2(0.29, lerp(-0.25, 0.25, seed));
        dist = sminPoly(dist, length(p - offset) - 0.24, 0.12);
        dist = sminPoly(dist, length(p + offset.yx) - 0.19, 0.12);
    }
    float grain = 1.0 - smoothstep(-soft, soft, dist);
    float veil = exp(-5.0 * r * r) * (1.0 - smoothstep(0.60, 1.0, r));
    float shape = lerp(veil, grain, 0.44 + 0.48 * focus);
    float twinkle = 0.94 + 0.06 * sin(uTime * 2.2 + i.twinklePhase);
    float3 col = lerp(float3(0.68, 0.79, 0.90), float3(1.0, 1.0, 1.0), shape);
    col = saturate(col + i.lightCol * 0.20);
    float a = saturate(shape * i.alpha * twinkle * uOpacity);
    return float4(col * a, a);
}
)HLSL";

inline constexpr const char* kOverlayHLSL_Part1b = R"HLSL(
struct VS_FrostOut {
    float4 pos : SV_Position;
    float2 px  : TEXCOORD0;
};

VS_FrostOut VS_Frost(uint vid : SV_VertexID) {
    float2 uv = kQuadUV[vid];
    float2 px = float2(uv.x * uScreenSize.x, uv.y * uFrostHeight);

    VS_FrostOut o;
    o.pos = float4(PixelToNDC(px), 0.0, 1.0);
    o.px = px;
    return o;
}

float4 PS_Frost(VS_FrostOut i) : SV_Target {
    float x = i.px.x / max(uDpiScale, 0.5);
    float y = i.px.y;

    float sx = x + 131.0 * uMonitorSeed;
    float shelf = ridgeNoise(sx * 0.012);
    float lump = ridgeNoise(sx * 0.076);
    float crust = ridgeNoise(sx * 0.29);
    float ridgeH = uFrostHeight * (0.18 + 0.33 * shelf + 0.21 * lump + 0.08 * crust);
    float dist = y - ridgeH;
    float mask = 1.0 - smoothstep(-0.75, 0.75, dist);
    if (mask <= 0.002) discard;

    float grain = valueNoise(float2(sx, y / uDpiScale) * 0.76) - 0.5;
    float shade = smoothstep(0.10, 1.0, y / ridgeH + 0.12 * grain);
    float3 col = lerp(float3(0.96, 0.98, 1.0), float3(0.60, 0.74, 0.85), shade);
    col = saturate(col + 0.10 * grain);
    float alpha = mask * lerp(0.96, 0.58, shade) * uOpacity;
    return float4(col * alpha, alpha);
}

struct IcicleInstance {
    float2 pivotPos;
    float  width;
    float  length;

    float  seed;
    float  shimmerPhase;
    float  angle;
    float  pivotFrac;

    float3 lightCol;
    float  lightAmt;

    float3 light2Col;
    float  light2Amt;

    float  broken;
    float  crack;
    float  alpha;
    float  waterRun;
};

StructuredBuffer<IcicleInstance> gIcicles : register(t0);

struct VS_IcicleOut {
    float4 pos       : SV_Position;
    float2 uv        : TEXCOORD0;
    float  seed      : TEXCOORD1;
    float  shimmer   : TEXCOORD2;
    float3 lightCol  : TEXCOORD3;
    float  lightAmt  : TEXCOORD4;
    float3 light2Col : TEXCOORD5;
    float  light2Amt : TEXCOORD6;
    float4 meta      : TEXCOORD7;
    float3 dyn       : TEXCOORD8;
};

VS_IcicleOut VS_Icicle(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    IcicleInstance ic = gIcicles[iid];
    float2 uv = kQuadUV[vid];

    float halfSpan = ic.width * 0.92;
    float2 localPt = float2((uv.x * 2.0 - 1.0) * halfSpan, (uv.y - ic.pivotFrac) * ic.length);

    float sn = sin(ic.angle);
    float cs = cos(ic.angle);
    float2 worldPx = ic.pivotPos + float2(
        localPt.x * cs + localPt.y * sn,
       -localPt.x * sn + localPt.y * cs
    );

    VS_IcicleOut o;
    o.pos = float4(PixelToNDC(worldPx), 0.0, 1.0);
    o.uv = uv;
    o.seed = ic.seed;
    o.shimmer = ic.shimmerPhase;
    o.lightCol = ic.lightCol;
    o.lightAmt = ic.lightAmt;
    o.light2Col = ic.light2Col;
    o.light2Amt = ic.light2Amt;
    o.meta = float4(ic.width, ic.broken, ic.crack, ic.alpha);
    o.dyn = float3(ic.angle, ic.waterRun, ic.length);
    return o;
}

float4 PS_Icicle(VS_IcicleOut i) : SV_Target {
    float t = i.uv.y;
    float nx = (i.uv.x * 2.0 - 1.0) * 1.84;
    float pxWidth = i.meta.x;
    float broken = i.meta.y;
    float crack = i.meta.z;
    float instAlpha = i.meta.w;
    float icAngle = i.dyn.x;
    float waterRun = i.dyn.y;

    bool isStub = (broken > 1.5);
    float isDetached = (broken > 0.5 && broken < 1.5) ? 1.0 : 0.0;

    // Uneven layers of frozen runoff, with the tip on the simulated drop path.
    float lengthPx = i.dyn.z;
    float height = t * lengthPx / uDpiScale;
    float z = height + i.seed * 99.0;
    float bend = ridgeNoise(z * 0.036) - 0.5;
    float ripple = ridgeNoise(z * 0.14) - 0.5;
    float centerX = (bend * 0.26 + ripple * 0.065) * 4.0 * t * (1.0 - t);
    float relX = nx - centerX;
    float root = exp(-t * 9.0) * (1.0 - isDetached);
    float taper = pow(saturate(1.0 - t), lerp(0.57, 0.90, frac(i.seed * 1.73)));
    float hw = (0.90 * taper + 0.36 * root) * (1.0 + 0.18 * ripple + 0.14 * bend);
    if (isStub) hw = 0.78 + 0.32 * root + 0.10 * ripple;

    float tipDist = (1.0 - t) * lengthPx;
    float tipRadius = min(0.87 * uDpiScale, pxWidth * 0.12);
    float tip = tipRadius * sqrt(saturate(tipDist / max(tipRadius, 0.01)));
    float halfWidthPx = lerp(hw * pxWidth * 0.5 + 0.54 * tip, tip, smoothstep(0.92, 1.0, t));
    float across = relX * pxWidth * 0.5;
    float dist = abs(across) - halfWidthPx;
    float aa = max(0.65, fwidth(dist) * 0.55);
    float mask = 1.0 - smoothstep(-aa, aa, dist);

    float snapBevel = 0.0;
    if (isDetached > 0.5) {
        float snapLine = 0.042 + 0.042 * sin(nx * 5.6 + i.seed * 17.3) + 0.022 * cos(nx * 12.1 + i.seed * 4.1);
        float topDist = t - snapLine;
        float topAA = max(fwidth(t), 0.016);
        mask *= smoothstep(-topAA, topAA, topDist);
        snapBevel = exp(-pow((topDist - 0.014) * 38.0, 2.0)) * 0.75;
    } else if (isStub) {
        float stubLine = 0.72 + 0.14 * sin(nx * 5.8 + i.seed * 13.1) + 0.08 * cos(nx * 11.4 + i.seed * 6.7);
        float botDist = stubLine - t;
        float botAA = max(fwidth(t), 0.025);
        mask *= smoothstep(-botAA, botAA, botDist);
        snapBevel = exp(-pow((botDist - 0.03) * 26.0, 2.0)) * 0.85;
    }

    if (mask <= 0.002 || instAlpha <= 0.002) discard;

    float u = clamp(across / max(halfWidthPx, 0.6), -1.0, 1.0);
    float side = abs(u);
    float detail = smoothstep(0.8, 2.8, halfWidthPx);
    float flank = smoothstep(0.35, 0.95, side);
    float cloud = valueNoise(float2(across / uDpiScale * 0.51, z * 0.12));
    float frost = exp(-height * 0.11) * (0.62 + 0.56 * cloud) * (1.0 - isDetached * 0.85);
    float bubbles = smoothstep(0.78, 0.98, valueNoise(float2(across / uDpiScale, z * 0.57)))
                  * (1.0 - flank) * detail;

    // A broad shadow beside a narrow reflected strip gives the clear core depth.
    float turn = sin(icAngle) * 0.42;
    float flute = -0.46 + turn + 0.26 * bend + 0.11 * ripple;
    float stripPx = abs(across - halfWidthPx * flute);
    float stripe = 1.0 - smoothstep(0.0, max(1.05, 0.32 * halfWidthPx), stripPx);
    float catchLight = smoothstep(0.26, 0.74, cloud + 0.18 * ripple);
    float reflection = stripe * (0.35 + 0.65 * catchLight) * detail;
    float edge = 1.0 - smoothstep(0.0, max(1.2, 0.26 * halfWidthPx), abs(dist + 0.66));
    float rim = edge * lerp(0.60, 0.27, smoothstep(-0.2, 0.2, u)) * (0.75 + 0.75 * ripple);
    float caustic = (1.0 - smoothstep(0.0, 0.29, abs(u - 0.56 - 0.16 * bend))) * detail;
    float shade = (1.0 - smoothstep(0.0, 0.38, abs(u - flute - 0.37))) * detail;
    float glint = pow(saturate(0.5 + 0.5 * sin(uTime * 1.4 + i.shimmer * 6.283 + height * 0.13)), 8.0);
    glint *= catchLight * (rim + caustic) * 0.34;

    float waterBead = 0.0;
    float wetTrail = 0.0;
    if (waterRun > 0.01 && !isStub && isDetached < 0.5) {
        float dRun = t - waterRun;
        waterBead = exp(-pow(dRun * 15.0, 2.0)) * smoothstep(0.85, 0.15, abs(u - 0.08 * sin(t * 7.0 + i.seed)));
        wetTrail = smoothstep(waterRun + 0.03, waterRun - 0.24, t) * smoothstep(0.0, 0.15, t) * step(t, waterRun + 0.02) * 0.22;
    }

    float crackLine = 0.0;
    if (crack > 0.01) {
        float crackCurve = 0.11 + 0.028 * sin(nx * 7.5 + i.seed * 9.0);
        crackLine = exp(-pow((t - crackCurve) * 48.0, 2.0)) * smoothstep(0.0, 0.35, 1.0 - abs(u)) * crack;
    }

    float3 col = lerp(float3(0.59, 0.79, 0.90), float3(0.24, 0.43, 0.56), shade);
    col = lerp(col, float3(0.89, 0.95, 0.99), saturate(frost + bubbles * 0.56));
    float through = 0.26 + 0.18 * cloud + 0.17 * flank + 0.14 * shade;

    if (uGarlandEnabled > 0.5) {
        float facing = smoothstep(-0.62, 0.62, u);
        float3 lamp = lerp(i.lightCol * i.lightAmt, i.light2Col * i.light2Amt, facing);
        float intensity = max(lamp.r, max(lamp.g, lamp.b));
        float scatter = (0.24 + 0.52 * caustic + 0.17 * flank) * exp(-height * 0.016);
        col += (lamp - col * intensity * 0.72) * scatter;
        through += intensity * scatter * 0.21;
    }

    float shine = (reflection + rim + caustic * 0.53 + glint) * (1.0 - 0.26 * isDetached);
    shine = saturate(shine + wetTrail + waterBead + snapBevel + crackLine);
    col = lerp(saturate(col), float3(0.99, 1.0, 1.0), shine);
    float density = saturate(through + 0.46 * frost + 0.35 * bubbles + 0.59 * shine);
    float alpha = density * mask * instAlpha * uOpacity;

    return float4(col * alpha, alpha);
}
)HLSL";

inline constexpr const char* kOverlayHLSL_Part2 = R"HLSL(
struct DropInstance {
    float2 pos;
    float  radius;
    float  stretch;
    float  alpha;
    float3 tint;
};

StructuredBuffer<DropInstance> gDrops : register(t0);

struct VS_DropOut {
    float4 pos    : SV_Position;
    float2 uv     : TEXCOORD0;
    float  alpha  : TEXCOORD1;
    float3 tint   : TEXCOORD2;
    float  radius : TEXCOORD3;
};

VS_DropOut VS_Drop(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    DropInstance d = gDrops[iid];
    float2 c = kQuadCorner[vid];
    float2 sz = float2(d.radius * 1.15, d.radius * d.stretch);

    VS_DropOut o;
    o.pos = float4(PixelToNDC(d.pos + c * sz), 0.0, 1.0);
    o.uv = c;
    o.alpha = d.alpha;
    o.tint = d.tint;
    o.radius = d.radius;
    return o;
}

float4 PS_Drop(VS_DropOut i) : SV_Target {
    float2 p = i.uv;
    float yNorm = saturate((p.y + 1.0) * 0.5);
    float pinch = lerp(2.15, 0.92, pow(yNorm, 0.65));
    float2 q = float2(p.x * pinch, p.y);
    float r = length(q);

    float aa = max(fwidth(r), 1.0 / max(i.radius, 2.0));
    float mask = 1.0 - smoothstep(0.88 - aa, 0.88 + aa, r);
    if (mask <= 0.002) discard;

    float nz = sqrt(saturate(1.0 - r * r));
    float fresnel = pow(1.0 - nz, 2.0);
    float specDot = exp(-dot(p - float2(-0.22, 0.18), p - float2(-0.22, 0.18)) * 20.0);
    float bottomCaustic = exp(-dot(p - float2(0.08, 0.52), p - float2(0.08, 0.52)) * 9.0) * 0.52;

    float3 col = lerp(float3(0.64, 0.86, 1.0), float3(0.95, 0.99, 1.0), saturate(fresnel * 0.68 + bottomCaustic));
    col += i.tint * (0.35 + bottomCaustic * 0.45) + float3(1.0, 1.0, 1.0) * specDot * 0.98;
    col = saturate(col);

    float alpha = mask * lerp(0.46, 0.94, saturate(fresnel + specDot + bottomCaustic * 0.5)) * i.alpha * uOpacity;
    return float4(col * alpha, alpha);
}

struct WireVertex {
    float2 pos;
    float2 normal;
    float  thickness;
    float  snowAmt;
    float  uCoord;
    float  pad;
};

StructuredBuffer<WireVertex> gWire : register(t0);

struct VS_WireOut {
    float4 pos       : SV_Position;
    float  dist      : TEXCOORD0;
    float  thickness : TEXCOORD1;
    float  snowAmt   : TEXCOORD2;
    float  uCoord    : TEXCOORD3;
};

VS_WireOut VS_Wire(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    WireVertex v0 = gWire[iid];
    WireVertex v1 = gWire[iid + 1];

    float2 c = kQuadCorner[vid];
    float2 vPos = v1.pos;
    float2 vNrm = v1.normal;
    float  vThick = v1.thickness;
    float  vSnow = v1.snowAmt;
    float  vU = v1.uCoord;
    if (c.x < 0.0) {
        vPos = v0.pos;
        vNrm = v0.normal;
        vThick = v0.thickness;
        vSnow = v0.snowAmt;
        vU = v0.uCoord;
    }

    float halfW = vThick * 0.5;
    float padDown = halfW + 3.8 * uDpiScale;
    float padUp   = halfW + 5.8 * uDpiScale;
    float signedOffset = (c.y < 0.0) ? (c.y * padUp) : (c.y * padDown);

    float2 worldPx = vPos + vNrm * signedOffset;

    VS_WireOut o;
    o.pos = float4(PixelToNDC(worldPx), 0.0, 1.0);
    o.dist = signedOffset;
    o.thickness = vThick;
    o.snowAmt = vSnow;
    o.uCoord = vU;
    return o;
}

float4 PS_Wire(VS_WireOut i) : SV_Target {
    float halfW = i.thickness * 0.5;
    float d = abs(i.dist);
    float aa = max(fwidth(i.dist), 0.75);

    float dShadow = abs(i.dist - 1.35 * uDpiScale);
    float shadowA = (1.0 - smoothstep(halfW * 0.5, halfW + 2.3 * uDpiScale, dShadow)) * 0.28;

    float wireA = 1.0 - smoothstep(halfW - aa * 0.7, halfW + aa * 0.9, d);

    float yRel = clamp(i.dist / max(halfW, 0.5), -1.0, 1.0);
    float topSpec = exp(-pow((yRel + 0.42) * 3.0, 2.0)) * 0.34;
    float3 wireCol = float3(0.10, 0.16, 0.13) + float3(0.30, 0.36, 0.34) * topSpec;

    float snowA = 0.0;
    float3 snowCol = float3(0.96, 0.985, 1.0);
    if (i.snowAmt > 0.03) {
        float x = i.uCoord + uMonitorSeed * 131.0;
        float lump = 0.12 + 0.67 * ridgeNoise(x * 0.067) + 0.21 * ridgeNoise(x * 0.35);
        float snowH = i.snowAmt * lump * 3.6 * uDpiScale;
        if (snowH > 0.35 * uDpiScale) {
            float topY = -halfW - snowH;
            float botY = -halfW * 0.10;
            float sTop = smoothstep(topY - aa * 0.9, topY + aa * 0.9, i.dist);
            float sBot = 1.0 - smoothstep(botY - aa * 0.8, botY + aa * 0.9, i.dist);
            float ny = saturate((i.dist - topY) / max(botY - topY, 0.5));
            snowCol = lerp(float3(0.99, 1.0, 1.0), float3(0.65, 0.77, 0.87), ny * ny);
            snowA = sTop * sBot * saturate(i.snowAmt * 1.15) * 0.92 * uOpacity;
        }
    }

    float sA = shadowA * uOpacity;
    float wA = wireA * 0.97 * uOpacity;
    float3 shadowPremul = float3(0.02, 0.03, 0.05) * sA;
    float3 wirePremul = wireCol * wA;

    float3 baseRGB = wirePremul + shadowPremul * (1.0 - wA);
    float  baseA   = wA + sA * (1.0 - wA);

    float3 outRGB = snowCol * snowA + baseRGB * (1.0 - snowA);
    float  outA   = snowA + baseA * (1.0 - snowA);
    if (outA <= 0.002) discard;

    return float4(outRGB, outA);
}

struct BulbInstance {
    float2 anchorPos;
    float  size;
    float  angle;
    float3 color;
    float  brightness;
};

StructuredBuffer<BulbInstance> gBulbs : register(t0);

struct VS_BulbOut {
    float4 pos        : SV_Position;
    float2 uv         : TEXCOORD0;
    float3 color      : TEXCOORD1;
    float  brightness : TEXCOORD2;
    float  size       : TEXCOORD3;
};

VS_BulbOut VS_BulbGlow(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    BulbInstance b = gBulbs[iid];
    float2 c = kQuadCorner[vid];

    float sn = sin(b.angle);
    float cs = cos(b.angle);
    float2 bulbCenter = b.anchorPos + float2(sn, cs) * (b.size * 1.15);

    float glowRadius = b.size * (3.8 + 2.6 * b.brightness);
    float2 worldPx = bulbCenter + c * glowRadius;

    VS_BulbOut o;
    o.pos = float4(PixelToNDC(worldPx), 0.0, 1.0);
    o.uv = c;
    o.color = b.color;
    o.brightness = b.brightness;
    o.size = b.size;
    return o;
}

float4 PS_BulbGlow(VS_BulbOut i) : SV_Target {
    float r = length(i.uv);
    if (r > 1.0 || i.brightness <= 0.01) discard;

    float innerHalo = exp(-r * r * 7.2);
    float outerHalo = exp(-r * r * 2.5) * (1.0 - smoothstep(0.60, 1.0, r));

    float intensity = (innerHalo * 0.48 + outerHalo * 0.17) * i.brightness;
    float3 glowCol = lerp(i.color, float3(1.0, 0.97, 0.90), innerHalo * 0.45);

    float alpha = saturate(intensity * uOpacity);
    return float4(glowCol * alpha, alpha);
}

VS_BulbOut VS_BulbBody(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    BulbInstance b = gBulbs[iid];
    float2 c = kQuadCorner[vid];

    float2 localPt = float2(c.x * b.size * 0.95, (c.y * 1.15 + 0.95) * b.size);

    float sn = sin(b.angle);
    float cs = cos(b.angle);
    float2 worldPx = b.anchorPos + float2(localPt.x * cs + localPt.y * sn, -localPt.x * sn + localPt.y * cs);

    VS_BulbOut o;
    o.pos = float4(PixelToNDC(worldPx), 0.0, 1.0);
    o.uv = float2(c.x * 0.95, c.y * 1.15 + 0.95);
    o.color = b.color;
    o.brightness = b.brightness;
    o.size = b.size;
    return o;
}

float4 PS_BulbBody(VS_BulbOut i) : SV_Target {
    float2 p = i.uv;
    float aa = max(fwidth(p.x), 1.1 / max(i.size, 4.0));

    float2 sp = p - float2(0.0, 0.20);
    float2 sb = float2(0.28, 0.25);
    float2 sd = abs(sp) - sb;
    float dSocket = length(max(sd, 0.0)) + min(max(sd.x, sd.y), 0.0) - 0.06;
    float socketMask = 1.0 - smoothstep(-aa, aa, dSocket);

    float by = (p.y - 1.16) / 0.72;
    float bulbRadius = lerp(0.28, 0.56, smoothstep(-1.05, 0.20, by)) * lerp(1.0, 0.82, smoothstep(0.35, 1.0, by));
    float2 bp = float2(p.x / max(bulbRadius, 0.08), by);
    float dBulb = (length(bp) - 1.0) * bulbRadius * 0.82;
    float bulbMask = 1.0 - smoothstep(-aa, aa, dBulb);

    if (socketMask <= 0.002 && bulbMask <= 0.002) discard;

    float sSpec = exp(-pow((sp.x + 0.11) * 8.0, 2.0)) * 0.35;
    float3 socketCol = float3(0.11, 0.17, 0.14) + float3(0.32, 0.38, 0.36) * sSpec;
    socketCol += i.color * (smoothstep(0.18, 0.45, p.y) * i.brightness * 0.22);
    socketCol = saturate(socketCol);

    float rNorm = saturate(length(bp));
    float lit = 0.20 + 0.80 * i.brightness;

    float2 filDist = (p - float2(0.0, 1.12)) * float2(1.4, 0.9);
    float filament = exp(-dot(filDist, filDist) * 7.5) * i.brightness;

    float2 specPos = p - float2(-0.18, 0.98);
    float glassSpec = exp(-dot(specPos * float2(2.6, 1.4), specPos * float2(2.6, 1.4)) * 5.0);

    float3 dimGlass = i.color * 0.38 + float3(0.08, 0.09, 0.11);
    float3 litGlass = lerp(i.color * 0.92, lerp(i.color, float3(1.0, 0.98, 0.92), 0.72), 1.0 - rNorm * 0.75);
    float3 bulbCol = lerp(dimGlass, litGlass, lit);
    bulbCol = lerp(bulbCol, float3(1.0, 0.99, 0.95), saturate(filament * 0.92));
    bulbCol += float3(1.0, 1.0, 1.0) * glassSpec * (0.50 + 0.35 * i.brightness);

    float rimDark = smoothstep(0.75, 1.0, rNorm) * (1.0 - i.brightness * 0.55);
    bulbCol *= (1.0 - rimDark * 0.32);
    bulbCol = saturate(bulbCol);

    float bA = bulbMask * lerp(0.78, 0.98, lit) * uOpacity;
    float sA = socketMask * 0.98 * uOpacity;

    float3 outRGB = socketCol * sA + bulbCol * bA * (1.0 - sA);
    float outA = sA + bA * (1.0 - sA);
    return float4(outRGB, outA);
}
)HLSL";

inline constexpr const char* kOverlayHLSL_Part3 = R"HLSL(
struct SnowCapSegment {
    float2 spanX;
    float  baseY0;
    float  baseY1;

    float  hPrev;
    float  h0;
    float  h1;
    float  hNext;

    float  seed;
    float  edgeFade0;
    float  edgeFade1;
    float  alpha;

    float3 lightRGB;
    float  localX0;

    float  overhang;
    float  shearX;
    float  airborne;
    float  crumble;
};

StructuredBuffer<SnowCapSegment> gSnowCaps : register(t0);

struct VS_SnowCapOut {
    float4 pos      : SV_Position;
    float2 px       : TEXCOORD0;
    float  u        : TEXCOORD1;
    float  baseY    : TEXCOORD2;
    float  overhang : TEXCOORD3;
    float4 heights  : TEXCOORD4;
    float  seed     : TEXCOORD5;
    float  edgeFade : TEXCOORD6;
    float  alpha    : TEXCOORD7;
    float4 light    : TEXCOORD8;
    float4 dyn      : TEXCOORD9;
};

VS_SnowCapOut VS_SnowCap(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    SnowCapSegment s = gSnowCaps[iid];
    float2 uv = kQuadUV[vid];

    float maxH = max(max(s.h0, s.h1), max(s.hPrev, s.hNext)) + 5.5 * uDpiScale;
    float botPad = max(s.overhang, 4.5 * uDpiScale) + maxH * 0.22 * saturate(s.airborne) + 6.5 * uDpiScale;
    float segBaseY = lerp(s.baseY0, s.baseY1, uv.x);
    float colTopY = segBaseY - maxH;
    float colBotY = segBaseY + botPad;

    float py = lerp(colTopY, colBotY, uv.y);
    float shearSlope = s.shearX / max(18.0 * uDpiScale, 1.0);
    float px = lerp(s.spanX.x, s.spanX.y, uv.x) + shearSlope * (segBaseY - py);

    float segLenLog = length(float2(s.spanX.y - s.spanX.x, s.baseY1 - s.baseY0)) / max(uDpiScale, 0.5);

    VS_SnowCapOut o;
    o.pos = float4(PixelToNDC(float2(px, py)), 0.0, 1.0);
    o.px = float2(px, py);
    o.u = uv.x;
    o.baseY = segBaseY;
    o.overhang = s.overhang;
    o.heights = float4(s.hPrev, s.h0, s.h1, s.hNext);
    o.seed = s.seed;
    o.edgeFade = lerp(s.edgeFade0, s.edgeFade1, uv.x);
    o.alpha = s.alpha;
    o.light = float4(s.lightRGB, s.localX0 + uv.x * segLenLog);
    o.dyn = float4(s.airborne, s.crumble, s.shearX, 0.0);
    return o;
}

float4 PS_SnowCap(VS_SnowCapOut i) : SV_Target {
    float u = saturate(i.u);
    float u2 = u * u;
    float u3 = u2 * u;

    float p0 = i.heights.x;
    float p1 = i.heights.y;
    float p2 = i.heights.z;
    float p3 = i.heights.w;

    float h = 0.5 * (
        (2.0 * p1) +
        (-p0 + p2) * u +
        (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * u2 +
        (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * u3
    );
    h = max(h, 0.0);

    float dh = 0.5 * ((-p0 + p2) + 2.0 * (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * u + 3.0 * (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * u2);
    float slopeShade = clamp(dh / max(6.0 * uDpiScale, 1.0), -1.0, 1.0);

    float lx = i.light.w;
    float ly = (i.px.y - i.baseY) / max(uDpiScale, 0.5);
    float air = saturate(i.dyn.x);
    float crum = saturate(i.dyn.y);

    if (h < 0.10 * uDpiScale) discard;

    float x = lx + i.seed * 131.0;
    float drift = ridgeNoise(x * 0.055);
    float tufts = ridgeNoise(x * 0.21);
    float powder = ridgeNoise(x * 0.63);
    float micro = (drift - 0.5) * 2.4 + (tufts - 0.5) * 1.28 + (powder - 0.5) * 0.66;
    float snowH = h + micro * uDpiScale * smoothstep(0.3, 5.0, h / uDpiScale);
    float presence = smoothstep(0.10, 1.45, snowH / uDpiScale);

    // Thin deposits rest flat. Only deep accumulations roll over the edge.
    float drape = smoothstep(3.0, 11.0, snowH / uDpiScale);
    float sag = ridgeNoise(x * 0.085 + 41.0);
    float lip = i.overhang * (0.065 + drape * (0.23 + 0.68 * sag)) * presence * i.edgeFade;
    float airBottomWave = 0.28 + 0.46 * sag + 0.26 * tufts;
    float airLip = max(lip * 0.85, (2.2 * uDpiScale + snowH * 0.17) * presence * airBottomWave * i.edgeFade);
    float effLip = lerp(lip, airLip, air);

    float topEdgeY = i.baseY - snowH;
    float botEdgeY = i.baseY + effLip;

    float aa = max(0.68, 0.38 * uDpiScale) * lerp(1.0, 2.0, crum);
    float topMask = smoothstep(topEdgeY - aa, topEdgeY + aa, i.px.y);
    float botMask = 1.0 - smoothstep(botEdgeY - aa, botEdgeY + aa, i.px.y);
    float bodyMask = topMask * botMask * presence * i.edgeFade;

    float thickness = max(botEdgeY - topEdgeY, 1.0);
    float ny = saturate((i.px.y - topEdgeY) / thickness);

    float crumbleMask = 1.0;
    if (crum > 0.01) {
        float cNoise = valueNoise(float2(x, ly) * 0.32);
        float coreResist = saturate(min(ny, 1.0 - ny) * 2.2) * presence;
        float cut = crum * 1.15 - coreResist * 0.34;
        crumbleMask = smoothstep(cut - 0.18, cut + 0.22, cNoise);
    }

    bodyMask *= crumbleMask;

    float shadowDepth = lerp(1.5, 3.8, drape) * uDpiScale;
    float dShadow = i.px.y - botEdgeY;
    float shadowMask = smoothstep(-aa, aa * 0.6, dShadow) * (1.0 - smoothstep(0.0, shadowDepth, dShadow));
    shadowMask *= presence * i.edgeFade * (1.0 - saturate(air * 1.4));

    float dTop = (i.px.y - topEdgeY) / uDpiScale;
    float topOutline = (1.0 - smoothstep(0.0, 0.94, abs(dTop))) * presence * i.edgeFade * crumbleMask;

    if (bodyMask <= 0.002 && shadowMask <= 0.002 && topOutline <= 0.002) discard;

    float grain = valueNoise(float2(x, ly) * 0.85) - 0.5;
    float pack = valueNoise(float2(x * 0.092, ly * 0.29));
    float face = ny + (pack - 0.5) * 0.26 + grain * 0.14;
    float shade = smoothstep(0.32, 1.04, face) * (1.0 - 0.36 * air);
    float3 snowCol = lerp(float3(0.96, 0.98, 1.00), float3(0.64, 0.76, 0.87), shade);
    float crest = 1.0 - smoothstep(0.25, 2.2, dTop);
    snowCol += 0.06 * crest + 0.09 * grain + slopeShade * (1.0 - ny) * 0.18;
    snowCol += i.light.rgb * (0.13 + 0.10 * shade);
    float sparkle = softSparkle(float2(lx, ly), i.seed, 0.22, 0.14, 1.8, 0.0);
    snowCol = saturate(snowCol + sparkle * 0.28 * (1.0 - crum));

    float bodyA = saturate(bodyMask * lerp(0.99, 0.92, ny) * i.alpha * uOpacity);
    float outlineA = saturate(topOutline * 0.24 * i.alpha * uOpacity);
    float shadowA = saturate(shadowMask * 0.24 * i.alpha * uOpacity);

    float3 outlineCol = float3(0.39, 0.51, 0.65);
    float3 shadowCol  = float3(0.10, 0.18, 0.32);

    float3 bgRGB = outlineCol * outlineA + shadowCol * shadowA * (1.0 - outlineA);
    float  bgA   = outlineA + shadowA * (1.0 - outlineA);

    float3 outRGB = snowCol * bodyA + bgRGB * (1.0 - bodyA);
    float  outA   = bodyA + bgA * (1.0 - bodyA);
    return float4(outRGB, outA);
}
)HLSL";

inline constexpr const char* kOverlayHLSL_Part3b = R"HLSL(
struct DebrisInstance {
    float2 pos;
    float  radius;
    float  rotation;

    float  alpha;
    float  kind;
    float  seed;
    float  tint;
};

StructuredBuffer<DebrisInstance> gDebris : register(t0);

struct VS_DebrisOut {
    float4 pos      : SV_Position;
    float2 uv       : TEXCOORD0;
    float  alpha    : TEXCOORD1;
    float  kind     : TEXCOORD2;
    float  seed     : TEXCOORD3;
    float  tint     : TEXCOORD4;
    float  rotation : TEXCOORD5;
    float  radius   : TEXCOORD6;
};

VS_DebrisOut VS_Debris(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    DebrisInstance d = gDebris[iid];
    float2 corner = kQuadCorner[vid];

    float c = cos(d.rotation);
    float s = sin(d.rotation);
    float2 rotCorner = float2(corner.x * c - corner.y * s, corner.x * s + corner.y * c);

    VS_DebrisOut o;
    o.pos = float4(PixelToNDC(d.pos + rotCorner * d.radius), 0.0, 1.0);
    o.uv = corner;
    o.alpha = d.alpha;
    o.kind = d.kind;
    o.seed = d.seed;
    o.tint = d.tint;
    o.rotation = d.rotation;
    o.radius = d.radius;
    return o;
}

float4 PS_Debris(VS_DebrisOut i) : SV_Target {
    float2 p = i.uv;
    float aa = max(fwidth(p.x), 1.15 / max(i.radius, 2.0));
    int snowMode = (int)(uSnowStyle + 0.5);

    if (i.kind > 1.5) {
        float r = length(p);
        if (r > 1.0) discard;
        float mask = 1.0 - smoothstep(0.75 - aa, 0.92, r);
        float nz = sqrt(saturate(1.0 - r * r));
        float spec = exp(-dot(p - float2(-0.26, -0.26), p - float2(-0.26, -0.26)) * 16.0);
        float3 col = lerp(float3(0.72, 0.90, 1.0), float3(1.0, 1.0, 1.0), saturate(pow(1.0 - nz, 1.8) * 0.65 + spec));
        float a = saturate(mask * (0.58 + 0.36 * spec) * i.alpha * uOpacity);
        return float4(col * a, a);
    }

    if (i.kind < 0.5) {
        float r0 = length(p);
        if (r0 > 1.0) discard;

        float styleSoft = (snowMode == 1) ? 0.24 : 0.0;
        float mistiness = saturate(i.tint + styleSoft * 0.55);

        if (mistiness > 0.62) {
            float dust = valueNoise(p * 4.0 + i.seed * 17.0);
            float mist = exp(-r0 * r0 * 3.2) * (1.0 - smoothstep(0.32, 1.0, r0));
            float grains = smoothstep(0.56, 0.88, dust) * (1.0 - smoothstep(0.28, 0.93, r0));
            float aMist = saturate((0.18 * mist + 0.46 * grains) * i.alpha * uOpacity);
            float3 mistCol = lerp(float3(0.98, 0.995, 1.0), float3(0.76, 0.89, 1.0), r0 * 0.65);
            return float4(mistCol * aMist, aMist);
        }

        float a = atan2(p.y, p.x);
        float lump = 0.78 + 0.12 * sin(a * 3.0 + i.seed * 9.0) + 0.07 * cos(a * 5.0 + i.seed * 4.3);
        float rn = r0 / max(lump, 0.55);
        float softBody = 1.0 - smoothstep(lerp(0.38, 0.14, mistiness), 1.0, rn);
        float core = exp(-rn * rn * lerp(4.0, 2.5, mistiness));
        float mask = saturate(softBody * 0.62 + core * 0.50);
        float halo = (1.0 - smoothstep(0.38, 1.0, r0)) * lerp(0.18, 0.10, mistiness);
        if (mask <= 0.002 && halo <= 0.002) discard;

        float shade = saturate((p.y + 0.6) * 0.55);
        float3 col = lerp(float3(1.0, 1.0, 1.0), float3(0.80, 0.90, 0.99), shade * 0.65);
        float density = lerp(0.84, 0.54, mistiness);
        float mainA = saturate(mask * density * i.alpha * uOpacity);
        float rimA  = saturate(halo * i.alpha * uOpacity);

        float3 rimCol = float3(0.48, 0.66, 0.84);
        float3 outRGB = col * mainA + rimCol * rimA * (1.0 - mainA);
        float  outA   = mainA + rimA * (1.0 - mainA);
        return float4(outRGB, outA);
    } else {
        float aspect = lerp(0.34, 0.68, frac(i.seed * 3.7));
        float skew   = lerp(-0.24, 0.24, frac(i.seed * 7.3));
        float2 q = float2((p.x + p.y * skew) / aspect, p.y);
        float tipPull = (q.y < 0.0) ? lerp(1.15, 1.45, frac(i.seed * 2.1)) : 0.88;
        float d = abs(q.x) * 0.80 + abs(q.y) * tipPull - 0.86;
        float mask = 1.0 - smoothstep(-aa * 0.65, aa * 1.1, d);
        if (mask <= 0.002) discard;

        float edgeDist = saturate(-d * 1.4);
        float fresnel = pow(1.0 - edgeDist, 1.8);
        float facetA = step(0.0, q.x - q.y * 0.35);
        float facetB = step(0.0, q.y + q.x * 0.25);
        float glint = pow(abs(sin(i.rotation * 2.4 + i.seed * 5.0)), 4.0) * (0.40 + 0.60 * facetA);

        float3 baseIce = lerp(float3(0.62, 0.85, 1.0), float3(0.95, 0.99, 1.0), facetA * 0.38 + facetB * 0.16 + fresnel * 0.42);
        float3 col = saturate(baseIce + float3(1.0, 1.0, 1.0) * (glint * 0.98 + i.tint * 0.22));
        col = lerp(col, float3(0.38, 0.64, 0.88), smoothstep(0.68, 1.0, 1.0 - edgeDist) * 0.38);

        float alpha = saturate(mask * lerp(0.48, 0.96, saturate(fresnel + glint)) * i.alpha * uOpacity);
        return float4(col * alpha, alpha);
    }
}
)HLSL";

inline constexpr const char* kOverlayHLSL_Part3c = R"HLSL(
Texture2D<float> gFrostMeltTex : register(t0);
Texture2DArray<float> gFrostPattern : register(t1);
SamplerState gLinearClamp : register(s0);

struct VS_CornerFrostOut {
    float4 pos       : SV_Position;
    float2 localPx   : TEXCOORD0;
    float2 localNorm : TEXCOORD1;
    nointerpolation uint cornerId : TEXCOORD2;
};

VS_CornerFrostOut VS_CornerFrost(uint vid : SV_VertexID) {
    uint cornerIdx = vid / 6;
    uint quadVert  = vid % 6;
    float2 uv = kQuadUV[quadVert];

    float baseW = min(310.0 * uDpiScale, uScreenSize.x * 0.28);
    float baseH = min(230.0 * uDpiScale, uScreenSize.y * 0.28);
    float wideW = min(560.0 * uDpiScale, uScreenSize.x * 0.44);
    float wideH = min(410.0 * uDpiScale, uScreenSize.y * 0.44);
    float patchW = (uCornerWide > 0.5) ? wideW : baseW;
    float patchH = (uCornerWide > 0.5) ? wideH : baseH;

    float2 px;
    if (cornerIdx == 0) {
        px = float2(uv.x * patchW, uv.y * patchH);
    } else if (cornerIdx == 1) {
        px = float2(uScreenSize.x - uv.x * patchW, uv.y * patchH);
    } else if (cornerIdx == 2) {
        px = float2(uv.x * patchW, uScreenSize.y - uv.y * patchH);
    } else {
        px = float2(uScreenSize.x - uv.x * patchW, uScreenSize.y - uv.y * patchH);
    }

    VS_CornerFrostOut o;
    o.pos = float4(PixelToNDC(px), 0.0, 1.0);
    // Keep the crystal field stationary as the wide patch grows and shrinks.
    o.localPx = uv * float2(patchW, patchH) * float2(310.0, 230.0) / float2(baseW, baseH);
    o.localNorm = uv;
    o.cornerId = cornerIdx;
    return o;
}

float4 PS_CornerFrost(VS_CornerFrostOut i) : SV_Target {
    float2 p = i.localPx;
    float2 cUV = i.localNorm;
    float2 base = p / float2(310.0, 230.0);
    float distance = length(base) + min(base.x, base.y) * 0.38;
    float reach = 0.06 + 0.94 * uCornerFrost;
    if (distance > reach + 0.14) discard;

    float seed = uMonitorSeed * 37.8 + i.cornerId * 67.1;
    float patches = fbm3(p * 0.036 + seed);
    float grain = valueNoise(p * 0.64 + seed);
    float front = reach - distance + 0.22 * (patches - 0.44);
    float growth = smoothstep(-0.02, 0.23, front) * (1.0 - smoothstep(0.88, 1.0, max(cUV.x, cUV.y)));
    if (growth < 0.002) discard;

    uint layer = (i.cornerId + (uint)(uMonitorSeed * 7.0)) & 3;
    float3 uv = float3(p / float2(560.0, 410.0), layer);
    float needles = gFrostPattern.Sample(gLinearClamp, uv);
    float scatter = gFrostPattern.SampleLevel(gLinearClamp, uv, 3.0);

    float melt = 0.0;
    if (uHasMeltMap > 0.5) {
        float2 offset = float2(i.cornerId & 1, i.cornerId >> 1) * 0.5;
        float2 halfTex = float2(0.5 / 192.0, 0.5 / 144.0);
        float2 meltUV = offset + halfTex + cUV * (0.5 - 2.0 * halfTex);
        melt = gFrostMeltTex.SampleLevel(gLinearClamp, meltUV, 0.0);
    }

    // Wisps thaw first. The dense spine stays wet for a short time.
    float ice = 0.18 + 0.28 * needles + 0.11 * patches + 0.07 * grain - melt;
    float frozen = smoothstep(-0.07, 0.18, ice);
    float wet = (1.0 - smoothstep(0.0, 0.10, abs(ice))) * smoothstep(0.07, 0.29, melt);

    float edge = min(p.x, p.y);
    float rime = exp(-edge * 0.055) * (0.03 + 0.22 * patches) + 0.08 * exp(-distance * 4.0);
    float body = needles * (0.42 + 0.27 * grain) + scatter * (0.22 + 0.20 * patches);
    float glint = smoothstep(0.76, 0.96, grain) * (0.5 + 0.5 * sin(uTime * 1.6 + seed + p.x * 0.18));
    float frost = body + rime * (0.54 + 0.76 * grain) + glint * (needles + rime) * 0.55;
    float3 color = lerp(float3(0.58, 0.74, 0.87), float3(0.97, 0.99, 1.0),
                        saturate(needles * 1.35 + scatter + glint + wet));
    float alpha = saturate(frost * frozen + wet * (0.60 * rime + 0.42 * body)) * growth * uOpacity;
    return float4(color * alpha, alpha);
}
)HLSL";

inline constexpr const char* kOverlayHLSL_Part4 = R"HLSL(
struct ClickParticleInstance {
    float2 pos;
    float2 prevPos;

    float  radius;
    float  rotation;
    float  alpha;
    float  kind;

    float3 color;
    float  life;

    float  seed;
    float  glow;
    float  tiltCos;
    float  extra;
};

StructuredBuffer<ClickParticleInstance> gClickParticles : register(t0);

struct VS_ClickOut {
    float4 pos      : SV_Position;
    float2 uv       : TEXCOORD0;
    float  alpha    : TEXCOORD1;
    float  kind     : TEXCOORD2;
    float3 color    : TEXCOORD3;
    float  life     : TEXCOORD4;
    float  seed     : TEXCOORD5;
    float  glow     : TEXCOORD6;
    float  tiltCos  : TEXCOORD7;
    float  extra    : TEXCOORD8;
    float  halfSeg  : TEXCOORD9;
    float  radius   : TEXCOORD10;
};

VS_ClickOut VS_ClickParticle(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    ClickParticleInstance p = gClickParticles[iid];
    float2 corner = kQuadCorner[vid];

    float2 worldPx;
    float2 localUV;
    float halfSeg = 0.0;
    float outRadius = max(p.radius, 1.25);

    if (p.kind < 0.5) {
        float2 delta = p.pos - p.prevPos;
        float segLen = length(delta);
        float2 dir = (segLen > 0.25) ? (delta / segLen) : float2(1.0, 0.0);
        float2 perp = float2(-dir.y, dir.x);
        float2 mid = 0.5 * (p.pos + p.prevPos);

        float glowR = max(p.radius * 3.1, 3.0 * uDpiScale);
        float hSeg = min(segLen * 0.5, 90.0 * uDpiScale);
        float extentX = hSeg + glowR;
        float extentY = glowR;

        worldPx = mid + dir * (corner.x * extentX) + perp * (corner.y * extentY);
        localUV = float2(corner.x * (extentX / glowR), corner.y);
        halfSeg = hSeg / glowR;
        outRadius = glowR;
    } else if (p.kind > 2.5 && p.kind < 3.5) {
        float squashY = snowProjection(p.tiltCos);
        float2 squashed = float2(corner.x, corner.y * squashY);
        float c = cos(p.rotation);
        float s = sin(p.rotation);
        float2 rotCorner = float2(squashed.x * c - squashed.y * s, squashed.x * s + squashed.y * c);
        worldPx = p.pos + rotCorner * outRadius;
        localUV = corner;
    } else {
        float padMul = (p.kind > 1.5 && p.kind < 2.5) ? 1.18 : 1.0;
        float c = cos(p.rotation);
        float s = sin(p.rotation);
        float2 rotCorner = float2(corner.x * c - corner.y * s, corner.x * s + corner.y * c);
        worldPx = p.pos + rotCorner * (outRadius * padMul);
        localUV = corner;
        outRadius *= padMul;
    }

    VS_ClickOut o;
    o.pos = float4(PixelToNDC(worldPx), 0.0, 1.0);
    o.uv = localUV;
    o.alpha = p.alpha;
    o.kind = p.kind;
    o.color = p.color;
    o.life = p.life;
    o.seed = p.seed;
    o.glow = p.glow;
    o.tiltCos = p.tiltCos;
    o.extra = p.extra;
    o.halfSeg = halfSeg;
    o.radius = outRadius;
    return o;
}

float4 PS_ClickParticle(VS_ClickOut i) : SV_Target {
    if (i.alpha <= 0.002) discard;

    // Kind 0: Firework comet spark with incandescent head & tapered glowing trail
    if (i.kind < 0.5) {
        float2 p = i.uv;
        float2 headPos = float2(i.halfSeg, 0.0);
        float2 tailPos = float2(-i.halfSeg, 0.0);

        float dHead = length(p - headPos);
        float dSeg = (i.halfSeg > 0.01) ? sdSegment(p, tailPos, headPos) : dHead;
        if (dSeg > 1.0) discard;

        float tAlong = (i.halfSeg > 0.01)
            ? saturate((p.x + i.halfSeg) / max(2.0 * i.halfSeg, 0.001))
            : 1.0;

        float trailW = lerp(0.08, 0.29, pow(tAlong, 0.65));
        float dTrail = dSeg / max(trailW, 0.055);

        float headCore = exp(-dHead * dHead * 26.0);
        float headHalo = exp(-dHead * dHead * 4.5) * (1.0 - smoothstep(0.46, 1.0, dHead));

        float sparkGrain = 0.76 + 0.24 * sin(p.x * 16.0 - uTime * 34.0 + i.seed * 6.28);
        float tailProfile = pow(tAlong, 0.88) * (1.0 - smoothstep(0.58, 1.0, dSeg));
        float tailCore = exp(-dTrail * dTrail * 3.0) * tailProfile * sparkGrain;
        float tailHalo = exp(-dSeg * dSeg * 5.2) * pow(tAlong, 0.70) * (1.0 - smoothstep(0.42, 1.0, dSeg));

        float hotMix = lerp(0.86, 0.40, smoothstep(0.0, 0.68, i.life));
        float3 coreCol = lerp(i.color, float3(1.0, 0.99, 0.94), saturate(headCore * hotMix + tailCore * 0.44));
        float3 haloCol = lerp(i.color, float3(1.0, 0.96, 0.86), headCore * 0.26);
        float3 rimCol = saturate(i.color * 0.60 + float3(0.04, 0.02, 0.05));

        float coreA = saturate((headCore * 0.98 + tailCore * 0.86) * i.alpha * uOpacity);
        float haloA = saturate((headHalo * 0.50 + tailHalo * 0.40) * i.alpha * min(i.glow, 1.25) * uOpacity);
        float rimA  = saturate(exp(-dSeg * dSeg * 11.0) * pow(tAlong, 0.55) * 0.28 * i.alpha * uOpacity);

        float3 bgRGB = haloCol * haloA + rimCol * rimA * (1.0 - haloA);
        float  bgA   = haloA + rimA * (1.0 - haloA);
        float3 outRGB = coreCol * coreA + bgRGB * (1.0 - coreA);
        float  outA   = coreA + bgA * (1.0 - coreA);
        if (outA <= 0.002) discard;
        return float4(outRGB, outA);
    }

    // Kind 1: Twinkling star glitter / secondary crackle pop
    if (i.kind < 1.5) {
        float2 p = i.uv;
        float r = length(p);
        if (r > 1.0) discard;

        float edgeFade = 1.0 - smoothstep(0.65, 1.0, r);
        float core = exp(-r * r * 14.0);
        float starH = exp(-abs(p.y) * 11.5) * exp(-abs(p.x) * 2.9);
        float starV = exp(-abs(p.x) * 11.5) * exp(-abs(p.y) * 2.9);
        float d1 = (p.x + p.y) * 0.70710678;
        float d2 = (p.x - p.y) * 0.70710678;
        float diag = (exp(-abs(d1) * 14.5) * exp(-abs(d2) * 4.6) + exp(-abs(d2) * 14.5) * exp(-abs(d1) * 4.6)) * 0.52;

        float starMask = saturate((core * 0.96 + (starH + starV + diag) * 0.74) * edgeFade);
        float haloMask = exp(-r * r * 3.6) * edgeFade;

        float3 coreCol = lerp(i.color, float3(1.0, 0.99, 0.95), saturate(core * 0.85 + 0.25));
        float3 haloCol = i.color;

        float coreA = saturate(starMask * i.alpha * uOpacity);
        float haloA = saturate(haloMask * 0.48 * i.alpha * uOpacity);

        float3 outRGB = coreCol * coreA + haloCol * haloA * (1.0 - coreA);
        float  outA   = coreA + haloA * (1.0 - coreA);
        if (outA <= 0.002) discard;
        return float4(outRGB, outA);
    }

    // Kind 2: Click impact flash + expanding luminous / frosty ring
    if (i.kind < 2.5) {
        float2 p = i.uv;
        float r = length(p);
        if (r > 1.0) discard;

        float ang = atan2(p.y, p.x);

        if (i.extra < 0.5) {
            // Firework flash + wispy spark ring
            float flashLife = pow(1.0 - saturate(i.life * 2.5), 2.0);
            float centerFlash = exp(-r * r * 6.5) * flashLife * 0.68;
            float ringW = lerp(0.09, 0.032, i.life);
            float dRing = abs(r - 0.74) / max(ringW, 0.025);
            float ring = exp(-dRing * dRing * 3.4) * (1.0 - smoothstep(0.84, 1.0, r));
            float beads = pow(0.5 + 0.5 * cos(ang * 14.0 + i.seed * 6.283), 6.0) * exp(-dRing * dRing * 5.0);

            float3 flashCol = lerp(i.color, float3(1.0, 0.98, 0.92), 0.74);
            float3 ringCol = lerp(i.color, float3(1.0, 0.97, 0.90), beads * 0.65);

            float fA = saturate(centerFlash * i.alpha * uOpacity);
            float rA = saturate((ring * 0.24 + beads * 0.36) * i.alpha * uOpacity);

            float3 outRGB = flashCol * fA + ringCol * rA * (1.0 - fA);
            float  outA   = fA + rA * (1.0 - fA);
            if (outA <= 0.002) discard;
            return float4(outRGB, outA);
        } else {
            // Delicate icy frost shimmer ring
            float mistLife = pow(1.0 - saturate(i.life * 2.1), 1.8);
            float centerMist = exp(-r * r * 5.2) * mistLife * 0.24;
            float ringW = lerp(0.075, 0.030, i.life);
            float dRing = abs(r - 0.76) / max(ringW, 0.022);
            float facets = 0.58 + 0.42 * pow(abs(cos(ang * 3.0)), 4.0);
            float ring = exp(-dRing * dRing * 3.8) * facets * (1.0 - smoothstep(0.86, 1.0, r));
            float rimOutline = exp(-dRing * dRing * 2.0) * 0.16 * (1.0 - smoothstep(0.84, 1.0, r));

            float3 frostCol = lerp(float3(0.76, 0.93, 1.0), float3(1.0, 1.0, 1.0), facets * 0.62);
            float3 rimCol = float3(0.40, 0.64, 0.88);

            float mainA = saturate((centerMist + ring * 0.34) * i.alpha * uOpacity);
            float rimA  = saturate(rimOutline * i.alpha * uOpacity);

            float3 outRGB = frostCol * mainA + rimCol * rimA * (1.0 - mainA);
            float  outA   = mainA + rimA * (1.0 - mainA);
            if (outA <= 0.002) discard;
            return float4(outRGB, outA);
        }
    }

    // Kind 3: snowflake burst
    if (i.kind < 3.5) {
        int shapeIdx = uSnowStyle < 0.5 ? (int)(uSnowShape + 0.5) : 0;
        float seed = lerp(frac(i.seed), i.extra, 0.35);
        return shadeCrystal(i.uv, i.radius, i.tiltCos, shapeIdx, seed, i.alpha, i.color);
    }

    // Kind 4: Frost diamond dust & soft glacial mist puff
    {
        float2 p = i.uv;
        float r = length(p);
        if (r > 1.0) discard;

        if (i.extra > 0.5) {
            float puff = exp(-r * r * 3.4) * (1.0 - smoothstep(0.35, 1.0, r));
            float a = saturate(puff * i.alpha * uOpacity);
            if (a <= 0.002) discard;
            float3 col = lerp(float3(0.96, 0.99, 1.0), float3(0.72, 0.88, 1.0), r * 0.65);
            return float4(col * a, a);
        } else {
            float flash = pow(0.5 + 0.5 * sin(uTime * 11.0 + i.seed * 9.7), 4.0);
            float core = exp(-r * r * 11.0);
            float starX = exp(-abs(p.y) * 13.0) * exp(-abs(p.x) * 3.4);
            float starY = exp(-abs(p.x) * 13.0) * exp(-abs(p.y) * 3.4);
            float edgeFade = 1.0 - smoothstep(0.65, 1.0, r);
            float shape = saturate((core * 0.92 + (starX + starY) * (0.40 + 0.70 * flash)) * edgeFade);
            float rim = (1.0 - smoothstep(0.30, 1.0, r)) * 0.22;

            float3 col = lerp(float3(0.84, 0.95, 1.0), float3(1.0, 1.0, 1.0), saturate(core + flash * 0.5));
            float3 rimCol = float3(0.42, 0.64, 0.86);

            float mainA = saturate(shape * i.alpha * uOpacity);
            float rimA  = saturate(rim * i.alpha * uOpacity);
            float3 outRGB = col * mainA + rimCol * rimA * (1.0 - mainA);
            float  outA   = mainA + rimA * (1.0 - mainA);
            if (outA <= 0.002) discard;
            return float4(outRGB, outA);
        }
    }
}
)HLSL";

inline std::string GetOverlayHLSL() {
    std::string src;
    src.reserve(78000);
    src.append(kOverlayHLSL_Part1);
    src.append("\n");
    src.append(kOverlayHLSL_Part1_Snow);
    src.append("\n");
    src.append(kOverlayHLSL_Part1b);
    src.append("\n");
    src.append(kOverlayHLSL_Part2);
    src.append("\n");
    src.append(kOverlayHLSL_Part3);
    src.append("\n");
    src.append(kOverlayHLSL_Part3b);
    src.append("\n");
    src.append(kOverlayHLSL_Part3c);
    src.append("\n");
    src.append(kOverlayHLSL_Part4);
    return src;
}

}
