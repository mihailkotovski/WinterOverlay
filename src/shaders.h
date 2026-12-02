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

float sdSnowShapeClassic(float2 p, float varSeed) {
    float r = length(p);
    float angle = atan2(p.y, p.x);
    const float sector = 1.04719755;
    float a = abs(frac(angle / sector + 0.5) * sector - sector * 0.5);
    float2 q = float2(cos(a), sin(a)) * r;

    float armW = lerp(0.056, 0.024, saturate(q.x));
    float d = sdSegment(q, float2(0.0, 0.0), float2(0.86, 0.0)) - armW;

    float b1Len = lerp(0.24, 0.31, frac(varSeed * 3.7));
    float2 b1a = float2(0.30, 0.0);
    float2 b1b = b1a + float2(0.5, 0.8660254) * b1Len;
    d = min(d, sdSegment(q, b1a, b1b) - 0.034);

    float b2Len = lerp(0.17, 0.23, frac(varSeed * 7.1));
    float2 b2a = float2(0.54, 0.0);
    float2 b2b = b2a + float2(0.5, 0.8660254) * b2Len;
    d = min(d, sdSegment(q, b2a, b2b) - 0.028);

    if (varSeed > 0.30) {
        float2 b3a = float2(0.73, 0.0);
        float2 b3b = b3a + float2(0.5, 0.8660254) * 0.11;
        d = min(d, sdSegment(q, b3a, b3b) - 0.022);
    }

    float hexR = 0.21;
    float dHex = (varSeed > 0.40) ? (abs(q.x - hexR) - 0.031) : (q.x - hexR * 0.86);
    d = min(d, dHex);
    return d;
}

float sdSnowShapeOrganic(float2 p) {
    float r = length(p);
    float angle = atan2(p.x, -p.y);
    const float sector = 1.04719755;
    float a = abs(frac(angle / sector + 0.5) * sector - sector * 0.5);
    float2 q = float2(cos(a), sin(a)) * r;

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

float sdSnowShapeByIndex(float2 p, int shapeIdx, float varSeed) {
    if (shapeIdx == 1) {
        return sdSnowShapeOrganic(p);
    }
    if (shapeIdx == 2) {
        return sdSnowShapeGeometric(p);
    }
    return sdSnowShapeClassic(p, varSeed);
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
        int snowMode = (int)(uSnowStyle + 0.5);
        int shapeIdx = (int)(uSnowShape + 0.5);
        float minSquash = (snowMode == 1 && s.style < 0.92) ? 0.62
                        : ((snowMode == 0 && shapeIdx != 0 && s.style >= 0.14) ? 0.56 : 0.36);
        float squashY = lerp(minSquash, 1.0, abs(s.tiltCos));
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

    if (mode == 1) {
        float2 p = i.uv;
        float r = length(p);
        if (r > 1.0) discard;

        float aa = max(fwidth(r), 1.05 / max(i.radius, 1.8));
        float twinkle = 0.88 + 0.12 * sin(uTime * 3.2 + i.twinklePhase);

        float shape = 0.0;
        float rimShade = 0.0;
        float shadowShape = 0.0;
        float specBoost = 0.0;

        if (i.style < 0.34) {
            float softEdge = 1.0 - smoothstep(0.42 - aa, 0.96, r);
            float core = exp(-r * r * 4.8);
            float flash = pow(0.5 + 0.5 * sin(uTime * 4.4 + i.twinklePhase * 3.1), 6.0) * step(0.18, i.style);
            shape = saturate(core * 0.78 + softEdge * 0.48 + flash * exp(-r * r * 9.0) * 0.35);
            rimShade = smoothstep(0.22, 0.88, r);
            shadowShape = (1.0 - smoothstep(0.38, 1.0, r)) * 0.22;
            specBoost = flash * 0.42;
        } else if (i.style < 0.92) {
            bool isCluster = (i.style >= 0.78);
            float s1 = i.style * 23.7;
            float s2 = i.style * 41.3;
            float spread = isCluster ? 0.25 : 0.22;
            float2 o1 = float2(cos(s1), sin(s1)) * spread;
            float2 o2 = float2(cos(s1 + 1.65), sin(s1 + 1.65)) * (spread * 0.92);
            float2 o3 = float2(cos(s2 + 3.40), sin(s2 + 3.40)) * (spread * 0.84);
            float2 o4 = float2(cos(s2 + 5.05), sin(s2 + 5.05)) * (spread * 0.74);

            float d1 = length(p - o1) / (isCluster ? 0.66 : 0.62);
            float d2 = length(p - o2) / (isCluster ? 0.60 : 0.57);
            float d3 = length(p - o3) / (isCluster ? 0.56 : 0.52);
            float d4 = length(p - o4) / (isCluster ? 0.52 : 0.48);

            float puff1 = exp(-d1 * d1 * 2.9) * (1.0 - smoothstep(0.52, 1.0, d1));
            float puff2 = exp(-d2 * d2 * 3.1) * (1.0 - smoothstep(0.52, 1.0, d2));
            float puff3 = exp(-d3 * d3 * 3.3) * (1.0 - smoothstep(0.52, 1.0, d3));
            float puff4 = exp(-d4 * d4 * 3.4) * (1.0 - smoothstep(0.52, 1.0, d4));
            float centerCore = exp(-r * r * (isCluster ? 3.4 : 4.2)) * (1.0 - smoothstep(0.45, 1.0, r));
            float outerFluff = isCluster ? (exp(-r * r * 2.2) * (1.0 - smoothstep(0.30, 1.0, r)) * 0.24) : 0.0;

            float env = 1.0 - smoothstep(0.76, 1.0, r);
            shape = saturate((puff1 * 0.50 + puff2 * 0.44 + puff3 * 0.38 + puff4 * 0.32 + centerCore * 0.50) * env + outerFluff);
            float volShade = saturate((p.y + 0.55) * 0.55);
            rimShade = saturate(smoothstep(0.22, 0.88, r) * 0.72 + volShade * 0.28);
            shadowShape = (1.0 - smoothstep(0.32, 1.0, r)) * (isCluster ? 0.18 : 0.24);
            specBoost = exp(-pow((abs(i.tiltCos) - 0.72) * 10.0, 2.0)) * 0.16;
        } else {
            float angle = atan2(p.y, p.x);
            const float sector = 1.04719755;
            float a = abs(frac(angle / sector + 0.5) * sector - sector * 0.5);
            float2 q = float2(cos(a), sin(a)) * r;

            float armW = lerp(0.068, 0.028, saturate(q.x));
            float d = sdSegment(q, float2(0.0, 0.0), float2(0.86, 0.0)) - armW;
            float2 b1a = float2(0.34, 0.0);
            float2 b1b = b1a + float2(0.5, 0.8660254) * 0.26;
            d = min(d, sdSegment(q, b1a, b1b) - 0.038);
            float2 b2a = float2(0.58, 0.0);
            float2 b2b = b2a + float2(0.5, 0.8660254) * 0.18;
            d = min(d, sdSegment(q, b2a, b2b) - 0.030);
            d = min(d, q.x - 0.20);

            float crystal = 1.0 - smoothstep(-aa * 0.6, aa * 1.4, d);
            float softHalo = exp(-r * r * 4.4) * (1.0 - smoothstep(0.45, 1.0, r)) * 0.26;
            shape = saturate(crystal + softHalo);
            rimShade = saturate(smoothstep(-aa * 1.4, aa * 1.4, d) * 0.60 + r * 0.35);
            shadowShape = (1.0 - smoothstep(0.25, 1.0, r)) * 0.18;
            float facetCatch = exp(-pow((abs(i.tiltCos) - 0.62) * 11.0, 2.0));
            specBoost = facetCatch * crystal * 0.58;
        }

        if (shape <= 0.002 && shadowShape <= 0.002) discard;

        float3 coreCol = float3(1.0, 1.0, 1.0);
        float3 edgeCol = float3(0.78, 0.90, 1.0);
        float3 col = lerp(coreCol, edgeCol, rimShade * 0.62);
        col = saturate(col + i.lightCol * 0.56 + float3(1.0, 1.0, 1.0) * specBoost);

        float mainA = saturate(shape * i.alpha * (twinkle + specBoost * 0.25) * uOpacity);
        float rimA = saturate(shadowShape * i.alpha * uOpacity);

        float3 rimCol = float3(0.46, 0.64, 0.82);
        float3 outRGB = col * mainA + rimCol * rimA * (1.0 - mainA);
        float outA = mainA + rimA * (1.0 - mainA);
        return float4(outRGB, outA);
    }
)HLSL";

inline constexpr const char* kOverlayHLSL_Part1a2 = R"HLSL(

    float r = (i.halfSeg > 0.001 && (i.style < 0.38 || i.radius < 4.5))
        ? sdSegment(i.uv, float2(-i.halfSeg, 0.0), float2(i.halfSeg, 0.0))
        : length(i.uv);
    if (r > 1.0) discard;

    float facetCatch = exp(-pow((abs(i.tiltCos) - 0.56) * 12.0, 2.0));
    float glintPulse = pow(0.5 + 0.5 * sin(uTime * 3.1 + i.twinklePhase * 2.3), 4.0);
    float diamondGlint = facetCatch * (0.45 + 0.55 * glintPulse);
    float twinkle = 0.86 + 0.14 * sin(uTime * 2.6 + i.twinklePhase);
    float aa = max(fwidth(r), 1.05 / max(i.radius, 2.0));

    int shapeIdx = (int)(uSnowShape + 0.5);
    float shape = 0.0;
    float rimShade = 0.0;
    float shadowShape = 0.0;
    float specBoost = 0.0;

    if (i.style < 0.14) {
        float core = exp(-r * r * 10.5);
        float starX = exp(-abs(i.uv.y) * 14.0) * exp(-abs(i.uv.x) * 3.4);
        float starY = exp(-abs(i.uv.x) * 14.0) * exp(-abs(i.uv.y) * 3.4);
        float flash = pow(0.5 + 0.5 * sin(uTime * 4.8 + i.twinklePhase * 3.7), 6.0);
        float sparkleStar = (starX + starY) * (0.28 + 0.85 * flash) * (1.0 - smoothstep(0.65, 1.0, r));
        shape = saturate(core * 0.92 + sparkleStar * 0.72);
        rimShade = smoothstep(0.25, 0.90, r);
        shadowShape = smoothstep(1.0, 0.35, r) * 0.22;
        specBoost = flash * 0.55;
    } else if (shapeIdx == 1 || shapeIdx == 2) {
        float d = sdSnowShapeByIndex(i.uv, shapeIdx, i.style);
        float crystal = 1.0 - smoothstep(-aa * 0.65, aa * 1.25, d);
        float edgeContour = (1.0 - smoothstep(0.0, aa * 3.2 + 0.042, d)) * smoothstep(-aa * 0.7, aa * 1.15, d) * 0.44;
        if (crystal <= 0.002 && edgeContour <= 0.002) discard;

        float innerDepth = saturate(-d / 0.11);
        shape = crystal;
        rimShade = saturate((1.0 - innerDepth) * 0.52 + r * 0.28);
        shadowShape = edgeContour;
        specBoost = diamondGlint * crystal * 0.50;
    } else if (i.style < 0.38 || i.radius < 4.4) {
        float s1 = i.style * 19.3;
        float s2 = i.style * 37.1;
        float2 o1 = float2(cos(s1), sin(s1)) * 0.22;
        float2 o2 = float2(cos(s1 + 2.15), sin(s1 + 2.15)) * 0.20;
        float2 o3 = float2(cos(s2 + 4.30), sin(s2 + 4.30)) * 0.16;

        float d1 = length(i.uv - o1) / 0.68;
        float d2 = length(i.uv - o2) / 0.62;
        float d3 = length(i.uv - o3) / 0.56;
        float puff1 = exp(-d1 * d1 * 3.1) * (1.0 - smoothstep(0.55, 1.0, d1));
        float puff2 = exp(-d2 * d2 * 3.3) * (1.0 - smoothstep(0.55, 1.0, d2));
        float puff3 = exp(-d3 * d3 * 3.5) * (1.0 - smoothstep(0.55, 1.0, d3));
        float centerSoft = exp(-r * r * 4.5) * (1.0 - smoothstep(0.45, 1.0, r));

        shape = saturate((puff1 * 0.55 + puff2 * 0.48 + puff3 * 0.42 + centerSoft * 0.52) * (1.0 - smoothstep(0.76, 1.0, r)));
        rimShade = smoothstep(0.20, 0.90, r);
        shadowShape = smoothstep(1.0, 0.32, r) * 0.20;
        specBoost = diamondGlint * 0.18;
    } else if (i.style < 0.62) {
        float angle = atan2(i.uv.y, i.uv.x);
        const float sector = 1.04719755;
        float a = abs(frac(angle / sector + 0.5) * sector - sector * 0.5);
        float2 q = float2(cos(a), sin(a)) * r;

        float hexEdge = q.x - 0.68;
        float tipNub = sdSegment(q, float2(0.50, 0.0), float2(0.86, 0.0)) - lerp(0.11, 0.04, saturate((q.x - 0.50) * 2.8));
        float dOuter = min(hexEdge, tipNub);
        float plateMask = 1.0 - smoothstep(-aa * 0.7, aa * 1.4, dOuter);

        float dRib = sdSegment(q, float2(0.0, 0.0), float2(0.84, 0.0)) - 0.036;
        float dRing1 = abs(q.x - 0.34) - 0.032;
        float dRing2 = abs(q.x - 0.60) - 0.030;
        float dVein = min(dRib, min(dRing1, dRing2));
        float veinMask = 1.0 - smoothstep(-aa * 0.6, aa * 1.3, dVein);

        float plateFill = plateMask * (0.48 + 0.28 * smoothstep(0.15, 0.72, r));
        shape = saturate(max(plateFill, veinMask * plateMask * 0.98) + exp(-r * r * 5.0) * 0.16);
        rimShade = saturate(0.55 * (1.0 - veinMask) + r * 0.35);
        shadowShape = smoothstep(1.0, 0.25, r) * 0.18;
        specBoost = diamondGlint * (0.35 + 0.50 * veinMask);
    } else {
        float angle = atan2(i.uv.y, i.uv.x);
        const float sector = 1.04719755;
        float a = abs(frac(angle / sector + 0.5) * sector - sector * 0.5);
        float2 q = float2(cos(a), sin(a)) * r;

        float armW = lerp(0.058, 0.024, saturate(q.x));
        float d = sdSegment(q, float2(0.0, 0.0), float2(0.88, 0.0)) - armW;

        float b1Len = lerp(0.24, 0.34, frac(i.style * 3.7));
        float2 b1a = float2(0.30, 0.0);
        float2 b1b = b1a + float2(0.5, 0.8660254) * b1Len;
        d = min(d, sdSegment(q, b1a, b1b) - 0.034);

        float b2Len = lerp(0.17, 0.25, frac(i.style * 7.1));
        float2 b2a = float2(0.54, 0.0);
        float2 b2b = b2a + float2(0.5, 0.8660254) * b2Len;
        d = min(d, sdSegment(q, b2a, b2b) - 0.028);

        if (i.style > 0.78) {
            float2 b3a = float2(0.73, 0.0);
            float2 b3b = b3a + float2(0.5, 0.8660254) * 0.12;
            d = min(d, sdSegment(q, b3a, b3b) - 0.022);
            if (i.style > 0.88) {
                float2 subA = lerp(b1a, b1b, 0.52);
                float2 subB = subA + float2(0.8660254, 0.5) * 0.10;
                d = min(d, sdSegment(q, subA, subB) - 0.019);
            }
        }

        float hexR = 0.21;
        float dHex = (i.style > 0.76) ? (abs(q.x - hexR) - 0.032) : (q.x - hexR * 0.88);
        d = min(d, dHex);

        float crystal = 1.0 - smoothstep(-aa * 0.6, aa * 1.35, d);
        float softHalo = exp(-r * r * 5.2) * 0.18;
        shape = saturate(crystal + softHalo);
        rimShade = saturate(smoothstep(-aa * 1.5, aa * 1.5, d) * 0.68 + r * 0.32);
        shadowShape = smoothstep(1.0, 0.20, r) * 0.15;
        specBoost = diamondGlint * crystal * 0.65;
    }

    float3 coreCol = float3(1.0, 1.0, 1.0);
    float3 edgeCol = float3(0.72, 0.88, 1.0);
    float3 rimShadowCol = float3(0.42, 0.60, 0.80);

    float3 col = lerp(coreCol, edgeCol, rimShade * 0.68);
    col = saturate(col + i.lightCol * (0.48 + 0.24 * rimShade));
    col = saturate(col + float3(1.0, 1.0, 1.0) * specBoost);

    float mainA = saturate(shape * i.alpha * (twinkle + specBoost * 0.35) * uOpacity);
    float rimA = saturate(shadowShape * i.alpha * uOpacity);

    float3 outRGB = col * mainA + rimShadowCol * rimA * (1.0 - mainA);
    float outA = mainA + rimA * (1.0 - mainA);
    return float4(outRGB, outA);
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

    float wave =
        0.48 +
        0.21 * sin(x * 0.021 + uMonitorSeed * 5.1) +
        0.14 * sin(x * 0.059 + uMonitorSeed * 11.7) +
        0.09 * sin(x * 0.145 + uMonitorSeed * 2.3) +
        0.07 * cos(x * 0.285 + uMonitorSeed * 8.9);

    float ridgeH = uFrostHeight * clamp(wave * 0.80, 0.20, 0.96);
    float dist = y - ridgeH;
    float aa = max(fwidth(dist), 1.0);
    float mask = 1.0 - smoothstep(-aa * 0.6, aa * 1.6, dist);
    if (mask <= 0.002) discard;

    float ny = saturate(y / max(ridgeH, 1.0));

    float ly = y / max(uDpiScale, 0.5);
    float2 grainP = float2(x * 0.30, ly * 0.30);
    float grain = valueNoise(grainP + uMonitorSeed * 13.0);
    float sparkle = softSparkle(float2(x, ly), uMonitorSeed + 3.7, 0.18, 0.24, 2.7, 0.0);

    float3 topSnow = float3(0.96, 0.985, 1.0);
    float3 midFrost = float3(0.84, 0.93, 1.0);
    float3 iceUnder = float3(0.58, 0.80, 0.97);
    float3 col = lerp(topSnow, midFrost, smoothstep(0.0, 0.55, ny));
    col = lerp(col, iceUnder, smoothstep(0.50, 1.0, ny));
    col = lerp(col, col * 1.06, grain * 0.35);
    col = saturate(col + float3(0.96, 0.99, 1.0) * (sparkle * 0.30));

    float edgeHighlight = exp(-pow((ny - 0.90) * 11.0, 2.0)) * 0.28;
    col = saturate(col + edgeHighlight);

    float alpha = mask * lerp(0.90, 0.64, ny) * uOpacity;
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
    float2 dyn       : TEXCOORD8;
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
    o.dyn = float2(ic.angle, ic.waterRun);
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

    float centerX = (0.068 * sin(t * 5.8 + i.seed * 19.3) + 0.032 * cos(t * 11.7 + i.seed * 7.1)) * pow(t, 0.85);

    float flare = exp(-t * 11.5) * 0.48 * (1.0 - isDetached * 0.92);

    float baseTaper = pow(saturate(1.0 - t), lerp(0.70, 0.86, frac(i.seed * 1.73))) * 0.78;
    float bulge = 1.0 + 0.07 * exp(-pow((t - lerp(0.26, 0.56, frac(i.seed * 3.1))) * 5.5, 2.0));

    float relX = nx - centerX;
    float ringFreq1 = lerp(16.0, 25.0, frac(i.seed * 2.31));
    float ringFreq2 = lerp(33.0, 46.0, frac(i.seed * 5.17));
    float ringsL = 1.0
        + 0.11 * sin(t * ringFreq1 + i.seed * 6.283) * (1.0 - t * 0.55)
        + 0.055 * sin(t * ringFreq2 + i.seed * 14.1) * (1.0 - t * 0.35);
    float ringsR = 1.0
        + 0.10 * sin(t * (ringFreq1 * 0.92) + i.seed * 9.42 + 0.7) * (1.0 - t * 0.55)
        + 0.055 * cos(t * (ringFreq2 * 1.05) + i.seed * 11.3) * (1.0 - t * 0.35);

    float rings = (relX < 0.0) ? ringsL : ringsR;
    float hw = (baseTaper * bulge + flare) * rings;
    float tipRound = smoothstep(1.0, 0.925, t);
    hw *= tipRound;

    float dist = abs(relX) - hw;
    float aa = max(fwidth(dist), 1.35 / max(pxWidth, 5.0));
    float mask = 1.0 - smoothstep(-aa * 0.55, aa * 1.25, dist);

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

    float u = clamp(relX / max(hw, 0.015), -1.0, 1.0);
    float nz = sqrt(saturate(1.0 - u * u));
    float rippleSlope = 0.16 * cos(t * ringFreq1 + i.seed * 6.283);
    float facetJitter = (valueNoise(float2(u * 4.0 + i.seed * 3.0, t * 9.0)) - 0.5) * 0.14;
    float3 N = normalize(float3(u + facetJitter, rippleSlope, nz));

    float fresnel = pow(1.0 - nz, 2.1);
    float3 L = normalize(float3(-0.54 + icAngle * 0.85, -0.32, 0.78));
    float3 H = normalize(L + float3(0.0, 0.0, 1.0));
    float specSharp = pow(saturate(dot(N, H)), 38.0);
    float specBroad = pow(saturate(dot(N, H)), 10.0) * 0.24;

    float leftRefract  = exp(-pow((u + 0.62) * 4.4, 2.0)) * (1.0 - t * 0.30) * 0.68;
    float rightRefract = exp(-pow((u - 0.72) * 5.2, 2.0)) * (1.0 - t * 0.35) * 0.54;
    float causticX = -0.14 + 0.12 * sin(t * 9.5 + i.seed * 8.3 + icAngle * 2.5);
    float innerCaustic = exp(-pow((u - causticX) * 5.6, 2.0)) * (1.0 - t * 0.25) * 0.42;

    float2 bubUV = float2(u * 3.8 + i.seed * 7.3, t * 15.5 + i.seed * 19.1);
    float2 bubCell = floor(bubUV);
    float2 bubF = frac(bubUV) - 0.5;
    float bubRand = hash21(bubCell + float2(i.seed * 11.0, i.seed * 3.7));
    float2 bubOff = float2(hash21(bubCell + 13.7) - 0.5, hash21(bubCell + 29.3) - 0.5) * 0.55;
    float2 bd = (bubF - bubOff) * float2(2.3, 1.05);
    float bubRadius = lerp(0.16, 0.36, frac(bubRand * 17.3));
    float bubMask = (bubRand > 0.56) ? (1.0 - smoothstep(bubRadius * 0.45, bubRadius, length(bd))) : 0.0;
    float coreBubbleZone = smoothstep(0.62, 0.10, abs(u)) * smoothstep(0.90, 0.12, t) * (1.0 - isDetached * 0.25);
    float bubbles = bubMask * coreBubbleZone * 0.55;

    float frostTop = exp(-t * 4.6) * (1.0 - isDetached * 0.70);
    float microFrost = valueNoise(float2(u * 5.0 + i.seed * 5.0, t * 12.0)) * frostTop;

    float sparkle = softSparkle(float2(u * 1.6, t * 4.8), i.seed + 7.1, 1.0, 0.28, 2.2, icAngle * 6.0)
                  * (0.4 + 0.6 * fresnel);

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

    float outerContour = smoothstep(0.76, 1.0, abs(u)) * 0.32;

    float3 clearCore = lerp(float3(0.78, 0.91, 1.0), float3(0.52, 0.78, 0.96), saturate(t * 0.85 + 0.15));
    float3 col = clearCore;
    col = lerp(col, float3(0.95, 0.985, 1.0), saturate(frostTop * 0.68 + microFrost * 0.28 + bubbles * 0.72));
    col = lerp(col, float3(0.38, 0.62, 0.84), outerContour);

    float prismAmt = saturate(specSharp * 0.85 + sparkle * 0.9) * fresnel;
    float3 prismTint = float3(1.0 + 0.14 * sin(t * 14.0 + i.seed), 1.0, 1.0 + 0.16 * cos(t * 14.0 + i.seed));

    col += float3(0.88, 0.96, 1.0) * (leftRefract * 0.56 + rightRefract * 0.45 + innerCaustic * 0.42 + specBroad + wetTrail);
    col += prismTint * (specSharp * 0.95 + sparkle * 0.65 + waterBead * 0.88 + snapBevel + crackLine * 0.92);

    if (uGarlandEnabled > 0.5) {
        float verticalFade = exp(-t * 0.65);
        if (i.lightAmt > 0.01) {
            float leftMask = (smoothstep(0.25, -0.95, u) * 0.75 + fresnel * 0.55 + innerCaustic * 0.65 + bubbles * 0.35) * verticalFade;
            col += i.lightCol * (i.lightAmt * leftMask * 0.72);
        }
        if (i.light2Amt > 0.01) {
            float rightMask = (smoothstep(-0.25, 0.95, u) * 0.75 + fresnel * 0.50 + innerCaustic * 0.45) * verticalFade;
            col += i.light2Col * (i.light2Amt * rightMask * 0.68);
        }
    }

    col = saturate(col);

    float opticalDensity = saturate(
        frostTop * 0.78 +
        fresnel * 0.72 +
        bubbles * 0.52 +
        specSharp * 0.80 +
        leftRefract * 0.38 +
        rightRefract * 0.34 +
        waterBead * 0.55 +
        snapBevel * 0.55 +
        crackLine * 0.55
    );
    float alpha = lerp(0.38, 0.92, opticalDensity);
    alpha *= mask * instAlpha * uOpacity;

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
        float lump = 0.55 + 0.28 * sin(i.uCoord * 0.16 + uMonitorSeed * 4.1) + 0.17 * cos(i.uCoord * 0.43 + uMonitorSeed * 9.7);
        float snowH = i.snowAmt * lump * 3.6 * uDpiScale;
        if (snowH > 0.35 * uDpiScale) {
            float topY = -halfW - snowH;
            float botY = -halfW * 0.10;
            float sTop = smoothstep(topY - aa * 0.9, topY + aa * 0.9, i.dist);
            float sBot = 1.0 - smoothstep(botY - aa * 0.8, botY + aa * 0.9, i.dist);
            float ny = saturate((i.dist - topY) / max(botY - topY, 0.5));
            snowCol = lerp(float3(1.0, 1.0, 1.0), float3(0.76, 0.88, 0.98), ny * 0.75);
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

    float micro = (0.48 * sin(lx * 0.23 + i.seed * 7.1) + 0.30 * cos(lx * 0.53 + i.seed * 13.7)) * uDpiScale;
    float snowH = max(0.0, h + micro * smoothstep(0.6 * uDpiScale, 4.5 * uDpiScale, h));

    if (snowH < 0.14 * uDpiScale) discard;

    float presence = smoothstep(0.18 * uDpiScale, 3.0 * uDpiScale, snowH);
    float drapeWeight = lerp(0.18, 1.0, smoothstep(1.6 * uDpiScale, 6.0 * uDpiScale, snowH));
    float scallop = 0.50 + 0.50 * sin(lx * 0.14 + i.seed * 4.3);
    float drapeWave = 0.62 + 0.38 * (scallop * 0.72 + 0.28 * cos(lx * 0.31 + i.seed * 9.7));
    float lip = i.overhang * presence * drapeWeight * drapeWave * i.edgeFade;

    float airBottomWave = 0.56 + 0.44 * (0.65 * sin(lx * 0.24 + i.seed * 11.3) + 0.35 * cos(lx * 0.51 + i.seed * 5.1));
    float airLip = max(lip * 0.85, (2.2 * uDpiScale + snowH * 0.17) * presence * airBottomWave * i.edgeFade);
    float effLip = lerp(lip, airLip, air);

    float topEdgeY = i.baseY - snowH;
    float botEdgeY = i.baseY + effLip;

    float aa = max(0.95, 0.85 * uDpiScale) * lerp(1.0, 2.0, crum);
    float topMask = smoothstep(topEdgeY - aa, topEdgeY + aa, i.px.y);
    float botMask = 1.0 - smoothstep(botEdgeY - aa, botEdgeY + aa, i.px.y);
    float bodyMask = topMask * botMask * presence * i.edgeFade;

    float thickness = max(botEdgeY - topEdgeY, 1.0);
    float ny = saturate((i.px.y - topEdgeY) / thickness);

    float crumbleMask = 1.0;
    if (crum > 0.01) {
        float n1 = 0.5 + 0.5 * sin(lx * 0.38 + ly * 0.29 + i.seed * 17.3);
        float n2 = 0.5 + 0.5 * cos(lx * 0.83 - ly * 0.61 + i.seed * 9.1);
        float n3 = 0.5 + 0.5 * sin((lx + ly) * 1.25 + i.seed * 23.7);
        float cNoise = n1 * 0.52 + n2 * 0.31 + n3 * 0.17;
        float coreResist = saturate(min(ny, 1.0 - ny) * 2.2) * presence;
        float cut = crum * 1.15 - coreResist * 0.34;
        crumbleMask = smoothstep(cut - 0.18, cut + 0.22, cNoise);
    }

    bodyMask *= crumbleMask;

    float shadowDepth = 3.8 * uDpiScale;
    float dShadow = i.px.y - botEdgeY;
    float shadowMask = smoothstep(-aa, aa * 0.6, dShadow) * (1.0 - smoothstep(0.0, shadowDepth, dShadow));
    shadowMask *= presence * i.edgeFade * (1.0 - saturate(air * 1.4));

    float dTop = i.px.y - topEdgeY;
    float topOutline = exp(-pow((dTop + 0.35 * uDpiScale) / max(1.15 * uDpiScale, 1.0), 2.0)) * presence * i.edgeFade;
    topOutline *= crumbleMask * lerp(1.0, 0.52, air) * (1.0 - crum * 0.72);

    float powderAura = 0.0;
    if (air > 0.01) {
        float distOutside = max(0.0, max(topEdgeY - i.px.y, i.px.y - botEdgeY));
        powderAura = exp(-pow(distOutside / max((2.6 + 2.8 * crum) * uDpiScale, 1.0), 2.0))
                   * presence * i.edgeFade * air * (0.20 + 0.24 * crum) * (0.55 + 0.45 * crumbleMask);
    }

    if (bodyMask <= 0.002 && shadowMask <= 0.002 && topOutline <= 0.002 && powderAura <= 0.002) discard;

    float3 crestCol = float3(1.00, 1.00, 1.00);
    float3 midCol   = float3(0.94, 0.975, 1.00);
    float3 underCol = lerp(float3(0.72, 0.85, 0.96), float3(0.82, 0.91, 0.99), air * 0.62);

    float3 snowCol = lerp(crestCol, midCol, smoothstep(0.0, 0.42, ny));
    snowCol = lerp(snowCol, underCol, smoothstep(0.45, 1.0, ny));

    snowCol = lerp(snowCol, float3(0.84, 0.92, 0.99), saturate(slopeShade * 0.28) * (1.0 - ny * 0.5));
    float ridgeLight = exp(-pow((ny - 0.14) * 5.0, 2.0)) * (0.12 + saturate(-slopeShade) * 0.08);
    snowCol = saturate(snowCol + ridgeLight);

    if (uGarlandEnabled > 0.5) {
        float topWash = (1.0 - ny * 0.65) * 0.34;
        snowCol = saturate(snowCol + i.light.rgb * topWash);
    }

    float sparkle = softSparkle(float2(lx, ly), i.seed, 0.19, 0.24, 2.8, 0.0);
    float sparkleVis = (1.0 - crum * 0.45) * (1.0 - smoothstep(0.76, 1.0, ny) * 0.45);
    snowCol = saturate(snowCol + float3(0.96, 0.99, 1.0) * (sparkle * 0.30 * sparkleVis));

    float botContour = smoothstep(0.80, 1.0, ny) * lerp(0.18, 0.09, air);
    snowCol = lerp(snowCol, float3(0.58, 0.76, 0.92), botContour);

    float bodyA = saturate(bodyMask * lerp(0.95, 0.90, ny) * i.alpha * uOpacity);
    float outlineA = saturate(topOutline * 0.34 * i.alpha * uOpacity);
    float shadowA = saturate(shadowMask * 0.24 * i.alpha * uOpacity);
    float auraA = saturate(powderAura * i.alpha * uOpacity);

    float3 outlineCol = float3(0.56, 0.74, 0.90);
    float3 shadowCol  = float3(0.10, 0.18, 0.32);
    float3 auraCol    = float3(0.92, 0.96, 1.00);

    float3 bgRGB = outlineCol * outlineA + shadowCol * shadowA * (1.0 - outlineA);
    float  bgA   = outlineA + shadowA * (1.0 - outlineA);

    bgRGB = auraCol * auraA + bgRGB * (1.0 - auraA);
    bgA   = auraA + bgA * (1.0 - auraA);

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
            float mist = exp(-r0 * r0 * lerp(3.4, 2.4, mistiness)) * (1.0 - smoothstep(0.32, 1.0, r0));
            if (mist <= 0.002) discard;
            float aMist = saturate(mist * lerp(0.56, 0.38, mistiness) * i.alpha * uOpacity);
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
SamplerState gLinearClamp : register(s0);

struct VS_CornerFrostOut {
    float4 pos       : SV_Position;
    float2 px        : TEXCOORD0;
    float2 localNorm : TEXCOORD1;
    float  cornerId  : TEXCOORD2;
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
    o.px = px;
    o.localNorm = uv;
    o.cornerId = (float)cornerIdx;
    return o;
}

float2 voronoiIceCrystal(float2 p) {
    float2 n = floor(p);
    float2 f = frac(p);
    float f1 = 8.0;
    float f2 = 8.0;
    float bestId = 0.5;
    [unroll]
    for (int j = -1; j <= 1; ++j) {
        [unroll]
        for (int k = -1; k <= 1; ++k) {
            float2 g = float2((float)k, (float)j);
            float2 id = n + g;
            float2 o = float2(hash21(id), hash21(id + float2(37.1, 17.3)));
            float2 r = g + o - f;
            float d = dot(r, r);
            if (d < f1) {
                f2 = f1;
                f1 = d;
                bestId = hash21(id + float2(11.7, 53.9));
            } else if (d < f2) {
                f2 = d;
            }
        }
    }
    return float2(sqrt(f2) - sqrt(f1), bestId);
}

float ridgedFrostFbm(float2 p) {
    float sum = 0.0;
    float amp = 0.52;
    float2x2 rot = float2x2(0.80, -0.60, 0.60, 0.80);
    for (int k = 0; k < 4; ++k) {
        float n = valueNoise(p);
        float ridge = 1.0 - abs(n * 2.0 - 1.0);
        sum += amp * (ridge * ridge);
        p = mul(rot, p) * 2.08 + float2(13.7, 29.1);
        amp *= 0.48;
    }
    return sum;
}

float4 PS_CornerFrost(VS_CornerFrostOut i) : SV_Target {
    if (uCornerFrost <= 0.005) discard;

    float2 cUV = i.localNorm;
    float qDist = length(cUV * float2(1.0, 1.06)) + min(cUV.x, cUV.y) * 0.42;
    if (qDist > 1.04) discard;

    float baseW = min(310.0 * uDpiScale, uScreenSize.x * 0.28);
    float baseH = min(230.0 * uDpiScale, uScreenSize.y * 0.28);
    float wideW = min(560.0 * uDpiScale, uScreenSize.x * 0.44);
    float wideH = min(410.0 * uDpiScale, uScreenSize.y * 0.44);
    float patchW = (uCornerWide > 0.5) ? wideW : baseW;
    float patchH = (uCornerWide > 0.5) ? wideH : baseH;

    float2 cornerPx = cUV * float2(patchW, patchH);
    float2 bUV = cornerPx / max(float2(baseW, baseH), float2(1.0, 1.0));
    float dCorner = length(bUV * float2(1.0, 1.06)) + min(bUV.x, bUV.y) * 0.42;

    float2 seedOff = float2(
        hash11(i.cornerId * 13.7 + uMonitorSeed * 3.1) * 90.0,
        hash11(i.cornerId * 27.3 + uMonitorSeed * 7.7) * 90.0
    );
    float2 lp = cornerPx / max(uDpiScale, 0.5);

    float rad = max(length(lp), 1.0);
    float2 radDir = lp / rad;
    float2 warp = float2(
        fbm3(lp * 0.024 + seedOff) - 0.5,
        fbm3(lp * 0.024 + seedOff + float2(19.4, 7.2)) - 0.5
    );
    float2 fernCoord = lp * 0.030 - radDir * 1.15 + warp * 1.35 + seedOff;

    float veins = ridgedFrostFbm(fernCoord);
    float fineVeins = ridgedFrostFbm(lp * 0.074 + warp * 1.85 + seedOff * 1.7);
    float frostGrain = fbm3(lp * 0.16 + warp * 1.4 + seedOff * 2.3);

    float2 vor1 = voronoiIceCrystal(lp * 0.056 + warp * 1.05 + seedOff * 0.6);
    float2 vor2 = voronoiIceCrystal(lp * 0.125 + warp * 1.35 + seedOff);
    float crystalRidge = exp(-vor1.x * 5.8) * 0.62 + exp(-vor2.x * 6.5) * 0.38;
    float facetPlate = (0.35 + 0.65 * vor1.y) * (0.55 + 0.45 * vor2.y);

    float frostTex = saturate(veins * 0.46 + fineVeins * 0.28 + facetPlate * 0.28 + frostGrain * 0.18 + crystalRidge * 0.18);

    float maxReach = 0.16 + 0.70 * uCornerFrost;
    float rawEnv = (maxReach - dCorner) * 1.46;
    float cappedEnv = (rawEnv > 0.98) ? (0.98 + (rawEnv - 0.98) * 0.22) : rawEnv;
    float quadTaper = smoothstep(0.86, 1.02, qDist) * 1.15;
    float rawFrost = cappedEnv + (frostTex - 0.54) * 0.92 - quadTaper;

    float melt = 0.0;
    if (uHasMeltMap > 0.5) {
        int cid = (int)(i.cornerId + 0.5);
        float qx = ((cid & 1) != 0) ? 0.5 : 0.0;
        float qy = ((cid & 2) != 0) ? 0.5 : 0.0;
        float2 halfTex = float2(0.5 / 192.0, 0.5 / 144.0);
        float2 qSize   = float2(0.5, 0.5) - halfTex * 2.0;
        float2 meltUV  = float2(qx, qy) + halfTex + saturate(cUV) * qSize;
        melt = gFrostMeltTex.SampleLevel(gLinearClamp, meltUV, 0.0);
    }

    float meltPower = melt * (1.76 + (1.0 - veins) * 0.38);
    float meltedFrost = rawFrost - meltPower;

    float meltSoft = smoothstep(0.0, 0.45, melt);
    float localMeltFrac = saturate(meltPower / max(rawFrost, 0.22));
    float thawFade = (1.0 - localMeltFrac * 0.58) * (1.0 - 0.36 * smoothstep(0.0, 0.88, localMeltFrac));

    float wetRim = exp(-pow((meltedFrost - 0.06) * 5.2, 2.0))
                 * smoothstep(0.06, 0.38, melt)
                 * smoothstep(0.02, 0.16, rawFrost)
                 * smoothstep(0.98, 0.14, qDist);

    if (meltedFrost <= 0.0 && wetRim <= 0.004) discard;

    float fadeLo  = lerp(0.01, 0.0, meltSoft);
    float fadeTop = lerp(0.24, 0.48, meltSoft);
    float edgeFade = smoothstep(fadeLo, fadeTop, meltedFrost);
    float sheetFill = edgeFade * (0.36 + 0.64 * facetPlate) * (0.45 + 0.55 * frostGrain)
                    * lerp(1.0, 0.72, smoothstep(0.0, 0.65, localMeltFrac));
    float plumeStructure = edgeFade * smoothstep(0.28, 0.84, veins * 0.65 + fineVeins * 0.45);
    float crystalHighlights = edgeFade * crystalRidge * (0.38 + 0.62 * smoothstep(0.08, 0.45, meltedFrost));
    float apexFrost = smoothstep(0.20, 0.80, meltedFrost) * smoothstep(0.62, 0.0, dCorner) * 0.42;
    float frostMask = saturate(sheetFill * 0.48 + plumeStructure * 0.40 + crystalHighlights * 0.32 + apexFrost) * thawFade;

    float sparkle = softSparkle(lp, i.cornerId * 17.3 + uMonitorSeed * 5.7, 0.20, 0.22, 2.4, 0.0)
                  * smoothstep(0.04, 0.30, meltedFrost)
                  * thawFade;

    float3 glacialTint = float3(0.75, 0.90, 1.0);
    float3 frostWhite  = float3(0.97, 0.995, 1.0);
    float3 col = lerp(glacialTint, frostWhite, saturate(facetPlate * 0.55 + fineVeins * 0.45 + apexFrost * 0.45));
    col = saturate(col + float3(1.0, 1.0, 1.0) * (sparkle * 0.80 + crystalHighlights * 0.24 + wetRim * 0.32));

    float outerContour = smoothstep(0.26, 0.02, meltedFrost) * 0.26 * (1.0 - meltSoft * 0.70);
    col = lerp(col, float3(0.54, 0.76, 0.94), outerContour);

    float frostA = saturate(frostMask * 0.54 * uOpacity);
    float wetA   = saturate(wetRim * 0.24 * uOpacity);
    float outA   = saturate(frostA + wetA * (1.0 - frostA));
    if (outA <= 0.002) discard;

    float3 outRGB = col * frostA + float3(0.90, 0.97, 1.0) * wetA * (1.0 - frostA);
    return float4(outRGB, outA);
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
        float squashY = lerp(0.38, 1.0, abs(p.tiltCos));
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

    // Kind 3: Detailed 6-ray dendritic & stellar snowflake crystal
)HLSL";

inline constexpr const char* kOverlayHLSL_Part4b = R"HLSL(
    if (i.kind < 3.5) {
        float r = length(i.uv);
        if (r > 1.0) discard;

        float aa = max(fwidth(r), 1.05 / max(i.radius, 2.0));
        float facetCatch = exp(-pow((abs(i.tiltCos) - 0.56) * 11.0, 2.0));
        float glintPulse = pow(0.5 + 0.5 * sin(uTime * 3.8 + i.seed * 6.283), 4.0);
        float diamondGlint = facetCatch * (0.45 + 0.55 * glintPulse);

        float angle = atan2(i.uv.y, i.uv.x);
        const float sector = 1.04719755;
        float a = abs(frac(angle / sector + 0.5) * sector - sector * 0.5);
        float2 q = float2(cos(a), sin(a)) * r;

        float shape = 0.0;
        float rimShade = 0.0;
        float shadowShape = 0.0;
        float specBoost = 0.0;

        int snowMode = (int)(uSnowStyle + 0.5);
        int shapeIdx = (int)(uSnowShape + 0.5);
        if (snowMode == 0 && (shapeIdx == 1 || shapeIdx == 2)) {
            float d = sdSnowShapeByIndex(i.uv, shapeIdx, i.seed);
            float crystal = 1.0 - smoothstep(-aa * 0.65, aa * 1.25, d);
            float softHalo = exp(-r * r * 5.2) * 0.14;
            shape = saturate(crystal + softHalo);
            float innerDepth = saturate(-d / 0.11);
            rimShade = saturate((1.0 - innerDepth) * 0.55 + r * 0.30);
            float edgeContour = (1.0 - smoothstep(0.0, aa * 3.6 + 0.04, d)) * smoothstep(-aa * 0.8, aa * 1.3, d) * 0.54;
            shadowShape = max(edgeContour, smoothstep(1.0, 0.22, r) * 0.18);
            specBoost = diamondGlint * crystal * 0.58;
        } else if (i.extra < 0.62) {
            // Hexagonal stellar ice plate
            float hexEdge = q.x - 0.68;
            float tipNub = sdSegment(q, float2(0.50, 0.0), float2(0.88, 0.0)) - lerp(0.11, 0.038, saturate((q.x - 0.50) * 2.8));
            float dOuter = min(hexEdge, tipNub);
            float plateMask = 1.0 - smoothstep(-aa * 0.7, aa * 1.35, dOuter);

            float dRib = sdSegment(q, float2(0.0, 0.0), float2(0.86, 0.0)) - 0.038;
            float dRing1 = abs(q.x - 0.34) - 0.032;
            float dRing2 = abs(q.x - 0.60) - 0.030;
            float dVein = min(dRib, min(dRing1, dRing2));
            float veinMask = 1.0 - smoothstep(-aa * 0.6, aa * 1.25, dVein);

            float plateFill = plateMask * (0.50 + 0.28 * smoothstep(0.14, 0.72, r));
            shape = saturate(max(plateFill, veinMask * plateMask * 0.98) + exp(-r * r * 5.0) * 0.18);
            rimShade = saturate(0.52 * (1.0 - veinMask) + r * 0.36);
            float edgeContour = (1.0 - smoothstep(0.0, aa * 3.8, dOuter)) * smoothstep(-aa * 0.8, aa * 1.5, dOuter) * 0.52;
            shadowShape = max(edgeContour, smoothstep(1.0, 0.22, r) * 0.26);
            specBoost = diamondGlint * (0.38 + 0.52 * veinMask);
        } else {
            // Ornate 6-ray dendritic crystal
            float armW = lerp(0.060, 0.025, saturate(q.x));
            float d = sdSegment(q, float2(0.0, 0.0), float2(0.90, 0.0)) - armW;

            float b1Len = lerp(0.25, 0.36, frac(i.seed * 3.7));
            float2 b1a = float2(0.30, 0.0);
            float2 b1b = b1a + float2(0.5, 0.8660254) * b1Len;
            d = min(d, sdSegment(q, b1a, b1b) - 0.035);

            float b2Len = lerp(0.18, 0.26, frac(i.seed * 7.1));
            float2 b2a = float2(0.55, 0.0);
            float2 b2b = b2a + float2(0.5, 0.8660254) * b2Len;
            d = min(d, sdSegment(q, b2a, b2b) - 0.029);

            if (i.extra > 0.78) {
                float2 b3a = float2(0.74, 0.0);
                float2 b3b = b3a + float2(0.5, 0.8660254) * 0.13;
                d = min(d, sdSegment(q, b3a, b3b) - 0.022);
                if (i.extra > 0.88) {
                    float2 subA = lerp(b1a, b1b, 0.52);
                    float2 subB = subA + float2(0.8660254, 0.5) * 0.10;
                    d = min(d, sdSegment(q, subA, subB) - 0.019);
                }
            }

            float hexR = 0.21;
            float dHex = (i.extra > 0.76) ? (abs(q.x - hexR) - 0.032) : (q.x - hexR * 0.88);
            d = min(d, dHex);

            float crystal = 1.0 - smoothstep(-aa * 0.6, aa * 1.35, d);
            float softHalo = exp(-r * r * 4.8) * 0.20;
            shape = saturate(crystal + softHalo);
            rimShade = saturate(smoothstep(-aa * 1.5, aa * 1.5, d) * 0.68 + r * 0.32);
            float edgeContour = (1.0 - smoothstep(0.0, aa * 3.8, d)) * smoothstep(-aa * 0.8, aa * 1.5, d) * 0.55;
            shadowShape = max(edgeContour, smoothstep(1.0, 0.20, r) * 0.24);
            specBoost = diamondGlint * crystal * 0.68;
        }

        float3 coreCol = float3(1.0, 1.0, 1.0);
        float3 edgeCol = float3(0.68, 0.86, 1.0);
        float3 rimShadowCol = float3(0.30, 0.54, 0.80);

        float3 col = lerp(coreCol, edgeCol, rimShade * 0.66);
        col = saturate(col + i.color * (0.52 + 0.22 * rimShade));
        col = saturate(col + float3(1.0, 1.0, 1.0) * specBoost);

        float mainA = saturate(shape * i.alpha * (0.94 + specBoost * 0.32) * uOpacity);
        float rimA  = saturate(shadowShape * i.alpha * uOpacity);

        float3 outRGB = col * mainA + rimShadowCol * rimA * (1.0 - mainA);
        float  outA   = mainA + rimA * (1.0 - mainA);
        if (outA <= 0.002) discard;
        return float4(outRGB, outA);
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
    src.append(kOverlayHLSL_Part1a2);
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
    src.append("\n");
    src.append(kOverlayHLSL_Part4b);
    return src;
}

}
