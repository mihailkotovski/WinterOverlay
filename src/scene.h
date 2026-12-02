#pragma once

#include "config.h"
#include "window_tracker.h"

#include <cstdint>
#include <vector>

struct alignas(16) SnowInstance {
    float x, y;
    float radius;
    float rotation;

    float vx, vy;
    float blurAmount;
    float streakScale;

    float alpha;
    float style;
    float twinklePhase;
    float depth;

    float lightR;
    float lightG;
    float lightB;
    float tiltCos;
};
static_assert(sizeof(SnowInstance) == 64, "SnowInstance must be 64 bytes");

struct alignas(16) IcicleInstance {
    float x;
    float y;
    float width;
    float length;

    float seed;
    float shimmerPhase;
    float angle;
    float pivotFrac;

    float lightR;
    float lightG;
    float lightB;
    float lightAmt;

    float light2R;
    float light2G;
    float light2B;
    float light2Amt;

    float broken;
    float crack;
    float alpha;
    float waterRun;
};
static_assert(sizeof(IcicleInstance) == 80, "IcicleInstance must be 80 bytes");

struct alignas(16) DropInstance {
    float x, y;
    float radius;
    float stretch;
    float alpha;
    float tintR, tintG, tintB;
};
static_assert(sizeof(DropInstance) == 32, "DropInstance must be 32 bytes");

struct alignas(16) WireVertex {
    float x, y;
    float nx, ny;
    float thickness;
    float snowAmt;
    float uCoord;
    float pad;
};
static_assert(sizeof(WireVertex) == 32, "WireVertex must be 32 bytes");

struct alignas(16) BulbInstance {
    float anchorX, anchorY;
    float size;
    float angle;
    float r, g, b;
    float brightness;
};
static_assert(sizeof(BulbInstance) == 32, "BulbInstance must be 32 bytes");

struct alignas(16) SnowCapSegment {
    float x0;
    float x1;
    float baseY0;
    float baseY1;

    float hPrev;
    float h0;
    float h1;
    float hNext;

    float seed;
    float edgeFade0;
    float edgeFade1;
    float alpha;

    float lightR;
    float lightG;
    float lightB;
    float localX0;

    float overhang;
    float shearX;
    float airborne;
    float crumble;
};
static_assert(sizeof(SnowCapSegment) == 80, "SnowCapSegment must be 80 bytes");

struct alignas(16) DebrisInstance {
    float x, y;
    float radius;
    float rotation;

    float alpha;
    float kind;
    float seed;
    float tint;
};
static_assert(sizeof(DebrisInstance) == 32, "DebrisInstance must be 32 bytes");

struct alignas(16) ClickParticleInstance {
    float x, y;
    float prevX, prevY;

    float radius;
    float rotation;
    float alpha;
    float kind;

    float r, g, b;
    float life;

    float seed;
    float glow;
    float tiltCos;
    float extra;
};
static_assert(sizeof(ClickParticleInstance) == 64, "ClickParticleInstance must be 64 bytes");

static constexpr int kCornerMeltGridW  = 96;
static constexpr int kCornerMeltGridH  = 72;
static constexpr int kCornerMeltAtlasW = kCornerMeltGridW * 2;
static constexpr int kCornerMeltAtlasH = kCornerMeltGridH * 2;

enum class SoundEventKind : uint8_t {
    IcicleSnap = 0,
    IcicleShatter = 1,
    SnowBrush = 2,
    FireworkBurst = 3,
    SnowBurst = 4
};

struct SoundEvent {
    SoundEventKind kind = SoundEventKind::IcicleSnap;
    float pitchScale = 1.0f;
    float intensity = 1.0f;
};

struct RenderData {
    float width = 0.0f;
    float height = 0.0f;
    float dpiScale = 1.0f;
    float time = 0.0f;
    float frostHeight = 0.0f;
    float monitorSeed = 0.0f;
    float cornerFrostGrowth = 0.0f;
    bool  cornerFrostWide = false;
    float weatherGust = 0.0f;

    const std::vector<SnowInstance>* snow = nullptr;
    const std::vector<SnowInstance>* snowBlurBack = nullptr;
    const std::vector<SnowInstance>* snowBlurFront = nullptr;
    const std::vector<SnowCapSegment>* snowCaps = nullptr;
    const std::vector<DebrisInstance>* debris = nullptr;
    const std::vector<IcicleInstance>* icicles = nullptr;
    const std::vector<DropInstance>* drops = nullptr;
    const std::vector<WireVertex>* wire = nullptr;
    const std::vector<BulbInstance>* bulbs = nullptr;
    const std::vector<ClickParticleInstance>* clickParticles = nullptr;
    const float* cornerMeltAtlas = nullptr;
};

struct CursorState {
    bool  valid = false;
    bool  hasPrev = false;
    bool  leftDown = false;
    bool  leftClicked = false;
    bool  overSettings = false;
    float localX = 0.0f;
    float localY = 0.0f;
    float prevLocalX = 0.0f;
    float prevLocalY = 0.0f;
    float velX = 0.0f;
    float velY = 0.0f;
};

class MonitorScene {
public:
    void Initialize(int width, int height, float dpiScale, uint32_t seed, const AppConfig& cfg);
    void ApplyConfig(const AppConfig& cfg);
    void Update(
        float dt,
        float totalTime,
        const AppConfig& cfg,
        const CursorState& cursor,
        const std::vector<SnowSurface>& surfaces
    );

    void ClearAllSnow();
    void DropAllIcicles();
    void RegrowAllIcicles();

    void ConsumeSoundEvents(std::vector<SoundEvent>& outEvents);
    RenderData GetRenderData(float totalTime) const;

private:
    struct FlakeSim {
        float x = 0.0f, y = 0.0f;
        float vx = 0.0f, vy = 0.0f;
        float terminalVy = 60.0f;
        float radius = 4.0f;
        float depth = 0.5f;
        float mass = 1.0f;
        float drag = 2.6f;
        float rotation = 0.0f;
        float rotVel = 0.0f;
        float baseRotVel = 0.0f;
        float tiltAngle = 0.0f;
        float tiltVel = 1.0f;
        float baseTiltVel = 1.0f;
        float flutterAmp = 14.0f;
        float flutterFreq = 1.0f;
        float flutterPhase = 0.0f;
        float baseAlpha = 0.7f;
        float style = 0.5f;
        float blurAmount = 0.0f;
        float streakScale = 0.0f;
        float twinklePhase = 0.0f;
        int   layer = 0;
        uint8_t blurPass = 0;
        uint8_t bounceCount = 0;
        float stickProb = 0.6f;
        uint64_t lastSkippedLedgeId = 0;
    };

    struct WakeVortex {
        float x = 0.0f;
        float y = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
        float radius = 96.0f;
        float swirl = 0.0f;
        float age = 0.0f;
        float maxAge = 0.75f;
    };

    struct AmbientEddy {
        float x = 0.0f;
        float y = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
        float radius = 180.0f;
        float swirl = 45.0f;
        float phase = 0.0f;
    };

    struct AirFlowSample {
        float vx = 0.0f;
        float vy = 0.0f;
        float curl = 0.0f;
        float gust = 0.0f;
    };

    enum class IcicleState : uint8_t {
        Hanging = 0,
        Falling = 1,
        Regrowing = 2
    };

    struct IcicleSim {
        float anchorX = 0.0f;
        float anchorTopY = 0.0f;
        float baseWidth = 10.0f;
        float baseLength = 30.0f;
        float baseAngle = 0.0f;
        float seed = 0.0f;
        float shimmerPhase = 0.0f;
        int   leftBulb = -1;
        int   rightBulb = -1;

        IcicleState state = IcicleState::Hanging;
        float growth = 1.0f;
        float regrowCooldown = 0.0f;
        float regrowDuration = 16.0f;

        float wobbleAngle = 0.0f;
        float wobbleVel = 0.0f;
        float crack = 0.0f;
        float cascadeDelay = -1.0f;
        float waterRun = 0.0f;

        float fallX = 0.0f;
        float fallY = 0.0f;
        float fallVx = 0.0f;
        float fallVy = 0.0f;
        float fallAngle = 0.0f;
        float fallAngVel = 0.0f;
        float fallLength = 30.0f;
        float fallWidth = 10.0f;
        float fallAlpha = 1.0f;
    };

    struct WindowIcicleSim {
        uint64_t ledgeId = 0;
        float offsetX = 0.0f;
        float anchorX = 0.0f;
        float anchorY = 0.0f;
        float baseWidth = 7.0f;
        float baseLength = 22.0f;
        float baseAngle = 0.0f;
        float seed = 0.0f;
        float growth = 0.0f;
        float wobbleAngle = 0.0f;
        float wobbleVel = 0.0f;
        float crack = 0.0f;

        bool  falling = false;
        float fallX = 0.0f;
        float fallY = 0.0f;
        float fallVx = 0.0f;
        float fallVy = 0.0f;
        float fallAngle = 0.0f;
        float fallAngVel = 0.0f;
        float fallWidth = 7.0f;
        float fallLength = 20.0f;
        float waterRun = 0.0f;
    };

    struct DropSim {
        int   icicleIndex = -1;
        float x = 0.0f;
        float y = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
        float radius = 0.0f;
        float runProgress = 0.0f;
        float runDuration = 0.9f;
        float growProgress = 0.0f;
        float growDuration = 2.0f;
        float cooldown = 3.0f;
        uint8_t phase = 0;
    };

    struct SwagSim {
        float baseSag = 28.0f;
        float swayX = 0.0f;
        float swayY = 0.0f;
        float velX = 0.0f;
        float velY = 0.0f;
        float wavePhase = 0.0f;
        float waveAmp = 0.0f;
    };

    struct BulbSim {
        int   swagIndex = 0;
        float swagU = 0.5f;
        float anchorX = 0.0f;
        float anchorY = 0.0f;
        float baseAngle = 0.0f;
        float size = 10.0f;
        int   colorIndex = 0;
        float phase = 0.0f;
        float speed = 1.0f;
        float swayAngle = 0.0f;
        float swayVel = 0.0f;
        float r = 1.0f, g = 1.0f, b = 1.0f;
        float brightness = 1.0f;
    };

    struct LedgeState {
        uint64_t id = 0;
        HWND  hwnd = nullptr;
        SurfaceKind kind = SurfaceKind::WindowTop;
        float fullX0 = 0.0f;
        float fullX1 = 0.0f;
        float y = 0.0f;
        float bottomY = 0.0f;
        float maxSnowHeight = 18.0f;
        int   zOrder = 0;
        float cellWidth = 6.0f;
        float seed = 0.0f;
        float profileOffset = 0.0f;
        bool  seenThisFrame = false;
        bool  hasPrevPos = false;
        float icicleSpawnTimer = 0.0f;

        float prevFullX0 = 0.0f;
        float prevFullX1 = 0.0f;
        float prevY = 0.0f;
        float prevBottomY = 0.0f;
        bool  teleportedThisFrame = false;

        float smoothWinVx = 0.0f;
        float smoothWinVy = 0.0f;
        float prevSmoothWinVx = 0.0f;
        float prevSmoothWinVy = 0.0f;
        float smoothAccX = 0.0f;
        float smoothAccY = 0.0f;
        float lastMoveDy = 0.0f;

        float liftY = 0.0f;
        float snowWorldVy = 0.0f;
        float squash = 0.0f;
        float squashVel = 0.0f;
        float shearX = 0.0f;
        float shearVx = 0.0f;
        float lateralSlosh = 0.0f;
        float shakeEnergy = 0.0f;
        float shakeShedTimer = 0.0f;
        float dragGraceTimer = 0.0f;

        std::vector<float> heights;
        std::vector<VisibleSpan> visibleSpans;
        std::vector<VisibleSpan> prevVisibleSpans;
    };

    struct FallingSnowSlab {
        float x = 0.0f;
        float y = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
        float angle = 0.0f;
        float angVel = 0.0f;
        float cellWidth = 6.0f;
        float overhang = 3.6f;
        float seed = 0.0f;
        float localXStart = 0.0f;
        float age = 0.0f;
        float maxAge = 1.35f;
        float crumble = 0.0f;
        float crumbleRate = 0.55f;
        float massFactor = 1.0f;
        float trailAccum = 0.0f;
        uint64_t sourceLedgeId = 0;
        float ignoreSourceTimer = 0.14f;
        bool  canResubdivide = true;

        std::vector<float> heights;
    };

    struct DebrisSim {
        float x = 0.0f;
        float y = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
        float radius = 3.0f;
        float rotation = 0.0f;
        float rotSpeed = 0.0f;
        float age = 0.0f;
        float maxAge = 1.0f;
        float kind = 0.0f;
        float seed = 0.0f;
        float tint = 0.0f;
    };

    struct ClickParticleSim {
        float x = 0.0f;
        float y = 0.0f;
        float tailX = 0.0f;
        float tailY = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;

        float radius = 4.0f;
        float endRadius = 4.0f;
        float rotation = 0.0f;
        float rotVel = 0.0f;
        float tiltAngle = 0.0f;
        float tiltVel = 0.0f;

        float age = 0.0f;
        float maxAge = 1.0f;
        float drag = 2.4f;
        float gravity = 260.0f;
        float windFactor = 0.2f;
        float tailRate = 18.0f;

        float flutterAmp = 0.0f;
        float flutterFreq = 1.0f;
        float flutterPhase = 0.0f;

        float r = 1.0f;
        float g = 1.0f;
        float b = 1.0f;
        float seed = 0.0f;
        float glow = 1.0f;
        float extra = 0.0f;

        uint8_t kind = 0;         // 0=comet, 1=glitter star, 2=flash/ring, 3=snowflake, 4=frost dust
        uint8_t crackleLeft = 0;  // secondary micro-spark pops
        bool    canStick = false;
    };

    void RebuildSnow(const AppConfig& cfg);
    void RebuildIcicles();
    void RebuildGarland(const AppConfig& cfg);
    void UpdateBulbPalette(GarlandPalette palette);
    void SpawnFlake(FlakeSim& f, bool randomY);
    void InitAmbientEddies();

    void EvaluateGarlandPoint(int swagIdx, float u, float& outX, float& outY, float& outSlope) const;
    void UpdateGarlandWireAndBulbs(
        float dt,
        float totalTime,
        float macroWindX,
        float gustWaveSpeed,
        const AppConfig& cfg,
        const CursorState& cursor
    );

    void SampleGarlandLight(
        float x, float y, float maxDist, bool garlandEnabled,
        float& outR, float& outG, float& outB, float& outAmt
    ) const;
    void SampleDualBulbLight(
        float x, float y, int leftIdx, int rightIdx, float maxDist, bool garlandEnabled,
        float& outL_R, float& outL_G, float& outL_B, float& outL_Amt,
        float& outR_R, float& outR_G, float& outR_B, float& outR_Amt
    ) const;

    void SyncSurfaces(const std::vector<SnowSurface>& surfaces, float dt, bool allowSnowAccum, bool allowWinIcicles);
    void ResolveLedgeInteractions(float dt, bool allowWinIcicles);
    void DepositSnowOnLedge(LedgeState& ledge, float x, float amount, float radiusPx, float capMultiplier = 1.0f);
    void RelaxLedges(float dt, float macroWindX, const AppConfig& cfg);
    void BrushSnowWithCursor(const CursorState& cursor, float dt);
    void ShedLedgeSnow(const LedgeState& ledge, float extraVx, float extraVy, int maxParticles);
    void FractureLedgeRegionToSlabs(
        LedgeState& ledge,
        int cellStart,
        int cellEnd,
        float worldBaseY,
        float inheritVx,
        float inheritVy,
        float detachFraction,
        bool checkVisibleSpans,
        float extraScatter
    );
    void SpawnEdgeSpillChunk(
        const LedgeState& ledge,
        bool leftEdge,
        float spillHeight,
        float worldBaseY,
        float spillVx,
        float spillVy
    );
    void SplatSlabOnLedge(const FallingSnowSlab& slab, LedgeState* hitLedge, float impactY);
    void UpdateFallingSlabs(float dt, float totalTime, float macroWindX, bool allowSnowAccum);
    void BuildSnowCapGPU(bool garlandEnabled);

    void UpdateWindowIcicles(
        float dt,
        float totalTime,
        float macroWindX,
        const AppConfig& cfg,
        const CursorState& cursor
    );
    void DetachWindowIcicle(WindowIcicleSim& wi, float impulseVx, float impulseVy, float hitFrac);
    void DetachLedgeWindowIcicles(uint64_t ledgeId, float extraVx, float extraVy);

    void UpdateCornerFrost(float dt, const AppConfig& cfg, const CursorState& cursor);

    AirFlowSample SampleAirFlow(
        float x, float y,
        float totalTime,
        float macroWindX,
        float gustBurst,
        float turbAmp,
        float gustWaveSpeed
    ) const;
    void UpdateCursorWakes(float dt, float macroWindX, const CursorState& cursor, bool interactive);

    void SnapIcicle(size_t idx, float impulseVx, float impulseVy, float hitFrac);
    void ShatterIcicle(
        float impactX, float impactY,
        float fallVx, float fallWidth, float fallLength,
        LedgeState* hitLedge
    );
    void SpawnWaterSplash(float impactX, float impactY, float dropVx, LedgeState* hitLedge);
    void SpawnDebris(
        float x, float y, float vx, float vy,
        float radius, float maxAge, float kind, float tint
    );
    void UpdateDebris(float dt, float totalTime, float macroWindX, bool allowSnowAccum);
    void SpawnClickBurst(float x, float y, const AppConfig& cfg);
    void SpawnFireworkBurst(float x, float y, float scale, bool withSound, float& outTintR, float& outTintG, float& outTintB);
    void SpawnSnowflakeBurst(float x, float y, float scale, bool withSound, float tintR, float tintG, float tintB, float tintStrength);
    void PushClickParticle(const ClickParticleSim& p);
    void UpdateClickParticles(float dt, float totalTime, float macroWindX, bool allowSnowAccum, const AppConfig& cfg);
    void EmitSound(SoundEventKind kind, float pitchScale = 1.0f, float intensity = 1.0f);

    static bool IsXInSpans(const std::vector<VisibleSpan>& spans, float x);

    float RandFloat(float lo, float hi);

    int m_width = 1920;
    int m_height = 1080;
    float m_dpiScale = 1.0f;
    float m_frostHeight = 16.0f;
    float m_monitorSeed = 0.0f;
    uint32_t m_rngState = 1;

    SnowDensity m_currentDensity = SnowDensity::Medium;
    SnowStyle m_currentStyle = SnowStyle::Classic;
    SnowShape m_currentShape = SnowShape::Classic;
    GarlandPalette m_currentPalette = GarlandPalette::Classic;

    float m_weatherGust = 0.0f;
    float m_cornerFrostGrowth = 0.58f;

    std::vector<FlakeSim> m_flakes;
    std::vector<SnowInstance> m_snowGPU;
    std::vector<SnowInstance> m_snowBlurBackGPU;
    std::vector<SnowInstance> m_snowBlurFrontGPU;

    std::vector<WakeVortex> m_wakes;
    std::vector<AmbientEddy> m_ambientEddies;
    float m_wakeDistAccum = 0.0f;
    float m_wakeSpinSign = 1.0f;
    float m_spindriftAccum = 0.0f;

    std::vector<LedgeState> m_ledges;
    std::vector<FallingSnowSlab> m_fallingSlabs;
    std::vector<SnowCapSegment> m_snowCapsGPU;

    std::vector<DebrisSim> m_debris;
    std::vector<DebrisInstance> m_debrisGPU;

    std::vector<ClickParticleSim> m_clickParticles;
    std::vector<ClickParticleInstance> m_clickParticlesGPU;
    uint32_t m_clickBurstCounter = 0;

    std::vector<IcicleSim> m_icicles;
    std::vector<WindowIcicleSim> m_winIcicles;
    std::vector<IcicleInstance> m_iciclesGPU;
    std::vector<DropSim> m_drops;
    std::vector<DropInstance> m_dropsGPU;

    int m_numSwags = 4;
    int m_samplesPerSwag = 20;
    float m_swagWidth = 300.0f;
    std::vector<SwagSim> m_swags;
    std::vector<float> m_wireSnow;
    std::vector<WireVertex> m_wireGPU;
    std::vector<BulbSim> m_bulbs;
    std::vector<BulbInstance> m_bulbsGPU;

    std::vector<float> m_frostMeltGrid;
    std::vector<float> m_frostHeatGrid;
    std::vector<float> m_frostHeatScratch;
    bool  m_cornerActive[4] = { false, false, false, false };
    bool  m_frostMeltActive = false;
    bool  m_useWideFrostPatch = false;
    float m_cursorWarmth = 0.0f;
    float m_cursorHeatRadius = 56.0f;
    bool  m_hadLiveCursorHeat = false;
    std::vector<SoundEvent> m_soundEvents;
};
