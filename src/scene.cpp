#include "scene.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr float kPi = 3.14159265359f;
constexpr float kTwoPi = 6.28318530718f;
constexpr size_t kMaxDebris = 1200;
constexpr size_t kMaxClickParticles = 960;
constexpr size_t kMaxSnowCapSegments = 6144;
constexpr size_t kMaxFallingSlabs = 56;
constexpr size_t kMaxWindowIcicles = 48;
constexpr size_t kMaxSoundEvents = 24;

struct RGB {
    float r, g, b;
};

constexpr RGB kClassicPalette[] = {
    { 1.00f, 0.75f, 0.24f },
    { 1.00f, 0.24f, 0.22f },
    { 0.20f, 0.90f, 0.44f },
    { 0.26f, 0.66f, 1.00f },
    { 1.00f, 0.48f, 0.16f },
};

constexpr RGB kWarmWhitePalette[] = {
    { 1.00f, 0.85f, 0.54f },
    { 1.00f, 0.77f, 0.40f },
    { 1.00f, 0.91f, 0.68f },
    { 1.00f, 0.72f, 0.34f },
};

constexpr RGB kWinterIcePalette[] = {
    { 0.32f, 0.76f, 1.00f },
    { 0.48f, 0.94f, 1.00f },
    { 0.90f, 0.97f, 1.00f },
    { 0.56f, 0.66f, 1.00f },
};

struct FireworkShellPalette {
    RGB primary;
    RGB secondary;
    RGB accent;
    bool multicolor;
};

constexpr FireworkShellPalette kFireworkPalettes[] = {
    { { 1.00f, 0.80f, 0.24f }, { 1.00f, 0.26f, 0.30f }, { 1.00f, 0.95f, 0.68f }, false },
    { { 0.20f, 0.88f, 1.00f }, { 0.46f, 0.54f, 1.00f }, { 0.90f, 0.98f, 1.00f }, false },
    { { 0.22f, 0.94f, 0.52f }, { 1.00f, 0.82f, 0.28f }, { 0.80f, 1.00f, 0.88f }, false },
    { { 1.00f, 0.28f, 0.66f }, { 1.00f, 0.62f, 0.16f }, { 1.00f, 0.84f, 0.95f }, false },
    { { 1.00f, 0.84f, 0.34f }, { 1.00f, 0.54f, 0.14f }, { 1.00f, 0.97f, 0.80f }, false },
    { { 1.00f, 0.78f, 0.24f }, { 0.24f, 0.86f, 1.00f }, { 1.00f, 0.28f, 0.36f }, true  },
};

constexpr RGB kFireworkRainbow[] = {
    { 1.00f, 0.82f, 0.22f },
    { 1.00f, 0.26f, 0.32f },
    { 0.20f, 0.88f, 1.00f },
    { 0.24f, 0.94f, 0.52f },
    { 1.00f, 0.34f, 0.74f },
    { 1.00f, 0.58f, 0.16f },
};

float Clamp01(float v) {
    return std::clamp(v, 0.0f, 1.0f);
}

float Smoothstep(float edge0, float edge1, float x) {
    float denom = edge1 - edge0;
    if (std::abs(denom) < 1e-6f) return (x >= edge1) ? 1.0f : 0.0f;
    float t = Clamp01((x - edge0) / denom);
    return t * t * (3.0f - 2.0f * t);
}

float PointToSegmentDistSq(
    float px, float py,
    float ax, float ay,
    float bx, float by,
    float* outT = nullptr
) {
    float abx = bx - ax;
    float aby = by - ay;
    float lenSq = abx * abx + aby * aby;
    float t = 0.0f;
    if (lenSq > 1e-6f) {
        t = Clamp01(((px - ax) * abx + (py - ay) * aby) / lenSq);
    }
    if (outT) *outT = t;
    float cx = ax + abx * t;
    float cy = ay + aby * t;
    float dx = px - cx;
    float dy = py - cy;
    return dx * dx + dy * dy;
}

float Cross2D(float ax, float ay, float bx, float by) {
    return ax * by - ay * bx;
}

float SegmentToSegmentDist(
    float a0x, float a0y, float a1x, float a1y,
    float b0x, float b0y, float b1x, float b1y,
    float& outTB
) {
    float rx = a1x - a0x;
    float ry = a1y - a0y;
    float sx = b1x - b0x;
    float sy = b1y - b0y;
    float denom = Cross2D(rx, ry, sx, sy);
    if (std::abs(denom) > 1e-5f) {
        float qpx = b0x - a0x;
        float qpy = b0y - a0y;
        float tA = Cross2D(qpx, qpy, sx, sy) / denom;
        float tB = Cross2D(qpx, qpy, rx, ry) / denom;
        if (tA >= 0.0f && tA <= 1.0f && tB >= 0.0f && tB <= 1.0f) {
            outTB = tB;
            return 0.0f;
        }
    }

    float bestSq = std::numeric_limits<float>::max();
    float bestTB = 0.5f;

    float t = 0.0f;
    float dSq = PointToSegmentDistSq(a0x, a0y, b0x, b0y, b1x, b1y, &t);
    if (dSq < bestSq) { bestSq = dSq; bestTB = t; }

    dSq = PointToSegmentDistSq(a1x, a1y, b0x, b0y, b1x, b1y, &t);
    if (dSq < bestSq) { bestSq = dSq; bestTB = t; }

    dSq = PointToSegmentDistSq(b0x, b0y, a0x, a0y, a1x, a1y);
    if (dSq < bestSq) { bestSq = dSq; bestTB = 0.0f; }

    dSq = PointToSegmentDistSq(b1x, b1y, a0x, a0y, a1x, a1y);
    if (dSq < bestSq) { bestSq = dSq; bestTB = 1.0f; }

    outTB = bestTB;
    return std::sqrt(std::max(bestSq, 0.0f));
}

float OrganicDriftCeiling(float worldX, float dpi, float seed) {
    float lx = worldX / std::max(dpi, 0.5f);
    float w1 = 0.5f + 0.5f * std::sin(lx * 0.017f + seed * 5.3f);
    float w2 = 0.5f + 0.5f * std::sin(lx * 0.043f + seed * 11.1f);
    float w3 = 0.5f + 0.5f * std::cos(lx * 0.097f + seed * 2.7f);
    return 0.68f + 0.32f * (0.50f * w1 + 0.32f * w2 + 0.18f * w3);
}

}

float MonitorScene::RandFloat(float lo, float hi) {
    uint32_t x = m_rngState;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    m_rngState = x ? x : 0x9E3779B9u;
    float u = static_cast<float>(m_rngState & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
    return lo + (hi - lo) * u;
}

bool MonitorScene::IsXInSpans(const std::vector<VisibleSpan>& spans, float x) {
    for (const auto& s : spans) {
        if (x >= s.x0 && x <= s.x1) return true;
    }
    return false;
}

void MonitorScene::EmitSound(SoundEventKind kind, float pitchScale, float intensity) {
    if (m_soundEvents.size() >= kMaxSoundEvents) {
        return;
    }
    m_soundEvents.push_back({ kind, pitchScale, intensity });
}

void MonitorScene::ConsumeSoundEvents(std::vector<SoundEvent>& outEvents) {
    if (m_soundEvents.empty()) return;
    outEvents.insert(outEvents.end(), m_soundEvents.begin(), m_soundEvents.end());
    m_soundEvents.clear();
}

void MonitorScene::InitAmbientEddies() {
    m_ambientEddies.clear();
    const float dpi = m_dpiScale;
    const float w = static_cast<float>(m_width);
    const float h = static_cast<float>(m_height);
    for (int i = 0; i < 3; ++i) {
        AmbientEddy e{};
        e.x = RandFloat(0.1f * w, 0.9f * w);
        e.y = RandFloat(0.15f * h, 0.85f * h);
        e.vx = RandFloat(-24.0f, 38.0f) * dpi;
        e.vy = RandFloat(-10.0f, 12.0f) * dpi;
        e.radius = RandFloat(145.0f, 235.0f) * dpi;
        e.swirl = ((i % 2 == 0) ? 1.0f : -1.0f) * RandFloat(38.0f, 68.0f) * dpi;
        e.phase = RandFloat(0.0f, kTwoPi);
        m_ambientEddies.push_back(e);
    }
}

void MonitorScene::Initialize(int width, int height, float dpiScale, uint32_t seed, const AppConfig& cfg) {
    m_width = std::max(width, 1);
    m_height = std::max(height, 1);
    m_dpiScale = std::clamp(dpiScale, 0.75f, 4.0f);
    m_frostHeight = 14.5f * m_dpiScale;
    m_rngState = seed ? seed : 1337u;
    m_monitorSeed = RandFloat(0.1f, 9.9f);

    m_currentDensity = cfg.snowDensity;
    m_currentStyle = cfg.snowStyle;
    m_currentShape = cfg.snowShape;
    m_currentPalette = cfg.garlandPalette;
    m_weatherGust = 0.25f;
    m_cornerFrostGrowth = cfg.showCornerFrost ? 0.62f : 0.0f;
    m_useWideFrostPatch = cfg.showCornerFrost && cfg.deepCornerFrost;

    m_ledges.clear();
    m_snowCapsGPU.clear();
    m_debris.clear();
    m_debrisGPU.clear();
    m_clickParticles.clear();
    m_clickParticlesGPU.clear();
    m_clickBurstCounter = 0;
    m_winIcicles.clear();
    m_wakes.clear();
    const size_t frostAtlasCells = static_cast<size_t>(kCornerMeltAtlasW * kCornerMeltAtlasH);
    m_frostMeltGrid.assign(frostAtlasCells, 0.0f);
    m_frostHeatGrid.assign(frostAtlasCells, 0.0f);
    m_frostHeatScratch.assign(static_cast<size_t>(kCornerMeltGridW * kCornerMeltGridH), 0.0f);
    for (bool& ca : m_cornerActive) ca = false;
    m_frostMeltActive = false;
    m_cursorWarmth = 0.0f;
    m_cursorHeatRadius = 56.0f * m_dpiScale;
    m_hadLiveCursorHeat = false;
    m_soundEvents.clear();
    m_wakeDistAccum = 0.0f;
    m_spindriftAccum = 0.0f;

    InitAmbientEddies();
    RebuildSnow(cfg);
    RebuildGarland(cfg);
    RebuildIcicles();
}

void MonitorScene::ApplyConfig(const AppConfig& cfg) {
    if (cfg.snowDensity != m_currentDensity || cfg.snowStyle != m_currentStyle ||
        (cfg.snowStyle == SnowStyle::Classic && cfg.snowShape != m_currentShape)) {
        m_currentDensity = cfg.snowDensity;
        m_currentStyle = cfg.snowStyle;
        m_currentShape = cfg.snowShape;
        RebuildSnow(cfg);
    } else {
        m_currentShape = cfg.snowShape;
    }
    if (cfg.garlandPalette != m_currentPalette) {
        m_currentPalette = cfg.garlandPalette;
        UpdateBulbPalette(m_currentPalette);
    }
    if (!cfg.showWindowSnow && !cfg.showUiElementSnow) {
        m_ledges.clear();
        m_snowCapsGPU.clear();
        m_winIcicles.clear();
    }
    if (!cfg.showWindowIcicles || !cfg.showIcicles || !cfg.showWindowSnow) {
        m_winIcicles.clear();
    }
    if (!cfg.showCornerFrost) {
        m_cornerFrostGrowth = 0.0f;
        m_useWideFrostPatch = false;
        std::fill(m_frostMeltGrid.begin(), m_frostMeltGrid.end(), 0.0f);
        std::fill(m_frostHeatGrid.begin(), m_frostHeatGrid.end(), 0.0f);
        for (bool& ca : m_cornerActive) ca = false;
        m_frostMeltActive = false;
        m_cursorWarmth = 0.0f;
        m_cursorHeatRadius = 56.0f * m_dpiScale;
        m_hadLiveCursorHeat = false;
    }
    if (!cfg.showClickEffects) {
        m_clickParticles.clear();
        m_clickParticlesGPU.clear();
    }
}

void MonitorScene::SpawnFlake(FlakeSim& f, bool randomY) {
    const float dpi = m_dpiScale;
    const float r = RandFloat(0.0f, 1.0f);
    const bool isBlizzard = (m_currentDensity == SnowDensity::Blizzard);
    const float densitySpeedMul = isBlizzard ? 1.28f : (m_currentDensity == SnowDensity::Light ? 0.90f : 1.0f);

    f.blurPass = 0;
    f.blurAmount = 0.0f;
    f.streakScale = 0.0f;
    f.bounceCount = 0;
    f.lastSkippedLedgeId = 0;

    switch (m_currentStyle) {
    case SnowStyle::Snowstorm: {
        if (r < 0.34f) {
            f.layer = 0;
            f.blurPass = 1;
            f.depth = RandFloat(0.08f, 0.36f);
            f.radius = RandFloat(1.7f, 3.3f) * dpi;
            f.terminalVy = RandFloat(64.0f, 118.0f) * dpi * densitySpeedMul;
            f.baseAlpha = RandFloat(0.40f, 0.68f);
            f.blurAmount = 0.0f;
            f.streakScale = 0.0f;
            f.mass = RandFloat(0.38f, 0.66f);
            f.drag = RandFloat(2.9f, 4.0f);
            f.flutterAmp = RandFloat(22.0f, 44.0f) * dpi;
            f.style = RandFloat(0.01f, 0.32f);
            f.stickProb = 0.26f;
        } else if (r < 0.82f) {
            f.layer = 1;
            f.blurPass = 0;
            f.depth = RandFloat(0.38f, 0.76f);
            const float pick = RandFloat(0.0f, 1.0f);
            if (pick < 0.28f) {
                f.radius = RandFloat(2.0f, 3.6f) * dpi;
                f.style = RandFloat(0.01f, 0.32f);
                f.baseAlpha = RandFloat(0.64f, 0.90f);
            } else if (pick < 0.90f) {
                f.radius = RandFloat(3.4f, 6.4f) * dpi;
                f.style = RandFloat(0.36f, 0.76f);
                f.baseAlpha = RandFloat(0.70f, 0.94f);
            } else {
                f.radius = RandFloat(4.8f, 7.8f) * dpi;
                f.style = RandFloat(0.93f, 1.00f);
                f.baseAlpha = RandFloat(0.76f, 0.96f);
            }
            f.terminalVy = RandFloat(88.0f, 162.0f) * dpi * densitySpeedMul;
            f.blurAmount = 0.0f;
            f.streakScale = 0.0f;
            f.mass = RandFloat(0.62f, 1.08f);
            f.drag = RandFloat(2.4f, 3.5f);
            f.flutterAmp = RandFloat(26.0f, 54.0f) * dpi;
            f.stickProb = 0.56f;
        } else {
            f.layer = 2;
            f.blurPass = 2;
            f.depth = RandFloat(0.78f, 0.98f);
            const bool isStar = (RandFloat(0.0f, 1.0f) < 0.14f);
            f.radius = isStar ? RandFloat(6.2f, 9.2f) * dpi : RandFloat(5.4f, 9.4f) * dpi;
            f.terminalVy = RandFloat(126.0f, 208.0f) * dpi * densitySpeedMul;
            f.baseAlpha = RandFloat(0.66f, 0.90f);
            f.blurAmount = 0.0f;
            f.streakScale = 0.0f;
            f.mass = RandFloat(0.95f, 1.40f);
            f.drag = RandFloat(2.0f, 2.9f);
            f.flutterAmp = RandFloat(32.0f, 62.0f) * dpi;
            f.style = isStar ? RandFloat(0.93f, 1.00f) : RandFloat(0.79f, 0.91f);
            f.stickProb = 0.0f;
        }
        break;
    }

    case SnowStyle::MinimalDots: {
        if (r < 0.45f) {
            f.layer = 0;
            f.depth = RandFloat(0.10f, 0.36f);
            f.radius = RandFloat(1.25f, 2.05f) * dpi;
            f.terminalVy = RandFloat(24.0f, 44.0f) * dpi * densitySpeedMul;
            f.baseAlpha = RandFloat(0.34f, 0.56f);
            f.mass = RandFloat(0.55f, 0.80f);
            f.drag = RandFloat(3.0f, 4.0f);
            f.flutterAmp = RandFloat(4.0f, 10.0f) * dpi;
            f.stickProb = 0.36f;
        } else if (r < 0.84f) {
            f.layer = 1;
            f.depth = RandFloat(0.40f, 0.72f);
            f.radius = RandFloat(2.2f, 3.3f) * dpi;
            f.terminalVy = RandFloat(44.0f, 74.0f) * dpi * densitySpeedMul;
            f.baseAlpha = RandFloat(0.60f, 0.82f);
            f.mass = RandFloat(0.85f, 1.15f);
            f.drag = RandFloat(2.5f, 3.4f);
            f.flutterAmp = RandFloat(7.0f, 15.0f) * dpi;
            f.stickProb = 0.62f;
        } else {
            f.layer = 2;
            f.depth = RandFloat(0.76f, 0.98f);
            f.radius = RandFloat(3.5f, 4.9f) * dpi;
            f.terminalVy = RandFloat(68.0f, 106.0f) * dpi * densitySpeedMul;
            f.baseAlpha = RandFloat(0.78f, 0.94f);
            f.mass = RandFloat(1.10f, 1.45f);
            f.drag = RandFloat(2.0f, 2.9f);
            f.flutterAmp = RandFloat(10.0f, 20.0f) * dpi;
            f.stickProb = 0.78f;
        }
        f.blurPass = 0;
        f.blurAmount = 0.0f;
        f.streakScale = 0.0f;
        f.style = RandFloat(0.0f, 1.0f);
        break;
    }

    case SnowStyle::Classic:
    default: {
        if (m_currentShape != SnowShape::Classic) {
            if (r < 0.12f) {
                f.layer = 0;
                f.depth = RandFloat(0.18f, 0.60f);
                f.radius = RandFloat(2.0f, 3.4f) * dpi;
                f.terminalVy = RandFloat(14.0f, 28.0f) * dpi * densitySpeedMul;
                f.baseAlpha = RandFloat(0.42f, 0.72f);
                f.style = RandFloat(0.01f, 0.13f);
                f.blurAmount = 0.0f;
                f.streakScale = 0.0f;
                f.mass = RandFloat(0.32f, 0.55f);
                f.drag = RandFloat(3.4f, 4.4f);
                f.flutterAmp = RandFloat(12.0f, 24.0f) * dpi;
                f.stickProb = 0.0f;
            } else if (r < 0.42f) {
                f.layer = 0;
                f.depth = RandFloat(0.14f, 0.44f);
                f.radius = RandFloat(5.2f, 7.6f) * dpi;
                f.terminalVy = RandFloat(26.0f, 48.0f) * dpi * densitySpeedMul;
                f.baseAlpha = RandFloat(0.48f, 0.72f);
                f.style = RandFloat(0.20f, 0.48f);
                f.blurAmount = 0.0f;
                f.streakScale = 0.0f;
                f.mass = RandFloat(0.55f, 0.84f);
                f.drag = RandFloat(2.7f, 3.7f);
                f.flutterAmp = RandFloat(12.0f, 24.0f) * dpi;
                f.stickProb = 0.48f;
            } else if (r < 0.80f) {
                f.layer = 1;
                f.depth = RandFloat(0.44f, 0.76f);
                f.radius = RandFloat(7.8f, 11.6f) * dpi;
                f.terminalVy = RandFloat(44.0f, 78.0f) * dpi * densitySpeedMul;
                f.baseAlpha = RandFloat(0.70f, 0.90f);
                f.style = RandFloat(0.50f, 0.82f);
                f.blurAmount = 0.0f;
                f.streakScale = 0.0f;
                f.mass = RandFloat(0.82f, 1.18f);
                f.drag = RandFloat(2.3f, 3.2f);
                f.flutterAmp = RandFloat(16.0f, 32.0f) * dpi;
                f.stickProb = 0.66f;
            } else {
                f.layer = 2;
                f.depth = RandFloat(0.78f, 0.98f);
                f.radius = RandFloat(11.8f, 17.0f) * dpi;
                f.terminalVy = RandFloat(66.0f, 108.0f) * dpi * densitySpeedMul;
                f.baseAlpha = RandFloat(0.80f, 0.96f);
                f.style = RandFloat(0.84f, 1.00f);
                f.blurAmount = 0.0f;
                f.streakScale = 0.0f;
                f.mass = RandFloat(1.08f, 1.48f);
                f.drag = RandFloat(1.9f, 2.7f);
                f.flutterAmp = RandFloat(20.0f, 40.0f) * dpi;
                f.stickProb = 0.78f;
            }
            break;
        }
        if (r < 0.14f) {
            f.layer = 0;
            f.depth = RandFloat(0.18f, 0.65f);
            f.radius = RandFloat(2.2f, 3.8f) * dpi;
            f.terminalVy = RandFloat(14.0f, 30.0f) * dpi * densitySpeedMul;
            f.baseAlpha = RandFloat(0.45f, 0.78f);
            f.style = RandFloat(0.01f, 0.13f);
            f.blurAmount = 0.0f;
            f.streakScale = 0.0f;
            f.mass = RandFloat(0.32f, 0.55f);
            f.drag = RandFloat(3.4f, 4.4f);
            f.flutterAmp = RandFloat(12.0f, 24.0f) * dpi;
            f.stickProb = 0.0f;
        } else if (r < 0.48f) {
            f.layer = 0;
            f.depth = RandFloat(0.10f, 0.48f);
            f.radius = RandFloat(2.8f, 6.2f) * dpi;
            f.terminalVy = RandFloat(28.0f, 58.0f) * dpi * densitySpeedMul;
            f.baseAlpha = RandFloat(0.40f, 0.72f);
            f.style = RandFloat(0.15f, 0.37f);
            f.blurAmount = 0.25f;
            f.streakScale = 0.0f;
            f.mass = RandFloat(0.50f, 0.82f);
            f.drag = RandFloat(2.8f, 3.8f);
            f.flutterAmp = RandFloat(11.0f, 24.0f) * dpi;
            f.stickProb = 0.48f;
        } else if (r < 0.70f) {
            f.layer = 1;
            f.depth = RandFloat(0.40f, 0.74f);
            f.radius = RandFloat(5.2f, 8.8f) * dpi;
            f.terminalVy = RandFloat(44.0f, 78.0f) * dpi * densitySpeedMul;
            f.baseAlpha = RandFloat(0.56f, 0.84f);
            f.style = RandFloat(0.39f, 0.61f);
            f.blurAmount = 0.0f;
            f.streakScale = 0.0f;
            f.mass = RandFloat(0.75f, 1.08f);
            f.drag = RandFloat(2.4f, 3.3f);
            f.flutterAmp = RandFloat(16.0f, 32.0f) * dpi;
            f.stickProb = 0.64f;
        } else if (r < 0.88f) {
            f.layer = 1;
            f.depth = RandFloat(0.52f, 0.82f);
            f.radius = RandFloat(6.2f, 10.6f) * dpi;
            f.terminalVy = RandFloat(54.0f, 94.0f) * dpi * densitySpeedMul;
            f.baseAlpha = RandFloat(0.64f, 0.88f);
            f.style = RandFloat(0.63f, 0.83f);
            f.blurAmount = 0.0f;
            f.streakScale = 0.0f;
            f.mass = RandFloat(0.88f, 1.25f);
            f.drag = RandFloat(2.2f, 3.0f);
            f.flutterAmp = RandFloat(18.0f, 36.0f) * dpi;
            f.stickProb = 0.72f;
        } else {
            f.layer = 2;
            f.depth = RandFloat(0.78f, 0.98f);
            f.radius = RandFloat(9.8f, 15.2f) * dpi;
            f.terminalVy = RandFloat(72.0f, 120.0f) * dpi * densitySpeedMul;
            f.baseAlpha = RandFloat(0.74f, 0.94f);
            f.style = RandFloat(0.84f, 1.00f);
            f.blurAmount = 0.0f;
            f.streakScale = 0.0f;
            f.mass = RandFloat(1.10f, 1.50f);
            f.drag = RandFloat(1.9f, 2.7f);
            f.flutterAmp = RandFloat(22.0f, 44.0f) * dpi;
            f.stickProb = 0.80f;
        }
        break;
    }
    }

    const float initWindX =
        (m_currentStyle == SnowStyle::Snowstorm)
            ? RandFloat(72.0f, 175.0f) * dpi * densitySpeedMul * (0.45f + 0.75f * f.depth)
            : (isBlizzard ? RandFloat(36.0f, 88.0f) * dpi * (0.45f + 0.75f * f.depth)
                          : RandFloat(-12.0f, 20.0f) * dpi);

    f.x = RandFloat(-f.radius, static_cast<float>(m_width) + f.radius);
    f.y = randomY
        ? RandFloat(-f.radius, static_cast<float>(m_height) + f.radius)
        : RandFloat(-f.radius * 3.5f - 24.0f * dpi, -f.radius);

    f.vx = initWindX;
    f.vy = f.terminalVy;
    f.rotation = RandFloat(0.0f, kTwoPi);
    f.baseRotVel = RandFloat(-1.35f, 1.35f);
    f.rotVel = f.baseRotVel;
    f.tiltAngle = RandFloat(0.0f, kTwoPi);
    f.baseTiltVel = (RandFloat(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f) * RandFloat(0.55f, 1.85f);
    f.tiltVel = f.baseTiltVel;
    f.flutterFreq = RandFloat(0.70f, 1.75f);
    f.flutterPhase = RandFloat(0.0f, kTwoPi);
    f.twinklePhase = RandFloat(0.0f, kTwoPi);
}

void MonitorScene::RebuildSnow(const AppConfig& cfg) {
    const float logicalW = static_cast<float>(m_width) / m_dpiScale;
    const float logicalH = static_cast<float>(m_height) / m_dpiScale;
    const float areaScale = std::clamp((logicalW * logicalH) / (1920.0f * 1080.0f), 0.45f, 2.5f);

    int baseCount = 240;
    switch (cfg.snowStyle) {
    case SnowStyle::Snowstorm:
        switch (cfg.snowDensity) {
        case SnowDensity::Light:    baseCount = 320; break;
        case SnowDensity::Medium:   baseCount = 640; break;
        case SnowDensity::Blizzard: baseCount = 1080; break;
        }
        break;
    case SnowStyle::MinimalDots:
        switch (cfg.snowDensity) {
        case SnowDensity::Light:    baseCount = 155; break;
        case SnowDensity::Medium:   baseCount = 310; break;
        case SnowDensity::Blizzard: baseCount = 560; break;
        }
        break;
    case SnowStyle::Classic:
    default:
        if (cfg.snowShape != SnowShape::Classic) {
            switch (cfg.snowDensity) {
            case SnowDensity::Light:    baseCount = 125; break;
            case SnowDensity::Medium:   baseCount = 240; break;
            case SnowDensity::Blizzard: baseCount = 430; break;
            }
        } else {
            switch (cfg.snowDensity) {
            case SnowDensity::Light:    baseCount = 140; break;
            case SnowDensity::Medium:   baseCount = 290; break;
            case SnowDensity::Blizzard: baseCount = 540; break;
            }
        }
        break;
    }

    const size_t count = static_cast<size_t>(std::max(40.0f, baseCount * areaScale));
    m_flakes.resize(count);
    for (auto& f : m_flakes) {
        SpawnFlake(f, true);
    }

    std::sort(m_flakes.begin(), m_flakes.end(), [](const FlakeSim& a, const FlakeSim& b) {
        if (a.layer != b.layer) return a.layer < b.layer;
        return a.depth < b.depth;
    });

    m_snowGPU.clear();
    m_snowGPU.reserve(count);
    m_snowBlurBackGPU.clear();
    m_snowBlurBackGPU.reserve(count / 2 + 16);
    m_snowBlurFrontGPU.clear();
    m_snowBlurFrontGPU.reserve(count / 3 + 16);
}

void MonitorScene::EvaluateGarlandPoint(int swagIdx, float u, float& outX, float& outY, float& outSlope) const {
    const float dpi = m_dpiScale;
    const float topY = 2.0f * dpi;
    const int s = std::clamp(swagIdx, 0, std::max(m_numSwags - 1, 0));
    u = Clamp01(u);

    const SwagSim& sw = m_swags[static_cast<size_t>(s)];
    const float bell = 4.0f * u * (1.0f - u);
    const float dbell = 4.0f * (1.0f - 2.0f * u);
    const float ripple = std::sin(u * kPi * 2.0f + sw.wavePhase) * sw.waveAmp * bell;
    const float dripple = (kPi * 2.0f * std::cos(u * kPi * 2.0f + sw.wavePhase) * bell +
                           std::sin(u * kPi * 2.0f + sw.wavePhase) * dbell) * sw.waveAmp;

    const float baseX = (static_cast<float>(s) + u) * m_swagWidth;
    const float effSag = sw.baseSag + sw.swayY;

    outX = baseX + sw.swayX * bell;
    outY = topY + effSag * bell + ripple;
    outSlope = (effSag * dbell + dripple) / std::max(m_swagWidth, 1.0f);
}

void MonitorScene::RebuildGarland(const AppConfig& cfg) {
    m_wireGPU.clear();
    m_wireSnow.clear();
    m_swags.clear();
    m_bulbs.clear();
    m_bulbsGPU.clear();

    const float dpi = m_dpiScale;
    const float w = static_cast<float>(m_width);
    const float logicalW = w / dpi;

    m_numSwags = std::max(3, static_cast<int>(std::round(logicalW / 295.0f)));
    m_swagWidth = w / static_cast<float>(m_numSwags);
    m_samplesPerSwag = std::max(18, static_cast<int>(std::round((m_swagWidth / dpi) / 10.0f)));

    m_swags.resize(static_cast<size_t>(m_numSwags));
    for (int s = 0; s < m_numSwags; ++s) {
        m_swags[static_cast<size_t>(s)].baseSag = RandFloat(24.0f, 35.0f) * dpi;
        m_swags[static_cast<size_t>(s)].wavePhase = RandFloat(0.0f, kTwoPi);
    }

    const int totalPts = m_numSwags * m_samplesPerSwag + 1;
    m_wireGPU.resize(static_cast<size_t>(totalPts));
    m_wireSnow.resize(static_cast<size_t>(totalPts), 0.32f);
    for (int i = 0; i < totalPts; ++i) {
        float u = static_cast<float>(i % m_samplesPerSwag) / static_cast<float>(m_samplesPerSwag);
        float bell = 4.0f * u * (1.0f - u);
        m_wireSnow[static_cast<size_t>(i)] = cfg.showSnow ? (0.20f + 0.45f * bell * RandFloat(0.6f, 1.0f)) : 0.0f;
    }

    const int bulbsPerSwag = std::max(5, static_cast<int>(std::round((m_swagWidth / dpi) / 48.0f)));
    int colorCounter = 0;

    for (int s = 0; s < m_numSwags; ++s) {
        for (int b = 0; b < bulbsPerSwag; ++b) {
            float u = (static_cast<float>(b) + 0.5f) / static_cast<float>(bulbsPerSwag);
            float x = 0.0f, y = 0.0f, slope = 0.0f;
            EvaluateGarlandPoint(s, u, x, y, slope);

            BulbSim bulb{};
            bulb.swagIndex = s;
            bulb.swagU = u;
            bulb.anchorX = x;
            bulb.anchorY = y + 2.6f * dpi * 0.25f;
            bulb.baseAngle = std::clamp(-slope * 0.42f + RandFloat(-0.08f, 0.08f), -0.35f, 0.35f);
            bulb.size = RandFloat(8.2f, 9.6f) * dpi;
            bulb.colorIndex = colorCounter++;
            bulb.phase = RandFloat(0.0f, kTwoPi);
            bulb.speed = RandFloat(1.3f, 2.5f);
            bulb.brightness = 1.0f;
            m_bulbs.push_back(bulb);
        }
    }

    m_bulbsGPU.resize(m_bulbs.size());
    UpdateBulbPalette(cfg.garlandPalette);

    CursorState emptyCursor{};
    UpdateGarlandWireAndBulbs(0.0f, 0.0f, 0.0f, 1.0f, cfg, emptyCursor);
}

void MonitorScene::UpdateBulbPalette(GarlandPalette palette) {
    for (auto& b : m_bulbs) {
        RGB c{};
        switch (palette) {
        case GarlandPalette::Classic:
            c = kClassicPalette[b.colorIndex % std::size(kClassicPalette)];
            break;
        case GarlandPalette::WarmWhite:
            c = kWarmWhitePalette[b.colorIndex % std::size(kWarmWhitePalette)];
            break;
        case GarlandPalette::WinterIce:
            c = kWinterIcePalette[b.colorIndex % std::size(kWinterIcePalette)];
            break;
        }
        b.r = c.r;
        b.g = c.g;
        b.b = c.b;
    }
}

void MonitorScene::UpdateGarlandWireAndBulbs(
    float dt,
    float totalTime,
    float macroWindX,
    float gustWaveSpeed,
    const AppConfig& cfg,
    const CursorState& cursor
) {
    if (m_swags.empty() || m_wireGPU.empty()) return;

    const float dpi = m_dpiScale;
    const float w = static_cast<float>(m_width);
    const float wireThickness = 2.6f * dpi;

    const bool cursorNearWire =
        cfg.mouseInteraction && cursor.valid && cursor.hasPrev && !cursor.overSettings &&
        std::min(cursor.localY, cursor.prevLocalY) < 92.0f * dpi;

    for (int s = 0; s < m_numSwags; ++s) {
        auto& sw = m_swags[static_cast<size_t>(s)];
        const float midX = (static_cast<float>(s) + 0.5f) * m_swagWidth;
        const float localGust = 0.5f + 0.5f * std::sin(midX / std::max(dpi, 0.5f) * 0.005f - totalTime * gustWaveSpeed);
        const float targetX = std::clamp((macroWindX / std::max(280.0f * dpi, 1.0f)) * (3.5f + 6.5f * localGust) * dpi, -16.0f * dpi, 16.0f * dpi)
                            + std::sin(totalTime * 1.15f + static_cast<float>(s) * 1.7f) * 1.4f * dpi;
        const float targetY = std::sin(totalTime * 1.65f + static_cast<float>(s) * 2.3f) * (0.9f + 1.4f * localGust) * dpi
                            - std::abs(targetX) * 0.14f;

        if (cursorNearWire && dt > 1e-4f) {
            const float swagX0 = static_cast<float>(s) * m_swagWidth;
            const float swagX1 = swagX0 + m_swagWidth;
            if (std::max(cursor.localX, cursor.prevLocalX) >= swagX0 &&
                std::min(cursor.localX, cursor.prevLocalX) <= swagX1) {
                float u = Clamp01((cursor.localX - swagX0) / std::max(m_swagWidth, 1.0f));
                float wx = 0.0f, wy = 0.0f, wslope = 0.0f;
                EvaluateGarlandPoint(s, u, wx, wy, wslope);
                float d = std::hypot(cursor.localX - wx, cursor.localY - wy);
                if (d < 34.0f * dpi) {
                    float fall = 1.0f - d / (34.0f * dpi);
                    float bell = 4.0f * u * (1.0f - u);
                    sw.velX += std::clamp(cursor.velX * 0.28f, -220.0f * dpi, 220.0f * dpi) * fall * bell * dt * 12.0f;
                    sw.velY += std::clamp(cursor.velY * 0.24f, -180.0f * dpi, 180.0f * dpi) * fall * bell * dt * 12.0f;
                    sw.waveAmp = std::min(7.5f * dpi, sw.waveAmp + std::hypot(cursor.velX, cursor.velY) * 0.008f * fall);
                }
            }
        }

        const float accX = -32.0f * (sw.swayX - targetX) - 4.2f * sw.velX;
        const float accY = -44.0f * (sw.swayY - targetY) - 4.8f * sw.velY;
        sw.velX += accX * dt;
        sw.velY += accY * dt;
        sw.swayX = std::clamp(sw.swayX + sw.velX * dt, -26.0f * dpi, 26.0f * dpi);
        sw.swayY = std::clamp(sw.swayY + sw.velY * dt, -14.0f * dpi, 18.0f * dpi);
        sw.wavePhase += dt * 11.5f;
        sw.waveAmp *= std::exp(-3.4f * dt);
    }

    const size_t totalPts = m_wireGPU.size();
    std::vector<std::pair<float, float>> pts(totalPts);
    size_t idx = 0;
    const float snowBuildRate = cfg.showSnow
        ? ((cfg.snowDensity == SnowDensity::Blizzard) ? 0.085f : (cfg.snowDensity == SnowDensity::Light ? 0.025f : 0.050f))
        : 0.0f;

    for (int s = 0; s < m_numSwags; ++s) {
        const auto& sw = m_swags[static_cast<size_t>(s)];
        const float swagSpeed = std::hypot(sw.velX, sw.velY) / std::max(dpi, 0.5f);
        const int endJ = (s == m_numSwags - 1) ? m_samplesPerSwag : (m_samplesPerSwag - 1);
        for (int j = 0; j <= endJ && idx < totalPts; ++j) {
            float u = static_cast<float>(j) / static_cast<float>(m_samplesPerSwag);
            float x = 0.0f, y = 0.0f, slope = 0.0f;
            EvaluateGarlandPoint(s, u, x, y, slope);
            pts[idx] = { x, y };

            float& ws = m_wireSnow[idx];
            if (cfg.showSnow) {
                float flatFactor = Clamp01(1.0f - std::abs(slope) * 1.45f);
                float maxCap = 0.25f + 0.72f * flatFactor;
                if (ws < maxCap) {
                    ws = std::min(maxCap, ws + snowBuildRate * flatFactor * dt);
                }
                if (swagSpeed > 26.0f || sw.waveAmp > 2.2f * dpi) {
                    float shed = std::min(ws, dt * (0.65f + swagSpeed * 0.028f));
                    ws = std::max(0.0f, ws - shed);
                    if (shed > 0.025f && RandFloat(0.0f, 1.0f) < 0.24f) {
                        SpawnDebris(
                            x, y - 2.5f * dpi,
                            sw.velX * 0.45f + macroWindX * 0.35f + RandFloat(-35.0f, 35.0f) * dpi,
                            sw.velY * 0.3f - RandFloat(12.0f, 45.0f) * dpi,
                            RandFloat(2.2f, 4.6f) * dpi,
                            RandFloat(0.45f, 0.95f),
                            0.0f,
                            RandFloat(0.45f, 0.85f)
                        );
                    }
                }
            } else {
                ws = std::max(0.0f, ws - dt * 0.5f);
            }
            ++idx;
        }
    }

    auto segNormalDown = [](std::pair<float, float> a, std::pair<float, float> b) -> std::pair<float, float> {
        float dx = b.first - a.first;
        float dy = b.second - a.second;
        float len = std::hypot(dx, dy);
        if (len < 1e-4f) return { 0.0f, 1.0f };
        return { -dy / len, dx / len };
    };

    for (size_t i = 0; i < totalPts; ++i) {
        std::pair<float, float> nPrev = (i > 0) ? segNormalDown(pts[i - 1], pts[i]) : segNormalDown(pts[0], pts[std::min<size_t>(1, totalPts - 1)]);
        std::pair<float, float> nNext = (i + 1 < totalPts) ? segNormalDown(pts[i], pts[i + 1]) : nPrev;

        float mx = nPrev.first + nNext.first;
        float my = nPrev.second + nNext.second;
        float mlen = std::hypot(mx, my);
        if (mlen < 1e-4f) { mx = 0.0f; my = 1.0f; }
        else { mx /= mlen; my /= mlen; }

        float denom = std::max(mx * nNext.first + my * nNext.second, 0.58f);
        float scale = std::min(1.0f / denom, 1.55f);

        WireVertex& v = m_wireGPU[i];
        v.x = pts[i].first;
        v.y = pts[i].second;
        v.nx = mx * scale;
        v.ny = my * scale;
        v.thickness = wireThickness;
        v.snowAmt = m_wireSnow[i];
        v.uCoord = pts[i].first / std::max(dpi, 0.5f);
        v.pad = 0.0f;
    }

    for (size_t i = 0; i < m_bulbs.size(); ++i) {
        auto& b = m_bulbs[i];
        float wx = 0.0f, wy = 0.0f, slope = 0.0f;
        EvaluateGarlandPoint(b.swagIndex, b.swagU, wx, wy, slope);
        b.anchorX = wx;
        b.anchorY = wy + wireThickness * 0.25f;

        float bright = 1.0f;
        switch (cfg.garlandMode) {
        case GarlandMode::Twinkle: {
            float s1 = 0.5f + 0.5f * std::sin(totalTime * b.speed + b.phase);
            float s2 = 0.5f + 0.5f * std::sin(totalTime * (b.speed * 0.53f) + b.phase * 1.9f);
            bright = 0.28f + 0.72f * (0.65f * s1 + 0.35f * s2);
            break;
        }
        case GarlandMode::Wave: {
            float wavePos = (b.anchorX / std::max(w, 1.0f)) * kTwoPi * 2.2f - totalTime * 2.4f;
            float s = 0.5f + 0.5f * std::sin(wavePos);
            bright = 0.20f + 0.80f * std::pow(s, 1.4f);
            break;
        }
        case GarlandMode::Chase: {
            int channel = static_cast<int>(i % 3);
            float step = totalTime * 1.8f;
            float phase = std::fmod(step - static_cast<float>(channel) * 0.3333f + 100.0f, 1.0f);
            float pulse = std::exp(-std::pow((phase - 0.25f) * 4.5f, 2.0f));
            bright = 0.16f + 0.84f * pulse;
            break;
        }
        case GarlandMode::Steady: {
            bright = 0.90f + 0.10f * std::sin(totalTime * 1.1f + b.phase);
            break;
        }
        }
        b.brightness = bright;

        const SwagSim& sw = m_swags[static_cast<size_t>(std::clamp(b.swagIndex, 0, m_numSwags - 1))];
        const float localGust = 0.5f + 0.5f * std::sin(b.anchorX / std::max(dpi, 0.5f) * 0.005f - totalTime * gustWaveSpeed);
        const float windTarget = std::clamp((macroWindX / std::max(540.0f * dpi, 1.0f)) * (0.55f + 0.65f * localGust), -0.26f, 0.26f)
                               - sw.velX / std::max(380.0f * dpi, 1.0f)
                               + std::sin(totalTime * 1.35f + b.anchorX * 0.008f + b.phase * 0.4f) * 0.035f;

        if (cfg.mouseInteraction && cursor.valid && !cursor.overSettings && cursor.localY < 105.0f * dpi) {
            float dx = cursor.localX - b.anchorX;
            float dy = cursor.localY - (b.anchorY + b.size * 1.1f);
            float dSq = dx * dx + dy * dy;
            float hitR = 48.0f * dpi;
            if (dSq < hitR * hitR) {
                float fall = 1.0f - std::sqrt(dSq) / hitR;
                b.swayVel += std::clamp(-cursor.velX / std::max(140.0f * dpi, 1.0f), -6.5f, 6.5f) * fall * dt * 15.0f;
            }
        }

        const float springAcc = -42.0f * (b.swayAngle - windTarget) - 4.6f * b.swayVel;
        b.swayVel += springAcc * dt;
        b.swayAngle = std::clamp(b.swayAngle + b.swayVel * dt, -0.56f, 0.56f);

        BulbInstance& inst = m_bulbsGPU[i];
        inst.anchorX = b.anchorX;
        inst.anchorY = b.anchorY;
        inst.size = b.size;
        inst.angle = b.baseAngle + b.swayAngle;
        inst.r = b.r;
        inst.g = b.g;
        inst.b = b.b;
        inst.brightness = b.brightness;
    }
}

void MonitorScene::SampleGarlandLight(
    float x, float y, float maxDist, bool garlandEnabled,
    float& outR, float& outG, float& outB, float& outAmt
) const {
    outR = 0.0f; outG = 0.0f; outB = 0.0f; outAmt = 0.0f;
    if (!garlandEnabled || m_bulbs.empty() || y > maxDist + 70.0f * m_dpiScale) {
        return;
    }

    const float maxDistSq = maxDist * maxDist;
    float sumR = 0.0f, sumG = 0.0f, sumB = 0.0f, sumW = 0.0f;
    for (const auto& b : m_bulbs) {
        float dx = x - b.anchorX;
        if (std::abs(dx) > maxDist) continue;
        float dy = y - (b.anchorY + b.size * 1.15f);
        float dSq = dx * dx + dy * dy;
        if (dSq >= maxDistSq) continue;

        float fall = 1.0f - std::sqrt(dSq) / maxDist;
        float w = fall * fall * b.brightness;
        sumR += b.r * w;
        sumG += b.g * w;
        sumB += b.b * w;
        sumW += w;
    }

    if (sumW > 0.005f) {
        float inv = 1.0f / std::max(sumW, 1.0f);
        outR = sumR * inv;
        outG = sumG * inv;
        outB = sumB * inv;
        outAmt = Clamp01(sumW);
    }
}

void MonitorScene::SampleDualBulbLight(
    float x, float y, int leftIdx, int rightIdx, float maxDist, bool garlandEnabled,
    float& outL_R, float& outL_G, float& outL_B, float& outL_Amt,
    float& outR_R, float& outR_G, float& outR_B, float& outR_Amt
) const {
    outL_R = 1.0f; outL_G = 0.9f; outL_B = 0.7f; outL_Amt = 0.0f;
    outR_R = 1.0f; outR_G = 0.9f; outR_B = 0.7f; outR_Amt = 0.0f;
    if (!garlandEnabled || m_bulbs.empty()) return;

    auto evalBulb = [&](int bi, float& r, float& g, float& b, float& amt) {
        if (bi < 0 || static_cast<size_t>(bi) >= m_bulbs.size()) return;
        const auto& bulb = m_bulbs[static_cast<size_t>(bi)];
        float dx = std::abs(bulb.anchorX - x);
        float dy = std::max(0.0f, y - bulb.anchorY);
        float fall = Clamp01(1.0f - std::hypot(dx, dy * 0.55f) / maxDist);
        r = bulb.r; g = bulb.g; b = bulb.b;
        amt = fall * fall * bulb.brightness;
    };

    evalBulb(leftIdx, outL_R, outL_G, outL_B, outL_Amt);
    evalBulb(rightIdx, outR_R, outR_G, outR_B, outR_Amt);
}

void MonitorScene::RebuildIcicles() {
    m_icicles.clear();
    m_iciclesGPU.clear();
    m_drops.clear();
    m_dropsGPU.clear();

    const float dpi = m_dpiScale;
    const float w = static_cast<float>(m_width);

    auto bindNearestBulbs = [&](IcicleSim& ic) {
        int bestL = -1, bestR = -1;
        float distL = std::numeric_limits<float>::max();
        float distR = std::numeric_limits<float>::max();
        for (size_t bi = 0; bi < m_bulbs.size(); ++bi) {
            float dx = m_bulbs[bi].anchorX - ic.anchorX;
            if (dx <= 8.0f * dpi && std::abs(dx) < distL) {
                distL = std::abs(dx);
                bestL = static_cast<int>(bi);
            }
            if (dx >= -8.0f * dpi && std::abs(dx) < distR) {
                distR = std::abs(dx);
                bestR = static_cast<int>(bi);
            }
        }
        if (bestL < 0) bestL = bestR;
        if (bestR < 0) bestR = bestL;
        ic.leftBulb = bestL;
        ic.rightBulb = bestR;
    };

    float clusterX = RandFloat(14.0f, 34.0f) * dpi;
    while (clusterX < w - 12.0f * dpi) {
        const float normX = clusterX / std::max(w, 1.0f);
        const float edgeFactor = 0.78f + 0.58f * std::pow(std::abs(normX * 2.0f - 1.0f), 1.9f);
        const float clusterBiasAngle = RandFloat(-0.042f, 0.042f);

        float mainLen = 0.0f;
        float mainW = 0.0f;
        float roll = RandFloat(0.0f, 1.0f);
        if (roll < 0.36f) {
            mainLen = RandFloat(58.0f, 96.0f) * dpi * edgeFactor;
            mainW = RandFloat(12.0f, 17.5f) * dpi;
        } else if (roll < 0.78f) {
            mainLen = RandFloat(34.0f, 62.0f) * dpi * edgeFactor;
            mainW = RandFloat(9.5f, 14.5f) * dpi;
        } else {
            mainLen = RandFloat(18.0f, 36.0f) * dpi * edgeFactor;
            mainW = RandFloat(7.5f, 11.5f) * dpi;
        }

        auto addIcicle = [&](float ax, float width, float length, float lean) {
            if (ax < 5.0f * dpi || ax > w - 5.0f * dpi) return;
            IcicleSim ic{};
            ic.anchorX = ax;
            ic.anchorTopY = RandFloat(0.0f, 2.5f) * dpi;
            ic.baseWidth = width;
            ic.baseLength = length;
            ic.baseAngle = lean;
            ic.seed = RandFloat(0.0f, 10.0f);
            ic.shimmerPhase = RandFloat(0.0f, 1.0f);
            ic.state = IcicleState::Hanging;
            ic.growth = 1.0f;
            bindNearestBulbs(ic);
            m_icicles.push_back(ic);
        };

        const int leftCount = (RandFloat(0.0f, 1.0f) < 0.65f) ? (RandFloat(0.0f, 1.0f) < 0.35f ? 2 : 1) : 0;
        float leftCursor = clusterX;
        for (int k = 0; k < leftCount; ++k) {
            float scale = (k == 0) ? RandFloat(0.42f, 0.72f) : RandFloat(0.26f, 0.48f);
            float cw = std::max(6.8f * dpi, mainW * (0.58f + 0.30f * scale));
            leftCursor -= cw * RandFloat(0.52f, 0.84f);
            addIcicle(leftCursor, cw, std::max(12.0f * dpi, mainLen * scale), clusterBiasAngle + RandFloat(-0.03f, 0.02f));
        }

        addIcicle(clusterX, mainW, mainLen, clusterBiasAngle + RandFloat(-0.02f, 0.02f));

        const int rightCount = (RandFloat(0.0f, 1.0f) < 0.72f) ? (RandFloat(0.0f, 1.0f) < 0.38f ? 2 : 1) : 0;
        float rightCursor = clusterX;
        for (int k = 0; k < rightCount; ++k) {
            float scale = (k == 0) ? RandFloat(0.40f, 0.74f) : RandFloat(0.24f, 0.46f);
            float cw = std::max(6.8f * dpi, mainW * (0.58f + 0.30f * scale));
            rightCursor += cw * RandFloat(0.52f, 0.84f);
            addIcicle(rightCursor, cw, std::max(12.0f * dpi, mainLen * scale), clusterBiasAngle + RandFloat(-0.02f, 0.03f));
        }

        const float centerAir = 1.0f + 0.55f * (1.0f - std::abs(normX * 2.0f - 1.0f));
        const float gap = RandFloat(16.0f, 44.0f) * dpi * centerAir;

        if (gap > 32.0f * dpi && RandFloat(0.0f, 1.0f) < 0.55f) {
            float toothX = rightCursor + gap * RandFloat(0.35f, 0.65f);
            addIcicle(toothX, RandFloat(6.5f, 9.2f) * dpi, RandFloat(11.0f, 21.0f) * dpi, RandFloat(-0.03f, 0.03f));
        }

        clusterX = rightCursor + gap;
    }

    m_iciclesGPU.reserve(m_icicles.size() + kMaxWindowIcicles);

    std::vector<int> longIndices;
    for (size_t i = 0; i < m_icicles.size(); ++i) {
        if (m_icicles[i].baseLength >= 46.0f * dpi) {
            longIndices.push_back(static_cast<int>(i));
        }
    }

    const size_t maxDrops = std::min<size_t>(longIndices.size(), 8);
    for (size_t d = 0; d < maxDrops; ++d) {
        int chosen = longIndices[(d * longIndices.size()) / std::max<size_t>(maxDrops, 1)];
        DropSim drop{};
        drop.icicleIndex = chosen;
        drop.cooldown = RandFloat(0.8f, 9.5f);
        drop.runDuration = RandFloat(0.65f, 1.25f);
        drop.growDuration = RandFloat(1.4f, 2.6f);
        drop.phase = 0;
        m_drops.push_back(drop);
    }
    m_dropsGPU.reserve(m_drops.size());
}

void MonitorScene::SpawnDebris(
    float x, float y, float vx, float vy,
    float radius, float maxAge, float kind, float tint
) {
    DebrisSim d{};
    d.x = x;
    d.y = y;
    d.vx = vx;
    d.vy = vy;
    d.radius = radius;
    d.rotation = RandFloat(0.0f, kTwoPi);
    d.rotSpeed = (kind > 0.5f && kind < 1.5f) ? RandFloat(-10.5f, 10.5f) : RandFloat(-4.2f, 4.2f);
    d.age = 0.0f;
    d.maxAge = maxAge;
    d.kind = kind;
    d.seed = RandFloat(0.0f, 10.0f);
    d.tint = tint;

    if (m_debris.size() < kMaxDebris) {
        m_debris.push_back(d);
    } else {
        size_t oldest = 0;
        float bestRatio = -1.0f;
        for (size_t i = 0; i < m_debris.size(); ++i) {
            float ratio = m_debris[i].age / std::max(m_debris[i].maxAge, 0.01f);
            if (ratio > bestRatio) {
                bestRatio = ratio;
                oldest = i;
            }
        }
        m_debris[oldest] = d;
    }
}

void MonitorScene::SpawnWaterSplash(float impactX, float impactY, float dropVx, LedgeState* hitLedge) {
    const float dpi = m_dpiScale;
    const int beads = 4;
    for (int i = 0; i < beads; ++i) {
        float dir = (i % 2 == 0) ? 1.0f : -1.0f;
        float vx = dropVx * 0.25f + dir * RandFloat(28.0f, 92.0f) * dpi;
        float vy = -RandFloat(48.0f, 128.0f) * dpi;
        SpawnDebris(
            impactX + RandFloat(-2.5f, 2.5f) * dpi,
            impactY - 1.5f * dpi,
            vx, vy,
            RandFloat(1.3f, 2.5f) * dpi,
            RandFloat(0.24f, 0.50f),
            2.0f,
            0.5f
        );
    }

    if (hitLedge && !hitLedge->heights.empty()) {
        int ci = std::clamp(
            static_cast<int>(std::floor((impactX - hitLedge->fullX0) / hitLedge->cellWidth)),
            0, static_cast<int>(hitLedge->heights.size()) - 1
        );
        float& ch = hitLedge->heights[static_cast<size_t>(ci)];
        ch = std::max(0.0f, ch - 0.85f * dpi);
    }
}

void MonitorScene::ShedLedgeSnow(const LedgeState& ledge, float extraVx, float extraVy, int maxParticles) {
    const float dpi = m_dpiScale;
    if (ledge.heights.empty() || maxParticles <= 0) return;

    int spawned = 0;
    const size_t n = ledge.heights.size();
    const size_t step = std::max<size_t>(1, n / static_cast<size_t>(std::max(maxParticles, 1)));

    for (size_t ci = 0; ci < n && spawned < maxParticles; ci += step) {
        float h = ledge.heights[ci];
        if (h < 1.2f * dpi) continue;

        float cx = ledge.fullX0 + (static_cast<float>(ci) + 0.5f) * ledge.cellWidth;
        if (!IsXInSpans(ledge.visibleSpans, cx)) continue;

        bool isMist = (spawned % 2 == 1);
        float r = isMist ? RandFloat(4.2f, 7.8f) * dpi : std::clamp(h * 0.38f, 2.8f * dpi, 6.8f * dpi);
        SpawnDebris(
            cx + RandFloat(-3.0f, 3.0f) * dpi,
            ledge.y - h * RandFloat(0.25f, 0.85f),
            extraVx + RandFloat(-55.0f, 55.0f) * dpi,
            extraVy + RandFloat(-65.0f, 15.0f) * dpi,
            r,
            RandFloat(0.55f, 1.25f),
            0.0f,
            isMist ? RandFloat(0.70f, 0.96f) : RandFloat(0.18f, 0.45f)
        );
        ++spawned;
    }
}

void MonitorScene::DetachWindowIcicle(WindowIcicleSim& wi, float impulseVx, float impulseVy, float hitFrac) {
    if (wi.falling || wi.growth < 0.25f) return;
    const float dpi = m_dpiScale;
    const float curLen = wi.baseLength * wi.growth;
    const float curW = wi.baseWidth * (0.48f + 0.52f * wi.growth);
    const float pivotFrac = 0.35f;
    const float ang = wi.baseAngle + wi.wobbleAngle;

    wi.falling = true;
    wi.fallX = wi.anchorX + std::sin(ang) * (curLen * pivotFrac);
    wi.fallY = wi.anchorY + std::cos(ang) * (curLen * pivotFrac);
    wi.fallLength = curLen;
    wi.fallWidth = curW;
    wi.fallAngle = ang;
    wi.fallVx = std::clamp(impulseVx * RandFloat(0.65f, 1.15f), -360.0f * dpi, 360.0f * dpi) + RandFloat(-45.0f, 45.0f) * dpi;
    wi.fallVy = std::clamp(impulseVy, -50.0f * dpi, 140.0f * dpi) + RandFloat(10.0f, 55.0f) * dpi;
    wi.fallAngVel = std::clamp((hitFrac - 0.3f) * (impulseVx / std::max(100.0f * dpi, 1.0f)) * 4.5f + RandFloat(-4.5f, 4.5f), -11.0f, 11.0f);

    EmitSound(SoundEventKind::IcicleSnap, 1.35f + RandFloat(0.0f, 0.30f), 0.75f);

    for (int s = 0; s < 3; ++s) {
        SpawnDebris(
            wi.anchorX + RandFloat(-curW * 0.4f, curW * 0.4f),
            wi.anchorY + RandFloat(1.0f, 5.0f) * dpi,
            wi.fallVx * 0.35f + RandFloat(-65.0f, 65.0f) * dpi,
            RandFloat(-35.0f, 35.0f) * dpi,
            RandFloat(1.6f, 3.2f) * dpi,
            RandFloat(0.30f, 0.72f),
            (s == 0) ? 0.0f : 1.0f,
            RandFloat(0.45f, 0.90f)
        );
    }
}

void MonitorScene::DetachLedgeWindowIcicles(uint64_t ledgeId, float extraVx, float extraVy) {
    for (auto& wi : m_winIcicles) {
        if (!wi.falling && wi.ledgeId == ledgeId) {
            DetachWindowIcicle(wi, extraVx, extraVy, 0.4f);
        }
    }
}

void MonitorScene::FractureLedgeRegionToSlabs(
    LedgeState& ledge,
    int cellStart,
    int cellEnd,
    float worldBaseY,
    float inheritVx,
    float inheritVy,
    float detachFraction,
    bool checkVisibleSpans,
    float extraScatter
) {
    const float dpi = m_dpiScale;
    const int n = static_cast<int>(ledge.heights.size());
    if (n <= 0 || detachFraction <= 0.01f) return;

    cellStart = std::clamp(cellStart, 0, n - 1);
    cellEnd = std::clamp(cellEnd, 0, n - 1);
    if (cellEnd < cellStart) return;

    const float overhang = (ledge.kind == SurfaceKind::UiElement) ? (2.5f * dpi) : (4.2f * dpi);
    const float minCellH = 0.85f * dpi;
    const float invDpi = 1.0f / std::max(dpi, 0.5f);
    const int minChunkCells = (ledge.kind == SurfaceKind::UiElement) ? 5 : 8;
    const int maxChunkCells = (ledge.kind == SurfaceKind::UiElement) ? 11 : 17;

    float totalDetachedMass = 0.0f;

    auto spawnPuffCluster = [&](int s0, int s1, float yBase, float frac) {
        int step = std::max(1, (s1 - s0 + 1) / 4);
        for (int ci = s0; ci <= s1; ci += step) {
            float ch = ledge.heights[static_cast<size_t>(ci)] * frac;
            if (ch < 0.7f * dpi) continue;
            float cx = ledge.fullX0 + (static_cast<float>(ci) + 0.5f) * ledge.cellWidth;
            bool isMist = (RandFloat(0.0f, 1.0f) < 0.52f);
            float r = isMist
                ? RandFloat(4.0f, 7.6f) * dpi
                : std::clamp(ch * 0.44f + 2.0f * dpi, 2.6f * dpi, 6.8f * dpi);
            SpawnDebris(
                cx + RandFloat(-3.0f, 3.0f) * dpi,
                yBase - ch * RandFloat(0.25f, 0.85f),
                std::clamp(inheritVx, -440.0f * dpi, 440.0f * dpi) + RandFloat(-65.0f, 65.0f) * dpi * extraScatter,
                std::clamp(inheritVy, -260.0f * dpi, 220.0f * dpi) + RandFloat(-50.0f, 20.0f) * dpi * extraScatter,
                r,
                isMist ? RandFloat(0.45f, 0.90f) : RandFloat(0.65f, 1.35f),
                0.0f,
                isMist ? RandFloat(0.72f, 0.96f) : RandFloat(0.22f, 0.50f)
            );
        }
    };

    auto spawnFractureSeamBurst = [&](float seamX, float seamY, float seamH) {
        int count = (seamH > 6.5f * dpi) ? 4 : 3;
        for (int k = 0; k < count; ++k) {
            bool isMist = (k < 2) || (RandFloat(0.0f, 1.0f) < 0.65f);
            float dir = (k % 2 == 0) ? -1.0f : 1.0f;
            SpawnDebris(
                seamX + RandFloat(-7.0f, 7.0f) * dpi,
                seamY - seamH * RandFloat(0.10f, 0.95f) + RandFloat(-3.0f, 3.0f) * dpi,
                std::clamp(inheritVx, -420.0f * dpi, 420.0f * dpi) + dir * RandFloat(18.0f, 82.0f) * dpi * extraScatter,
                std::clamp(inheritVy, -240.0f * dpi, 180.0f * dpi) - RandFloat(12.0f, 64.0f) * dpi * extraScatter,
                isMist ? RandFloat(5.8f, 11.2f) * dpi : RandFloat(2.4f, 5.2f) * dpi,
                isMist ? RandFloat(0.45f, 0.92f) : RandFloat(0.55f, 1.15f),
                0.0f,
                isMist ? RandFloat(0.76f, 0.98f) : RandFloat(0.28f, 0.56f)
            );
        }
    };

    int scan = cellStart;
    while (scan <= cellEnd) {
        auto cellEligible = [&](int ci) -> bool {
            if (ledge.heights[static_cast<size_t>(ci)] < minCellH) return false;
            if (!checkVisibleSpans) return true;
            float cx = ledge.fullX0 + (static_cast<float>(ci) + 0.5f) * ledge.cellWidth;
            return IsXInSpans(ledge.visibleSpans, cx);
        };

        while (scan <= cellEnd && !cellEligible(scan)) ++scan;
        if (scan > cellEnd) break;

        int r0 = scan;
        while (scan <= cellEnd && cellEligible(scan)) ++scan;
        int r1 = scan - 1;
        int runLen = r1 - r0 + 1;

        if (runLen < 3) {
            spawnPuffCluster(r0, r1, worldBaseY, detachFraction);
            for (int ci = r0; ci <= r1; ++ci) {
                float removed = ledge.heights[static_cast<size_t>(ci)] * detachFraction;
                ledge.heights[static_cast<size_t>(ci)] = (detachFraction >= 0.94f)
                    ? 0.0f
                    : std::max(0.0f, ledge.heights[static_cast<size_t>(ci)] - removed);
                totalDetachedMass += removed;
            }
            continue;
        }

        int cur = r0;
        while (cur <= r1) {
            int rem = r1 - cur + 1;
            int s0 = cur;
            int s1 = r1;

            if (rem > minChunkCells + 3) {
                int targetLen = static_cast<int>(std::lround(RandFloat(
                    static_cast<float>(minChunkCells),
                    static_cast<float>(maxChunkCells)
                )));
                if (rem > targetLen + 3) {
                    int idealSplit = cur + targetLen - 1;
                    int lo = std::max(cur + 3, idealSplit - 3);
                    int hi = std::min(r1 - 3, idealSplit + 3);
                    int bestSplit = idealSplit;
                    float lowestH = ledge.heights[static_cast<size_t>(idealSplit)];
                    for (int k = lo; k <= hi; ++k) {
                        if (ledge.heights[static_cast<size_t>(k)] < lowestH) {
                            lowestH = ledge.heights[static_cast<size_t>(k)];
                            bestSplit = k;
                        }
                    }
                    s1 = bestSplit;
                }
            }

            int m = s1 - s0 + 1;
            float sumDetached = 0.0f;
            float sumRemain = 0.0f;
            float maxDetached = 0.0f;
            float weightedPos = 0.0f;

            std::vector<float> chunkHeights(static_cast<size_t>(m), 0.0f);
            for (int k = 0; k < m; ++k) {
                int ci = s0 + k;
                float origH = ledge.heights[static_cast<size_t>(ci)];
                float localFrac = detachFraction;
                if (detachFraction < 0.94f) {
                    localFrac = Clamp01(detachFraction * RandFloat(0.86f, 1.12f));
                }
                float detH = origH * localFrac;
                float remH = (detachFraction >= 0.94f) ? 0.0f : std::max(0.0f, origH - detH);
                ledge.heights[static_cast<size_t>(ci)] = remH;

                chunkHeights[static_cast<size_t>(k)] = detH;
                sumDetached += detH;
                sumRemain += remH;
                maxDetached = std::max(maxDetached, detH);
                float t = (m > 1) ? (static_cast<float>(k) / static_cast<float>(m - 1) * 2.0f - 1.0f) : 0.0f;
                weightedPos += detH * t;
            }

            totalDetachedMass += sumDetached;
            float avgDetached = sumDetached / static_cast<float>(m);
            float avgRemain = sumRemain / static_cast<float>(m);
            float slabBaseY = worldBaseY - avgRemain * 0.85f;

            if (m < 3 || maxDetached < 2.2f * dpi || m_fallingSlabs.size() >= kMaxFallingSlabs) {
                int step = std::max(1, m / 4);
                for (int k = 0; k < m; k += step) {
                    float ch = chunkHeights[static_cast<size_t>(k)];
                    if (ch < 0.7f * dpi) continue;
                    float cx = ledge.fullX0 + (static_cast<float>(s0 + k) + 0.5f) * ledge.cellWidth;
                    bool isMist = (k % 2 == 1);
                    SpawnDebris(
                        cx + RandFloat(-3.0f, 3.0f) * dpi,
                        slabBaseY - ch * RandFloat(0.25f, 0.85f),
                        std::clamp(inheritVx, -440.0f * dpi, 440.0f * dpi) + RandFloat(-65.0f, 65.0f) * dpi * extraScatter,
                        std::clamp(inheritVy, -260.0f * dpi, 220.0f * dpi) + RandFloat(-45.0f, 20.0f) * dpi * extraScatter,
                        isMist ? RandFloat(4.2f, 7.8f) * dpi : std::clamp(ch * 0.44f + 2.0f * dpi, 2.6f * dpi, 6.8f * dpi),
                        isMist ? RandFloat(0.45f, 0.88f) : RandFloat(0.65f, 1.35f),
                        0.0f,
                        isMist ? RandFloat(0.72f, 0.96f) : RandFloat(0.22f, 0.50f)
                    );
                }
            } else {
                float comBias = (sumDetached > 0.01f) ? std::clamp(weightedPos / sumDetached, -1.0f, 1.0f) : 0.0f;
                float massFactor = std::clamp(
                    (avgDetached / (12.0f * dpi)) * 0.65f + (static_cast<float>(m) / 14.0f) * 0.35f,
                    0.55f, 1.45f
                );

                FallingSnowSlab slab{};
                slab.cellWidth = ledge.cellWidth;
                slab.x = ledge.fullX0 + (static_cast<float>(s0 + s1 + 1) * 0.5f) * ledge.cellWidth;
                slab.y = slabBaseY;
                slab.vx = std::clamp(inheritVx, -460.0f * dpi, 460.0f * dpi)
                        + RandFloat(-24.0f, 24.0f) * dpi * extraScatter;
                slab.vy = std::clamp(inheritVy, -320.0f * dpi, 240.0f * dpi)
                        + RandFloat(-16.0f, 24.0f) * dpi * extraScatter;
                slab.angle = RandFloat(-0.035f, 0.035f);
                slab.angVel = std::clamp(
                    comBias * RandFloat(0.85f, 1.75f) + RandFloat(-0.70f, 0.70f) * extraScatter,
                    -2.5f, 2.5f
                );
                slab.overhang = overhang;
                slab.seed = ledge.seed + static_cast<float>(s0 % 19) * 0.07f;
                slab.localXStart = (ledge.profileOffset + static_cast<float>(s0) * ledge.cellWidth) * invDpi;
                slab.age = 0.0f;
                slab.maxAge = RandFloat(1.05f, 1.65f) * (0.82f + 0.28f * massFactor);
                slab.crumble = 0.0f;
                slab.crumbleRate = RandFloat(0.42f, 0.68f) / (0.72f + 0.38f * massFactor);
                slab.massFactor = massFactor;
                slab.trailAccum = RandFloat(0.0f, 0.6f);
                slab.sourceLedgeId = ledge.id;
                slab.ignoreSourceTimer = 0.13f;
                slab.canResubdivide = (m >= 10);
                slab.heights = std::move(chunkHeights);
                m_fallingSlabs.push_back(std::move(slab));

                if (s1 < r1) {
                    float seamX = ledge.fullX0 + static_cast<float>(s1 + 1) * ledge.cellWidth;
                    spawnFractureSeamBurst(seamX, slabBaseY, maxDetached);
                }
                if (RandFloat(0.0f, 1.0f) < 0.70f) {
                    SpawnDebris(
                        ledge.fullX0 + (static_cast<float>(s0 + s1 + 1) * 0.5f) * ledge.cellWidth + RandFloat(-12.0f, 12.0f) * dpi,
                        slabBaseY - avgDetached * 0.35f,
                        std::clamp(inheritVx * 0.65f, -320.0f * dpi, 320.0f * dpi) + RandFloat(-35.0f, 35.0f) * dpi,
                        std::clamp(inheritVy * 0.5f, -160.0f * dpi, 120.0f * dpi) - RandFloat(8.0f, 28.0f) * dpi,
                        RandFloat(4.8f, 8.8f) * dpi,
                        RandFloat(0.40f, 0.80f),
                        0.0f,
                        RandFloat(0.76f, 0.96f)
                    );
                }
            }

            cur = s1 + 1;
        }
    }

    if (totalDetachedMass > 18.0f * dpi) {
        EmitSound(SoundEventKind::SnowBrush, 1.0f, Clamp01(totalDetachedMass / (140.0f * dpi)));
    }
}

void MonitorScene::SpawnEdgeSpillChunk(
    const LedgeState& ledge,
    bool leftEdge,
    float spillHeight,
    float worldBaseY,
    float spillVx,
    float spillVy
) {
    const float dpi = m_dpiScale;
    const float edgeX = leftEdge ? (ledge.fullX0 + 4.0f * dpi) : (ledge.fullX1 - 4.0f * dpi);
    if (!IsXInSpans(ledge.visibleSpans, edgeX)) return;

    const float outDir = leftEdge ? -1.0f : 1.0f;
    const float invDpi = 1.0f / std::max(dpi, 0.5f);

    if (spillHeight >= 3.8f * dpi && m_fallingSlabs.size() < kMaxFallingSlabs) {
        FallingSnowSlab slab{};
        slab.cellWidth = ledge.cellWidth;
        slab.x = edgeX + outDir * 6.0f * dpi;
        slab.y = worldBaseY;
        slab.vx = std::clamp(spillVx, -420.0f * dpi, 420.0f * dpi) + outDir * RandFloat(32.0f, 78.0f) * dpi;
        slab.vy = std::clamp(spillVy, -180.0f * dpi, 160.0f * dpi) + RandFloat(-18.0f, 18.0f) * dpi;
        slab.angle = outDir * RandFloat(0.08f, 0.22f);
        slab.angVel = outDir * RandFloat(1.3f, 2.5f);
        slab.overhang = (ledge.kind == SurfaceKind::UiElement) ? (2.2f * dpi) : (3.4f * dpi);
        slab.seed = ledge.seed + (leftEdge ? 1.3f : 4.7f);
        slab.localXStart = (ledge.profileOffset + (leftEdge ? 0.0f : (ledge.fullX1 - ledge.fullX0))) * invDpi;
        slab.age = 0.0f;
        slab.maxAge = RandFloat(0.85f, 1.35f);
        slab.crumble = 0.05f;
        slab.crumbleRate = RandFloat(0.55f, 0.85f);
        slab.massFactor = std::clamp(spillHeight / (12.0f * dpi), 0.55f, 1.15f);
        slab.trailAccum = 0.4f;
        slab.sourceLedgeId = ledge.id;
        slab.ignoreSourceTimer = 0.22f;
        slab.canResubdivide = false;
        slab.heights = {
            spillHeight * 0.52f,
            spillHeight * 0.94f,
            spillHeight * 1.00f,
            spillHeight * 0.82f,
            spillHeight * 0.44f
        };
        m_fallingSlabs.push_back(std::move(slab));
    }

    const int puffs = (spillHeight >= 4.0f * dpi) ? 4 : 3;
    for (int k = 0; k < puffs; ++k) {
        bool isMist = (k % 2 == 1);
        SpawnDebris(
            edgeX + outDir * RandFloat(0.0f, 8.0f) * dpi,
            worldBaseY - RandFloat(0.0f, spillHeight * 0.8f),
            std::clamp(spillVx, -400.0f * dpi, 400.0f * dpi) + outDir * RandFloat(24.0f, 105.0f) * dpi,
            std::clamp(spillVy, -160.0f * dpi, 140.0f * dpi) - RandFloat(10.0f, 58.0f) * dpi,
            isMist ? RandFloat(4.2f, 8.0f) * dpi : std::clamp(spillHeight * 0.42f + 2.0f * dpi, 2.8f * dpi, 6.4f * dpi),
            isMist ? RandFloat(0.42f, 0.82f) : RandFloat(0.62f, 1.20f),
            0.0f,
            isMist ? RandFloat(0.74f, 0.96f) : RandFloat(0.24f, 0.50f)
        );
    }
}

void MonitorScene::SplatSlabOnLedge(const FallingSnowSlab& slab, LedgeState* hitLedge, float impactY) {
    const float dpi = m_dpiScale;
    const int m = static_cast<int>(slab.heights.size());
    if (m <= 0) return;

    const float cosA = std::cos(slab.angle);
    const float halfLen = static_cast<float>(m - 1) * slab.cellWidth * 0.5f;
    const float remainScale = std::max(0.22f, 1.0f - 0.55f * slab.crumble);
    const float impactSpeed = std::max(std::abs(slab.vy), 90.0f * dpi);
    const float splashScale = Clamp01(impactSpeed / (420.0f * dpi));

    if (hitLedge && !hitLedge->heights.empty()) {
        const float depositFrac = std::clamp(0.68f - 0.22f * splashScale, 0.42f, 0.68f);
        for (int k = 0; k < m; ++k) {
            float ch = slab.heights[static_cast<size_t>(k)] * remainScale;
            if (ch < 0.5f * dpi) continue;
            float s = static_cast<float>(k) * slab.cellWidth - halfLen;
            float wx = slab.x + s * cosA;
            if (wx >= hitLedge->fullX0 && wx <= hitLedge->fullX1 && IsXInSpans(hitLedge->visibleSpans, wx)) {
                DepositSnowOnLedge(*hitLedge, wx, ch * depositFrac, slab.cellWidth * 1.15f, 1.35f);
            } else if (k % 2 == 0) {
                float outDir = (wx < hitLedge->fullX0) ? -1.0f : 1.0f;
                SpawnDebris(
                    wx,
                    impactY - 2.0f * dpi,
                    slab.vx * 0.45f + outDir * RandFloat(30.0f, 85.0f) * dpi,
                    RandFloat(-35.0f, 45.0f) * dpi,
                    std::clamp(ch * 0.46f + 2.0f * dpi, 2.8f * dpi, 6.6f * dpi),
                    RandFloat(0.65f, 1.25f),
                    0.0f,
                    RandFloat(0.24f, 0.50f)
                );
            }
        }

        hitLedge->squashVel -= 1.2f * splashScale;
        for (auto& wi : m_winIcicles) {
            if (!wi.falling && wi.ledgeId == hitLedge->id) {
                float dist = std::abs(wi.anchorX - slab.x);
                float hitRadius = halfLen + 45.0f * dpi;
                if (dist < hitRadius) {
                    float falloff = 1.0f - dist / std::max(hitRadius, 1.0f);
                    float dir = (wi.anchorX >= slab.x) ? 1.0f : -1.0f;
                    wi.wobbleVel += dir * falloff * (1.5f + 3.2f * splashScale);
                }
            }
        }
    }

    const int splashCount = std::clamp(3 + m / 2 + static_cast<int>(splashScale * 5.0f), 4, 14);
    for (int k = 0; k < splashCount; ++k) {
        float u = (splashCount > 1)
            ? (static_cast<float>(k) / static_cast<float>(splashCount - 1) * 2.0f - 1.0f)
            : 0.0f;
        float px = slab.x + u * halfLen * cosA + RandFloat(-5.0f, 5.0f) * dpi;
        bool isMist = (k % 2 == 0) || (RandFloat(0.0f, 1.0f) < 0.55f);
        float spreadVx = slab.vx * 0.25f + u * RandFloat(55.0f, 145.0f) * dpi * (0.55f + 0.65f * splashScale)
                       + RandFloat(-35.0f, 35.0f) * dpi;
        float upVy = -RandFloat(22.0f, 92.0f) * dpi * (0.45f + 0.75f * splashScale);
        SpawnDebris(
            px,
            impactY - RandFloat(1.0f, 5.0f) * dpi,
            spreadVx,
            upVy,
            isMist ? RandFloat(4.8f, 9.5f) * dpi : RandFloat(2.8f, 5.8f) * dpi,
            isMist ? RandFloat(0.38f, 0.85f) : RandFloat(0.55f, 1.15f),
            0.0f,
            isMist ? RandFloat(0.74f, 0.98f) : RandFloat(0.24f, 0.52f)
        );
    }

    if (impactSpeed > 130.0f * dpi && m >= 4) {
        EmitSound(SoundEventKind::SnowBrush, 1.0f, Clamp01(0.24f + 0.56f * splashScale));
    }
}

void MonitorScene::UpdateFallingSlabs(float dt, float totalTime, float macroWindX, bool allowSnowAccum) {
    if (m_fallingSlabs.empty()) return;

    const float dpi = m_dpiScale;
    const float w = static_cast<float>(m_width);
    const float h = static_cast<float>(m_height);
    const float invDpi = 1.0f / std::max(dpi, 0.5f);

    std::vector<FallingSnowSlab> newborn;

    for (size_t i = 0; i < m_fallingSlabs.size();) {
        auto& slab = m_fallingSlabs[i];
        slab.age += dt;
        if (slab.ignoreSourceTimer > 0.0f) {
            slab.ignoreSourceTimer = std::max(0.0f, slab.ignoreSourceTimer - dt);
        }

        const float prevY = slab.y;
        const int m = static_cast<int>(slab.heights.size());
        if (m < 2) {
            m_fallingSlabs[i] = std::move(m_fallingSlabs.back());
            m_fallingSlabs.pop_back();
            continue;
        }

        AirFlowSample air = SampleAirFlow(slab.x, slab.y, totalTime, macroWindX, m_weatherGust, 28.0f, 1.15f);

        const float gravity = (740.0f + 220.0f * slab.massFactor) * dpi;
        const float dragX = 1.65f / std::max(slab.massFactor, 0.55f);
        const float dragY = 0.62f / std::max(slab.massFactor, 0.60f);

        slab.vx += (air.vx * 0.68f - slab.vx) * (1.0f - std::exp(-dragX * dt));
        slab.vy += (gravity + air.vy * 0.35f) * dt;
        slab.vy *= std::exp(-dragY * dt);

        slab.angVel += (air.curl * 0.72f - slab.angVel * 1.55f) * dt;
        slab.angle += slab.angVel * dt;
        if (slab.angle > 0.54f) {
            slab.angle = 0.54f;
            slab.angVel *= -0.30f;
        } else if (slab.angle < -0.54f) {
            slab.angle = -0.54f;
            slab.angVel *= -0.30f;
        }

        slab.x += slab.vx * dt;
        slab.y += slab.vy * dt;

        const float fallSpeed = std::hypot(slab.vx, slab.vy);
        const float speedNorm = Clamp01(fallSpeed / (420.0f * dpi));
        slab.crumble = Clamp01(slab.crumble + slab.crumbleRate * (0.38f + 1.15f * speedNorm) * dt);

        const float edgeErode = std::exp(-(0.55f + 1.10f * speedNorm) * dt);
        slab.heights.front() *= edgeErode;
        slab.heights.back() *= edgeErode;

        const float cosA = std::cos(slab.angle);
        const float sinA = std::sin(slab.angle);
        const float halfLen = static_cast<float>(m - 1) * slab.cellWidth * 0.5f;

        const float widthLog = static_cast<float>(m) * slab.cellWidth * invDpi;
        const float trailRate = (4.8f + widthLog * 0.16f) * (0.45f + 1.10f * speedNorm);
        slab.trailAccum += trailRate * dt;
        int trailBurstCap = 0;
        while (slab.trailAccum >= 1.0f && trailBurstCap < 4) {
            slab.trailAccum -= 1.0f;
            ++trailBurstCap;
            int k = std::clamp(static_cast<int>(RandFloat(0.0f, static_cast<float>(m) - 0.01f)), 0, m - 1);
            float ch = slab.heights[static_cast<size_t>(k)];
            if (ch < 0.8f * dpi) continue;
            float s = static_cast<float>(k) * slab.cellWidth - halfLen;
            float px = slab.x + s * cosA;
            float py = slab.y + s * sinA - ch * RandFloat(0.10f, 0.85f);
            bool isMist = (RandFloat(0.0f, 1.0f) < 0.72f);
            SpawnDebris(
                px + RandFloat(-6.0f, 6.0f) * dpi,
                py + RandFloat(-3.0f, 3.0f) * dpi,
                slab.vx * 0.52f + RandFloat(-52.0f, 52.0f) * dpi,
                slab.vy * 0.26f - RandFloat(12.0f, 52.0f) * dpi,
                isMist ? RandFloat(5.6f, 11.4f) * dpi : RandFloat(2.4f, 5.2f) * dpi,
                isMist ? RandFloat(0.42f, 0.90f) : RandFloat(0.55f, 1.15f),
                0.0f,
                isMist ? RandFloat(0.76f, 0.98f) : RandFloat(0.28f, 0.56f)
            );
        }

        if (slab.canResubdivide && m >= 10 && slab.age > 0.17f &&
            slab.crumble > 0.14f && slab.crumble < 0.56f &&
            (slab.vy > 180.0f * dpi || std::abs(slab.angVel) > 1.05f) &&
            (m_fallingSlabs.size() + newborn.size() < kMaxFallingSlabs)) {
            int mid = m / 2;
            int splitIdx = mid;
            float bestH = slab.heights[static_cast<size_t>(mid)];
            for (int k = std::max(4, mid - 2); k <= std::min(m - 5, mid + 2); ++k) {
                if (slab.heights[static_cast<size_t>(k)] < bestH) {
                    bestH = slab.heights[static_cast<size_t>(k)];
                    splitIdx = k;
                }
            }

            FallingSnowSlab rightSlab = slab;
            rightSlab.heights.assign(slab.heights.begin() + splitIdx, slab.heights.end());
            slab.heights.resize(static_cast<size_t>(splitIdx));

            const float leftHalf = static_cast<float>(slab.heights.size() - 1) * slab.cellWidth * 0.5f;
            const float rightHalf = static_cast<float>(rightSlab.heights.size() - 1) * rightSlab.cellWidth * 0.5f;
            const float leftShift = -halfLen + leftHalf;
            const float rightShift = halfLen - rightHalf;

            const float origX = slab.x;
            const float origY = slab.y;
            slab.x = origX + leftShift * cosA;
            slab.y = origY + leftShift * sinA;
            rightSlab.x = origX + rightShift * cosA;
            rightSlab.y = origY + rightShift * sinA;
            rightSlab.localXStart = slab.localXStart + static_cast<float>(splitIdx) * (slab.cellWidth * invDpi);
            rightSlab.seed = slab.seed + 0.37f;

            const float kick = RandFloat(18.0f, 38.0f) * dpi;
            slab.vx -= kick;
            rightSlab.vx += kick;
            slab.vy += RandFloat(-18.0f, 12.0f) * dpi;
            rightSlab.vy += RandFloat(-12.0f, 22.0f) * dpi;
            slab.angVel = std::clamp(slab.angVel - RandFloat(0.8f, 1.5f), -2.8f, 2.8f);
            rightSlab.angVel = std::clamp(rightSlab.angVel + RandFloat(0.8f, 1.5f), -2.8f, 2.8f);
            slab.canResubdivide = false;
            rightSlab.canResubdivide = false;

            const float splitS = static_cast<float>(splitIdx) * slab.cellWidth - halfLen;
            const float splitX = origX + splitS * cosA;
            const float splitY = origY + splitS * sinA;
            for (int p = 0; p < 3; ++p) {
                SpawnDebris(
                    splitX + RandFloat(-3.0f, 3.0f) * dpi,
                    splitY - RandFloat(0.0f, 6.0f) * dpi,
                    slab.vx * 0.5f + RandFloat(-48.0f, 48.0f) * dpi,
                    slab.vy * 0.35f - RandFloat(15.0f, 45.0f) * dpi,
                    RandFloat(4.0f, 7.6f) * dpi,
                    RandFloat(0.35f, 0.72f),
                    0.0f,
                    RandFloat(0.72f, 0.95f)
                );
            }

            newborn.push_back(std::move(rightSlab));
        }

        bool removed = false;
        if (allowSnowAccum && !m_ledges.empty()) {
            const int curM = static_cast<int>(slab.heights.size());
            const float curHalfX = static_cast<float>(curM - 1) * slab.cellWidth * 0.5f * std::abs(cosA);
            const float slabMinX = slab.x - curHalfX;
            const float slabMaxX = slab.x + curHalfX;

            LedgeState* bestHit = nullptr;
            float bestHitY = 1e9f;

            for (auto& ledge : m_ledges) {
                if (ledge.heights.empty() || ledge.visibleSpans.empty()) continue;
                if (ledge.id == slab.sourceLedgeId) {
                    if (slab.age < 0.08f) continue;
                    if (slab.ignoreSourceTimer > 0.0f && ledge.smoothWinVy > 150.0f * dpi) continue;
                }
                if (slabMaxX < ledge.fullX0 || slabMinX > ledge.fullX1) continue;

                const float relVy = slab.vy - ledge.smoothWinVy;
                if (relVy < 25.0f * dpi) continue;

                const float probeX = std::clamp(slab.x, ledge.fullX0 + 1.0f, ledge.fullX1 - 1.0f);
                const float probeL = std::clamp(slab.x - curHalfX * 0.55f, ledge.fullX0 + 1.0f, ledge.fullX1 - 1.0f);
                const float probeR = std::clamp(slab.x + curHalfX * 0.55f, ledge.fullX0 + 1.0f, ledge.fullX1 - 1.0f);
                if (!IsXInSpans(ledge.visibleSpans, probeX) &&
                    !IsXInSpans(ledge.visibleSpans, probeL) &&
                    !IsXInSpans(ledge.visibleSpans, probeR)) {
                    continue;
                }

                int ci = std::clamp(
                    static_cast<int>(std::floor((probeX - ledge.fullX0) / ledge.cellWidth)),
                    0, static_cast<int>(ledge.heights.size()) - 1
                );
                const float surfY = ledge.y + ledge.liftY - ledge.heights[static_cast<size_t>(ci)] * 0.65f;
                const float prevLedgeY = ledge.y - ledge.lastMoveDy;
                if (prevY <= prevLedgeY + 14.0f * dpi && slab.y >= surfY - 2.0f * dpi) {
                    if (surfY < bestHitY) {
                        bestHitY = surfY;
                        bestHit = &ledge;
                    }
                }
            }

            if (bestHit) {
                SplatSlabOnLedge(slab, bestHit, bestHitY);
                removed = true;
            }
        }

        if (!removed && slab.y >= h - 4.0f * dpi) {
            SplatSlabOnLedge(slab, nullptr, h - 4.0f * dpi);
            removed = true;
        }

        if (!removed && (slab.crumble >= 0.98f || slab.age >= slab.maxAge ||
            slab.x < -180.0f * dpi || slab.x > w + 180.0f * dpi || slab.y > h + 90.0f * dpi)) {
            if (slab.x >= -40.0f * dpi && slab.x <= w + 40.0f * dpi && slab.y <= h + 20.0f * dpi) {
                for (int p = 0; p < 3; ++p) {
                    SpawnDebris(
                        slab.x + RandFloat(-halfLen * 0.5f, halfLen * 0.5f),
                        slab.y - RandFloat(0.0f, 5.0f) * dpi,
                        slab.vx * 0.45f + RandFloat(-35.0f, 35.0f) * dpi,
                        slab.vy * 0.25f + RandFloat(-20.0f, 20.0f) * dpi,
                        RandFloat(4.8f, 8.8f) * dpi,
                        RandFloat(0.35f, 0.72f),
                        0.0f,
                        RandFloat(0.76f, 0.98f)
                    );
                }
            }
            removed = true;
        }

        if (removed) {
            m_fallingSlabs[i] = std::move(m_fallingSlabs.back());
            m_fallingSlabs.pop_back();
        } else {
            ++i;
        }
    }

    for (auto& nb : newborn) {
        if (m_fallingSlabs.size() < kMaxFallingSlabs) {
            m_fallingSlabs.push_back(std::move(nb));
        }
    }
}

void MonitorScene::SyncSurfaces(const std::vector<SnowSurface>& surfaces, float dt, bool allowSnowAccum, bool allowWinIcicles) {
    const float dpi = m_dpiScale;
    const float cellW = 6.0f * dpi;

    if (!allowSnowAccum) {
        m_ledges.clear();
        m_fallingSlabs.clear();
        m_snowCapsGPU.clear();
        m_winIcicles.clear();
        return;
    }

    for (auto& l : m_ledges) {
        l.seenThisFrame = false;
    }

    for (const auto& surf : surfaces) {
        if (surf.fullX1 <= surf.fullX0 + 8.0f * dpi) {
            continue;
        }

        LedgeState* found = nullptr;
        for (auto& l : m_ledges) {
            if (l.id == surf.id) {
                found = &l;
                break;
            }
        }

        const size_t desiredCells = static_cast<size_t>(
            std::clamp(static_cast<int>(std::ceil((surf.fullX1 - surf.fullX0) / cellW)) + 1, 4, 800)
        );

        if (surf.visibleSpans.empty()) {
            if (found) {
                found->prevFullX0 = found->fullX0;
                found->prevFullX1 = found->fullX1;
                found->prevY = found->y;
                found->prevBottomY = found->bottomY;
                found->prevVisibleSpans = found->visibleSpans;
                found->teleportedThisFrame = false;

                if (desiredCells != found->heights.size()) {
                    found->heights.resize(desiredCells, 0.0f);
                }
                found->hwnd = surf.hwnd;
                found->kind = surf.kind;
                found->fullX0 = surf.fullX0;
                found->fullX1 = surf.fullX1;
                found->y = surf.y;
                found->bottomY = surf.bottomY;
                found->maxSnowHeight = surf.maxSnowHeight;
                found->zOrder = surf.zOrder;
                found->cellWidth = cellW;
                found->visibleSpans.clear();
                found->liftY = 0.0f;
                found->snowWorldVy = 0.0f;
                found->shearX = 0.0f;
                found->shearVx = 0.0f;
                found->squash = 0.0f;
                found->squashVel = 0.0f;
                found->shakeEnergy = 0.0f;
                found->smoothWinVx = 0.0f;
                found->smoothWinVy = 0.0f;
                found->smoothAccX = 0.0f;
                found->smoothAccY = 0.0f;
                found->lastMoveDy = 0.0f;
                found->seenThisFrame = true;
                found->hasPrevPos = true;
            }
            continue;
        }

        if (found) {
            const float oldX0 = found->fullX0;
            const float oldX1 = found->fullX1;
            const float oldY = found->y;
            const float oldBottomY = found->bottomY;
            const float dX0 = surf.fullX0 - oldX0;
            const float dX1 = surf.fullX1 - oldX1;
            const float dy = surf.y - oldY;

            found->prevFullX0 = oldX0;
            found->prevFullX1 = oldX1;
            found->prevY = oldY;
            found->prevBottomY = oldBottomY;
            found->prevVisibleSpans = found->visibleSpans;
            found->teleportedThisFrame = false;

            const bool leftEdgeResize  = (std::abs(dX1) < 2.5f * dpi && std::abs(dX0) >= 2.5f * dpi);
            const bool rightEdgeResize = (std::abs(dX0) < 2.5f * dpi && std::abs(dX1) >= 2.5f * dpi);
            const float moveDx = (leftEdgeResize || rightEdgeResize) ? 0.0f : 0.5f * (dX0 + dX1);
            const float moveDy = dy;
            const float moveDist = std::hypot(moveDx, moveDy);

            found->lastMoveDy = moveDy;
            if (moveDist > 0.75f * dpi) {
                found->dragGraceTimer = 0.14f;
            } else if (found->dragGraceTimer > 0.0f) {
                found->dragGraceTimer = std::max(0.0f, found->dragGraceTimer - dt);
            }

            float maxExistingH = 0.0f;
            for (float h : found->heights) {
                if (h > maxExistingH) maxExistingH = h;
            }
            bool hasSnow = (maxExistingH >= 0.75f * dpi);

            if (found->hasPrevPos && dt > 0.0005f && moveDist > 95.0f * dpi) {
                if (hasSnow && !found->visibleSpans.empty()) {
                    float inheritVx = std::clamp(found->smoothWinVx * 0.25f, -180.0f * dpi, 180.0f * dpi);
                    float inheritVy = std::clamp(found->smoothWinVy * 0.15f, -120.0f * dpi, 60.0f * dpi);
                    FractureLedgeRegionToSlabs(
                        *found, 0, static_cast<int>(found->heights.size()) - 1,
                        oldY + found->liftY,
                        inheritVx, inheritVy,
                        1.0f, true, 1.15f
                    );
                }
                if (allowWinIcicles) {
                    DetachLedgeWindowIcicles(found->id, found->smoothWinVx * 0.25f, 25.0f * dpi);
                }
                found->heights.assign(desiredCells, 0.0f);
                found->hwnd = surf.hwnd;
                found->kind = surf.kind;
                found->fullX0 = surf.fullX0;
                found->fullX1 = surf.fullX1;
                found->y = surf.y;
                found->bottomY = surf.bottomY;
                found->maxSnowHeight = surf.maxSnowHeight;
                found->zOrder = surf.zOrder;
                found->cellWidth = cellW;
                found->visibleSpans = surf.visibleSpans;
                found->teleportedThisFrame = true;
                found->liftY = 0.0f;
                found->snowWorldVy = 0.0f;
                found->squash = 0.0f;
                found->squashVel = 0.0f;
                found->shearX = 0.0f;
                found->shearVx = 0.0f;
                found->lateralSlosh = 0.0f;
                found->shakeEnergy = 0.0f;
                found->smoothWinVx = 0.0f;
                found->smoothWinVy = 0.0f;
                found->prevSmoothWinVx = 0.0f;
                found->prevSmoothWinVy = 0.0f;
                found->smoothAccX = 0.0f;
                found->smoothAccY = 0.0f;
                found->seenThisFrame = true;
                found->hasPrevPos = true;
                continue;
            }

            if (leftEdgeResize && !found->heights.empty()) {
                int shiftCells = static_cast<int>(std::lround(dX0 / cellW));
                if (shiftCells > 0 && hasSnow) {
                    int cutEnd = std::min(shiftCells - 1, static_cast<int>(found->heights.size()) - 1);
                    FractureLedgeRegionToSlabs(
                        *found, 0, cutEnd,
                        oldY + found->liftY,
                        -38.0f * dpi, 12.0f * dpi,
                        1.0f, true, 0.9f
                    );
                }
                std::vector<float> shifted(desiredCells, 0.0f);
                const int oldN = static_cast<int>(found->heights.size());
                for (int newIdx = 0; newIdx < static_cast<int>(desiredCells); ++newIdx) {
                    int oldIdx = newIdx + shiftCells;
                    if (oldIdx >= 0 && oldIdx < oldN) {
                        shifted[static_cast<size_t>(newIdx)] = found->heights[static_cast<size_t>(oldIdx)];
                    }
                }
                found->heights = std::move(shifted);
                found->profileOffset += dX0;
            } else if (rightEdgeResize && !found->heights.empty()) {
                if (desiredCells < found->heights.size() && hasSnow) {
                    FractureLedgeRegionToSlabs(
                        *found, static_cast<int>(desiredCells), static_cast<int>(found->heights.size()) - 1,
                        oldY + found->liftY,
                        38.0f * dpi, 12.0f * dpi,
                        1.0f, true, 0.9f
                    );
                }
                found->heights.resize(desiredCells, 0.0f);
            }

            maxExistingH = 0.0f;
            for (float h : found->heights) {
                if (h > maxExistingH) maxExistingH = h;
            }
            hasSnow = (maxExistingH >= 0.75f * dpi);

            if (found->hasPrevPos && dt > 0.0005f) {
                const float instVx = moveDx / dt;
                const float instVy = moveDy / dt;
                const float velAlpha = 1.0f - std::exp(-dt / 0.042f);
                found->prevSmoothWinVx = found->smoothWinVx;
                found->prevSmoothWinVy = found->smoothWinVy;
                found->smoothWinVx += (instVx - found->smoothWinVx) * velAlpha;
                found->smoothWinVy += (instVy - found->smoothWinVy) * velAlpha;

                const float rawAccX = (found->smoothWinVx - found->prevSmoothWinVx) / dt;
                const float rawAccY = (found->smoothWinVy - found->prevSmoothWinVy) / dt;
                const float accAlpha = 1.0f - std::exp(-dt / 0.032f);
                found->smoothAccX += (rawAccX - found->smoothAccX) * accAlpha;
                found->smoothAccY += (rawAccY - found->smoothAccY) * accAlpha;

                if (hasSnow) {
                    const float gravity = 1120.0f * dpi;
                    const float oldSnowWorldY = oldY + found->liftY;
                    bool enteredAirborneNow = false;

                    if (found->liftY >= -0.25f * dpi) {
                        const bool upwardStopLaunch =
                            (found->snowWorldVy < -245.0f * dpi) &&
                            (found->smoothWinVy > found->snowWorldVy + 170.0f * dpi);

                        const bool fastDownPull =
                            (found->smoothWinVy > 255.0f * dpi) ||
                            (found->smoothWinVy > 145.0f * dpi && found->smoothAccY > 1350.0f * dpi) ||
                            (moveDy > 12.0f * dpi);

                        if (upwardStopLaunch) {
                            found->snowWorldVy = std::max(found->snowWorldVy * 0.56f, -340.0f * dpi);
                            found->snowWorldVy += gravity * dt;
                            float newSnowY = oldSnowWorldY + found->snowWorldVy * dt;
                            found->liftY = std::min(0.0f, newSnowY - surf.y);
                            enteredAirborneNow = (found->liftY < -0.25f * dpi);
                        } else if (fastDownPull) {
                            found->snowWorldVy = std::clamp(found->snowWorldVy * 0.45f, -40.0f * dpi, 85.0f * dpi);
                            found->snowWorldVy += gravity * dt;
                            float newSnowY = oldSnowWorldY + found->snowWorldVy * dt;
                            found->liftY = std::min(0.0f, newSnowY - surf.y);
                            enteredAirborneNow = (found->liftY < -0.25f * dpi);
                        } else {
                            found->liftY = 0.0f;
                            if (moveDy < -0.5f * dpi) {
                                found->squashVel -= std::min(2.4f, (-moveDy / dt) / (420.0f * dpi)) * dt * 12.0f;
                            }
                            found->snowWorldVy = found->smoothWinVy;
                        }
                    }

                    if (found->liftY < -0.25f * dpi) {
                        if (!enteredAirborneNow) {
                            found->snowWorldVy += gravity * dt;
                            found->snowWorldVy *= std::exp(-0.75f * dt);
                            float newSnowY = oldSnowWorldY + found->snowWorldVy * dt;
                            found->liftY = newSnowY - surf.y;
                        }

                        if (found->liftY >= 0.0f) {
                            float impactVy = found->snowWorldVy - found->smoothWinVy;
                            found->liftY = 0.0f;
                            found->snowWorldVy = found->smoothWinVy;

                            if (impactVy > 95.0f * dpi) {
                                found->squashVel -= std::min(2.8f, impactVy / (165.0f * dpi));
                                int puffs = std::clamp(static_cast<int>(impactVy / (45.0f * dpi)), 3, 11);
                                const size_t n = found->heights.size();
                                const size_t step = std::max<size_t>(1, n / static_cast<size_t>(puffs));
                                for (size_t ci = 0; ci < n; ci += step) {
                                    float ch = found->heights[ci];
                                    if (ch < 1.5f * dpi) continue;
                                    float cx = surf.fullX0 + (static_cast<float>(ci) + 0.5f) * found->cellWidth;
                                    if (!IsXInSpans(surf.visibleSpans, cx)) continue;
                                    SpawnDebris(
                                        cx + RandFloat(-4.0f, 4.0f) * dpi,
                                        surf.y - ch * RandFloat(0.2f, 0.8f),
                                        found->smoothWinVx * 0.35f + RandFloat(-58.0f, 58.0f) * dpi,
                                        -RandFloat(16.0f, 65.0f) * dpi,
                                        RandFloat(4.2f, 8.2f) * dpi,
                                        RandFloat(0.35f, 0.72f),
                                        0.0f,
                                        RandFloat(0.74f, 0.96f)
                                    );
                                }
                                if (impactVy > 220.0f * dpi) {
                                    EmitSound(SoundEventKind::SnowBrush, 1.0f, Clamp01(impactVy / (560.0f * dpi)));
                                }
                            }
                        } else {
                            const float gapThreshold = (found->snowWorldVy < -40.0f * dpi) ? (10.5f * dpi) : (8.0f * dpi);
                            if (found->liftY < -gapThreshold) {
                                const float slabVx = std::clamp(found->smoothWinVx * 0.30f, -260.0f * dpi, 260.0f * dpi);
                                const float slabVy = std::clamp(found->snowWorldVy, -260.0f * dpi, 95.0f * dpi);
                                const bool hardYank =
                                    (found->smoothWinVy > 500.0f * dpi) ||
                                    (moveDy > 14.0f * dpi) ||
                                    (slabVy < -140.0f * dpi);
                                const float detachFrac = hardYank ? 1.0f : 0.90f;

                                FractureLedgeRegionToSlabs(
                                    *found, 0, static_cast<int>(found->heights.size()) - 1,
                                    oldSnowWorldY,
                                    slabVx, slabVy,
                                    detachFrac, true, 1.0f
                                );
                                if (allowWinIcicles) {
                                    DetachLedgeWindowIcicles(found->id, slabVx * 0.85f, std::max(slabVy, 22.0f * dpi));
                                }
                                found->liftY = 0.0f;
                                found->snowWorldVy = found->smoothWinVy;
                                found->shearX *= 0.25f;
                                hasSnow = !hardYank;
                            }
                        }
                    }
                } else {
                    found->liftY = 0.0f;
                    found->snowWorldVy = found->smoothWinVy;
                }

                const float targetSquash = (found->liftY < -0.5f * dpi)
                    ? std::min(0.14f, (-found->liftY) / (45.0f * dpi))
                    : 0.0f;
                const float sqAcc = -115.0f * (found->squash - targetSquash) - 11.5f * found->squashVel;
                found->squashVel += sqAcc * dt;
                found->squash = std::clamp(found->squash + found->squashVel * dt, -0.24f, 0.18f);

                const float targetShear = std::clamp(
                    -found->smoothAccX * 0.0042f - found->smoothWinVx * 0.0085f,
                    -13.5f * dpi, 13.5f * dpi
                );
                const float shAcc = -84.0f * (found->shearX - targetShear) - 9.2f * found->shearVx;
                found->shearVx += shAcc * dt;
                found->shearX = std::clamp(found->shearX + found->shearVx * dt, -15.0f * dpi, 15.0f * dpi);

                found->shakeEnergy = std::max(0.0f, found->shakeEnergy - dt * 1.65f);
                const float accXMag = std::abs(found->smoothAccX);
                const float vxMag = std::abs(found->smoothWinVx);
                if (accXMag > 1350.0f * dpi) {
                    found->shakeEnergy = std::min(
                        2.2f,
                        found->shakeEnergy + ((accXMag - 1350.0f * dpi) / (2500.0f * dpi)) * dt * 4.6f
                    );
                }
                if (vxMag > 620.0f * dpi) {
                    found->shakeEnergy = std::min(
                        2.2f,
                        found->shakeEnergy + ((vxMag - 620.0f * dpi) / (900.0f * dpi)) * dt * 2.2f
                    );
                }
                if (found->smoothWinVx * found->prevSmoothWinVx < -35000.0f * dpi * dpi) {
                    found->shakeEnergy = std::min(2.2f, found->shakeEnergy + 0.35f);
                }

                if (found->shakeShedTimer > 0.0f) {
                    found->shakeShedTimer = std::max(0.0f, found->shakeShedTimer - dt);
                }

                if (hasSnow && found->shakeEnergy > 0.36f && found->shakeShedTimer <= 0.0f && found->heights.size() >= 4) {
                    found->shakeShedTimer = std::clamp(0.11f - found->shakeEnergy * 0.032f, 0.042f, 0.11f);
                    const int n = static_cast<int>(found->heights.size());
                    const int chunksToBreak = (found->shakeEnergy > 1.15f) ? 2 : 1;

                    for (int b = 0; b < chunksToBreak; ++b) {
                        int bestIdx = -1;
                        float bestScore = 1.6f * dpi;
                        for (int attempt = 0; attempt < 8; ++attempt) {
                            int ci = static_cast<int>(RandFloat(0.0f, static_cast<float>(n) - 0.01f));
                            float cx = oldX0 + (static_cast<float>(ci) + 0.5f) * found->cellWidth;
                            if (!IsXInSpans(found->visibleSpans, cx)) continue;
                            float edgeBonus = (ci < 6 || ci > n - 7) ? (3.5f * dpi) : 0.0f;
                            float score = found->heights[static_cast<size_t>(ci)] + edgeBonus;
                            if (score > bestScore) {
                                bestScore = score;
                                bestIdx = ci;
                            }
                        }

                        if (bestIdx >= 0) {
                            int halfW = static_cast<int>(RandFloat(2.0f, 5.0f));
                            int c0 = std::max(0, bestIdx - halfW);
                            int c1 = std::min(n - 1, bestIdx + halfW);
                            float chunkVx = std::clamp(
                                -found->smoothAccX * 0.048f + found->smoothWinVx * 0.22f,
                                -380.0f * dpi, 380.0f * dpi
                            );
                            float chunkVy = -RandFloat(28.0f, 92.0f) * dpi;
                            float detachFrac = std::clamp(0.58f + found->shakeEnergy * 0.22f, 0.58f, 0.96f);

                            FractureLedgeRegionToSlabs(
                                *found, c0, c1,
                                oldY + found->liftY,
                                chunkVx, chunkVy,
                                detachFrac, true, 1.15f
                            );
                        }
                    }

                    if (allowWinIcicles && found->shakeEnergy > 0.58f) {
                        float icVx = std::clamp(-found->smoothAccX * 0.04f + found->smoothWinVx * 0.35f, -320.0f * dpi, 320.0f * dpi);
                        DetachLedgeWindowIcicles(found->id, icVx, 22.0f * dpi);
                    }
                }
            }

            if (!leftEdgeResize && !rightEdgeResize && desiredCells != found->heights.size()) {
                if (desiredCells < found->heights.size() && hasSnow) {
                    FractureLedgeRegionToSlabs(
                        *found, static_cast<int>(desiredCells), static_cast<int>(found->heights.size()) - 1,
                        oldY + found->liftY,
                        25.0f * dpi, 10.0f * dpi,
                        1.0f, true, 0.85f
                    );
                }
                found->heights.resize(desiredCells, 0.0f);
            }

            found->hwnd = surf.hwnd;
            found->kind = surf.kind;
            found->fullX0 = surf.fullX0;
            found->fullX1 = surf.fullX1;
            found->y = surf.y;
            found->bottomY = surf.bottomY;
            found->maxSnowHeight = surf.maxSnowHeight;
            found->zOrder = surf.zOrder;
            found->cellWidth = cellW;
            found->visibleSpans = surf.visibleSpans;
            found->seenThisFrame = true;
            found->hasPrevPos = true;

            if (dt > 0.0005f && found->heights.size() >= 4 && found->liftY >= -4.0f * dpi) {
                const size_t n = found->heights.size();
                const float lateralForce = -found->smoothAccX * 0.11f - found->smoothWinVx * 0.22f;
                const float staticFriction = 95.0f * dpi;

                if (std::abs(lateralForce) > staticFriction) {
                    const float excess = std::abs(lateralForce) - staticFriction;
                    const float flow = std::min((excess / std::max(cellW, 1.0f)) * dt * 0.24f, 0.48f);
                    const float capH = found->maxSnowHeight * 1.26f;

                    if (lateralForce > 0.0f) {
                        float spilled = found->heights[n - 1] * flow * 1.45f;
                        found->heights[n - 1] = std::max(0.0f, found->heights[n - 1] - spilled);
                        found->lateralSlosh += spilled;
                        for (size_t ci = n - 1; ci > 0; --ci) {
                            float move = found->heights[ci - 1] * flow;
                            found->heights[ci - 1] -= move;
                            found->heights[ci] = std::min(capH, found->heights[ci] + move);
                        }
                    } else {
                        float spilled = found->heights[0] * flow * 1.45f;
                        found->heights[0] = std::max(0.0f, found->heights[0] - spilled);
                        found->lateralSlosh -= spilled;
                        for (size_t ci = 0; ci + 1 < n; ++ci) {
                            float move = found->heights[ci + 1] * flow;
                            found->heights[ci + 1] -= move;
                            found->heights[ci] = std::min(capH, found->heights[ci] + move);
                        }
                    }

                    if (std::abs(found->lateralSlosh) >= 2.6f * dpi) {
                        const bool leftEdge = (found->lateralSlosh < 0.0f);
                        const float spillH = std::min(std::abs(found->lateralSlosh) * 1.35f, found->maxSnowHeight * 0.95f);
                        found->lateralSlosh = 0.0f;

                        const bool isBraking = (found->smoothAccX * found->prevSmoothWinVx < 0.0f);
                        const float spillVx = isBraking
                            ? (found->prevSmoothWinVx * 0.55f)
                            : (-found->smoothWinVx * 0.12f);
                        SpawnEdgeSpillChunk(
                            *found, leftEdge, spillH,
                            found->y + found->liftY,
                            spillVx, -RandFloat(12.0f, 44.0f) * dpi
                        );
                    }
                } else {
                    found->lateralSlosh *= std::exp(-3.5f * dt);
                }

                const float moveSpeed = std::hypot(found->smoothWinVx, found->smoothWinVy);
                if (moveSpeed > 260.0f * dpi) {
                    const float wispChance = Clamp01((moveSpeed - 260.0f * dpi) / (680.0f * dpi)) * dt * 16.0f;
                    if (RandFloat(0.0f, 1.0f) < wispChance) {
                        size_t ci = static_cast<size_t>(RandFloat(1.0f, static_cast<float>(n - 2)));
                        float ch = found->heights[ci];
                        if (ch > 3.2f * dpi) {
                            float cx = found->fullX0 + (static_cast<float>(ci) + 0.5f) * found->cellWidth;
                            if (IsXInSpans(found->visibleSpans, cx)) {
                                SpawnDebris(
                                    cx,
                                    found->y + found->liftY - ch - 1.0f * dpi,
                                    -found->smoothWinVx * RandFloat(0.15f, 0.35f) + RandFloat(-35.0f, 35.0f) * dpi,
                                    -found->smoothWinVy * 0.12f - RandFloat(12.0f, 46.0f) * dpi,
                                    RandFloat(4.2f, 8.2f) * dpi,
                                    RandFloat(0.35f, 0.72f),
                                    0.0f,
                                    RandFloat(0.76f, 0.98f)
                                );
                            }
                        }
                    }
                }
            }
        } else {
            LedgeState l{};
            l.id = surf.id;
            l.hwnd = surf.hwnd;
            l.kind = surf.kind;
            l.fullX0 = surf.fullX0;
            l.fullX1 = surf.fullX1;
            l.y = surf.y;
            l.bottomY = surf.bottomY;
            l.maxSnowHeight = surf.maxSnowHeight;
            l.zOrder = surf.zOrder;
            l.cellWidth = cellW;
            l.seed = static_cast<float>(surf.id & 0xFFFFu) / 6553.5f;
            l.prevFullX0 = surf.fullX0;
            l.prevFullX1 = surf.fullX1;
            l.prevY = surf.y;
            l.prevBottomY = surf.bottomY;
            l.seenThisFrame = true;
            l.hasPrevPos = false;
            l.icicleSpawnTimer = RandFloat(1.0f, 2.5f);
            l.heights.assign(desiredCells, 0.0f);
            l.visibleSpans = surf.visibleSpans;
            l.prevVisibleSpans = surf.visibleSpans;
            m_ledges.push_back(std::move(l));
        }
    }

    for (size_t i = 0; i < m_ledges.size();) {
        if (!m_ledges[i].seenThisFrame) {
            auto& dead = m_ledges[i];
            if (!dead.heights.empty() && !dead.visibleSpans.empty()) {
                float inheritVx = std::clamp(dead.smoothWinVx * 0.28f, -220.0f * dpi, 220.0f * dpi);
                float inheritVy = std::clamp(dead.smoothWinVy * 0.15f, -90.0f * dpi, 60.0f * dpi);
                FractureLedgeRegionToSlabs(
                    dead, 0, static_cast<int>(dead.heights.size()) - 1,
                    dead.y + dead.liftY,
                    inheritVx, inheritVy,
                    1.0f, true, 1.0f
                );
            }
            if (allowWinIcicles) {
                DetachLedgeWindowIcicles(dead.id, dead.smoothWinVx * 0.25f, 20.0f * dpi);
            }
            m_ledges.erase(m_ledges.begin() + static_cast<ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
}

void MonitorScene::ResolveLedgeInteractions(float dt, bool allowWinIcicles) {
    if (m_ledges.size() < 2 || dt <= 0.0001f) return;
    const float dpi = m_dpiScale;

    auto transferSnowCell = [&](LedgeState& dst, float wx, float amount, float capMult) -> float {
        if (dst.heights.empty() || amount <= 0.0f) return 0.0f;
        const int n = static_cast<int>(dst.heights.size());
        const int center = static_cast<int>(std::floor((wx - dst.fullX0) / dst.cellWidth));
        static constexpr int kOff[3] = { -1, 0, 1 };
        static constexpr float kW[3] = { 0.22f, 0.56f, 0.22f };

        float overflow = 0.0f;
        for (int k = 0; k < 3; ++k) {
            int ci = center + kOff[k];
            if (ci < 0 || ci >= n) {
                overflow += amount * kW[k];
                continue;
            }
            float cx = dst.fullX0 + (static_cast<float>(ci) + 0.5f) * dst.cellWidth;
            if (!IsXInSpans(dst.visibleSpans, cx)) {
                overflow += amount * kW[k];
                continue;
            }
            float cap = dst.maxSnowHeight * capMult;
            float& h = dst.heights[static_cast<size_t>(ci)];
            float nextH = h + amount * kW[k];
            if (nextH > cap) {
                overflow += (nextH - cap);
                h = cap;
            } else {
                h = nextH;
            }
        }
        return overflow;
    };

    auto detachIciclesInXRange = [&](uint64_t ledgeId, float x0, float x1, float vx, float vy) {
        if (!allowWinIcicles) return;
        for (auto& wi : m_winIcicles) {
            if (!wi.falling && wi.ledgeId == ledgeId && wi.anchorX >= x0 - 6.0f * dpi && wi.anchorX <= x1 + 6.0f * dpi) {
                DetachWindowIcicle(wi, vx, vy, 0.45f);
            }
        }
    };

    for (size_t ai = 0; ai < m_ledges.size(); ++ai) {
        auto& A = m_ledges[ai];
        if (A.kind != SurfaceKind::WindowTop || !A.hasPrevPos || A.teleportedThisFrame || A.visibleSpans.empty()) {
            continue;
        }

        const float moveDx = 0.5f * ((A.fullX0 - A.prevFullX0) + (A.fullX1 - A.prevFullX1));
        const float moveDy = A.y - A.prevY;
        const float bottomMoveDy = A.bottomY - A.prevBottomY;

        const bool movedUp = (moveDy <= -0.5f);
        const bool movedHoriz = (std::abs(moveDx) >= 0.5f);
        const bool bottomMovedDown = (bottomMoveDy >= 0.5f);
        if (!movedUp && !movedHoriz && !bottomMovedDown) continue;

        const float winInset = (A.kind == SurfaceKind::WindowTop) ? (6.0f * dpi) : 0.0f;
        const float aLeft = A.fullX0 - winInset;
        const float aRight = A.fullX1 + winInset;
        const float aPrevLeft = A.prevFullX0 - winInset;
        const float aPrevRight = A.prevFullX1 + winInset;

        float totalScoopedOnA = 0.0f;

        for (size_t bi = 0; bi < m_ledges.size(); ++bi) {
            if (bi == ai) continue;
            auto& B = m_ledges[bi];
            if (B.heights.empty() || B.prevVisibleSpans.empty()) continue;
            if (B.hwnd != nullptr && A.hwnd != nullptr && B.hwnd == A.hwnd) continue;
            if (B.zOrder <= A.zOrder) continue;

            const int bn = static_cast<int>(B.heights.size());

            if (movedUp &&
                A.prevY >= B.y - B.maxSnowHeight - 6.0f * dpi &&
                A.y <= B.y + 5.5f * dpi) {
                const float ov0 = std::max(aLeft, B.fullX0);
                const float ov1 = std::min(aRight, B.fullX1);
                if (ov1 > ov0 + 2.0f * dpi) {
                    int c0 = std::clamp(static_cast<int>(std::floor((ov0 - B.fullX0) / B.cellWidth)), 0, bn - 1);
                    int c1 = std::clamp(static_cast<int>(std::ceil((ov1 - B.fullX0) / B.cellWidth)), 0, bn - 1);

                    float scoopedFromB = 0.0f;
                    int puffCount = 0;
                    for (int ci = c0; ci <= c1; ++ci) {
                        float bh = B.heights[static_cast<size_t>(ci)];
                        if (bh < 0.35f * dpi) continue;
                        float wx = B.fullX0 + (static_cast<float>(ci) + 0.5f) * B.cellWidth;
                        if (!IsXInSpans(B.prevVisibleSpans, wx)) continue;

                        float dstX = std::clamp(wx, A.fullX0 + 2.0f * dpi, A.fullX1 - 2.0f * dpi);
                        if (!IsXInSpans(A.visibleSpans, dstX)) continue;

                        B.heights[static_cast<size_t>(ci)] = 0.0f;
                        scoopedFromB += bh;

                        float overflow = transferSnowCell(A, dstX, bh * 0.88f, 1.58f);
                        bool shouldPuff = (puffCount < 16) && (overflow > 0.5f * dpi || RandFloat(0.0f, 1.0f) < 0.34f);
                        if (shouldPuff) {
                            bool isMist = (overflow < 1.2f * dpi) && (RandFloat(0.0f, 1.0f) < 0.62f);
                            SpawnDebris(
                                wx + RandFloat(-4.0f, 4.0f) * dpi,
                                A.y + A.liftY - bh * RandFloat(0.35f, 1.10f),
                                A.smoothWinVx * 0.40f + RandFloat(-75.0f, 75.0f) * dpi,
                                std::min(A.smoothWinVy * 0.35f, -15.0f * dpi) - RandFloat(28.0f, 95.0f) * dpi,
                                isMist ? RandFloat(5.2f, 10.2f) * dpi : std::clamp(bh * 0.42f + 2.2f * dpi, 2.8f * dpi, 6.4f * dpi),
                                isMist ? RandFloat(0.40f, 0.86f) : RandFloat(0.55f, 1.15f),
                                0.0f,
                                isMist ? RandFloat(0.74f, 0.97f) : RandFloat(0.24f, 0.52f)
                            );
                            ++puffCount;
                        }
                    }

                    if (scoopedFromB > 3.0f * dpi) {
                        totalScoopedOnA += scoopedFromB;
                        detachIciclesInXRange(B.id, ov0, ov1, A.smoothWinVx * 0.35f, 24.0f * dpi);
                    }
                }
            }

            if (movedHoriz &&
                A.y <= B.y + 8.0f * dpi &&
                A.bottomY >= B.y - B.maxSnowHeight - 2.0f * dpi) {
                const bool movingRight = (moveDx > 0.0f);
                const float strip0 = movingRight ? std::max(aPrevRight - 2.0f * dpi, aLeft) : aLeft;
                const float strip1 = movingRight ? aRight : std::min(aPrevLeft + 2.0f * dpi, aRight);
                const float ov0 = std::max(strip0, B.fullX0);
                const float ov1 = std::min(strip1, B.fullX1);

                if (ov1 > ov0 + 0.5f * dpi) {
                    int c0 = std::clamp(static_cast<int>(std::floor((ov0 - B.fullX0) / B.cellWidth)), 0, bn - 1);
                    int c1 = std::clamp(static_cast<int>(std::ceil((ov1 - B.fullX0) / B.cellWidth)), 0, bn - 1);

                    const bool topLevelScoop = (A.y >= B.y - B.maxSnowHeight - 10.0f * dpi);

                    if (topLevelScoop) {
                        float scoopedSide = 0.0f;
                        int puffCount = 0;
                        const float inwardShift = movingRight ? (-10.0f * dpi) : (10.0f * dpi);

                        for (int ci = c0; ci <= c1; ++ci) {
                            float bh = B.heights[static_cast<size_t>(ci)];
                            if (bh < 0.35f * dpi) continue;
                            float wx = B.fullX0 + (static_cast<float>(ci) + 0.5f) * B.cellWidth;
                            if (!IsXInSpans(B.prevVisibleSpans, wx)) continue;

                            B.heights[static_cast<size_t>(ci)] = 0.0f;
                            scoopedSide += bh;

                            float dstX = std::clamp(wx + inwardShift, A.fullX0 + 4.0f * dpi, A.fullX1 - 4.0f * dpi);
                            transferSnowCell(A, dstX, bh * 0.82f, 1.58f);

                            if (puffCount < 10 && RandFloat(0.0f, 1.0f) < 0.55f) {
                                bool isMist = (RandFloat(0.0f, 1.0f) < 0.60f);
                                SpawnDebris(
                                    wx,
                                    A.y + A.liftY - bh * RandFloat(0.3f, 0.9f),
                                    A.smoothWinVx * 0.35f + (movingRight ? -1.0f : 1.0f) * RandFloat(20.0f, 80.0f) * dpi,
                                    -RandFloat(25.0f, 85.0f) * dpi,
                                    isMist ? RandFloat(5.0f, 9.6f) * dpi : RandFloat(2.8f, 5.6f) * dpi,
                                    isMist ? RandFloat(0.38f, 0.80f) : RandFloat(0.55f, 1.12f),
                                    0.0f,
                                    isMist ? RandFloat(0.74f, 0.97f) : RandFloat(0.24f, 0.52f)
                                );
                                ++puffCount;
                            }
                        }

                        if (scoopedSide > 2.5f * dpi) {
                            totalScoopedOnA += scoopedSide;
                            detachIciclesInXRange(B.id, ov0, ov1, A.smoothWinVx * 0.4f, 22.0f * dpi);
                        }
                    } else {
                        float plowedMass = 0.0f;
                        for (int ci = c0; ci <= c1; ++ci) {
                            float bh = B.heights[static_cast<size_t>(ci)];
                            if (bh < 0.35f * dpi) continue;
                            float wx = B.fullX0 + (static_cast<float>(ci) + 0.5f) * B.cellWidth;
                            if (!IsXInSpans(B.prevVisibleSpans, wx)) continue;

                            B.heights[static_cast<size_t>(ci)] = 0.0f;
                            plowedMass += bh;
                        }

                        if (plowedMass > 1.2f * dpi) {
                            const float pushDir = movingRight ? 1.0f : -1.0f;
                            const float leadX = movingRight ? aRight : aLeft;
                            const float bermX = leadX + pushDir * (7.0f * dpi);

                            if (bermX >= B.fullX0 + 2.0f * dpi && bermX <= B.fullX1 - 2.0f * dpi &&
                                IsXInSpans(B.visibleSpans, bermX)) {
                                float overflow = transferSnowCell(B, bermX, plowedMass * 0.72f, 1.50f);
                                if (overflow > 2.5f * dpi) {
                                    SpawnDebris(
                                        bermX,
                                        B.y - B.maxSnowHeight * 0.85f,
                                        A.smoothWinVx * 0.55f + pushDir * RandFloat(35.0f, 105.0f) * dpi,
                                        -RandFloat(40.0f, 110.0f) * dpi,
                                        std::clamp(overflow * 0.5f + 3.0f * dpi, 3.2f * dpi, 7.2f * dpi),
                                        RandFloat(0.60f, 1.20f),
                                        0.0f,
                                        RandFloat(0.24f, 0.50f)
                                    );
                                }
                            } else {
                                SpawnEdgeSpillChunk(
                                    B, !movingRight,
                                    std::min(plowedMass * 0.75f, B.maxSnowHeight * 1.15f),
                                    B.y + B.liftY,
                                    A.smoothWinVx * 0.65f,
                                    -RandFloat(22.0f, 65.0f) * dpi
                                );
                            }

                            int sprays = std::clamp(static_cast<int>(plowedMass / (5.0f * dpi)) + 1, 1, 6);
                            for (int s = 0; s < sprays; ++s) {
                                bool isMist = (s % 2 == 0);
                                SpawnDebris(
                                    leadX + pushDir * RandFloat(1.0f, 8.0f) * dpi,
                                    B.y - RandFloat(2.0f, 14.0f) * dpi,
                                    A.smoothWinVx * 0.45f + pushDir * RandFloat(28.0f, 110.0f) * dpi,
                                    -RandFloat(28.0f, 95.0f) * dpi,
                                    isMist ? RandFloat(5.0f, 9.5f) * dpi : RandFloat(2.6f, 5.4f) * dpi,
                                    isMist ? RandFloat(0.38f, 0.82f) : RandFloat(0.55f, 1.15f),
                                    0.0f,
                                    isMist ? RandFloat(0.74f, 0.97f) : RandFloat(0.24f, 0.52f)
                                );
                            }

                            detachIciclesInXRange(B.id, ov0, ov1, A.smoothWinVx * 0.5f, 25.0f * dpi);
                            if (plowedMass > 8.0f * dpi) {
                                EmitSound(SoundEventKind::SnowBrush, 1.0f, Clamp01(plowedMass / (55.0f * dpi)));
                            }
                        }
                    }
                }
            }

            if (bottomMovedDown &&
                A.prevBottomY <= B.y + 4.0f * dpi &&
                A.bottomY >= B.y - B.maxSnowHeight - 2.0f * dpi) {
                const float ov0 = std::max(aLeft, B.fullX0);
                const float ov1 = std::min(aRight, B.fullX1);
                if (ov1 > ov0 + 2.0f * dpi) {
                    int c0 = std::clamp(static_cast<int>(std::floor((ov0 - B.fullX0) / B.cellWidth)), 0, bn - 1);
                    int c1 = std::clamp(static_cast<int>(std::ceil((ov1 - B.fullX0) / B.cellWidth)), 0, bn - 1);

                    float crushedMass = 0.0f;
                    int puffCount = 0;
                    const float ovMid = 0.5f * (ov0 + ov1);

                    for (int ci = c0; ci <= c1; ++ci) {
                        float bh = B.heights[static_cast<size_t>(ci)];
                        if (bh < 0.4f * dpi) continue;
                        float wx = B.fullX0 + (static_cast<float>(ci) + 0.5f) * B.cellWidth;
                        if (!IsXInSpans(B.prevVisibleSpans, wx)) continue;

                        B.heights[static_cast<size_t>(ci)] = 0.0f;
                        crushedMass += bh;

                        float sideDir = (wx < ovMid) ? -1.0f : 1.0f;
                        float sideX = (sideDir < 0.0f) ? (aLeft - 6.0f * dpi) : (aRight + 6.0f * dpi);
                        if (sideX >= B.fullX0 && sideX <= B.fullX1 && IsXInSpans(B.visibleSpans, sideX)) {
                            transferSnowCell(B, sideX, bh * 0.25f, 1.40f);
                        }

                        if (puffCount < 14 && RandFloat(0.0f, 1.0f) < 0.42f) {
                            bool isMist = (RandFloat(0.0f, 1.0f) < 0.58f);
                            SpawnDebris(
                                wx,
                                B.y - bh * RandFloat(0.2f, 0.7f),
                                sideDir * RandFloat(48.0f, 155.0f) * dpi + A.smoothWinVx * 0.25f,
                                RandFloat(-25.0f, 45.0f) * dpi,
                                isMist ? RandFloat(5.2f, 9.8f) * dpi : RandFloat(2.8f, 5.8f) * dpi,
                                isMist ? RandFloat(0.38f, 0.80f) : RandFloat(0.55f, 1.12f),
                                0.0f,
                                isMist ? RandFloat(0.74f, 0.97f) : RandFloat(0.24f, 0.52f)
                            );
                            ++puffCount;
                        }
                    }

                    if (crushedMass > 4.0f * dpi) {
                        detachIciclesInXRange(B.id, ov0, ov1, A.smoothWinVx * 0.3f, 35.0f * dpi);
                        EmitSound(SoundEventKind::SnowBrush, 1.0f, Clamp01(crushedMass / (65.0f * dpi)));
                    }
                }
            }
        }

        if (totalScoopedOnA > 4.0f * dpi) {
            A.squashVel -= std::min(2.2f, totalScoopedOnA / (75.0f * dpi));
            EmitSound(SoundEventKind::SnowBrush, 1.0f, Clamp01(totalScoopedOnA / (65.0f * dpi)));
        }
    }
}

void MonitorScene::DepositSnowOnLedge(LedgeState& ledge, float x, float amount, float radiusPx, float capMultiplier) {
    if (ledge.heights.empty() || amount <= 0.0f) return;

    const float dpi = m_dpiScale;
    const float relX = x - ledge.fullX0;
    const float exactIdx = relX / ledge.cellWidth;
    const int centerIdx = static_cast<int>(std::lround(exactIdx));
    const int spanCells = std::clamp(static_cast<int>(std::ceil((radiusPx * 1.45f) / ledge.cellWidth)), 1, 5);
    const int n = static_cast<int>(ledge.heights.size());

    for (int offset = -spanCells; offset <= spanCells; ++offset) {
        int ci = centerIdx + offset;
        if (ci < 0 || ci >= n) continue;

        float nodeX = std::clamp(ledge.fullX0 + static_cast<float>(ci) * ledge.cellWidth, ledge.fullX0, ledge.fullX1);
        if (!IsXInSpans(ledge.visibleSpans, nodeX)) continue;

        float norm = (static_cast<float>(ci) - exactIdx) / (static_cast<float>(spanCells) + 0.5f);
        float weight = std::exp(-norm * norm * 2.4f);
        float localProfileX = ledge.profileOffset + static_cast<float>(ci) * ledge.cellWidth;
        float maxLocal = ledge.maxSnowHeight * OrganicDriftCeiling(localProfileX, dpi, ledge.seed) * capMultiplier;

        float& h = ledge.heights[static_cast<size_t>(ci)];
        h = std::min(maxLocal, h + amount * weight);
    }
}

void MonitorScene::RelaxLedges(float dt, float macroWindX, const AppConfig& cfg) {
    const float dpi = m_dpiScale;
    const float maxDiff = 1.65f * dpi;
    const float hiddenDecay = std::exp(-0.55f * dt);
    const float windNorm = std::clamp(macroWindX / std::max(260.0f * dpi, 1.0f), -1.0f, 1.0f);
    const float windStrengthAbs = std::abs(windNorm);

    if (cfg.showSnow && (windStrengthAbs > 0.45f || m_weatherGust > 0.65f) && !m_ledges.empty()) {
        float emitRate = (cfg.snowStyle == SnowStyle::Snowstorm ? 5.2f : 3.4f) * std::max(windStrengthAbs - 0.35f, m_weatherGust * 0.45f);
        m_spindriftAccum += emitRate * dt;
        while (m_spindriftAccum >= 1.0f) {
            m_spindriftAccum -= 1.0f;
            const auto& ledge = m_ledges[static_cast<size_t>(RandFloat(0.0f, static_cast<float>(m_ledges.size()) - 0.001f))];
            if (ledge.heights.size() > 4 && !ledge.visibleSpans.empty()) {
                size_t ci = static_cast<size_t>(RandFloat(1.0f, static_cast<float>(ledge.heights.size() - 2)));
                float h = ledge.heights[ci];
                if (h > 5.0f * dpi) {
                    float cx = ledge.fullX0 + (static_cast<float>(ci) + 0.5f) * ledge.cellWidth;
                    if (IsXInSpans(ledge.visibleSpans, cx)) {
                        SpawnDebris(
                            cx,
                            ledge.y + ledge.liftY - h - 1.5f * dpi,
                            macroWindX * RandFloat(0.65f, 1.10f) + RandFloat(-22.0f, 22.0f) * dpi,
                            -RandFloat(10.0f, 38.0f) * dpi,
                            RandFloat(4.5f, 8.8f) * dpi,
                            RandFloat(0.45f, 0.90f),
                            0.0f,
                            RandFloat(0.84f, 1.00f)
                        );
                    }
                }
            }
        }
    }

    for (auto& ledge : m_ledges) {
        const size_t n = ledge.heights.size();
        if (n < 2) continue;

        for (size_t i = 0; i < n; ++i) {
            float nodeX = std::clamp(ledge.fullX0 + static_cast<float>(i) * ledge.cellWidth, ledge.fullX0, ledge.fullX1);
            if (!IsXInSpans(ledge.visibleSpans, nodeX)) {
                ledge.heights[i] *= hiddenDecay;
            }
        }

        const float windBias = windNorm * 0.24f * dpi;
        for (int pass = 0; pass < 2; ++pass) {
            if (pass == 0) {
                for (size_t i = 0; i + 1 < n; ++i) {
                    float diff = ledge.heights[i] - ledge.heights[i + 1];
                    float effRight = maxDiff - windBias;
                    float effLeft  = maxDiff + windBias;
                    if (diff > effRight) {
                        float move = (diff - effRight) * 0.30f;
                        ledge.heights[i] -= move;
                        ledge.heights[i + 1] += move;
                    } else if (diff < -effLeft) {
                        float move = (-diff - effLeft) * 0.30f;
                        ledge.heights[i] += move;
                        ledge.heights[i + 1] -= move;
                    }
                }
            } else {
                for (size_t i = n - 1; i > 0; --i) {
                    float diff = ledge.heights[i] - ledge.heights[i - 1];
                    float effLeft  = maxDiff + windBias;
                    float effRight = maxDiff - windBias;
                    if (diff > effLeft) {
                        float move = (diff - effLeft) * 0.30f;
                        ledge.heights[i] -= move;
                        ledge.heights[i - 1] += move;
                    } else if (diff < -effRight) {
                        float move = (-diff - effRight) * 0.30f;
                        ledge.heights[i] += move;
                        ledge.heights[i - 1] -= move;
                    }
                }
            }
        }

        float edgeDecay = std::exp(-2.8f * dt);
        ledge.heights[0] *= edgeDecay;
        ledge.heights[n - 1] *= edgeDecay;
    }
}

MonitorScene::AirFlowSample MonitorScene::SampleAirFlow(
    float x, float y,
    float totalTime,
    float macroWindX,
    float gustBurst,
    float turbAmp,
    float gustWaveSpeed
) const {
    const float dpi = m_dpiScale;
    const float invDpi = 1.0f / std::max(dpi, 0.5f);
    const float lx = x * invDpi;
    const float ly = y * invDpi;

    const float frontPhase = lx * 0.0042f - totalTime * gustWaveSpeed + ly * 0.0016f + m_monitorSeed * 1.7f;
    const float frontWave = 0.5f + 0.5f * std::sin(frontPhase);
    const float localGust = frontWave * frontWave * (0.50f + 0.50f * gustBurst);

    constexpr float k1 = 0.0076f;
    constexpr float k2 = 0.0185f;
    constexpr float k3 = 0.0360f;

    const float ax1 = lx * k1 - totalTime * 0.38f + m_monitorSeed * 2.3f;
    const float ay1 = ly * k1 + totalTime * 0.27f + m_monitorSeed * 1.1f;
    const float sAx1 = std::sin(ax1), cAx1 = std::cos(ax1);
    const float sAy1 = std::sin(ay1), cAy1 = std::cos(ay1);

    const float ax2 = lx * k2 + totalTime * 0.72f + m_monitorSeed * 5.7f;
    const float ay2 = ly * k2 - totalTime * 0.54f + m_monitorSeed * 3.9f;
    const float sAx2 = std::sin(ax2), cAx2 = std::cos(ax2);
    const float sAy2 = std::sin(ay2), cAy2 = std::cos(ay2);

    const float ax3 = lx * k3 - totalTime * 1.18f + m_monitorSeed * 8.1f;
    const float ay3 = ly * k3 + totalTime * 0.94f + m_monitorSeed * 4.4f;
    const float sAx3 = std::sin(ax3), cAx3 = std::cos(ax3);
    const float sAy3 = std::sin(ay3), cAy3 = std::cos(ay3);

    const float amp1 = turbAmp * 0.62f;
    const float amp2 = turbAmp * 0.34f;
    const float amp3 = turbAmp * 0.16f;

    float uTot = (-amp1 * sAx1 * sAy1 + amp2 * sAx2 * cAy2 - amp3 * sAx3 * sAy3) * dpi;
    float vTot = (-amp1 * cAx1 * cAy1 - amp2 * cAx2 * sAy2 - amp3 * cAx3 * cAy3) * dpi;
    float curl = (sAx1 * cAy1) * 0.70f + (sAx2 * sAy2) * 1.05f + (sAx3 * cAy3) * 0.85f;

    for (const auto& ed : m_ambientEddies) {
        const float rx = x - ed.x;
        const float ry = y - ed.y;
        const float rSq = rx * rx + ry * ry;
        if (rSq >= ed.radius * ed.radius || rSq < 4.0f) continue;

        const float dist = std::sqrt(rSq);
        const float rCore = ed.radius * 0.36f;
        const float prof = (dist / (rSq + rCore * rCore)) * rCore * 1.65f * (1.0f - dist / ed.radius);
        const float pulse = 0.65f + 0.35f * std::sin(totalTime * 0.65f + ed.phase);
        uTot += (-ry / dist) * ed.swirl * prof * pulse;
        vTot += ( rx / dist) * ed.swirl * prof * pulse * 0.72f;
        curl += (ed.swirl >= 0.0f ? 1.0f : -1.0f) * prof * 1.4f;
    }

    AirFlowSample out{};
    out.vx = macroWindX * (0.60f + 0.78f * localGust) + uTot;
    out.vy = vTot;
    out.curl = curl;
    out.gust = localGust;
    return out;
}

void MonitorScene::UpdateCursorWakes(float dt, float macroWindX, const CursorState& cursor, bool interactive) {
    const float dpi = m_dpiScale;
    constexpr size_t kMaxWakes = 6;

    for (size_t i = 0; i < m_wakes.size();) {
        auto& w = m_wakes[i];
        w.age += dt;
        if (w.age >= w.maxAge) {
            m_wakes[i] = m_wakes.back();
            m_wakes.pop_back();
            continue;
        }
        w.x += macroWindX * 0.14f * dt;
        w.radius += 18.0f * dpi * dt;
        ++i;
    }

    if (!interactive || !cursor.valid || !cursor.hasPrev) {
        m_wakeDistAccum = 0.0f;
        return;
    }

    const float dx = cursor.localX - cursor.prevLocalX;
    const float dy = cursor.localY - cursor.prevLocalY;
    const float segLen = std::hypot(dx, dy);
    if (segLen > 520.0f * dpi) {
        m_wakeDistAccum = 0.0f;
        return;
    }

    const float speed = (dt > 1e-4f) ? (segLen / dt) : 0.0f;
    if (speed < 180.0f * dpi || segLen < 1.5f * dpi) {
        m_wakeDistAccum *= std::exp(-5.0f * dt);
        return;
    }

    m_wakeDistAccum += segLen;
    const float spawnSpacing = 44.0f * dpi;
    if (m_wakeDistAccum >= spawnSpacing) {
        m_wakeDistAccum = std::fmod(m_wakeDistAccum, spawnSpacing);

        const float invLen = 1.0f / std::max(segLen, 1e-4f);
        const float dirX = dx * invLen;
        const float dirY = dy * invLen;
        const float perpX = -dirY;
        const float perpY =  dirX;

        m_wakeSpinSign = -m_wakeSpinSign;
        const float strengthNorm = (speed - 180.0f * dpi) / (speed + 360.0f * dpi);

        WakeVortex v{};
        v.x = cursor.localX - dirX * (12.0f * dpi) + perpX * (m_wakeSpinSign * 12.0f * dpi);
        v.y = cursor.localY - dirY * (12.0f * dpi) + perpY * (m_wakeSpinSign * 12.0f * dpi);
        v.vx = 0.0f;
        v.vy = 0.0f;
        v.radius = (48.0f + 22.0f * strengthNorm) * dpi;
        v.swirl = m_wakeSpinSign * (135.0f + 85.0f * strengthNorm) * dpi;
        v.age = 0.0f;
        v.maxAge = 0.38f + 0.14f * strengthNorm;

        if (m_wakes.size() < kMaxWakes) {
            m_wakes.push_back(v);
        } else {
            size_t oldest = 0;
            float bestRatio = -1.0f;
            for (size_t i = 0; i < m_wakes.size(); ++i) {
                float ratio = m_wakes[i].age / std::max(m_wakes[i].maxAge, 0.01f);
                if (ratio > bestRatio) {
                    bestRatio = ratio;
                    oldest = i;
                }
            }
            m_wakes[oldest] = v;
        }
    }
}

void MonitorScene::BrushSnowWithCursor(const CursorState& cursor, float dt) {
    if (!cursor.valid || !cursor.hasPrev || m_ledges.empty()) return;

    const float dpi = m_dpiScale;
    const float ax = cursor.prevLocalX;
    const float ay = cursor.prevLocalY;
    const float bx = cursor.localX;
    const float by = cursor.localY;

    const float segLen = std::hypot(bx - ax, by - ay);
    if (segLen < 0.4f * dpi) return;

    const float speed = (dt > 1e-4f) ? (segLen / dt) : 0.0f;
    const float brushR = (22.0f + std::clamp(speed / (40.0f * dpi), 0.0f, 28.0f)) * dpi;
    const float minCursorX = std::min(ax, bx) - brushR;
    const float maxCursorX = std::max(ax, bx) + brushR;
    const float minCursorY = std::min(ay, by) - brushR;
    const float maxCursorY = std::max(ay, by) + brushR;

    const int pushDir = (cursor.velX >= 0.0f) ? 1 : -1;
    float totalRemoved = 0.0f;

    for (auto& ledge : m_ledges) {
        if (ledge.heights.empty()) continue;

        if (cursor.leftDown && ledge.dragGraceTimer > 0.0f && cursor.localY >= ledge.y - 6.0f * dpi) {
            continue;
        }

        const float visualBaseY = ledge.y + ledge.liftY;
        const float cursorLowestY = std::min(ay, by);
        const float cursorHighestY = std::max(ay, by);
        if (cursorHighestY < visualBaseY - ledge.maxSnowHeight - 16.0f * dpi ||
            cursorLowestY > visualBaseY + 9.0f * dpi) {
            continue;
        }
        if (maxCursorY < visualBaseY - ledge.maxSnowHeight - 6.0f * dpi ||
            minCursorY > visualBaseY + 10.0f * dpi) {
            continue;
        }
        if (maxCursorX < ledge.fullX0 || minCursorX > ledge.fullX1) {
            continue;
        }

        const int n = static_cast<int>(ledge.heights.size());
        const float wipePower = std::clamp(0.32f + speed / (480.0f * dpi), 0.32f, 0.98f);

        for (const auto& span : ledge.visibleSpans) {
            float ov0 = std::max(span.x0, minCursorX);
            float ov1 = std::min(span.x1, maxCursorX);
            if (ov1 <= ov0) continue;

            int c0 = std::clamp(static_cast<int>(std::floor((ov0 - ledge.fullX0) / ledge.cellWidth)), 0, n - 1);
            int c1 = std::clamp(static_cast<int>(std::ceil((ov1 - ledge.fullX0) / ledge.cellWidth)), 0, n - 1);

            for (int ci = c0; ci <= c1; ++ci) {
                float& ch = ledge.heights[static_cast<size_t>(ci)];
                if (ch < 0.25f * dpi) continue;

                float cx = ledge.fullX0 + (static_cast<float>(ci) + 0.5f) * ledge.cellWidth;
                float midY = visualBaseY - ch * 0.5f;
                float topY = visualBaseY - ch;

                float dSq1 = PointToSegmentDistSq(cx, midY, ax, ay, bx, by);
                float dSq2 = PointToSegmentDistSq(cx, topY, ax, ay, bx, by);
                float d = std::sqrt(std::min(dSq1, dSq2));

                float falloff = Smoothstep(brushR, 0.0f, d);
                if (falloff <= 0.01f) continue;

                float removed = ch * falloff * wipePower;
                if (removed < 0.14f * dpi) continue;

                ch = std::max(0.0f, ch - removed);
                totalRemoved += removed;

                if (speed < 480.0f * dpi) {
                    int ni = ci + pushDir * 2;
                    if (ni >= 0 && ni < n) {
                        float ncx = ledge.fullX0 + (static_cast<float>(ni) + 0.5f) * ledge.cellWidth;
                        if (IsXInSpans(ledge.visibleSpans, ncx)) {
                            ledge.heights[static_cast<size_t>(ni)] = std::min(
                                ledge.maxSnowHeight * 1.12f,
                                ledge.heights[static_cast<size_t>(ni)] + removed * 0.16f
                            );
                        }
                    }
                }

                float spawnChance = std::clamp(removed / (2.4f * dpi), 0.22f, 1.0f);
                if (RandFloat(0.0f, 1.0f) < spawnChance) {
                    int count = (removed > 3.2f * dpi && speed > 300.0f * dpi) ? 2 : 1;
                    for (int k = 0; k < count; ++k) {
                        bool isMist = (k == 1) || (RandFloat(0.0f, 1.0f) < 0.58f);
                        float vx = std::clamp(cursor.velX * RandFloat(0.18f, 0.54f), -560.0f * dpi, 560.0f * dpi)
                                 + RandFloat(-90.0f, 90.0f) * dpi;
                        float vy = std::clamp(cursor.velY * RandFloat(0.12f, 0.36f), -320.0f * dpi, 160.0f * dpi)
                                 - RandFloat(32.0f, 155.0f) * dpi;
                        float radius = isMist
                            ? RandFloat(4.2f, 9.2f) * dpi
                            : std::clamp((2.4f + removed * 0.42f) * RandFloat(0.80f, 1.32f), 3.0f * dpi, 7.6f * dpi);
                        SpawnDebris(
                            cx + RandFloat(-4.0f, 4.0f) * dpi,
                            visualBaseY - ch - RandFloat(0.0f, removed * 0.95f),
                            vx, vy,
                            radius,
                            isMist ? RandFloat(0.42f, 0.92f) : RandFloat(0.58f, 1.30f),
                            0.0f,
                            isMist ? RandFloat(0.72f, 0.98f) : RandFloat(0.22f, 0.52f)
                        );
                    }
                }
            }
        }
    }

    if (totalRemoved > 5.0f * dpi) {
        EmitSound(SoundEventKind::SnowBrush, 1.0f, Clamp01(totalRemoved / (28.0f * dpi)));
    }
}

void MonitorScene::BuildSnowCapGPU(bool garlandEnabled) {
    m_snowCapsGPU.clear();
    const float dpi = m_dpiScale;
    const float invDpi = 1.0f / std::max(dpi, 0.5f);
    const float maxLightDist = 260.0f * dpi;

    for (const auto& ledge : m_ledges) {
        const int n = static_cast<int>(ledge.heights.size());
        if (n < 2) continue;

        const float overhang = (ledge.kind == SurfaceKind::UiElement) ? (2.5f * dpi) : (4.2f * dpi);
        const float visualBaseY = ledge.y + ledge.liftY;
        const float hoverAirborne = Clamp01((-ledge.liftY) / (3.2f * dpi));
        const float hVisualScale = std::max(0.65f, 1.0f + ledge.squash);
        const bool nearGarland = garlandEnabled && (visualBaseY < maxLightDist + 65.0f * dpi);

        for (const auto& span : ledge.visibleSpans) {
            if (span.x1 - span.x0 < 8.0f * dpi) continue;

            int cStart = std::clamp(
                static_cast<int>(std::floor((span.x0 - ledge.fullX0) / ledge.cellWidth)),
                0, n - 2
            );
            int cEnd = std::clamp(
                static_cast<int>(std::ceil((span.x1 - ledge.fullX0) / ledge.cellWidth)),
                cStart + 1, n - 1
            );

            auto sampleHeight = [&](int idx) -> float {
                if (idx < cStart || idx > cEnd) return 0.0f;
                float h = ledge.heights[static_cast<size_t>(idx)] * hVisualScale;
                if (idx == cStart || idx == cEnd) return h * 0.25f;
                if (idx == cStart + 1 || idx == cEnd - 1) return h * 0.72f;
                return h;
            };

            for (int ci = cStart; ci < cEnd; ++ci) {
                if (m_snowCapsGPU.size() >= kMaxSnowCapSegments) return;

                float hPrev = sampleHeight(ci - 1);
                float h0 = sampleHeight(ci);
                float h1 = sampleHeight(ci + 1);
                float hNext = sampleHeight(ci + 2);

                if (h0 < 0.12f * dpi && h1 < 0.12f * dpi && hPrev < 0.20f * dpi && hNext < 0.20f * dpi) {
                    continue;
                }

                float sx0 = ledge.fullX0 + static_cast<float>(ci) * ledge.cellWidth;
                float sx1 = sx0 + ledge.cellWidth;
                float clampedX0 = std::max(sx0, span.x0);
                float clampedX1 = std::min(sx1, span.x1);
                if (clampedX1 - clampedX0 < 0.5f) continue;

                float fadeDist = 8.0f * dpi;
                float f0 = Smoothstep(span.x0, span.x0 + fadeDist, clampedX0)
                         * Smoothstep(span.x1, span.x1 - fadeDist, clampedX0);
                float f1 = Smoothstep(span.x0, span.x0 + fadeDist, clampedX1)
                         * Smoothstep(span.x1, span.x1 - fadeDist, clampedX1);

                float lr = 0.0f, lg = 0.0f, lb = 0.0f, lamt = 0.0f;
                if (nearGarland) {
                    SampleGarlandLight((clampedX0 + clampedX1) * 0.5f, visualBaseY - h0 * 0.5f, maxLightDist, true, lr, lg, lb, lamt);
                }

                SnowCapSegment seg{};
                seg.x0 = clampedX0;
                seg.x1 = clampedX1;
                seg.baseY0 = visualBaseY;
                seg.baseY1 = visualBaseY;
                seg.hPrev = hPrev;
                seg.h0 = h0;
                seg.h1 = h1;
                seg.hNext = hNext;
                seg.seed = ledge.seed;
                seg.edgeFade0 = std::max(f0, 0.08f);
                seg.edgeFade1 = std::max(f1, 0.08f);
                seg.alpha = 1.0f;
                seg.lightR = lr * lamt;
                seg.lightG = lg * lamt;
                seg.lightB = lb * lamt;
                seg.localX0 = (ledge.profileOffset + (clampedX0 - ledge.fullX0)) * invDpi;
                seg.overhang = overhang;
                seg.shearX = ledge.shearX;
                seg.airborne = hoverAirborne;
                seg.crumble = 0.0f;
                m_snowCapsGPU.push_back(seg);
            }
        }
    }

    for (const auto& slab : m_fallingSlabs) {
        const int m = static_cast<int>(slab.heights.size());
        if (m < 2) continue;

        const float lifeT = Clamp01(slab.age / std::max(slab.maxAge, 0.05f));
        const float alpha = (1.0f - Smoothstep(0.66f, 1.0f, slab.crumble))
                          * (1.0f - Smoothstep(0.74f, 1.0f, lifeT));
        if (alpha <= 0.01f) continue;

        const float cosA = std::cos(slab.angle);
        const float sinA = std::sin(slab.angle);
        const float slabLen = static_cast<float>(m + 1) * slab.cellWidth;
        const float halfLen = slabLen * 0.5f;
        const float hScale = std::max(0.22f, 1.0f - 0.50f * slab.crumble);
        const float bowAmt = Clamp01(slab.vy / (560.0f * dpi)) * std::min(slabLen * 0.085f, 7.5f * dpi);
        const bool nearGarland = garlandEnabled && (slab.y < maxLightDist + 75.0f * dpi);

        auto sampleSlabH = [&](int idx) -> float {
            if (idx < 0 || idx >= m) return 0.0f;
            return slab.heights[static_cast<size_t>(idx)] * hScale;
        };

        for (int ci = -1; ci <= m - 1; ++ci) {
            if (m_snowCapsGPU.size() >= kMaxSnowCapSegments) return;

            float hPrev = sampleSlabH(ci - 1);
            float h0 = sampleSlabH(ci);
            float h1 = sampleSlabH(ci + 1);
            float hNext = sampleSlabH(ci + 2);

            if (h0 < 0.12f * dpi && h1 < 0.12f * dpi && hPrev < 0.20f * dpi && hNext < 0.20f * dpi) {
                continue;
            }

            float s0 = static_cast<float>(ci + 1) * slab.cellWidth - halfLen;
            float s1 = static_cast<float>(ci + 2) * slab.cellWidth - halfLen;
            float u0 = s0 / std::max(halfLen, 1.0f);
            float u1 = s1 / std::max(halfLen, 1.0f);

            float bow0 = u0 * u0 * bowAmt;
            float bow1 = u1 * u1 * bowAmt;
            float px0 = slab.x + s0 * cosA;
            float py0 = slab.y + s0 * sinA - bow0;
            float px1 = slab.x + s1 * cosA;
            float py1 = slab.y + s1 * sinA - bow1;

            float f0 = Smoothstep(-1.0f, -0.76f, u0) * Smoothstep(1.0f, 0.76f, u0);
            float f1 = Smoothstep(-1.0f, -0.76f, u1) * Smoothstep(1.0f, 0.76f, u1);

            float lr = 0.0f, lg = 0.0f, lb = 0.0f, lamt = 0.0f;
            if (nearGarland) {
                SampleGarlandLight((px0 + px1) * 0.5f, (py0 + py1) * 0.5f - h0 * 0.5f, maxLightDist, true, lr, lg, lb, lamt);
            }

            SnowCapSegment seg{};
            seg.x0 = px0;
            seg.x1 = px1;
            seg.baseY0 = py0;
            seg.baseY1 = py1;
            seg.hPrev = hPrev;
            seg.h0 = h0;
            seg.h1 = h1;
            seg.hNext = hNext;
            seg.seed = slab.seed;
            seg.edgeFade0 = std::max(f0, 0.06f);
            seg.edgeFade1 = std::max(f1, 0.06f);
            seg.alpha = alpha;
            seg.lightR = lr * lamt;
            seg.lightG = lg * lamt;
            seg.lightB = lb * lamt;
            seg.localX0 = slab.localXStart + static_cast<float>(ci) * (slab.cellWidth * invDpi);
            seg.overhang = slab.overhang * (1.0f - 0.35f * slab.crumble);
            seg.shearX = 0.0f;
            seg.airborne = 1.0f;
            seg.crumble = slab.crumble;
            m_snowCapsGPU.push_back(seg);
        }
    }
}

void MonitorScene::UpdateWindowIcicles(
    float dt,
    float totalTime,
    float macroWindX,
    const AppConfig& cfg,
    const CursorState& cursor
) {
    if (!cfg.showWindowIcicles || !cfg.showIcicles || !cfg.showWindowSnow) {
        m_winIcicles.clear();
        return;
    }

    const float dpi = m_dpiScale;
    const float w = static_cast<float>(m_width);
    const float h = static_cast<float>(m_height);
    const float maxLightDist = 220.0f * dpi;

    for (auto& ledge : m_ledges) {
        if (ledge.kind != SurfaceKind::WindowTop || ledge.heights.size() < 8) continue;
        if (ledge.y < 68.0f * dpi) continue;

        ledge.icicleSpawnTimer -= dt;
        if (ledge.icicleSpawnTimer > 0.0f) continue;
        ledge.icicleSpawnTimer = RandFloat(0.65f, 1.55f);

        if (m_winIcicles.size() >= kMaxWindowIcicles) break;

        int onThisLedge = 0;
        for (const auto& wi : m_winIcicles) {
            if (!wi.falling && wi.ledgeId == ledge.id) ++onThisLedge;
        }
        const int maxPerWindow = std::clamp(static_cast<int>((ledge.fullX1 - ledge.fullX0) / (58.0f * dpi)), 2, 10);
        if (onThisLedge >= maxPerWindow) continue;

        for (int attempt = 0; attempt < 4; ++attempt) {
            size_t ci = static_cast<size_t>(RandFloat(2.0f, static_cast<float>(ledge.heights.size() - 3)));
            if (ledge.heights[ci] < 4.2f * dpi) continue;
            float cx = ledge.fullX0 + (static_cast<float>(ci) + 0.5f) * ledge.cellWidth;
            if (!IsXInSpans(ledge.visibleSpans, cx)) continue;

            float offX = cx - ledge.fullX0;
            bool tooClose = false;
            for (const auto& wi : m_winIcicles) {
                if (!wi.falling && wi.ledgeId == ledge.id && std::abs(wi.offsetX - offX) < 16.0f * dpi) {
                    tooClose = true;
                    break;
                }
            }
            if (tooClose) continue;

            WindowIcicleSim wi{};
            wi.ledgeId = ledge.id;
            wi.offsetX = offX;
            wi.anchorX = cx;
            wi.anchorY = ledge.y + 1.8f * dpi;
            wi.baseWidth = RandFloat(5.6f, 9.2f) * dpi;
            wi.baseLength = RandFloat(16.0f, 34.0f) * dpi;
            wi.baseAngle = RandFloat(-0.04f, 0.04f);
            wi.seed = RandFloat(0.0f, 10.0f);
            wi.growth = 0.08f;
            m_winIcicles.push_back(wi);
            break;
        }
    }

    const bool mouseActive = cfg.mouseInteraction && cursor.valid && !cursor.overSettings;
    const float cursorSegLen = (mouseActive && cursor.hasPrev)
        ? std::hypot(cursor.localX - cursor.prevLocalX, cursor.localY - cursor.prevLocalY)
        : 0.0f;
    const float cursorSpeed = (cursorSegLen > 0.1f && dt > 1e-4f) ? (cursorSegLen / dt) : 0.0f;

    for (size_t i = 0; i < m_winIcicles.size();) {
        auto& wi = m_winIcicles[i];

        if (!wi.falling) {
            LedgeState* owner = nullptr;
            for (auto& l : m_ledges) {
                if (l.id == wi.ledgeId) { owner = &l; break; }
            }
            if (!owner || owner->heights.empty()) {
                DetachWindowIcicle(wi, 0.0f, 15.0f * dpi, 0.4f);
                ++i;
                continue;
            }

            wi.anchorX = owner->fullX0 + wi.offsetX;
            wi.anchorY = owner->y + 1.8f * dpi;

            int ci = std::clamp(
                static_cast<int>(std::floor(wi.offsetX / owner->cellWidth)),
                0, static_cast<int>(owner->heights.size()) - 1
            );
            const bool exposed = IsXInSpans(owner->visibleSpans, wi.anchorX);
            if (!exposed) {
                m_winIcicles.erase(m_winIcicles.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            if (owner->heights[static_cast<size_t>(ci)] < 1.8f * dpi) {
                DetachWindowIcicle(wi, cursor.velX * 0.25f, 22.0f * dpi, 0.35f);
                ++i;
                continue;
            }

            float snowFactor = Clamp01((owner->heights[static_cast<size_t>(ci)] - 2.0f * dpi) / (10.0f * dpi));
            if (wi.growth < 1.0f) {
                wi.growth = std::min(1.0f, wi.growth + dt * (0.09f + 0.08f * snowFactor));
            }

            const float curLen = wi.baseLength * wi.growth;
            const float curW = wi.baseWidth * (0.48f + 0.52f * wi.growth);
            const float ang = wi.baseAngle + wi.wobbleAngle;

            if (std::abs(macroWindX) > 75.0f * dpi) {
                wi.wobbleVel += std::sin(totalTime * 15.0f + wi.seed * 7.0f) * (macroWindX / (420.0f * dpi)) * dt * 6.0f;
            }
            if (std::abs(owner->smoothAccX) > 120.0f * dpi) {
                wi.wobbleVel += std::clamp(-owner->smoothAccX / (1400.0f * dpi), -3.5f, 3.5f) * dt * 15.0f;
            }

            if (mouseActive && wi.growth >= 0.30f) {
                if (cursor.leftClicked &&
                    std::abs(cursor.localX - wi.anchorX) <= std::max(curW * 1.1f, 11.0f * dpi) &&
                    cursor.localY >= wi.anchorY - 4.0f * dpi &&
                    cursor.localY <= wi.anchorY + curLen + 8.0f * dpi) {
                    float dir = (cursor.localX >= wi.anchorX) ? -1.0f : 1.0f;
                    DetachWindowIcicle(wi, dir * RandFloat(45.0f, 110.0f) * dpi, 32.0f * dpi, 0.5f);
                    ++i;
                    continue;
                }
                if (cursor.hasPrev && cursorSpeed >= 30.0f * dpi) {
                    float tipX = wi.anchorX + std::sin(ang) * curLen;
                    float tipY = wi.anchorY + std::cos(ang) * curLen;
                    float hitFrac = 0.5f;
                    float dist = SegmentToSegmentDist(
                        cursor.prevLocalX, cursor.prevLocalY,
                        cursor.localX, cursor.localY,
                        wi.anchorX, wi.anchorY, tipX, tipY, hitFrac
                    );
                    if (dist <= curW * 0.7f + 5.0f * dpi) {
                        if (cursorSpeed >= 210.0f * dpi) {
                            DetachWindowIcicle(wi, cursor.velX * 0.28f, cursor.velY * 0.16f, hitFrac);
                            ++i;
                            continue;
                        } else {
                            float push = std::clamp(cursor.velX / (140.0f * dpi), -4.0f, 4.0f);
                            wi.wobbleVel += push * (0.4f + 0.6f * hitFrac) * dt * 28.0f;
                            wi.crack = Clamp01(wi.crack + dt * 2.6f);
                            if (wi.crack >= 1.0f) {
                                DetachWindowIcicle(wi, cursor.velX * 0.32f, 28.0f * dpi, hitFrac);
                                ++i;
                                continue;
                            }
                        }
                    }
                }
            }

            float springAcc = -165.0f * wi.wobbleAngle - 8.2f * wi.wobbleVel;
            wi.wobbleVel += springAcc * dt;
            wi.wobbleAngle = std::clamp(wi.wobbleAngle + wi.wobbleVel * dt, -0.42f, 0.42f);
            if (wi.crack > 0.0f) wi.crack = std::max(0.0f, wi.crack - dt * 0.45f);

            if (curLen > 2.0f * dpi) {
                float lr = 0.0f, lg = 0.0f, lb = 0.0f, lamt = 0.0f;
                SampleGarlandLight(wi.anchorX, wi.anchorY, maxLightDist, cfg.showGarland, lr, lg, lb, lamt);

                IcicleInstance gpu{};
                gpu.x = wi.anchorX;
                gpu.y = wi.anchorY;
                gpu.width = curW;
                gpu.length = curLen;
                gpu.seed = wi.seed;
                gpu.shimmerPhase = wi.seed * 0.1f;
                gpu.angle = ang;
                gpu.pivotFrac = 0.0f;
                gpu.lightR = lr; gpu.lightG = lg; gpu.lightB = lb; gpu.lightAmt = lamt;
                gpu.light2R = lr; gpu.light2G = lg; gpu.light2B = lb; gpu.light2Amt = lamt * 0.7f;
                gpu.broken = 0.0f;
                gpu.crack = wi.crack;
                gpu.alpha = Smoothstep(0.0f, 0.25f, wi.growth) * 0.94f;
                gpu.waterRun = 0.0f;
                m_iciclesGPU.push_back(gpu);
            }
            ++i;
        } else {
            float prevLowestY = wi.fallY + std::abs(std::cos(wi.fallAngle)) * (wi.fallLength * 0.55f);
            wi.fallVy += 940.0f * dpi * dt;
            wi.fallX += wi.fallVx * dt;
            wi.fallY += wi.fallVy * dt;
            wi.fallAngle += wi.fallAngVel * dt;
            float lowestY = wi.fallY + std::abs(std::cos(wi.fallAngle)) * (wi.fallLength * 0.55f);

            bool shattered = false;
            for (auto& ledge : m_ledges) {
                if (ledge.id == wi.ledgeId) continue;
                if (wi.fallX < ledge.fullX0 || wi.fallX > ledge.fullX1) continue;
                if (lowestY >= ledge.y - 2.0f * dpi && prevLowestY <= ledge.y + 18.0f * dpi &&
                    IsXInSpans(ledge.visibleSpans, wi.fallX)) {
                    ShatterIcicle(wi.fallX, ledge.y, wi.fallVx, wi.fallWidth, wi.fallLength, &ledge);
                    shattered = true;
                    break;
                }
            }
            if (!shattered && lowestY >= h - 4.0f * dpi) {
                ShatterIcicle(wi.fallX, h - 4.0f * dpi, wi.fallVx, wi.fallWidth, wi.fallLength, nullptr);
                shattered = true;
            }
            if (!shattered && (wi.fallX < -80.0f * dpi || wi.fallX > w + 80.0f * dpi || wi.fallY > h + 90.0f * dpi)) {
                shattered = true;
            }

            if (shattered) {
                m_winIcicles.erase(m_winIcicles.begin() + static_cast<ptrdiff_t>(i));
                continue;
            } else {
                IcicleInstance gpu{};
                gpu.x = wi.fallX;
                gpu.y = wi.fallY;
                gpu.width = wi.fallWidth;
                gpu.length = wi.fallLength;
                gpu.seed = wi.seed;
                gpu.shimmerPhase = wi.seed * 0.1f;
                gpu.angle = wi.fallAngle;
                gpu.pivotFrac = 0.35f;
                gpu.broken = 1.0f;
                gpu.crack = 0.0f;
                gpu.alpha = 0.94f;
                gpu.waterRun = 0.0f;
                m_iciclesGPU.push_back(gpu);
                ++i;
            }
        }
    }
}

void MonitorScene::UpdateCornerFrost(float dt, const AppConfig& cfg, const CursorState& cursor) {
    if (!cfg.showCornerFrost) {
        m_cornerFrostGrowth = 0.0f;
        m_useWideFrostPatch = false;
        const bool anyCorner = m_frostMeltActive || m_cornerActive[0] || m_cornerActive[1] || m_cornerActive[2] || m_cornerActive[3];
        if (anyCorner) {
            std::fill(m_frostMeltGrid.begin(), m_frostMeltGrid.end(), 0.0f);
            std::fill(m_frostHeatGrid.begin(), m_frostHeatGrid.end(), 0.0f);
            for (bool& ca : m_cornerActive) ca = false;
            m_frostMeltActive = false;
        }
        m_cursorWarmth = 0.0f;
        m_hadLiveCursorHeat = false;
        return;
    }

    const size_t expectedCells = static_cast<size_t>(kCornerMeltAtlasW * kCornerMeltAtlasH);
    if (m_frostMeltGrid.size() != expectedCells || m_frostHeatGrid.size() != expectedCells) {
        m_frostMeltGrid.assign(expectedCells, 0.0f);
        m_frostHeatGrid.assign(expectedCells, 0.0f);
        for (bool& ca : m_cornerActive) ca = false;
        m_frostMeltActive = false;
    }
    const size_t quadCells = static_cast<size_t>(kCornerMeltGridW * kCornerMeltGridH);
    if (m_frostHeatScratch.size() != quadCells) {
        m_frostHeatScratch.assign(quadCells, 0.0f);
    }

    const float dpi = m_dpiScale;
    const float w = static_cast<float>(m_width);
    const float h = static_cast<float>(m_height);

    float targetGrowth = 0.72f;
    float growthRate = 0.22f;
    if (cfg.deepCornerFrost) {
        const float baseTarget = (cfg.snowDensity == SnowDensity::Blizzard) ? 1.72f
                               : (cfg.snowDensity == SnowDensity::Light)    ? 1.32f : 1.54f;
        targetGrowth = std::clamp(baseTarget + m_weatherGust * 0.14f, 0.0f, 1.82f);
        growthRate = (targetGrowth > m_cornerFrostGrowth) ? 0.026f : 0.045f;
    } else {
        const float baseTarget = (cfg.snowDensity == SnowDensity::Blizzard) ? 0.88f
                               : (cfg.snowDensity == SnowDensity::Light)    ? 0.56f : 0.72f;
        targetGrowth = Clamp01(baseTarget + m_weatherGust * 0.14f);
        growthRate = 0.22f;
    }
    m_cornerFrostGrowth += (targetGrowth - m_cornerFrostGrowth) * (1.0f - std::exp(-growthRate * dt));

    const float baseW = std::min(310.0f * dpi, w * 0.28f);
    const float baseH = std::min(230.0f * dpi, h * 0.28f);
    const float wideW = std::min(560.0f * dpi, w * 0.44f);
    const float wideH = std::min(410.0f * dpi, h * 0.44f);

    const bool wantWide = cfg.deepCornerFrost || (m_cornerFrostGrowth > 1.02f);
    if (wantWide != m_useWideFrostPatch) {
        const bool anyCorner = m_frostMeltActive || m_cornerActive[0] || m_cornerActive[1] || m_cornerActive[2] || m_cornerActive[3];
        if (anyCorner) {
            const float oldW = m_useWideFrostPatch ? wideW : baseW;
            const float oldH = m_useWideFrostPatch ? wideH : baseH;
            const float newW = wantWide ? wideW : baseW;
            const float newH = wantWide ? wideH : baseH;
            const float invW = 1.0f / static_cast<float>(kCornerMeltGridW - 1);
            const float invH = 1.0f / static_cast<float>(kCornerMeltGridH - 1);

            auto remapAtlas = [&](std::vector<float>& grid) {
                std::vector<float> remapped(expectedCells, 0.0f);
                for (int c = 0; c < 4; ++c) {
                    if (!m_cornerActive[c]) continue;
                    const int baseX = (c & 1) ? kCornerMeltGridW : 0;
                    const int baseY = (c & 2) ? kCornerMeltGridH : 0;
                    for (int gy = 0; gy < kCornerMeltGridH; ++gy) {
                        const float py = (static_cast<float>(gy) * invH) * newH;
                        const float oldV = py / std::max(oldH, 1.0f);
                        if (oldV > 1.0f) continue;
                        const float fy = oldV * static_cast<float>(kCornerMeltGridH - 1);
                        const int y0 = std::clamp(static_cast<int>(fy), 0, kCornerMeltGridH - 1);
                        const int y1 = std::min(y0 + 1, kCornerMeltGridH - 1);
                        const float ty = fy - static_cast<float>(y0);

                        for (int gx = 0; gx < kCornerMeltGridW; ++gx) {
                            const float px = (static_cast<float>(gx) * invW) * newW;
                            const float oldU = px / std::max(oldW, 1.0f);
                            if (oldU > 1.0f) continue;
                            const float fx = oldU * static_cast<float>(kCornerMeltGridW - 1);
                            const int x0 = std::clamp(static_cast<int>(fx), 0, kCornerMeltGridW - 1);
                            const int x1 = std::min(x0 + 1, kCornerMeltGridW - 1);
                            const float tx = fx - static_cast<float>(x0);

                            const float v00 = grid[static_cast<size_t>((baseY + y0) * kCornerMeltAtlasW + (baseX + x0))];
                            const float v10 = grid[static_cast<size_t>((baseY + y0) * kCornerMeltAtlasW + (baseX + x1))];
                            const float v01 = grid[static_cast<size_t>((baseY + y1) * kCornerMeltAtlasW + (baseX + x0))];
                            const float v11 = grid[static_cast<size_t>((baseY + y1) * kCornerMeltAtlasW + (baseX + x1))];
                            const float top = v00 + (v10 - v00) * tx;
                            const float bot = v01 + (v11 - v01) * tx;
                            remapped[static_cast<size_t>((baseY + gy) * kCornerMeltAtlasW + (baseX + gx))] = top + (bot - top) * ty;
                        }
                    }
                }
                grid.swap(remapped);
            };

            remapAtlas(m_frostMeltGrid);
            remapAtlas(m_frostHeatGrid);
        }
        m_useWideFrostPatch = wantWide;
    }

    const float frostW = m_useWideFrostPatch ? wideW : baseW;
    const float frostH = m_useWideFrostPatch ? wideH : baseH;
    const float baseRadius = 56.0f * dpi;
    const float maxRadius  = 78.0f * dpi;
    const float detectW = frostW + maxRadius + 16.0f * dpi;
    const float detectH = frostH + maxRadius + 16.0f * dpi;

    auto isInCornerZone = [&](float px, float py) -> bool {
        if (px < -maxRadius || px > w + maxRadius || py < -maxRadius || py > h + maxRadius) {
            return false;
        }
        const bool nearLeft  = (px <= detectW);
        const bool nearRight = (px >= w - detectW);
        const bool nearTop   = (py <= detectH);
        const bool nearBot   = (py >= h - detectH);
        return (nearLeft || nearRight) && (nearTop || nearBot);
    };

    const bool cursorInCorner = cfg.mouseInteraction && cursor.valid && isInCornerZone(cursor.localX, cursor.localY);

    if (cursorInCorner) {
        const float strokeDx = cursor.hasPrev ? (cursor.localX - cursor.prevLocalX) : 0.0f;
        const float strokeDy = cursor.hasPrev ? (cursor.localY - cursor.prevLocalY) : 0.0f;
        const float strokeLen = std::hypot(strokeDx, strokeDy);
        const bool isTeleport = (!cursor.hasPrev) || (strokeLen > 450.0f * dpi);

        if (isTeleport) {
            if (m_hadLiveCursorHeat) {
                m_cursorWarmth *= 0.25f;
            }
            m_cursorHeatRadius = baseRadius;
        }
        m_cursorWarmth += (1.0f - m_cursorWarmth) * (1.0f - std::exp(-6.0f * dt));

        const float cursorSpeed = std::hypot(cursor.velX, cursor.velY) / std::max(dpi, 0.5f);
        const float targetRadius = maxRadius - (maxRadius - baseRadius) * Smoothstep(40.0f, 320.0f, cursorSpeed);
        m_cursorHeatRadius += (targetRadius - m_cursorHeatRadius) * (1.0f - std::exp(-2.2f * dt));

        const float brushR = m_cursorHeatRadius;
        const float brushRSq = brushR * brushR;
        const float invBrushRSq = 1.0f / std::max(brushRSq, 1.0f);
        const bool useSegment = !isTeleport && strokeLen > 0.5f;
        const float ax = useSegment ? cursor.prevLocalX : cursor.localX;
        const float ay = useSegment ? cursor.prevLocalY : cursor.localY;
        const float bx = cursor.localX;
        const float by = cursor.localY;

        const float segMinX = std::min(ax, bx);
        const float segMaxX = std::max(ax, bx);
        const float segMinY = std::min(ay, by);
        const float segMaxY = std::max(ay, by);

        const int substeps = useSegment
            ? std::clamp(static_cast<int>(std::ceil(strokeLen / std::max(8.0f * dpi, 1.0f))), 1, 12)
            : 1;
        const float subDt = dt / static_cast<float>(substeps);
        const float heatInAlpha = 1.0f - std::exp(-16.0f * subDt);
        const float heatPeak = 1.26f * m_cursorWarmth;

        float subX[12];
        float subY[12];
        for (int s = 0; s < substeps; ++s) {
            const float frac = (static_cast<float>(s) + 0.5f) / static_cast<float>(substeps);
            subX[s] = ax + (bx - ax) * frac;
            subY[s] = ay + (by - ay) * frac;
        }

        const float invGridW = 1.0f / static_cast<float>(kCornerMeltGridW - 1);
        const float invGridH = 1.0f / static_cast<float>(kCornerMeltGridH - 1);

        if (m_cursorWarmth > 0.005f && frostW > 1.0f && frostH > 1.0f) {
            for (int c = 0; c < 4; ++c) {
                const bool isRight = (c & 1) != 0;
                const bool isBot   = (c & 2) != 0;
                const float cxMin = isRight ? (w - frostW) : 0.0f;
                const float cxMax = isRight ? w            : frostW;
                const float cyMin = isBot   ? (h - frostH) : 0.0f;
                const float cyMax = isBot   ? h            : frostH;

                if (segMaxX < cxMin - brushR || segMinX > cxMax + brushR ||
                    segMaxY < cyMin - brushR || segMinY > cyMax + brushR) {
                    continue;
                }

                const float uMin = isRight ? ((w - (segMaxX + brushR)) / frostW) : ((segMinX - brushR) / frostW);
                const float uMax = isRight ? ((w - (segMinX - brushR)) / frostW) : ((segMaxX + brushR) / frostW);
                const float vMin = isBot   ? ((h - (segMaxY + brushR)) / frostH) : ((segMinY - brushR) / frostH);
                const float vMax = isBot   ? ((h - (segMinY - brushR)) / frostH) : ((segMaxY + brushR) / frostH);

                const int gx0 = std::clamp(static_cast<int>(std::floor(uMin * static_cast<float>(kCornerMeltGridW - 1))), 0, kCornerMeltGridW - 1);
                const int gx1 = std::clamp(static_cast<int>(std::ceil (uMax * static_cast<float>(kCornerMeltGridW - 1))), 0, kCornerMeltGridW - 1);
                const int gy0 = std::clamp(static_cast<int>(std::floor(vMin * static_cast<float>(kCornerMeltGridH - 1))), 0, kCornerMeltGridH - 1);
                const int gy1 = std::clamp(static_cast<int>(std::ceil (vMax * static_cast<float>(kCornerMeltGridH - 1))), 0, kCornerMeltGridH - 1);

                const int baseX = isRight ? kCornerMeltGridW : 0;
                const int baseY = isBot   ? kCornerMeltGridH : 0;

                for (int gy = gy0; gy <= gy1; ++gy) {
                    const float v = static_cast<float>(gy) * invGridH;
                    const float wy = isBot ? (h - v * frostH) : (v * frostH);
                    float* heatRow = m_frostHeatGrid.data() + (baseY + gy) * kCornerMeltAtlasW + baseX;
                    for (int gx = gx0; gx <= gx1; ++gx) {
                        const float u = static_cast<float>(gx) * invGridW;
                        const float wx = isRight ? (w - u * frostW) : (u * frostW);

                        if (substeps == 1) {
                            const float dx = wx - bx;
                            const float dy = wy - by;
                            const float dSq = dx * dx + dy * dy;
                            if (dSq < brushRSq) {
                                const float q = 1.0f - dSq * invBrushRSq;
                                const float targetHeat = (q * q) * heatPeak;
                                float hVal = heatRow[gx];
                                if (targetHeat > hVal) {
                                    hVal += (targetHeat - hVal) * heatInAlpha;
                                    heatRow[gx] = hVal;
                                    if (hVal > 0.0005f) {
                                        m_cornerActive[c] = true;
                                    }
                                }
                            }
                        } else {
                            if (PointToSegmentDistSq(wx, wy, ax, ay, bx, by) >= brushRSq) {
                                continue;
                            }
                            float hVal = heatRow[gx];
                            bool updated = false;
                            for (int s = 0; s < substeps; ++s) {
                                const float dx = wx - subX[s];
                                const float dy = wy - subY[s];
                                const float dSq = dx * dx + dy * dy;
                                if (dSq < brushRSq) {
                                    const float q = 1.0f - dSq * invBrushRSq;
                                    const float targetHeat = (q * q) * heatPeak;
                                    if (targetHeat > hVal) {
                                        hVal += (targetHeat - hVal) * heatInAlpha;
                                        updated = true;
                                    }
                                }
                            }
                            if (updated) {
                                heatRow[gx] = hVal;
                                if (hVal > 0.0005f) {
                                    m_cornerActive[c] = true;
                                }
                            }
                        }
                    }
                }
            }
        }

        m_hadLiveCursorHeat = true;
    } else {
        m_hadLiveCursorHeat = false;
        m_cursorWarmth *= std::exp(-4.5f * dt);
        if (m_cursorWarmth < 0.001f) m_cursorWarmth = 0.0f;
        m_cursorHeatRadius += (baseRadius - m_cursorHeatRadius) * (1.0f - std::exp(-2.5f * dt));
    }

    const float diffRate = m_useWideFrostPatch ? 2.2f : 3.8f;
    const float diffCoeff = std::min(0.18f, diffRate * dt);
    const float heatDecayMul = std::exp(-1.45f * dt);
    const float thawAlpha = 1.0f - std::exp(-1.85f * dt);
    const float coolRate = cfg.deepCornerFrost ? 0.052f : 0.105f;

    bool anyMelt = false;
    for (int c = 0; c < 4; ++c) {
        if (!m_cornerActive[c]) continue;

        const int baseX = (c & 1) ? kCornerMeltGridW : 0;
        const int baseY = (c & 2) ? kCornerMeltGridH : 0;
        const float* heatBase = m_frostHeatGrid.data() + baseY * kCornerMeltAtlasW + baseX;

        for (int gy = 0; gy < kCornerMeltGridH; ++gy) {
            const float* rowC = heatBase + gy * kCornerMeltAtlasW;
            const float* rowU = (gy > 0) ? (rowC - kCornerMeltAtlasW) : rowC;
            const float* rowD = (gy + 1 < kCornerMeltGridH) ? (rowC + kCornerMeltAtlasW) : nullptr;
            float* dst = m_frostHeatScratch.data() + gy * kCornerMeltGridW;

            for (int gx = 0; gx < kCornerMeltGridW; ++gx) {
                const float center = rowC[gx];
                const float left   = (gx > 0) ? rowC[gx - 1] : center;
                const float right  = (gx + 1 < kCornerMeltGridW) ? rowC[gx + 1] : 0.0f;
                const float up     = rowU[gx];
                const float down   = rowD ? rowD[gx] : 0.0f;

                float nh = (center + diffCoeff * (left + right + up + down - 4.0f * center)) * heatDecayMul;
                if (nh < 0.0005f) nh = 0.0f;
                dst[gx] = nh;
            }
        }

        bool cornerHasAny = false;
        bool cornerHasMelt = false;
        for (int gy = 0; gy < kCornerMeltGridH; ++gy) {
            float* heatRow = m_frostHeatGrid.data() + (baseY + gy) * kCornerMeltAtlasW + baseX;
            float* meltRow = m_frostMeltGrid.data() + (baseY + gy) * kCornerMeltAtlasW + baseX;
            const float* srcRow = m_frostHeatScratch.data() + gy * kCornerMeltGridW;

            for (int gx = 0; gx < kCornerMeltGridW; ++gx) {
                const float hVal = srcRow[gx];
                heatRow[gx] = hVal;

                float mVal = meltRow[gx];
                if (hVal > mVal) {
                    mVal = std::min(1.0f, mVal + (hVal - mVal) * thawAlpha);
                } else if (mVal > 0.0f) {
                    const float coolFrac = 1.0f - Clamp01(hVal / std::max(mVal, 0.05f));
                    const float smoothCool = coolFrac * coolFrac * (3.0f - 2.0f * coolFrac);
                    mVal = std::max(0.0f, mVal - coolRate * smoothCool * dt);
                }
                if (mVal < 0.0005f) {
                    mVal = 0.0f;
                }
                meltRow[gx] = mVal;

                if (hVal > 0.0f || mVal > 0.0f) {
                    cornerHasAny = true;
                }
                if (mVal > 0.0f) {
                    cornerHasMelt = true;
                }
            }
        }

        m_cornerActive[c] = cornerHasAny;
        anyMelt = anyMelt || cornerHasMelt;
    }

    m_frostMeltActive = anyMelt;
}

void MonitorScene::SnapIcicle(size_t idx, float impulseVx, float impulseVy, float hitFrac) {
    if (idx >= m_icicles.size()) return;
    auto& ic = m_icicles[idx];
    if (ic.state != IcicleState::Hanging || ic.growth < 0.30f) return;

    const float dpi = m_dpiScale;
    const float curLen = ic.baseLength * ic.growth;
    const float curWidth = ic.baseWidth * (0.45f + 0.55f * ic.growth);
    const float pivotFrac = 0.35f;
    const float totalAng = ic.baseAngle + ic.wobbleAngle;

    const float sn = std::sin(totalAng);
    const float cs = std::cos(totalAng);

    ic.fallX = ic.anchorX + sn * (curLen * pivotFrac);
    ic.fallY = ic.anchorTopY + cs * (curLen * pivotFrac);
    ic.fallLength = curLen;
    ic.fallWidth = curWidth;
    ic.fallAngle = totalAng;
    ic.fallAlpha = 1.0f;

    ic.fallVx = std::clamp(impulseVx * RandFloat(0.72f, 1.25f), -420.0f * dpi, 420.0f * dpi) + RandFloat(-55.0f, 55.0f) * dpi;
    ic.fallVy = std::clamp(impulseVy, -60.0f * dpi, 180.0f * dpi) + RandFloat(-15.0f, 75.0f) * dpi;

    float lever = (hitFrac - 0.28f);
    float torque = lever * (impulseVx / std::max(115.0f * dpi, 1.0f)) * 4.8f;
    ic.fallAngVel = std::clamp(torque + RandFloat(-4.6f, 4.6f), -10.5f, 10.5f);

    ic.state = IcicleState::Falling;
    ic.wobbleAngle = 0.0f;
    ic.wobbleVel = 0.0f;
    ic.crack = 0.0f;
    ic.cascadeDelay = -1.0f;
    ic.waterRun = 0.0f;

    float pitch = std::clamp(58.0f * dpi / std::max(curLen, 16.0f * dpi), 0.72f, 1.65f);
    EmitSound(SoundEventKind::IcicleSnap, pitch, 0.9f);

    int splinters = 4 + static_cast<int>(curWidth / (4.5f * dpi));
    for (int s = 0; s < splinters; ++s) {
        SpawnDebris(
            ic.anchorX + RandFloat(-curWidth * 0.4f, curWidth * 0.4f),
            ic.anchorTopY + RandFloat(3.0f, 10.0f) * dpi,
            ic.fallVx * 0.35f + RandFloat(-95.0f, 95.0f) * dpi,
            RandFloat(-45.0f, 55.0f) * dpi,
            RandFloat(1.8f, 4.0f) * dpi,
            RandFloat(0.35f, 0.85f),
            (s % 3 == 0) ? 0.0f : 1.0f,
            RandFloat(0.45f, 0.95f)
        );
    }

    for (size_t j = 0; j < m_icicles.size(); ++j) {
        if (j == idx || m_icicles[j].state != IcicleState::Hanging) continue;
        float dx = m_icicles[j].anchorX - ic.anchorX;
        float dist = std::abs(dx);
        if (dist < 62.0f * dpi) {
            float push = (1.0f - dist / (62.0f * dpi)) * (dx >= 0.0f ? 1.0f : -1.0f);
            m_icicles[j].wobbleVel += push * RandFloat(1.6f, 3.4f);
        }
    }

    for (auto& drop : m_drops) {
        if (drop.icicleIndex == static_cast<int>(idx) && drop.phase == 2 && drop.growProgress > 0.05f) {
            drop.phase = 3;
            drop.vx = ic.fallVx * 0.4f;
            drop.vy = std::max(drop.vy, 45.0f * dpi);
        } else if (drop.icicleIndex == static_cast<int>(idx) && drop.phase == 1) {
            drop.phase = 0;
            drop.cooldown = RandFloat(2.0f, 6.0f);
        }
    }
}

void MonitorScene::ShatterIcicle(
    float impactX, float impactY,
    float fallVx, float fallWidth, float fallLength,
    LedgeState* hitLedge
) {
    const float dpi = m_dpiScale;
    const float sizeScale = std::clamp(fallLength / (48.0f * dpi), 0.55f, 1.45f);

    float pitch = std::clamp(52.0f * dpi / std::max(fallLength, 16.0f * dpi), 0.72f, 1.65f);
    EmitSound(SoundEventKind::IcicleShatter, pitch, sizeScale);

    int bigChunks = (fallLength >= 38.0f * dpi) ? 3 : 2;
    for (int c = 0; c < bigChunks; ++c) {
        float dir = (c == 0) ? -1.0f : ((c == 1) ? 1.0f : RandFloat(-0.6f, 0.6f));
        SpawnDebris(
            impactX + RandFloat(-fallWidth * 0.5f, fallWidth * 0.5f),
            impactY - RandFloat(2.0f, 7.0f) * dpi,
            fallVx * 0.35f + dir * RandFloat(75.0f, 185.0f) * dpi,
            -RandFloat(95.0f, 225.0f) * dpi,
            RandFloat(5.2f, 9.2f) * dpi * sizeScale,
            RandFloat(0.68f, 1.25f),
            1.0f,
            RandFloat(0.55f, 1.0f)
        );
    }

    int shardCount = std::clamp(static_cast<int>(fallLength / (7.5f * dpi)) + 3, 4, 12);
    for (int s = 0; s < shardCount; ++s) {
        float spreadVx = fallVx * 0.28f + RandFloat(-220.0f, 220.0f) * dpi;
        float bounceVy = -RandFloat(60.0f, 255.0f) * dpi;
        float radius = RandFloat(2.0f, 4.8f) * dpi * sizeScale;
        SpawnDebris(
            impactX + RandFloat(-fallWidth * 0.6f, fallWidth * 0.6f),
            impactY - RandFloat(1.0f, 6.0f) * dpi,
            spreadVx, bounceVy,
            radius,
            RandFloat(0.42f, 1.00f),
            1.0f,
            RandFloat(0.50f, 1.0f)
        );
    }

    for (int p = 0; p < 4; ++p) {
        SpawnDebris(
            impactX + RandFloat(-8.0f, 8.0f) * dpi,
            impactY - RandFloat(1.0f, 5.0f) * dpi,
            fallVx * 0.2f + RandFloat(-85.0f, 85.0f) * dpi,
            -RandFloat(25.0f, 95.0f) * dpi,
            RandFloat(4.5f, 8.5f) * dpi,
            RandFloat(0.38f, 0.78f),
            0.0f,
            RandFloat(0.75f, 0.96f)
        );
    }

    if (hitLedge && !hitLedge->heights.empty()) {
        int n = static_cast<int>(hitLedge->heights.size());
        int center = static_cast<int>(std::floor((impactX - hitLedge->fullX0) / hitLedge->cellWidth));
        int craterCells = std::clamp(static_cast<int>(std::ceil((18.0f * dpi) / hitLedge->cellWidth)), 2, 5);
        for (int off = -craterCells; off <= craterCells; ++off) {
            int ci = center + off;
            if (ci < 0 || ci >= n) continue;
            float t = 1.0f - std::abs(static_cast<float>(off)) / static_cast<float>(craterCells + 1);
            float& ch = hitLedge->heights[static_cast<size_t>(ci)];
            float splashed = ch * t * 0.65f;
            if (splashed > 0.5f * dpi) {
                ch = std::max(0.0f, ch - splashed);
                float cx = hitLedge->fullX0 + (static_cast<float>(ci) + 0.5f) * hitLedge->cellWidth;
                SpawnDebris(
                    cx,
                    hitLedge->y - ch - 2.0f * dpi,
                    (off >= 0 ? 1.0f : -1.0f) * RandFloat(35.0f, 130.0f) * dpi,
                    -RandFloat(55.0f, 165.0f) * dpi,
                    std::clamp(splashed * 0.7f + 3.0f * dpi, 3.0f * dpi, 7.5f * dpi),
                    RandFloat(0.45f, 0.95f),
                    0.0f,
                    RandFloat(0.55f, 0.90f)
                );
            }
        }
    }
}

void MonitorScene::UpdateDebris(float dt, float totalTime, float macroWindX, bool allowSnowAccum) {
    const float dpi = m_dpiScale;
    const float h = static_cast<float>(m_height);

    m_debrisGPU.clear();
    m_debrisGPU.reserve(m_debris.size());

    for (size_t i = 0; i < m_debris.size();) {
        auto& d = m_debris[i];
        d.age += dt;
        if (d.age >= d.maxAge || d.y > h + 40.0f * dpi) {
            m_debris[i] = m_debris.back();
            m_debris.pop_back();
            continue;
        }

        const float prevY = d.y;
        const bool isWater = (d.kind > 1.5f);
        const bool isShard = (!isWater && d.kind > 0.5f);

        if (isWater) {
            d.vy += 680.0f * dpi * dt;
            d.vx *= std::exp(-1.2f * dt);
        } else if (isShard) {
            const float gravity = 940.0f * dpi;
            const float drag = std::exp(-0.55f * dt);
            d.vx *= drag;
            d.vy += gravity * dt;
        } else {
            const bool isMist = (d.tint > 0.62f);
            AirFlowSample air = SampleAirFlow(d.x, d.y, totalTime, macroWindX, 0.4f, isMist ? 42.0f : 22.0f, 1.2f);
            const float gravity = (isMist ? 110.0f : 290.0f) * dpi;
            const float kDrag = isMist ? 3.8f : 2.3f;
            const float blend = 1.0f - std::exp(-kDrag * dt);
            d.vx += (air.vx * (isMist ? 0.88f : 0.55f) - d.vx) * blend;
            d.vy += ((gravity / kDrag + air.vy * 0.45f) - d.vy) * (blend * 0.55f) + gravity * dt * 0.45f;
            d.rotSpeed += air.curl * 2.5f * dt;
        }

        d.x += d.vx * dt;
        d.y += d.vy * dt;
        d.rotation += d.rotSpeed * dt;

        if (!isWater && !isShard && allowSnowAccum && d.tint <= 0.62f && d.vy > 20.0f * dpi && d.age > 0.16f && !m_ledges.empty()) {
            bool resettled = false;
            for (auto& ledge : m_ledges) {
                if (d.x < ledge.fullX0 || d.x > ledge.fullX1) continue;
                if (prevY <= ledge.y + 3.0f * dpi && d.y >= ledge.y + ledge.liftY - ledge.maxSnowHeight &&
                    IsXInSpans(ledge.visibleSpans, d.x)) {
                    int ci = std::clamp(
                        static_cast<int>(std::floor((d.x - ledge.fullX0) / ledge.cellWidth)),
                        0, static_cast<int>(ledge.heights.size()) - 1
                    );
                    float surfY = ledge.y + ledge.liftY - ledge.heights[static_cast<size_t>(ci)];
                    if (prevY <= surfY + 4.5f * dpi && d.y >= surfY - 1.0f * dpi) {
                        DepositSnowOnLedge(ledge, d.x, d.radius * 0.42f, d.radius);
                        resettled = true;
                        break;
                    }
                }
            }
            if (resettled) {
                m_debris[i] = m_debris.back();
                m_debris.pop_back();
                continue;
            }
        }

        if (isShard && d.vy > 0.0f) {
            if (allowSnowAccum && d.age > 0.10f) {
                for (const auto& ledge : m_ledges) {
                    if (d.x >= ledge.fullX0 && d.x <= ledge.fullX1 &&
                        prevY <= ledge.y + 4.0f * dpi && d.y >= ledge.y - d.radius &&
                        IsXInSpans(ledge.visibleSpans, d.x)) {
                        d.y = ledge.y - d.radius;
                        d.vy = -d.vy * 0.36f;
                        d.vx *= 0.72f;
                        d.rotSpeed *= 0.65f;
                        break;
                    }
                }
            }
            if (d.y >= h - d.radius) {
                d.y = h - d.radius;
                d.vy = -d.vy * 0.36f;
                d.vx *= 0.68f;
                d.rotSpeed *= 0.6f;
            }
        }

        float lifeT = Clamp01(d.age / std::max(d.maxAge, 0.01f));
        float fade = 1.0f - Smoothstep(0.48f, 1.0f, lifeT);

        DebrisInstance inst{};
        inst.x = d.x;
        inst.y = d.y;
        inst.radius = d.radius * (isShard ? 1.0f : (isWater ? (1.0f - lifeT * 0.35f) : (1.0f + (d.tint > 0.62f ? lifeT * 0.35f : -lifeT * 0.20f))));
        inst.rotation = d.rotation;
        inst.alpha = fade * (isShard ? 0.94f : (isWater ? 0.92f : 0.88f));
        inst.kind = d.kind;
        inst.seed = d.seed;
        inst.tint = d.tint;
        m_debrisGPU.push_back(inst);

        ++i;
    }
}

void MonitorScene::PushClickParticle(const ClickParticleSim& p) {
    if (m_clickParticles.size() < kMaxClickParticles) {
        m_clickParticles.push_back(p);
        return;
    }
    size_t bestIdx = 0;
    float bestRatio = -1.0f;
    for (size_t i = 0; i < m_clickParticles.size(); ++i) {
        const auto& cur = m_clickParticles[i];
        float ratio = cur.age / std::max(cur.maxAge, 0.01f);
        if (ratio > bestRatio) {
            bestRatio = ratio;
            bestIdx = i;
        }
    }
    m_clickParticles[bestIdx] = p;
}

void MonitorScene::SpawnFireworkBurst(
    float x, float y,
    float scale,
    bool withSound,
    float& outTintR,
    float& outTintG,
    float& outTintB
) {
    const float dpi = m_dpiScale;
    const size_t palIdx = static_cast<size_t>((m_clickBurstCounter * 5u + 1u) % std::size(kFireworkPalettes));
    const auto& pal = kFireworkPalettes[palIdx];
    const uint32_t arch = m_clickBurstCounter % 4u;

    outTintR = pal.primary.r;
    outTintG = pal.primary.g;
    outTintB = pal.primary.b;

    auto pickColor = [&](int idx, float secProb) -> RGB {
        if (pal.multicolor) {
            return kFireworkRainbow[static_cast<size_t>(idx) % std::size(kFireworkRainbow)];
        }
        float r = RandFloat(0.0f, 1.0f);
        if (r < secProb) return pal.secondary;
        if (r < secProb + 0.16f) return pal.accent;
        return pal.primary;
    };

    // 1) Crisp impact flash + expanding spark ring
    {
        ClickParticleSim ring{};
        ring.x = x;
        ring.y = y;
        ring.tailX = x;
        ring.tailY = y;
        ring.radius = 5.0f * dpi;
        ring.endRadius = RandFloat(40.0f, 52.0f) * dpi * scale;
        ring.rotation = RandFloat(0.0f, kTwoPi);
        ring.age = 0.0f;
        ring.maxAge = 0.24f;
        ring.r = pal.primary.r;
        ring.g = pal.primary.g;
        ring.b = pal.primary.b;
        ring.seed = RandFloat(0.0f, 100.0f);
        ring.glow = 0.90f;
        ring.extra = 0.0f; // firework flash/ring
        ring.kind = 2;
        PushClickParticle(ring);
    }

    // 2) Main firework comet sparks according to archetype
    const float baseAngle = RandFloat(0.0f, kTwoPi);
    if (arch == 2) {
        // Star Crown: crisp evenly-spaced outer ring + contrasting inner bloom
        const int outerCount = std::max(10, static_cast<int>(std::round(18.0f * scale)));
        for (int i = 0; i < outerCount; ++i) {
            const float ang = baseAngle + (static_cast<float>(i) / static_cast<float>(outerCount)) * kTwoPi + RandFloat(-0.07f, 0.07f);
            const float spd = RandFloat(275.0f, 355.0f) * dpi * scale;
            const RGB col = pickColor(i, 0.30f);

            ClickParticleSim p{};
            p.x = x;
            p.y = y;
            p.tailX = x;
            p.tailY = y;
            p.vx = std::cos(ang) * spd;
            p.vy = std::sin(ang) * spd - 36.0f * dpi;
            p.radius = RandFloat(1.9f, 2.8f) * dpi;
            p.endRadius = p.radius * 0.42f;
            p.maxAge = RandFloat(0.68f, 0.96f);
            p.drag = RandFloat(2.3f, 2.9f);
            p.gravity = RandFloat(240.0f, 310.0f) * dpi;
            p.windFactor = 0.18f;
            p.tailRate = RandFloat(6.2f, 8.6f);
            p.r = col.r;
            p.g = col.g;
            p.b = col.b;
            p.seed = RandFloat(0.0f, 100.0f);
            p.glow = RandFloat(0.90f, 1.15f);
            p.extra = 0.85f;
            p.kind = 0;
            p.crackleLeft = (RandFloat(0.0f, 1.0f) < 0.35f) ? 1 : 0;
            PushClickParticle(p);
        }

        const int innerCount = std::max(8, static_cast<int>(std::round(13.0f * scale)));
        for (int i = 0; i < innerCount; ++i) {
            const float ang = baseAngle + (static_cast<float>(i) + 0.5f) / static_cast<float>(innerCount) * kTwoPi + RandFloat(-0.18f, 0.18f);
            const float spd = RandFloat(125.0f, 210.0f) * dpi * scale;
            const RGB col = pal.multicolor ? kFireworkRainbow[(i + 2) % std::size(kFireworkRainbow)] : pal.secondary;

            ClickParticleSim p{};
            p.x = x;
            p.y = y;
            p.tailX = x;
            p.tailY = y;
            p.vx = std::cos(ang) * spd;
            p.vy = std::sin(ang) * spd - 24.0f * dpi;
            p.radius = RandFloat(1.6f, 2.4f) * dpi;
            p.endRadius = p.radius * 0.4f;
            p.maxAge = RandFloat(0.55f, 0.82f);
            p.drag = RandFloat(2.7f, 3.4f);
            p.gravity = RandFloat(200.0f, 265.0f) * dpi;
            p.windFactor = 0.22f;
            p.tailRate = RandFloat(7.5f, 10.5f);
            p.r = col.r;
            p.g = col.g;
            p.b = col.b;
            p.seed = RandFloat(0.0f, 100.0f);
            p.glow = 1.0f;
            p.extra = 0.7f;
            p.kind = 0;
            PushClickParticle(p);
        }
    } else if (arch == 1) {
        // Chrysanthemum / Willow: silky longer glowing arcs with crackling tips
        const int count = std::max(14, static_cast<int>(std::round(28.0f * scale)));
        for (int i = 0; i < count; ++i) {
            const float ang = baseAngle + (static_cast<float>(i) / static_cast<float>(count)) * kTwoPi + RandFloat(-0.16f, 0.16f);
            const float ringBias = std::sqrt(RandFloat(0.32f, 1.0f));
            const float spd = (195.0f + 235.0f * ringBias) * dpi * scale;
            const RGB col = pickColor(i, 0.28f);

            ClickParticleSim p{};
            p.x = x;
            p.y = y;
            p.tailX = x;
            p.tailY = y;
            p.vx = std::cos(ang) * spd;
            p.vy = std::sin(ang) * spd - 54.0f * dpi;
            p.radius = RandFloat(1.8f, 2.7f) * dpi;
            p.endRadius = p.radius * 0.35f;
            p.maxAge = RandFloat(0.78f, 1.14f);
            p.drag = RandFloat(2.0f, 2.7f);
            p.gravity = RandFloat(295.0f, 370.0f) * dpi;
            p.windFactor = 0.24f;
            p.tailRate = RandFloat(4.6f, 6.8f); // long graceful willow trails
            p.r = col.r;
            p.g = col.g;
            p.b = col.b;
            p.seed = RandFloat(0.0f, 100.0f);
            p.glow = RandFloat(0.95f, 1.2f);
            p.extra = 1.0f;
            p.kind = 0;
            p.crackleLeft = (RandFloat(0.0f, 1.0f) < 0.58f) ? 1 : 0;
            PushClickParticle(p);
        }
    } else if (arch == 3) {
        // Double Bloom: fast outer burst + complementary inner core bloom
        const int outerCount = std::max(12, static_cast<int>(std::round(21.0f * scale)));
        const int innerCount = std::max(8, static_cast<int>(std::round(14.0f * scale)));
        for (int i = 0; i < outerCount; ++i) {
            const float ang = baseAngle + (static_cast<float>(i) / static_cast<float>(outerCount)) * kTwoPi + RandFloat(-0.14f, 0.14f);
            const float spd = RandFloat(280.0f, 405.0f) * dpi * scale;
            const RGB col = pal.multicolor ? kFireworkRainbow[i % std::size(kFireworkRainbow)] : pal.primary;

            ClickParticleSim p{};
            p.x = x;
            p.y = y;
            p.tailX = x;
            p.tailY = y;
            p.vx = std::cos(ang) * spd;
            p.vy = std::sin(ang) * spd - 44.0f * dpi;
            p.radius = RandFloat(1.9f, 2.9f) * dpi;
            p.endRadius = p.radius * 0.4f;
            p.maxAge = RandFloat(0.72f, 1.02f);
            p.drag = RandFloat(2.4f, 3.1f);
            p.gravity = RandFloat(250.0f, 320.0f) * dpi;
            p.windFactor = 0.20f;
            p.tailRate = RandFloat(5.8f, 8.2f);
            p.r = col.r;
            p.g = col.g;
            p.b = col.b;
            p.seed = RandFloat(0.0f, 100.0f);
            p.glow = 1.05f;
            p.extra = 0.9f;
            p.kind = 0;
            p.crackleLeft = (RandFloat(0.0f, 1.0f) < 0.42f) ? 1 : 0;
            PushClickParticle(p);
        }
        for (int i = 0; i < innerCount; ++i) {
            const float ang = RandFloat(0.0f, kTwoPi);
            const float spd = RandFloat(115.0f, 215.0f) * dpi * scale;
            const RGB col = pal.multicolor ? kFireworkRainbow[(i + 3) % std::size(kFireworkRainbow)] : pal.secondary;

            ClickParticleSim p{};
            p.x = x;
            p.y = y;
            p.tailX = x;
            p.tailY = y;
            p.vx = std::cos(ang) * spd;
            p.vy = std::sin(ang) * spd - 26.0f * dpi;
            p.radius = RandFloat(1.7f, 2.5f) * dpi;
            p.endRadius = p.radius * 0.35f;
            p.maxAge = RandFloat(0.55f, 0.85f);
            p.drag = RandFloat(2.6f, 3.4f);
            p.gravity = RandFloat(210.0f, 270.0f) * dpi;
            p.windFactor = 0.20f;
            p.tailRate = RandFloat(7.2f, 9.8f);
            p.r = col.r;
            p.g = col.g;
            p.b = col.b;
            p.seed = RandFloat(0.0f, 100.0f);
            p.glow = 1.0f;
            p.extra = 0.75f;
            p.kind = 0;
            PushClickParticle(p);
        }
    } else {
        // Classic Peony: lush full radial burst with varied depths
        const int count = std::max(16, static_cast<int>(std::round(32.0f * scale)));
        for (int i = 0; i < count; ++i) {
            const float ang = baseAngle + (static_cast<float>(i) / static_cast<float>(count)) * kTwoPi + RandFloat(-0.18f, 0.18f);
            const float radial = std::sqrt(RandFloat(0.20f, 1.0f));
            const float spd = (140.0f + 275.0f * radial) * dpi * scale;
            const RGB col = pickColor(i, 0.36f);

            ClickParticleSim p{};
            p.x = x;
            p.y = y;
            p.tailX = x;
            p.tailY = y;
            p.vx = std::cos(ang) * spd;
            p.vy = std::sin(ang) * spd - 40.0f * dpi;
            p.radius = RandFloat(1.7f, 2.8f) * dpi;
            p.endRadius = p.radius * 0.4f;
            p.maxAge = RandFloat(0.62f, 0.98f);
            p.drag = RandFloat(2.3f, 3.1f);
            p.gravity = RandFloat(235.0f, 315.0f) * dpi;
            p.windFactor = 0.20f;
            p.tailRate = RandFloat(6.0f, 8.8f);
            p.r = col.r;
            p.g = col.g;
            p.b = col.b;
            p.seed = RandFloat(0.0f, 100.0f);
            p.glow = RandFloat(0.90f, 1.15f);
            p.extra = 0.85f;
            p.kind = 0;
            p.crackleLeft = (radial > 0.75f && RandFloat(0.0f, 1.0f) < 0.38f) ? 1 : 0;
            PushClickParticle(p);
        }
    }

    // 3) Inner twinkling glitter stars
    const int starCount = std::max(6, static_cast<int>(std::round(12.0f * scale)));
    for (int i = 0; i < starCount; ++i) {
        const float ang = RandFloat(0.0f, kTwoPi);
        const float spd = RandFloat(45.0f, 170.0f) * dpi * scale;
        const RGB col = (i % 2 == 0) ? pal.accent : pal.primary;

        ClickParticleSim st{};
        st.x = x + RandFloat(-3.0f, 3.0f) * dpi;
        st.y = y + RandFloat(-3.0f, 3.0f) * dpi;
        st.tailX = st.x;
        st.tailY = st.y;
        st.vx = std::cos(ang) * spd;
        st.vy = std::sin(ang) * spd - 20.0f * dpi;
        st.radius = RandFloat(4.2f, 8.2f) * dpi;
        st.endRadius = st.radius * 0.55f;
        st.rotation = RandFloat(0.0f, kTwoPi);
        st.rotVel = RandFloat(-3.5f, 3.5f);
        st.maxAge = RandFloat(0.50f, 0.92f);
        st.drag = RandFloat(3.0f, 4.2f);
        st.gravity = RandFloat(115.0f, 175.0f) * dpi;
        st.windFactor = 0.28f;
        st.r = col.r;
        st.g = col.g;
        st.b = col.b;
        st.seed = RandFloat(0.0f, 100.0f);
        st.glow = 1.15f;
        st.extra = 0.0f;
        st.kind = 1;
        PushClickParticle(st);
    }

    if (withSound) {
        EmitSound(SoundEventKind::FireworkBurst, RandFloat(0.88f, 1.18f), std::clamp(scale, 0.6f, 1.1f));
    }
}

void MonitorScene::SpawnSnowflakeBurst(
    float x, float y,
    float scale,
    bool withSound,
    float tintR,
    float tintG,
    float tintB,
    float tintStrength
) {
    const float dpi = m_dpiScale;

    // 1) Crisp crystalline frost ring ripple (skip if scale < 0.85 and paired with firework ring)
    if (scale >= 0.85f) {
        ClickParticleSim ring{};
        ring.x = x;
        ring.y = y;
        ring.tailX = x;
        ring.tailY = y;
        ring.radius = 6.0f * dpi;
        ring.endRadius = RandFloat(48.0f, 64.0f) * dpi * scale;
        ring.rotation = RandFloat(0.0f, kTwoPi);
        ring.age = 0.0f;
        ring.maxAge = 0.36f;
        ring.r = 0.74f;
        ring.g = 0.92f;
        ring.b = 1.00f;
        ring.seed = RandFloat(0.0f, 100.0f);
        ring.glow = 0.95f;
        ring.extra = 1.0f; // frost ring
        ring.kind = 2;
        PushClickParticle(ring);
    }

    // 2) Detailed 6-ray dendritic & stellar crystal snowflakes
    const int flakeCount = std::max(8, static_cast<int>(std::round(18.0f * scale)));
    const float baseAngle = RandFloat(0.0f, kTwoPi);
    for (int i = 0; i < flakeCount; ++i) {
        const float ang = baseAngle + (static_cast<float>(i) / static_cast<float>(flakeCount)) * kTwoPi + RandFloat(-0.22f, 0.22f);
        const float radial = std::sqrt(RandFloat(0.18f, 1.0f));
        const float spd = (95.0f + 205.0f * radial) * dpi * scale;
        const bool heroCrystal = (i % 3 == 0);

        ClickParticleSim fl{};
        fl.x = x + RandFloat(-2.5f, 2.5f) * dpi;
        fl.y = y + RandFloat(-2.5f, 2.5f) * dpi;
        fl.tailX = fl.x;
        fl.tailY = fl.y;
        fl.vx = std::cos(ang) * spd;
        fl.vy = std::sin(ang) * spd - RandFloat(28.0f, 62.0f) * dpi;
        fl.radius = (heroCrystal ? RandFloat(8.6f, 13.8f) : RandFloat(4.8f, 8.6f)) * dpi;
        fl.endRadius = fl.radius * 0.92f;
        fl.rotation = RandFloat(0.0f, kTwoPi);
        fl.rotVel = (RandFloat(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f) * RandFloat(2.2f, 5.8f);
        fl.tiltAngle = RandFloat(0.0f, kTwoPi);
        fl.tiltVel = (RandFloat(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f) * RandFloat(1.8f, 4.4f);
        fl.maxAge = RandFloat(1.35f, 2.30f);
        fl.drag = RandFloat(3.0f, 4.2f);
        fl.gravity = RandFloat(46.0f, 78.0f) * dpi; // terminal float downward speed
        fl.windFactor = RandFloat(0.55f, 0.95f);
        fl.flutterAmp = RandFloat(16.0f, 34.0f) * dpi;
        fl.flutterFreq = RandFloat(1.4f, 2.6f);
        fl.flutterPhase = RandFloat(0.0f, kTwoPi);
        fl.r = tintR;
        fl.g = tintG;
        fl.b = tintB;
        fl.seed = RandFloat(0.0f, 100.0f);
        fl.glow = tintStrength;
        fl.extra = heroCrystal ? RandFloat(0.68f, 0.98f) : RandFloat(0.42f, 0.92f);
        fl.kind = 3;
        fl.canStick = true;
        PushClickParticle(fl);
    }

    // 3) Shimmering frost diamond dust & soft snow mist motes
    const int dustCount = std::max(6, static_cast<int>(std::round(15.0f * scale)));
    for (int i = 0; i < dustCount; ++i) {
        const float ang = RandFloat(0.0f, kTwoPi);
        const float spd = RandFloat(40.0f, 195.0f) * dpi * scale;
        const bool isSparkle = (i % 2 == 0);

        ClickParticleSim d{};
        d.x = x + RandFloat(-3.0f, 3.0f) * dpi;
        d.y = y + RandFloat(-3.0f, 3.0f) * dpi;
        d.tailX = d.x;
        d.tailY = d.y;
        d.vx = std::cos(ang) * spd;
        d.vy = std::sin(ang) * spd - RandFloat(15.0f, 40.0f) * dpi;
        d.radius = (isSparkle ? RandFloat(3.4f, 6.4f) : RandFloat(4.2f, 8.2f)) * dpi;
        d.endRadius = d.radius * (isSparkle ? 0.50f : 1.35f);
        d.rotation = RandFloat(0.0f, kTwoPi);
        d.rotVel = RandFloat(-2.5f, 2.5f);
        d.maxAge = isSparkle ? RandFloat(0.55f, 1.15f) : RandFloat(0.40f, 0.85f);
        d.drag = RandFloat(3.6f, 5.0f);
        d.gravity = RandFloat(22.0f, 46.0f) * dpi;
        d.windFactor = 0.65f;
        d.r = isSparkle ? (0.86f + 0.14f * tintR) : 0.88f;
        d.g = isSparkle ? (0.95f + 0.05f * tintG) : 0.96f;
        d.b = 1.00f;
        d.seed = RandFloat(0.0f, 100.0f);
        d.glow = isSparkle ? 1.0f : 0.45f;
        d.extra = isSparkle ? 0.0f : 1.0f; // 0 = diamond star dust, 1 = frosty mist puff
        d.kind = 4;
        PushClickParticle(d);
    }

    if (withSound) {
        EmitSound(SoundEventKind::SnowBurst, RandFloat(0.88f, 1.18f), std::clamp(scale, 0.6f, 1.1f));
    }
}

void MonitorScene::SpawnClickBurst(float x, float y, const AppConfig& cfg) {
    if (!cfg.showClickEffects) return;

    const float dpi = m_dpiScale;
    ++m_clickBurstCounter;

    // Gentle outward air-puff impulse into nearby falling snowflakes
    if (cfg.showSnow && !m_flakes.empty()) {
        const float puffR = 115.0f * dpi;
        const float puffRSq = puffR * puffR;
        for (auto& f : m_flakes) {
            const float dx = f.x - x;
            const float dy = f.y - y;
            const float dSq = dx * dx + dy * dy;
            if (dSq < puffRSq && dSq > 1.0f) {
                const float dist = std::sqrt(dSq);
                const float fall = (1.0f - dist / puffR);
                const float push = fall * fall * (155.0f * dpi) * (0.55f + 0.55f * f.depth);
                f.vx = std::clamp(f.vx + (dx / dist) * push, -440.0f * dpi, 440.0f * dpi);
                f.vy = std::clamp(f.vy + (dy / dist) * push * 0.85f - 28.0f * dpi * fall, -260.0f * dpi, std::max(f.terminalVy * 1.45f, 240.0f * dpi));
                f.rotVel = std::clamp(f.rotVel + ((dx >= 0.0f) ? 4.5f : -4.5f) * fall, -14.0f, 14.0f);
            }
        }
    }

    float tr = 0.72f, tg = 0.90f, tb = 1.00f;
    switch (cfg.clickEffectStyle) {
    case ClickEffectStyle::Fireworks:
        SpawnFireworkBurst(x, y, 1.0f, true, tr, tg, tb);
        break;
    case ClickEffectStyle::Snowflakes:
        SpawnSnowflakeBurst(x, y, 1.0f, true, 0.76f, 0.92f, 1.0f, 0.0f);
        break;
    case ClickEffectStyle::Mixed:
        SpawnFireworkBurst(x, y, 0.80f, true, tr, tg, tb);
        SpawnSnowflakeBurst(x, y, 0.74f, false, tr, tg, tb, 0.52f);
        break;
    }
}

void MonitorScene::UpdateClickParticles(
    float dt,
    float totalTime,
    float macroWindX,
    bool allowSnowAccum,
    const AppConfig& cfg
) {
    m_clickParticlesGPU.clear();
    if (m_clickParticles.empty()) return;

    const float dpi = m_dpiScale;
    const float w = static_cast<float>(m_width);
    const float h = static_cast<float>(m_height);

    // Collect secondary crackles into a small scratch vector to avoid invalidating loop bounds
    std::vector<ClickParticleSim> crackles;
    crackles.reserve(24);

    m_clickParticlesGPU.reserve(m_clickParticles.size());

    for (size_t i = 0; i < m_clickParticles.size();) {
        auto& p = m_clickParticles[i];
        p.age += dt;
        if (p.age >= p.maxAge || p.x < -120.0f * dpi || p.x > w + 120.0f * dpi || p.y > h + 90.0f * dpi || p.y < -120.0f * dpi) {
            m_clickParticles[i] = m_clickParticles.back();
            m_clickParticles.pop_back();
            continue;
        }

        const float prevY = p.y;
        const float lifeT = Clamp01(p.age / std::max(p.maxAge, 0.01f));

        if (p.kind == 2) {
            // Expanding click impact ring / flash
            const float easeOut = 1.0f - (1.0f - lifeT) * (1.0f - lifeT) * (1.0f - lifeT);
            const float curRadius = p.radius + (p.endRadius - p.radius) * easeOut;
            const float alpha = (1.0f - Smoothstep(0.10f, 1.0f, lifeT));

            ClickParticleInstance inst{};
            inst.x = p.x;
            inst.y = p.y;
            inst.prevX = p.x;
            inst.prevY = p.y;
            inst.radius = curRadius;
            inst.rotation = p.rotation + lifeT * 0.45f;
            inst.alpha = alpha;
            inst.kind = 2.0f;
            inst.r = p.r;
            inst.g = p.g;
            inst.b = p.b;
            inst.life = lifeT;
            inst.seed = p.seed;
            inst.glow = p.glow;
            inst.tiltCos = 1.0f;
            inst.extra = p.extra;
            m_clickParticlesGPU.push_back(inst);
            ++i;
            continue;
        }

        if (p.kind == 0) {
            // Firework comet streak
            const float dragMul = std::exp(-p.drag * dt);
            p.vx = p.vx * dragMul + (macroWindX * p.windFactor) * (1.0f - dragMul);
            p.vy = p.vy * dragMul + p.gravity * dt;
            p.x += p.vx * dt;
            p.y += p.vy * dt;

            const float tailBlend = 1.0f - std::exp(-p.tailRate * dt);
            p.tailX += (p.x - p.tailX) * tailBlend;
            p.tailY += (p.y - p.tailY) * tailBlend;

            // Optional secondary crackle pop near end of comet trajectory
            if (p.crackleLeft > 0 && lifeT >= 0.64f) {
                p.crackleLeft = 0;
                const int popCount = (RandFloat(0.0f, 1.0f) < 0.5f) ? 3 : 4;
                for (int c = 0; c < popCount; ++c) {
                    const float cAng = RandFloat(0.0f, kTwoPi);
                    const float cSpd = RandFloat(38.0f, 105.0f) * dpi;
                    ClickParticleSim ck{};
                    ck.x = p.x;
                    ck.y = p.y;
                    ck.tailX = p.x;
                    ck.tailY = p.y;
                    ck.vx = p.vx * 0.25f + std::cos(cAng) * cSpd;
                    ck.vy = p.vy * 0.25f + std::sin(cAng) * cSpd - 16.0f * dpi;
                    ck.radius = RandFloat(3.4f, 5.8f) * dpi;
                    ck.endRadius = ck.radius * 0.4f;
                    ck.rotation = RandFloat(0.0f, kTwoPi);
                    ck.rotVel = RandFloat(-4.0f, 4.0f);
                    ck.maxAge = RandFloat(0.24f, 0.44f);
                    ck.drag = 4.2f;
                    ck.gravity = 150.0f * dpi;
                    ck.windFactor = 0.2f;
                    ck.r = std::min(1.0f, p.r * 0.65f + 0.35f);
                    ck.g = std::min(1.0f, p.g * 0.65f + 0.35f);
                    ck.b = std::min(1.0f, p.b * 0.65f + 0.35f);
                    ck.seed = RandFloat(0.0f, 100.0f);
                    ck.glow = 1.2f;
                    ck.kind = 1;
                    crackles.push_back(ck);
                }
            }

            const float fadeIn = Smoothstep(0.0f, 0.05f, lifeT);
            const float fadeOut = 1.0f - Smoothstep(0.50f, 1.0f, lifeT);
            const float flicker = (lifeT > 0.55f)
                ? (0.68f + 0.32f * std::sin(totalTime * 34.0f + p.seed * 6.283f))
                : 1.0f;

            ClickParticleInstance inst{};
            inst.x = p.x;
            inst.y = p.y;
            inst.prevX = p.tailX;
            inst.prevY = p.tailY;
            inst.radius = p.radius + (p.endRadius - p.radius) * lifeT;
            inst.rotation = p.rotation;
            inst.alpha = fadeIn * fadeOut * flicker;
            inst.kind = 0.0f;
            inst.r = p.r;
            inst.g = p.g;
            inst.b = p.b;
            inst.life = lifeT;
            inst.seed = p.seed;
            inst.glow = p.glow;
            inst.tiltCos = 1.0f;
            inst.extra = p.extra;
            m_clickParticlesGPU.push_back(inst);
            ++i;
            continue;
        }

        if (p.kind == 1) {
            // Twinkling firework glitter / crackle star
            const float dragMul = std::exp(-p.drag * dt);
            p.vx = p.vx * dragMul + (macroWindX * p.windFactor) * (1.0f - dragMul);
            p.vy = p.vy * dragMul + p.gravity * dt;
            p.x += p.vx * dt;
            p.y += p.vy * dt;
            p.rotation += p.rotVel * dt;

            const float fadeIn = Smoothstep(0.0f, 0.12f, lifeT);
            const float fadeOut = 1.0f - Smoothstep(0.35f, 1.0f, lifeT);
            const float twinkle = 0.52f + 0.48f * std::sin(totalTime * 22.0f + p.seed * 11.7f);

            ClickParticleInstance inst{};
            inst.x = p.x;
            inst.y = p.y;
            inst.prevX = p.x;
            inst.prevY = p.y;
            inst.radius = p.radius + (p.endRadius - p.radius) * lifeT;
            inst.rotation = p.rotation;
            inst.alpha = fadeIn * fadeOut * twinkle;
            inst.kind = 1.0f;
            inst.r = p.r;
            inst.g = p.g;
            inst.b = p.b;
            inst.life = lifeT;
            inst.seed = p.seed;
            inst.glow = p.glow;
            inst.tiltCos = 1.0f;
            inst.extra = p.extra;
            m_clickParticlesGPU.push_back(inst);
            ++i;
            continue;
        }

        if (p.kind == 3) {
            // Burst snowflake crystal: pops outward then catches curl wind & flutters down
            AirFlowSample air = SampleAirFlow(p.x, p.y, totalTime, macroWindX, m_weatherGust, 34.0f, 1.15f);
            p.flutterPhase += p.flutterFreq * dt;
            const float glideVx = std::cos(p.flutterPhase) * p.flutterAmp;
            const float targetVx = air.vx * p.windFactor + glideVx;
            const float targetVy = p.gravity + air.vy * 0.55f;

            const float blend = 1.0f - std::exp(-p.drag * dt);
            p.vx += (targetVx - p.vx) * blend;
            p.vy += (targetVy - p.vy) * blend;
            p.x += p.vx * dt;
            p.y += p.vy * dt;

            // Spin decays from energetic burst spin to calm floating spin
            const float calmRot = (p.rotVel >= 0.0f ? 0.85f : -0.85f) + air.curl * 1.3f;
            p.rotVel += (calmRot - p.rotVel) * (1.0f - std::exp(-2.4f * dt));
            p.rotation += p.rotVel * dt;

            const float calmTilt = (p.tiltVel >= 0.0f ? 1.15f : -1.15f);
            p.tiltVel += (calmTilt - p.tiltVel) * (1.0f - std::exp(-2.0f * dt));
            p.tiltAngle += p.tiltVel * dt;

            // Gently settle onto window snowdrifts if falling downward
            if (allowSnowAccum && p.canStick && p.age > 0.28f && p.vy > 14.0f * dpi && !m_ledges.empty()) {
                bool landed = false;
                for (auto& ledge : m_ledges) {
                    if (p.x < ledge.fullX0 || p.x > ledge.fullX1) continue;
                    if (prevY <= ledge.y + 4.0f * dpi && p.y >= ledge.y + ledge.liftY - ledge.maxSnowHeight - 2.0f * dpi &&
                        IsXInSpans(ledge.visibleSpans, p.x)) {
                        int ci = std::clamp(
                            static_cast<int>(std::floor((p.x - ledge.fullX0) / ledge.cellWidth)),
                            0, static_cast<int>(ledge.heights.size()) - 1
                        );
                        float surfY = ledge.y + ledge.liftY - ledge.heights[static_cast<size_t>(ci)];
                        if (prevY <= surfY + 4.5f * dpi && p.y >= surfY - 1.5f * dpi) {
                            const float kindScale = (ledge.kind == SurfaceKind::UiElement) ? 0.55f : 0.85f;
                            DepositSnowOnLedge(ledge, p.x, (0.65f * dpi + p.radius * 0.22f) * kindScale, p.radius);
                            landed = true;
                            break;
                        }
                    }
                }
                if (landed) {
                    m_clickParticles[i] = m_clickParticles.back();
                    m_clickParticles.pop_back();
                    continue;
                }
            }

            const float popIn = Smoothstep(0.0f, 0.09f, lifeT);
            const float fadeOut = 1.0f - Smoothstep(0.62f, 1.0f, lifeT);
            const float scalePop = 0.62f + 0.38f * Smoothstep(0.0f, 0.14f, lifeT);

            // Fade any firework flash lighting on the snowflake as the burst cools
            const float flashCool = 1.0f - Smoothstep(0.08f, 0.65f, lifeT);
            float lr = 0.0f, lg = 0.0f, lb = 0.0f, lamt = 0.0f;
            SampleGarlandLight(p.x, p.y, 220.0f * dpi, cfg.showGarland, lr, lg, lb, lamt);
            const float tintAmt = p.glow * flashCool;

            ClickParticleInstance inst{};
            inst.x = p.x;
            inst.y = p.y;
            inst.prevX = p.x;
            inst.prevY = p.y;
            inst.radius = p.radius * scalePop;
            inst.rotation = p.rotation;
            inst.alpha = popIn * fadeOut * 0.94f;
            inst.kind = 3.0f;
            inst.r = std::min(1.0f, p.r * tintAmt + lr * lamt);
            inst.g = std::min(1.0f, p.g * tintAmt + lg * lamt);
            inst.b = std::min(1.0f, p.b * tintAmt + lb * lamt);
            inst.life = lifeT;
            inst.seed = p.seed;
            inst.glow = tintAmt;
            inst.tiltCos = std::cos(p.tiltAngle);
            inst.extra = p.extra;
            m_clickParticlesGPU.push_back(inst);
            ++i;
            continue;
        }

        // kind == 4: frost diamond dust / soft mist puff
        {
            const float blend = 1.0f - std::exp(-p.drag * dt);
            p.vx += (macroWindX * p.windFactor - p.vx) * blend;
            p.vy += (p.gravity - p.vy) * blend;
            p.x += p.vx * dt;
            p.y += p.vy * dt;
            p.rotation += p.rotVel * dt;

            const float fadeIn = Smoothstep(0.0f, 0.12f, lifeT);
            const float fadeOut = 1.0f - Smoothstep(0.38f, 1.0f, lifeT);

            ClickParticleInstance inst{};
            inst.x = p.x;
            inst.y = p.y;
            inst.prevX = p.x;
            inst.prevY = p.y;
            inst.radius = p.radius + (p.endRadius - p.radius) * lifeT;
            inst.rotation = p.rotation;
            inst.alpha = fadeIn * fadeOut * ((p.extra > 0.5f) ? 0.56f : 0.90f);
            inst.kind = 4.0f;
            inst.r = p.r;
            inst.g = p.g;
            inst.b = p.b;
            inst.life = lifeT;
            inst.seed = p.seed;
            inst.glow = p.glow;
            inst.tiltCos = 1.0f;
            inst.extra = p.extra;
            m_clickParticlesGPU.push_back(inst);
            ++i;
        }
    }

    for (const auto& ck : crackles) {
        PushClickParticle(ck);
    }
}

void MonitorScene::ClearAllSnow() {
    const float dpi = m_dpiScale;
    for (auto& ledge : m_ledges) {
        ShedLedgeSnow(ledge, RandFloat(-65.0f, 65.0f) * dpi, -65.0f * dpi, 32);
        std::fill(ledge.heights.begin(), ledge.heights.end(), 0.0f);
        ledge.liftY = 0.0f;
        ledge.shearX = 0.0f;
        ledge.shearVx = 0.0f;
        ledge.squash = 0.0f;
        ledge.squashVel = 0.0f;
    }
    for (const auto& slab : m_fallingSlabs) {
        SpawnDebris(
            slab.x, slab.y - 4.0f * dpi,
            slab.vx * 0.5f + RandFloat(-55.0f, 55.0f) * dpi,
            -RandFloat(30.0f, 80.0f) * dpi,
            RandFloat(5.0f, 9.0f) * dpi,
            RandFloat(0.4f, 0.8f),
            0.0f,
            RandFloat(0.75f, 0.96f)
        );
    }
    m_fallingSlabs.clear();
    for (auto& wi : m_winIcicles) {
        DetachWindowIcicle(wi, RandFloat(-55.0f, 55.0f) * dpi, 20.0f * dpi, 0.4f);
    }
    for (auto& ws : m_wireSnow) ws = 0.0f;
    m_snowCapsGPU.clear();
    EmitSound(SoundEventKind::SnowBrush, 1.0f, 1.0f);
}

void MonitorScene::DropAllIcicles() {
    const float w = std::max(static_cast<float>(m_width), 1.0f);
    for (auto& ic : m_icicles) {
        if (ic.state == IcicleState::Hanging && ic.growth >= 0.30f) {
            ic.cascadeDelay = (ic.anchorX / w) * 0.55f + RandFloat(0.0f, 0.07f);
            ic.crack = 0.65f;
        }
    }
    for (auto& wi : m_winIcicles) {
        DetachWindowIcicle(wi, RandFloat(-45.0f, 45.0f) * m_dpiScale, 25.0f * m_dpiScale, 0.5f);
    }
}

void MonitorScene::RegrowAllIcicles() {
    for (auto& ic : m_icicles) {
        ic.state = IcicleState::Hanging;
        ic.growth = 1.0f;
        ic.regrowCooldown = 0.0f;
        ic.wobbleAngle = 0.0f;
        ic.wobbleVel = 0.0f;
        ic.crack = 0.0f;
        ic.cascadeDelay = -1.0f;
        ic.waterRun = 0.0f;
    }
}

void MonitorScene::Update(
    float dt,
    float totalTime,
    const AppConfig& cfg,
    const CursorState& cursor,
    const std::vector<SnowSurface>& surfaces
) {
    dt = std::clamp(dt, 0.0f, 0.05f);
    const float dpi = m_dpiScale;
    const float w = static_cast<float>(m_width);
    const float h = static_cast<float>(m_height);

    float weatherWindScale = 1.0f;
    float weatherTurbScale = 1.0f;
    float weatherFallScale = 1.0f;
    float weatherGustBoost = 0.0f;
    if (cfg.liveWeather) {
        const float wWave1 = 0.5f + 0.5f * std::sin(totalTime * 0.068f + m_monitorSeed * 1.9f);
        const float wWave2 = 0.5f + 0.5f * std::sin(totalTime * 0.172f + m_monitorSeed * 4.7f);
        const float squall = std::pow(wWave1 * 0.65f + wWave2 * 0.35f, 2.2f);
        weatherWindScale = 0.58f + 1.15f * squall;
        weatherTurbScale = 0.72f + 0.80f * squall;
        weatherFallScale = 0.86f + 0.28f * squall;
        weatherGustBoost = squall;
    }

    float styleWindMul = 1.0f;
    float styleTurbAmp = 34.0f;
    float styleFlutterLift = 0.22f;
    switch (cfg.snowStyle) {
    case SnowStyle::Snowstorm:
        styleWindMul = 1.55f;
        styleTurbAmp = 82.0f;
        styleFlutterLift = 0.24f;
        break;
    case SnowStyle::MinimalDots:
        styleWindMul = 0.78f;
        styleTurbAmp = 20.0f;
        styleFlutterLift = 0.10f;
        break;
    case SnowStyle::Classic:
    default:
        styleWindMul = 1.0f;
        styleTurbAmp = 38.0f;
        styleFlutterLift = 0.24f;
        break;
    }

    const float densityWindMul = (cfg.snowDensity == SnowDensity::Blizzard) ? 1.85f
                               : (cfg.snowDensity == SnowDensity::Light)    ? 0.72f : 1.0f;

    const float slowBreeze = std::sin(totalTime * 0.17f + m_monitorSeed) * 20.0f
                           + std::sin(totalTime * 0.43f + 1.35f) * 12.0f
                           + std::cos(totalTime * 0.09f + m_monitorSeed * 3.1f) * 14.0f;
    const float gustEnv = 0.5f + 0.5f * std::sin(totalTime * 0.31f + m_monitorSeed * 2.1f);
    const float gustBurst = Clamp01(gustEnv * gustEnv * gustEnv + weatherGustBoost * 0.45f);
    m_weatherGust = gustBurst;

    const bool strongStorm = (cfg.snowStyle == SnowStyle::Snowstorm || cfg.snowDensity == SnowDensity::Blizzard);
    const float prevailing = strongStorm ? (52.0f + 88.0f * gustBurst) : (4.0f + 26.0f * gustBurst);
    const float macroWindX = (prevailing + slowBreeze) * dpi * styleWindMul * densityWindMul * weatherWindScale;
    const float turbAmp = styleTurbAmp * (0.75f + 0.55f * gustBurst) * densityWindMul * weatherTurbScale;
    const float gustWaveSpeed = strongStorm ? (1.65f + 0.75f * gustBurst) : (0.95f + 0.45f * gustBurst);

    for (auto& ed : m_ambientEddies) {
        ed.x += (ed.vx + macroWindX * 0.18f) * dt;
        ed.y += ed.vy * dt;
        const float pad = ed.radius;
        if (ed.x < -pad) ed.x += w + pad * 2.0f;
        if (ed.x > w + pad) ed.x -= w + pad * 2.0f;
        if (ed.y < -pad) ed.y += h + pad * 2.0f;
        if (ed.y > h + pad) ed.y -= h + pad * 2.0f;
    }

    UpdateCursorWakes(dt, macroWindX, cursor, cfg.mouseInteraction && cfg.showSnow);

    const bool allowSnowAccum = cfg.showWindowSnow || cfg.showUiElementSnow;
    const bool allowWinIcicles = cfg.showWindowIcicles && cfg.showIcicles && cfg.showWindowSnow;
    SyncSurfaces(surfaces, dt, allowSnowAccum, allowWinIcicles);
    if (allowSnowAccum) {
        ResolveLedgeInteractions(dt, allowWinIcicles);
    }

    if (cfg.showGarland) {
        UpdateGarlandWireAndBulbs(dt, totalTime, macroWindX, gustWaveSpeed, cfg, cursor);
    }

    m_snowGPU.clear();
    m_snowBlurBackGPU.clear();
    m_snowBlurFrontGPU.clear();

    if (cfg.showSnow) {
        const bool mouseActive = cfg.mouseInteraction && cursor.valid;
        const float hoverRadius = 46.0f * dpi;
        const float hoverRadiusSq = hoverRadius * hoverRadius;

        const float sweepRadius = 92.0f * dpi;
        const float sweepRadiusSq = sweepRadius * sweepRadius;
        const float curSegAx = cursor.hasPrev ? cursor.prevLocalX : cursor.localX;
        const float curSegAy = cursor.hasPrev ? cursor.prevLocalY : cursor.localY;
        const float curSegBx = cursor.localX;
        const float curSegBy = cursor.localY;
        const float segDx = curSegBx - curSegAx;
        const float segDy = curSegBy - curSegAy;
        const float segLen = std::hypot(segDx, segDy);
        const bool hasSweep = mouseActive && cursor.hasPrev && segLen >= 0.5f * dpi && segLen <= 520.0f * dpi;
        const float cursorSpeed = (hasSweep && dt > 1e-4f) ? (segLen / dt) : 0.0f;
        const float sweepSpeedNorm = hasSweep ? (cursorSpeed / (cursorSpeed + 180.0f * dpi)) : 0.0f;
        const float sweepExposure = hasSweep ? std::min(segLen / (sweepRadius * 0.58f), 1.35f) : 0.0f;
        const float segInvLen = hasSweep ? (1.0f / std::max(segLen, 1e-4f)) : 0.0f;
        const float curDirX = segDx * segInvLen;
        const float curDirY = segDy * segInvLen;
        const float curPerpX = -curDirY;
        const float curPerpY =  curDirX;
        const float curMinX = std::min(curSegAx, curSegBx) - sweepRadius;
        const float curMaxX = std::max(curSegAx, curSegBx) + sweepRadius;
        const float curMinY = std::min(curSegAy, curSegBy) - sweepRadius;
        const float curMaxY = std::max(curSegAy, curSegBy) + sweepRadius;
        const float snowLightMaxDist = 230.0f * dpi;

        for (size_t i = 0; i < m_flakes.size(); ++i) {
            auto& f = m_flakes[i];
            const float prevX = f.x;
            const float prevY = f.y;

            AirFlowSample air = SampleAirFlow(f.x, f.y, totalTime, macroWindX, gustBurst, turbAmp, gustWaveSpeed);

            f.flutterPhase += f.flutterFreq * (1.0f + 0.22f * air.gust) * dt;
            const float flutterCos = std::cos(f.flutterPhase);
            const float glideVx = flutterCos * f.flutterAmp;
            const float liftFactor = 1.0f - styleFlutterLift * std::abs(flutterCos);

            const float depthParallax = 0.34f + 0.88f * f.depth;
            float targetVx = air.vx * depthParallax + glideVx;
            float targetVy = f.terminalVy * weatherFallScale * liftFactor + air.vy * depthParallax * 0.72f;

            if (allowSnowAccum && !m_ledges.empty()) {
                for (const auto& ledge : m_ledges) {
                    if (ledge.kind != SurfaceKind::WindowTop || ledge.visibleSpans.empty()) continue;
                    const float dyTop = ledge.y - f.y;
                    if (dyTop >= -6.0f * dpi && dyTop <= 30.0f * dpi) {
                        const float dLeft = f.x - ledge.fullX0;
                        const float dRight = f.x - ledge.fullX1;
                        if (std::abs(dLeft) < 28.0f * dpi) {
                            float u = 1.0f - std::abs(dLeft) / (28.0f * dpi);
                            targetVx -= (26.0f * dpi) * u;
                            targetVy -= (18.0f * dpi) * u;
                        } else if (std::abs(dRight) < 28.0f * dpi) {
                            float u = 1.0f - std::abs(dRight) / (28.0f * dpi);
                            targetVx += (26.0f * dpi) * u;
                            targetVy -= (18.0f * dpi) * u;
                        }
                    }

                    const float winSpeedSq = ledge.smoothWinVx * ledge.smoothWinVx + ledge.smoothWinVy * ledge.smoothWinVy;
                    if (winSpeedSq > (150.0f * dpi) * (150.0f * dpi) &&
                        f.x >= ledge.fullX0 - 32.0f * dpi && f.x <= ledge.fullX1 + 32.0f * dpi &&
                        dyTop >= -16.0f * dpi && dyTop <= 58.0f * dpi) {
                        const float vertProx = 1.0f - std::abs(dyTop - 18.0f * dpi) / (40.0f * dpi);
                        if (vertProx > 0.0f) {
                            const float edgeNorm = std::clamp(
                                (f.x - 0.5f * (ledge.fullX0 + ledge.fullX1)) / std::max(0.5f * (ledge.fullX1 - ledge.fullX0), 40.0f * dpi),
                                -1.0f, 1.0f
                            );
                            const float pushScale = vertProx * vertProx * 0.24f;
                            targetVx += std::clamp(ledge.smoothWinVx * pushScale + edgeNorm * (-ledge.smoothWinVy) * pushScale * 0.65f, -220.0f * dpi, 220.0f * dpi);
                            targetVy += std::clamp(ledge.smoothWinVy * pushScale * 0.72f, -180.0f * dpi, 140.0f * dpi);
                        }
                    }
                }
            }

            const float kDrag = std::clamp(f.drag / std::max(f.mass, 0.25f), 1.4f, 3.6f);
            const float dragBlend = 1.0f - std::exp(-kDrag * dt);
            f.vx += (targetVx - f.vx) * dragBlend;
            f.vy += (targetVy - f.vy) * dragBlend;

            float extraSpinTorque = 0.0f;
            const float depthResp = 0.56f + 0.58f * f.depth;

            if (mouseActive) {
                const float hx = f.x - cursor.localX;
                const float hy = f.y - cursor.localY;
                const float hSq = hx * hx + hy * hy;
                if (hSq < hoverRadiusSq) {
                    const float dist = std::sqrt(hSq);
                    const float u = 1.0f - dist / hoverRadius;
                    const float hoverFall = u * u * depthResp;
                    float nx = 0.0f, ny = 0.0f;
                    if (dist > 0.75f) { nx = hx / dist; ny = hy / dist; }
                    else { nx = (f.twinklePhase > kPi) ? 1.0f : -1.0f; ny = -0.35f; }
                    f.vx += (nx * 195.0f * dpi) * hoverFall * dt * 8.5f;
                    f.vy += (std::min(ny, 0.12f) * 115.0f * dpi - 36.0f * dpi) * hoverFall * dt * 6.5f;
                    extraSpinTorque += (nx >= 0.0f ? 1.0f : -1.0f) * hoverFall * 6.0f;
                }
            }

            if (hasSweep &&
                f.x >= curMinX && f.x <= curMaxX &&
                f.y >= curMinY && f.y <= curMaxY) {
                float segT = 0.0f;
                float dSq = PointToSegmentDistSq(f.x, f.y, curSegAx, curSegAy, curSegBx, curSegBy, &segT);
                if (dSq < sweepRadiusSq) {
                    const float cx = curSegAx + segDx * segT;
                    const float cy = curSegAy + segDy * segT;
                    const float rx = f.x - cx;
                    const float ry = f.y - cy;
                    const float dist = std::sqrt(dSq);
                    const float fall = Smoothstep(sweepRadius, 0.0f, dist);

                    const float side = rx * curPerpX + ry * curPerpY;
                    const float sideSign = (std::abs(side) > 0.1f)
                        ? ((side >= 0.0f) ? 1.0f : -1.0f)
                        : ((f.twinklePhase > kPi) ? 1.0f : -1.0f);

                    float radX = curPerpX * sideSign;
                    float radY = curPerpY * sideSign;
                    if (dist > 0.75f) {
                        const float invDist = 1.0f / dist;
                        radX = radX * 0.62f + (rx * invDist) * 0.38f;
                        radY = radY * 0.62f + (ry * invDist) * 0.38f;
                        const float rLen = std::hypot(radX, radY);
                        if (rLen > 1e-4f) { radX /= rLen; radY /= rLen; }
                    }

                    const float tangX = -radY * sideSign;
                    const float tangY =  radX * sideSign;
                    const float followX = curDirX * 72.0f * dpi;
                    const float followY = std::min(curDirY, 0.20f) * 48.0f * dpi - 32.0f * dpi;

                    const float hit = fall * sweepSpeedNorm * sweepExposure * depthResp;
                    const float addVx = (radX * 155.0f * dpi + tangX * 92.0f * dpi + followX) * hit;
                    const float addVy = (radY * 110.0f * dpi + tangY * 82.0f * dpi + followY) * hit;

                    const float maxDownVy = std::max(f.terminalVy * 1.38f, 240.0f * dpi);
                    f.vx = std::clamp(f.vx + addVx, -440.0f * dpi, 440.0f * dpi);
                    f.vy = std::clamp(f.vy + addVy, -260.0f * dpi, maxDownVy);

                    f.rotVel = std::clamp(f.rotVel + sideSign * fall * sweepSpeedNorm * sweepExposure * 9.0f, -14.0f, 14.0f);
                    f.tiltVel = std::clamp(f.tiltVel + sideSign * fall * sweepSpeedNorm * 6.0f, -9.0f, 9.0f);
                }
            }

            if (!m_wakes.empty()) {
                for (const auto& wk : m_wakes) {
                    const float rx = f.x - wk.x;
                    const float ry = f.y - wk.y;
                    const float rSq = rx * rx + ry * ry;
                    const float maxR = wk.radius;
                    if (rSq >= maxR * maxR || rSq < 1.0f) continue;

                    const float lifeFade = 1.0f - Smoothstep(0.10f, 1.0f, wk.age / std::max(wk.maxAge, 0.01f));
                    const float dist = std::sqrt(rSq);
                    const float rCore = maxR * 0.30f;
                    const float profile = (dist / (rSq + rCore * rCore)) * rCore * 1.85f * (1.0f - dist / maxR);
                    const float tangX = -ry / dist;
                    const float tangY =  rx / dist;
                    const float gain = lifeFade * profile * depthResp * dt * 3.8f;

                    const float maxDownVy = std::max(f.terminalVy * 1.38f, 240.0f * dpi);
                    f.vx = std::clamp(f.vx + (tangX * wk.swirl) * gain, -440.0f * dpi, 440.0f * dpi);
                    f.vy = std::clamp(f.vy + (tangY * wk.swirl * 0.75f) * gain, -260.0f * dpi, maxDownVy);
                    extraSpinTorque += (wk.swirl >= 0.0f ? 1.0f : -1.0f) * lifeFade * profile * 6.5f;
                }
            }

            const float shearTorque = (targetVx - f.vx) / std::max(150.0f * dpi, 1.0f);
            const float targetRotVel = f.baseRotVel + air.curl * 1.50f + shearTorque;
            f.rotVel += (targetRotVel - f.rotVel) * (1.0f - std::exp(-2.6f * dt)) + extraSpinTorque * dt * 4.5f;
            f.rotVel = std::clamp(f.rotVel, -14.0f, 14.0f);

            const float targetTiltVel = f.baseTiltVel + air.curl * 1.25f + std::abs(shearTorque) * 0.9f;
            f.tiltVel += (targetTiltVel - f.tiltVel) * (1.0f - std::exp(-2.2f * dt));
            f.tiltVel = std::clamp(f.tiltVel, -9.0f, 9.0f);

            f.x += f.vx * dt;
            f.y += f.vy * dt;
            f.rotation += f.rotVel * dt;
            f.tiltAngle += f.tiltVel * dt;

            bool landed = false;
            if (allowSnowAccum && f.stickProb > 0.0f && f.vy > 0.0f && !m_ledges.empty()) {
                LedgeState* hitLedge = nullptr;
                float hitSurfY = std::numeric_limits<float>::max();
                float hitX = f.x;

                const float minFlakeX = std::min(prevX, f.x);
                const float maxFlakeX = std::max(prevX, f.x);

                for (auto& ledge : m_ledges) {
                    if (ledge.heights.empty() || ledge.visibleSpans.empty()) continue;
                    if (ledge.id == f.lastSkippedLedgeId) continue;
                    if (maxFlakeX < ledge.fullX0 || minFlakeX > ledge.fullX1) continue;

                    const float visualBaseY = ledge.y + ledge.liftY;
                    if (prevY > visualBaseY + 3.0f * dpi || f.y < visualBaseY - ledge.maxSnowHeight * 1.4f - 3.0f * dpi) continue;

                    auto sampleLedgeH = [&](float worldX) -> float {
                        const float exactIdx = std::clamp(
                            (worldX - ledge.fullX0) / ledge.cellWidth,
                            0.0f,
                            static_cast<float>(ledge.heights.size() - 1)
                        );
                        const int ci0 = static_cast<int>(std::floor(exactIdx));
                        const int ci1 = std::min(ci0 + 1, static_cast<int>(ledge.heights.size()) - 1);
                        const float frac = exactIdx - static_cast<float>(ci0);
                        return ledge.heights[static_cast<size_t>(ci0)] * (1.0f - frac)
                             + ledge.heights[static_cast<size_t>(ci1)] * frac;
                    };

                    const float estSurfY = visualBaseY - sampleLedgeH(std::clamp(f.x, ledge.fullX0, ledge.fullX1));
                    const float dy = f.y - prevY;
                    const float t = (dy > 1e-4f) ? Clamp01((estSurfY - prevY) / dy) : 1.0f;
                    const float crossX = prevX + (f.x - prevX) * t;
                    if (crossX < ledge.fullX0 || crossX > ledge.fullX1) continue;
                    if (!IsXInSpans(ledge.visibleSpans, crossX)) continue;

                    const float surfY = visualBaseY - sampleLedgeH(crossX);
                    if (surfY < 0.0f || surfY > h - 2.0f * dpi) continue;

                    if (prevY <= surfY + 2.5f * dpi && f.y >= surfY - 1.0f * dpi) {
                        if (surfY < hitSurfY) {
                            hitSurfY = surfY;
                            hitLedge = &ledge;
                            hitX = crossX;
                        }
                    }
                }

                if (hitLedge) {
                    if (std::abs(hitLedge->smoothWinVy) > 320.0f * dpi) {
                        f.x = hitX;
                        f.y = hitSurfY - 2.0f * dpi;
                        f.vy = std::min(f.vy, hitLedge->smoothWinVy * 0.25f) - RandFloat(20.0f, 55.0f) * dpi;
                        f.vx += hitLedge->smoothWinVx * 0.25f + RandFloat(-35.0f, 35.0f) * dpi;
                        f.lastSkippedLedgeId = 0;
                    } else {
                        float ledgeStickMul = 1.0f;
                        if (hitLedge->kind == SurfaceKind::UiElement) {
                            ledgeStickMul = 0.68f;
                        } else if (hitLedge->kind == SurfaceKind::Taskbar) {
                            ledgeStickMul = 1.35f;
                        }
                        const float effStickProb = (f.bounceCount > 0)
                            ? 1.0f
                            : Clamp01(f.stickProb * ledgeStickMul);

                        if (RandFloat(0.0f, 1.0f) < effStickProb) {
                            const float kindScale = (hitLedge->kind == SurfaceKind::UiElement) ? 0.65f : 1.0f;
                            const float amount = (0.78f * dpi + std::min(f.radius, 12.0f * dpi) * 0.28f) * kindScale;

                            if (f.bounceCount == 0 && std::abs(f.vx) > 90.0f * dpi && RandFloat(0.0f, 1.0f) < 0.36f) {
                                DepositSnowOnLedge(*hitLedge, hitX, amount * 0.35f, f.radius);
                                f.x = hitX;
                                f.y = hitSurfY - 2.0f * dpi;
                                f.vy = -RandFloat(18.0f, 52.0f) * dpi;
                                f.vx *= 0.80f;
                                f.rotVel += (f.vx >= 0.0f ? 4.2f : -4.2f);
                                f.bounceCount = 1;
                                f.lastSkippedLedgeId = 0;
                            } else {
                                DepositSnowOnLedge(*hitLedge, hitX, amount, f.radius);
                                if (f.radius > 7.5f * dpi && RandFloat(0.0f, 1.0f) < 0.22f) {
                                    SpawnDebris(
                                        hitX, hitSurfY - 1.5f * dpi,
                                        f.vx * 0.18f + RandFloat(-18.0f, 18.0f) * dpi,
                                        -RandFloat(8.0f, 22.0f) * dpi,
                                        RandFloat(3.5f, 6.2f) * dpi,
                                        RandFloat(0.24f, 0.45f),
                                        0.0f,
                                        0.90f
                                    );
                                }
                                SpawnFlake(f, false);
                                landed = true;
                            }
                        } else {
                            f.lastSkippedLedgeId = hitLedge->id;
                        }
                    }
                }
            }

            if (!landed) {
                float margin = f.radius + 36.0f * dpi;
                if (f.x < -margin) {
                    f.x += w + margin * 2.0f;
                    f.lastSkippedLedgeId = 0;
                }
                if (f.x > w + margin) {
                    f.x -= w + margin * 2.0f;
                    f.lastSkippedLedgeId = 0;
                }

                if (f.y > h + margin) {
                    SpawnFlake(f, false);
                }
            }

            float topFade = Smoothstep(-f.radius, 32.0f * dpi, f.y);
            float bottomFade = 1.0f - Smoothstep(h - 42.0f * dpi, h + f.radius, f.y);

            float lr = 0.0f, lg = 0.0f, lb = 0.0f, lamt = 0.0f;
            SampleGarlandLight(f.x, f.y, snowLightMaxDist, cfg.showGarland, lr, lg, lb, lamt);

            SnowInstance inst{};
            inst.x = f.x;
            inst.y = f.y;
            inst.radius = f.radius;
            inst.rotation = f.rotation;
            inst.vx = f.vx;
            inst.vy = f.vy;
            inst.blurAmount = f.blurAmount;
            inst.streakScale = f.streakScale;
            inst.alpha = f.baseAlpha * topFade * bottomFade;
            inst.style = f.style;
            inst.twinklePhase = f.twinklePhase + std::abs(f.rotVel) * 0.22f;
            inst.depth = f.depth;
            inst.lightR = lr * lamt;
            inst.lightG = lg * lamt;
            inst.lightB = lb * lamt;
            const bool customClassicShape = (m_currentStyle == SnowStyle::Classic && m_currentShape != SnowShape::Classic);
            inst.tiltCos = ((m_currentStyle == SnowStyle::Classic && (f.style >= 0.38f || (customClassicShape && f.style >= 0.14f))) ||
                            (m_currentStyle == SnowStyle::Snowstorm && f.style >= 0.34f))
                ? std::cos(f.tiltAngle)
                : 1.0f;

            if (f.blurPass == 1) {
                m_snowBlurBackGPU.push_back(inst);
            } else if (f.blurPass == 2) {
                m_snowBlurFrontGPU.push_back(inst);
            } else {
                m_snowGPU.push_back(inst);
            }
        }
    }

    if (allowSnowAccum) {
        RelaxLedges(dt, macroWindX, cfg);
        UpdateFallingSlabs(dt, totalTime, macroWindX, allowSnowAccum);
        if (cfg.mouseInteraction && !cursor.overSettings) {
            BrushSnowWithCursor(cursor, dt);
        }
        BuildSnowCapGPU(cfg.showGarland);
    }

    m_iciclesGPU.clear();
    m_dropsGPU.clear();

    if (cfg.showIcicles) {
        const float maxBounceDist = 135.0f * dpi;

        if (cfg.mouseInteraction && cursor.valid && !cursor.overSettings) {
            if (cursor.leftClicked && cursor.localY <= 150.0f * dpi) {
                for (size_t i = 0; i < m_icicles.size(); ++i) {
                    const auto& ic = m_icicles[i];
                    if (ic.state != IcicleState::Hanging || ic.growth < 0.30f) continue;

                    float curLen = ic.baseLength * ic.growth;
                    float curWidth = ic.baseWidth * (0.45f + 0.55f * ic.growth);
                    float hitHalfW = std::max(curWidth * 0.95f, 14.0f * dpi);

                    if (cursor.localY >= ic.anchorTopY - 6.0f * dpi &&
                        cursor.localY <= ic.anchorTopY + curLen + 10.0f * dpi &&
                        std::abs(cursor.localX - ic.anchorX) <= hitHalfW) {
                        float hitFrac = Clamp01((cursor.localY - ic.anchorTopY) / std::max(curLen, 1.0f));
                        float dir = (cursor.localX >= ic.anchorX) ? -1.0f : 1.0f;
                        SnapIcicle(i, dir * RandFloat(55.0f, 130.0f) * dpi, 42.0f * dpi, hitFrac);
                    }
                }
            }

            if (cursor.hasPrev) {
                float minY = std::min(cursor.prevLocalY, cursor.localY);
                if (minY <= 145.0f * dpi) {
                    float segLen = std::hypot(cursor.localX - cursor.prevLocalX, cursor.localY - cursor.prevLocalY);
                    float cursorSpeed = (dt > 1e-4f) ? (segLen / dt) : 0.0f;
                    if (cursorSpeed >= 25.0f * dpi) {
                        for (size_t i = 0; i < m_icicles.size(); ++i) {
                            auto& ic = m_icicles[i];
                            if (ic.state != IcicleState::Hanging || ic.growth < 0.30f) continue;

                            float curLen = ic.baseLength * ic.growth;
                            float curWidth = ic.baseWidth * (0.45f + 0.55f * ic.growth);
                            float totalAng = ic.baseAngle + ic.wobbleAngle;
                            float tipX = ic.anchorX + std::sin(totalAng) * curLen;
                            float tipY = ic.anchorTopY + std::cos(totalAng) * curLen;

                            float hitFrac = 0.5f;
                            float dist = SegmentToSegmentDist(
                                cursor.prevLocalX, cursor.prevLocalY,
                                cursor.localX, cursor.localY,
                                ic.anchorX, ic.anchorTopY, tipX, tipY, hitFrac
                            );

                            float hitR = curWidth * 0.65f + 6.0f * dpi;
                            if (dist <= hitR) {
                                if (cursorSpeed >= 220.0f * dpi) {
                                    SnapIcicle(i, cursor.velX * 0.30f, cursor.velY * 0.18f, hitFrac);
                                } else {
                                    float push = std::clamp(cursor.velX / (140.0f * dpi), -4.5f, 4.5f);
                                    ic.wobbleVel += push * (0.4f + 0.6f * hitFrac) * dt * 32.0f;
                                    ic.crack = Clamp01(ic.crack + dt * (2.2f + cursorSpeed / (130.0f * dpi)));
                                    if (ic.crack >= 1.0f) {
                                        SnapIcicle(i, cursor.velX * 0.35f, 32.0f * dpi, hitFrac);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        for (auto& ic : m_icicles) ic.waterRun = 0.0f;

        for (auto& drop : m_drops) {
            if (drop.icicleIndex < 0 || static_cast<size_t>(drop.icicleIndex) >= m_icicles.size()) continue;
            auto& ic = m_icicles[static_cast<size_t>(drop.icicleIndex)];
            const float curLen = ic.baseLength * ic.growth;
            const float totalAng = ic.baseAngle + ic.wobbleAngle;
            const float tipX = ic.anchorX + std::sin(totalAng) * (curLen - 1.5f * dpi);
            const float tipY = ic.anchorTopY + std::cos(totalAng) * (curLen - 1.5f * dpi);

            float l1r, l1g, l1b, l1a, l2r, l2g, l2b, l2a;
            SampleDualBulbLight(ic.anchorX, ic.anchorTopY + curLen * 0.5f, ic.leftBulb, ic.rightBulb, maxBounceDist, cfg.showGarland,
                                l1r, l1g, l1b, l1a, l2r, l2g, l2b, l2a);
            const float warmthBoost = 1.0f + (l1a + l2a) * 0.65f;
            const float tintR = l1r * l1a * 0.6f + l2r * l2a * 0.6f;
            const float tintG = l1g * l1a * 0.6f + l2g * l2a * 0.6f;
            const float tintB = l1b * l1a * 0.6f + l2b * l2a * 0.6f;

            if (drop.phase == 0) {
                if (ic.state != IcicleState::Hanging || ic.growth < 0.78f) continue;
                drop.cooldown -= dt * warmthBoost;
                if (drop.cooldown <= 0.0f) {
                    drop.phase = 1;
                    drop.runProgress = 0.14f;
                    drop.runDuration = RandFloat(0.65f, 1.20f);
                }
            } else if (drop.phase == 1) {
                if (ic.state != IcicleState::Hanging || ic.growth < 0.78f) {
                    drop.phase = 0;
                    drop.cooldown = RandFloat(2.0f, 6.0f);
                    continue;
                }
                drop.runProgress += dt / std::max(drop.runDuration, 0.25f);
                ic.waterRun = Clamp01(drop.runProgress);
                if (drop.runProgress >= 1.0f) {
                    drop.phase = 2;
                    drop.growProgress = 0.0f;
                    drop.growDuration = RandFloat(1.3f, 2.5f);
                }
            } else if (drop.phase == 2) {
                if (ic.state != IcicleState::Hanging || ic.growth < 0.78f) {
                    drop.phase = 0;
                    drop.growProgress = 0.0f;
                    continue;
                }
                drop.growProgress += (dt * warmthBoost) / std::max(drop.growDuration, 0.4f);
                float g = Clamp01(drop.growProgress);
                drop.x = tipX;
                drop.y = tipY + g * 3.0f * dpi;
                drop.radius = (1.3f + 2.2f * g) * dpi;
                ic.waterRun = 0.96f;

                DropInstance inst{};
                inst.x = drop.x;
                inst.y = drop.y;
                inst.radius = drop.radius;
                inst.stretch = 1.15f + 0.40f * g;
                inst.alpha = Smoothstep(0.0f, 0.25f, g) * 0.92f;
                inst.tintR = tintR;
                inst.tintG = tintG;
                inst.tintB = tintB;
                m_dropsGPU.push_back(inst);

                if (drop.growProgress >= 1.0f) {
                    drop.phase = 3;
                    drop.vx = macroWindX * 0.16f;
                    drop.vy = 26.0f * dpi;
                }
            } else {
                const float prevDropY = drop.y;
                drop.vx += (macroWindX * 0.30f - drop.vx) * (1.0f - std::exp(-1.8f * dt));
                drop.vy += 520.0f * dpi * dt;
                drop.x += drop.vx * dt;
                drop.y += drop.vy * dt;

                bool splashed = false;
                if (allowSnowAccum && drop.y > tipY + 18.0f * dpi) {
                    for (auto& ledge : m_ledges) {
                        if (drop.x < ledge.fullX0 || drop.x > ledge.fullX1) continue;
                        if (IsXInSpans(ledge.visibleSpans, drop.x)) {
                            int ci = std::clamp(
                                static_cast<int>(std::floor((drop.x - ledge.fullX0) / ledge.cellWidth)),
                                0, static_cast<int>(ledge.heights.size()) - 1
                            );
                            float surfY = ledge.y + ledge.liftY - ledge.heights[static_cast<size_t>(ci)];
                            if (prevDropY <= surfY + 6.0f * dpi && drop.y >= surfY - 1.0f * dpi) {
                                SpawnWaterSplash(drop.x, surfY, drop.vx, &ledge);
                                splashed = true;
                                break;
                            }
                        }
                    }
                }
                if (!splashed && drop.y >= h - 3.0f * dpi) {
                    SpawnWaterSplash(drop.x, h - 3.0f * dpi, drop.vx, nullptr);
                    splashed = true;
                }

                if (splashed || drop.x < -40.0f * dpi || drop.x > w + 40.0f * dpi) {
                    drop.phase = 0;
                    drop.growProgress = 0.0f;
                    drop.runProgress = 0.0f;
                    drop.cooldown = RandFloat(3.5f, 11.5f);
                } else {
                    DropInstance inst{};
                    inst.x = drop.x;
                    inst.y = drop.y;
                    inst.radius = drop.radius * 0.92f;
                    inst.stretch = std::clamp(1.35f + drop.vy / (270.0f * dpi), 1.35f, 2.45f);
                    inst.alpha = 0.90f;
                    inst.tintR = tintR * 0.65f;
                    inst.tintG = tintG * 0.65f;
                    inst.tintB = tintB * 0.65f;
                    m_dropsGPU.push_back(inst);
                }
            }
        }

        for (size_t i = 0; i < m_icicles.size(); ++i) {
            auto& ic = m_icicles[i];

            float refX = (ic.state == IcicleState::Falling) ? ic.fallX : ic.anchorX;
            float refY = (ic.state == IcicleState::Falling) ? ic.fallY : (ic.anchorTopY + ic.baseLength * 0.35f);
            float l1r, l1g, l1b, l1a, l2r, l2g, l2b, l2a;
            SampleDualBulbLight(refX, refY, ic.leftBulb, ic.rightBulb, maxBounceDist, cfg.showGarland,
                                l1r, l1g, l1b, l1a, l2r, l2g, l2b, l2a);

            if (ic.state == IcicleState::Hanging && ic.cascadeDelay >= 0.0f) {
                ic.cascadeDelay -= dt;
                ic.wobbleVel += RandFloat(-18.0f, 18.0f) * dt;
                if (ic.cascadeDelay <= 0.0f) {
                    SnapIcicle(i, RandFloat(-55.0f, 75.0f) * dpi, 30.0f * dpi, 0.55f);
                }
            }

            if (ic.state == IcicleState::Hanging) {
                if (ic.growth < 1.0f) {
                    ic.growth = std::min(1.0f, ic.growth + dt / std::max(ic.regrowDuration, 2.0f));
                }

                if (std::abs(macroWindX) > 65.0f * dpi && ic.baseLength > 34.0f * dpi) {
                    float gustPush = (macroWindX / std::max(460.0f * dpi, 1.0f)) * (0.4f + 0.6f * gustBurst);
                    float tremor = std::sin(totalTime * (12.0f + ic.seed * 1.4f) + ic.shimmerPhase * kTwoPi);
                    ic.wobbleVel += gustPush * tremor * (ic.baseLength / (65.0f * dpi)) * dt * 8.5f;
                }

                float springAcc = -145.0f * ic.wobbleAngle - 7.8f * ic.wobbleVel;
                ic.wobbleVel += springAcc * dt;
                ic.wobbleAngle = std::clamp(ic.wobbleAngle + ic.wobbleVel * dt, -0.45f, 0.45f);

                if (ic.cascadeDelay < 0.0f && ic.crack > 0.0f) {
                    ic.crack = std::max(0.0f, ic.crack - dt * 0.45f);
                }

                float curLen = ic.baseLength * ic.growth;
                float curWidth = ic.baseWidth * (0.45f + 0.55f * ic.growth);
                if (curLen > 2.0f * dpi) {
                    IcicleInstance gpu{};
                    gpu.x = ic.anchorX;
                    gpu.y = ic.anchorTopY;
                    gpu.width = curWidth;
                    gpu.length = curLen;
                    gpu.seed = ic.seed;
                    gpu.shimmerPhase = ic.shimmerPhase;
                    gpu.angle = ic.baseAngle + ic.wobbleAngle;
                    gpu.pivotFrac = 0.0f;
                    gpu.lightR = l1r; gpu.lightG = l1g; gpu.lightB = l1b; gpu.lightAmt = l1a;
                    gpu.light2R = l2r; gpu.light2G = l2g; gpu.light2B = l2b; gpu.light2Amt = l2a;
                    gpu.broken = 0.0f;
                    gpu.crack = ic.crack;
                    gpu.alpha = Smoothstep(0.0f, 0.18f, ic.growth);
                    gpu.waterRun = ic.waterRun;
                    m_iciclesGPU.push_back(gpu);
                }
            } else if (ic.state == IcicleState::Falling) {
                {
                    IcicleInstance stub{};
                    stub.x = ic.anchorX;
                    stub.y = ic.anchorTopY;
                    stub.width = ic.baseWidth * 0.92f;
                    stub.length = std::min(15.0f * dpi, ic.baseLength * 0.28f);
                    stub.seed = ic.seed;
                    stub.shimmerPhase = ic.shimmerPhase;
                    stub.angle = ic.baseAngle;
                    stub.pivotFrac = 0.0f;
                    stub.lightR = l1r; stub.lightG = l1g; stub.lightB = l1b; stub.lightAmt = l1a * 0.7f;
                    stub.light2R = l2r; stub.light2G = l2g; stub.light2B = l2b; stub.light2Amt = l2a * 0.7f;
                    stub.broken = 2.0f;
                    stub.crack = 0.0f;
                    stub.alpha = 0.88f;
                    stub.waterRun = 0.0f;
                    m_iciclesGPU.push_back(stub);
                }

                float prevLowestY = ic.fallY + std::abs(std::cos(ic.fallAngle)) * (ic.fallLength * 0.55f);
                ic.fallVy += 980.0f * dpi * dt;
                ic.fallX += ic.fallVx * dt;
                ic.fallY += ic.fallVy * dt;
                ic.fallAngle += ic.fallAngVel * dt;
                float lowestY = ic.fallY + std::abs(std::cos(ic.fallAngle)) * (ic.fallLength * 0.55f);

                bool shattered = false;
                if (allowSnowAccum && ic.fallY > ic.anchorTopY + ic.fallLength * 0.55f + 16.0f * dpi) {
                    for (auto& ledge : m_ledges) {
                        if (ic.fallX < ledge.fullX0 || ic.fallX > ledge.fullX1) continue;
                        if (lowestY >= ledge.y - 2.0f * dpi && prevLowestY <= ledge.y + 22.0f * dpi &&
                            IsXInSpans(ledge.visibleSpans, ic.fallX)) {
                            ShatterIcicle(ic.fallX, ledge.y, ic.fallVx, ic.fallWidth, ic.fallLength, &ledge);
                            shattered = true;
                            break;
                        }
                    }
                }
                if (!shattered && lowestY >= h - 4.0f * dpi) {
                    ShatterIcicle(ic.fallX, h - 4.0f * dpi, ic.fallVx, ic.fallWidth, ic.fallLength, nullptr);
                    shattered = true;
                }
                if (!shattered && (ic.fallX < -120.0f * dpi || ic.fallX > w + 120.0f * dpi || ic.fallY > h + 140.0f * dpi)) {
                    shattered = true;
                }

                if (shattered) {
                    ic.state = IcicleState::Regrowing;
                    ic.growth = 0.0f;
                    ic.regrowCooldown = RandFloat(7.0f, 16.0f);
                    ic.regrowDuration = RandFloat(12.0f, 22.0f);
                } else {
                    IcicleInstance gpu{};
                    gpu.x = ic.fallX;
                    gpu.y = ic.fallY;
                    gpu.width = ic.fallWidth;
                    gpu.length = ic.fallLength;
                    gpu.seed = ic.seed;
                    gpu.shimmerPhase = ic.shimmerPhase;
                    gpu.angle = ic.fallAngle;
                    gpu.pivotFrac = 0.35f;
                    gpu.lightR = l1r; gpu.lightG = l1g; gpu.lightB = l1b; gpu.lightAmt = l1a;
                    gpu.light2R = l2r; gpu.light2G = l2g; gpu.light2B = l2b; gpu.light2Amt = l2a;
                    gpu.broken = 1.0f;
                    gpu.crack = 0.0f;
                    gpu.alpha = ic.fallAlpha;
                    gpu.waterRun = 0.0f;
                    m_iciclesGPU.push_back(gpu);
                }
            } else {
                ic.regrowCooldown -= dt;
                if (ic.regrowCooldown <= 0.0f) {
                    ic.state = IcicleState::Hanging;
                    ic.growth = 0.08f;
                    ic.wobbleAngle = 0.0f;
                    ic.wobbleVel = 0.0f;
                    ic.crack = 0.0f;
                } else {
                    IcicleInstance stub{};
                    stub.x = ic.anchorX;
                    stub.y = ic.anchorTopY;
                    stub.width = ic.baseWidth * 0.90f;
                    stub.length = std::min(14.0f * dpi, ic.baseLength * 0.26f);
                    stub.seed = ic.seed;
                    stub.shimmerPhase = ic.shimmerPhase;
                    stub.angle = ic.baseAngle;
                    stub.pivotFrac = 0.0f;
                    stub.lightR = l1r; stub.lightG = l1g; stub.lightB = l1b; stub.lightAmt = l1a * 0.7f;
                    stub.light2R = l2r; stub.light2G = l2g; stub.light2B = l2b; stub.light2Amt = l2a * 0.7f;
                    stub.broken = 2.0f;
                    stub.crack = 0.0f;
                    stub.alpha = 0.75f;
                    stub.waterRun = 0.0f;
                    m_iciclesGPU.push_back(stub);
                }
            }
        }

        UpdateWindowIcicles(dt, totalTime, macroWindX, cfg, cursor);
    }

    UpdateCornerFrost(dt, cfg, cursor);

    UpdateDebris(dt, totalTime, macroWindX, allowSnowAccum);

    if (cfg.showClickEffects && cursor.valid && cursor.leftClicked && !cursor.overSettings &&
        cursor.localX >= 0.0f && cursor.localX <= w &&
        cursor.localY >= 0.0f && cursor.localY <= h) {
        SpawnClickBurst(cursor.localX, cursor.localY, cfg);
    }
    UpdateClickParticles(dt, totalTime, macroWindX, allowSnowAccum, cfg);
}

RenderData MonitorScene::GetRenderData(float totalTime) const {
    RenderData rd{};
    rd.width = static_cast<float>(m_width);
    rd.height = static_cast<float>(m_height);
    rd.dpiScale = m_dpiScale;
    rd.time = totalTime;
    rd.frostHeight = m_frostHeight;
    rd.monitorSeed = m_monitorSeed;
    rd.cornerFrostGrowth = m_cornerFrostGrowth;
    rd.cornerFrostWide = m_useWideFrostPatch;
    rd.weatherGust = m_weatherGust;
    rd.snow = &m_snowGPU;
    rd.snowBlurBack = &m_snowBlurBackGPU;
    rd.snowBlurFront = &m_snowBlurFrontGPU;
    rd.snowCaps = &m_snowCapsGPU;
    rd.debris = &m_debrisGPU;
    rd.icicles = &m_iciclesGPU;
    rd.drops = &m_dropsGPU;
    rd.wire = &m_wireGPU;
    rd.bulbs = &m_bulbsGPU;
    rd.clickParticles = &m_clickParticlesGPU;
    rd.cornerMeltAtlas = m_frostMeltActive ? m_frostMeltGrid.data() : nullptr;
    return rd;
}
