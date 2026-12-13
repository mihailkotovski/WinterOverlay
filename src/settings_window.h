#pragma once

#include "config.h"
#include "tray.h"

#include <windows.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <dxgi1_3.h>
#include <dcomp.h>
#include <wrl/client.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

class OverlayRenderer;

enum class SettingsPage : int {
    Overview = 0,
    Snow = 1,
    Garland = 2,
    Presets = 3,
    System = 4,
    Count
};

class SettingsWindow {
public:
    using ConfigChangedCallback = std::function<void()>;
    using ActionCallback = std::function<void(TrayAction)>;
    using ExitCallback = std::function<void()>;

    SettingsWindow() = default;
    ~SettingsWindow();

    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    bool Initialize(
        HINSTANCE hInstance,
        OverlayRenderer* renderer,
        AppConfig* config,
        HICON appIconBig,
        HICON appIconSmall,
        ConfigChangedCallback onConfigChanged,
        ActionCallback onAction,
        ExitCallback onExit
    );
    void Shutdown();

    void ReleaseDeviceResources();
    void RecreateDeviceResources();

    void Show();
    void Hide();
    void ToggleVisible();
    bool IsVisible() const;
    HWND GetHwnd() const { return m_hwnd; }
    bool ContainsScreenPoint(POINT pt) const;

    void SyncFromExternalConfig();
    void PreviewAction(TrayAction action);
    void UpdateAndRender(float dt, float totalTime);
    bool NeedsFastTick() const;

    static bool RenderPreviewBmp(
        OverlayRenderer& renderer,
        const AppConfig& cfg,
        SettingsPage page,
        bool darkTheme,
        int width,
        int height,
        const std::wstring& bmpPath
    );

    static bool RenderAnimStoryboardBmp(
        OverlayRenderer& renderer,
        const AppConfig& cfg,
        bool darkTheme,
        const std::wstring& outDir
    );

private:
    enum ControlId : uint32_t {
        CID_CAPTION_MIN = 100,
        CID_CAPTION_MAX = 101,
        CID_CAPTION_CLOSE = 102,

        CID_SIDEBAR = 190,
        CID_NAV_BASE = 200,
        CID_FOOTER_HIDE = 220,
        CID_FOOTER_EXIT = 221,

        CID_HERO_MASTER = 300,

        CID_OV_SNOW = 400,
        CID_OV_WINDOW_SNOW = 401,
        CID_OV_GARLAND = 402,
        CID_OV_ICICLES = 403,
        CID_OV_FROST = 404,
        CID_OV_CLICK = 405,
        CID_PREVIEW = 406,

        CID_ACT_CLEAR_SNOW = 450,
        CID_ACT_DROP_ICICLES = 451,
        CID_ACT_REGROW_ICICLES = 452,
        CID_ACT_RESET_DEFAULTS = 453,
        CID_UNDO_RESET = 454,

        CID_TOGGLE_SNOW = 500,
        CID_TOGGLE_WINDOW_SNOW = 501,
        CID_TOGGLE_UI_SNOW = 502,
        CID_TOGGLE_MOUSE = 503,
        CID_TOGGLE_LIVE_WEATHER = 504,
        CID_TOGGLE_CORNER_FROST = 505,
        CID_TOGGLE_DEEP_CORNER_FROST = 506,
        CID_SEG_DENSITY = 520,
        CID_SNOW_STYLE_BASE = 530,
        CID_TOGGLE_CLICK_EFFECT = 540,
        CID_CLICK_STYLE_BASE = 550,
        CID_SNOW_SHAPE_BASE = 570,

        CID_TOGGLE_GARLAND = 600,
        CID_TOGGLE_ICICLES = 601,
        CID_TOGGLE_WINDOW_ICICLES = 602,
        CID_PALETTE_BASE = 610,
        CID_SEG_MODE = 620,
        CID_ACT_DROP_ICICLES_2 = 630,
        CID_ACT_REGROW_ICICLES_2 = 631,

        CID_SLIDER_OPACITY_OV = 700,
        CID_SLIDER_OPACITY = 701,
        CID_SEG_FPS = 710,
        CID_TOGGLE_FULLSCREEN = 720,
        CID_TOGGLE_AUTOSTART = 721,
        CID_TOGGLE_SOUND = 722,
        CID_TOGGLE_SCREENSHOTS = 723,
        CID_TOGGLE_ABOVE_TOPMOST = 724,
        CID_LINK_GITHUB = 730,

        CID_PRESET_SAVE = 800,
        CID_BUILTIN = 810,
        CID_SCROLLBAR = 900,
        CID_CUSTOM = 1000
    };

    enum UiIcon : int {
        ICON_None = 0,
        ICON_Home,
        ICON_Snowflake,
        ICON_SnowShape,
        ICON_Wind,
        ICON_CloudWeather,
        ICON_WindowSnow,
        ICON_UiElements,
        ICON_CornerFrost,
        ICON_Expand,
        ICON_Garland,
        ICON_GarlandMode,
        ICON_Icicles,
        ICON_WindowIcicles,
        ICON_Firework,
        ICON_Cursor,
        ICON_Sweep,
        ICON_Settings,
        ICON_Brightness,
        ICON_FpsGauge,
        ICON_Sound,
        ICON_Gamepad,
        ICON_Capture,
        ICON_WindowStack,
        ICON_Autostart,
        ICON_Reset,
        ICON_Refresh,
        ICON_DropDown,
        ICON_GitHub,
        ICON_MinimizeToTray,
        ICON_Power,
        ICON_Play,
        ICON_Pause,
        ICON_ExternalLink
    };

    enum class HitKind {
        None,
        CaptionMin,
        CaptionMax,
        CaptionClose,
        NavTab,
        Sidebar,
        Preview,
        ApplyPreset,
        SavePreset,
        DeletePreset,
        FooterHide,
        FooterExit,
        HeroMasterToggle,
        ToggleSwitch,
        SegmentedOption,
        PaletteCard,
        SnowStyleCard,
        SnowShapeCard,
        ClickStyleCard,
        SliderTrack,
        ActionButton,
        ExternalLink,
        ScrollbarThumb,
        ScrollbarTrack
    };

    struct HitRegion {
        uint32_t id = 0;
        HitKind kind = HitKind::None;
        D2D1_RECT_F rect{};
        bool inScrollArea = false;
        int paramA = 0;
        int paramB = 0;
        std::wstring hint{};
        bool enabled = true;
    };

    struct ThemePalette {
        bool dark = true;
        D2D1_COLOR_F accent{};
        D2D1_COLOR_F accentHover{};
        D2D1_COLOR_F accentPress{};
        D2D1_COLOR_F textOnAccent{};

        D2D1_COLOR_F fallbackBgTop{};
        D2D1_COLOR_F fallbackBgBottom{};
        D2D1_COLOR_F contentPaneBg{};
        D2D1_COLOR_F contentPaneBorder{};

        D2D1_COLOR_F cardBg{};
        D2D1_COLOR_F cardHoverBg{};
        D2D1_COLOR_F cardPressBg{};
        D2D1_COLOR_F cardBorder{};
        D2D1_COLOR_F cardTopBevel{};

        D2D1_COLOR_F subtleHoverBg{};
        D2D1_COLOR_F subtlePressBg{};
        D2D1_COLOR_F navSelectedBg{};

        D2D1_COLOR_F controlBg{};
        D2D1_COLOR_F controlHoverBg{};
        D2D1_COLOR_F controlPressBg{};
        D2D1_COLOR_F controlBorder{};
        D2D1_COLOR_F controlStrongBorder{};

        D2D1_COLOR_F textPrimary{};
        D2D1_COLOR_F textSecondary{};
        D2D1_COLOR_F textTertiary{};
        D2D1_COLOR_F divider{};
        D2D1_COLOR_F dangerHoverBg{};
        D2D1_COLOR_F dangerText{};
    };

    struct HeroFlake {
        float x = 0.0f;
        float y = 0.0f;
        float speed = 18.0f;
        float radius = 2.0f;
        float phase = 0.0f;
        float alpha = 0.7f;
    };

    struct Spring1D {
        float pos = 0.0f;
        float vel = 0.0f;
        float target = 0.0f;
        bool initialized = false;
    };

    struct ActionFeedback {
        float elapsed = 0.0f;
        float duration = 1.45f;
        float clickRelX = 0.5f;
        float clickRelY = 0.5f;
        int actionId = 0;
    };

    struct ClickRipple {
        float elapsed = 0.0f;
        float duration = 0.42f;
        float clickRelX = 0.5f;
        float clickRelY = 0.5f;
    };

    struct Disclosure {
        Spring1D progress;
        float height = 0;
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    bool CreateD2DFactoryAndFonts();
    bool CreateWindowSurface();
    void ReleaseWindowSurface();
    bool ResizeSwapChain(int pixelWidth, int pixelHeight);

    void RefreshSystemTheme(bool applyToWindow);
    void ApplyWindowDwmAttributes();
    void UpdateDpiScale();
    float DipWidth() const { return static_cast<float>(m_pixelWidth) / m_dpiScale; }
    float DipHeight() const { return static_cast<float>(m_pixelHeight) / m_dpiScale; }

    void InitHeroParticles();
    void RenderToContext(ID2D1DeviceContext* ctx, float widthDip, float heightDip, float totalTime, bool transparentMica);

    void DrawTitleBar(ID2D1DeviceContext* ctx, float w, float h, std::vector<HitRegion>& hits);
    void DrawSidebar(ID2D1DeviceContext* ctx, float w, float h, std::vector<HitRegion>& hits);
    void DrawContentArea(ID2D1DeviceContext* ctx, float w, float h, float totalTime, std::vector<HitRegion>& hits);

    float DrawOverviewPage(ID2D1DeviceContext* ctx, float x, float y, float w, float totalTime, std::vector<HitRegion>& hits);
    float DrawSnowPage(ID2D1DeviceContext* ctx, float x, float y, float w, float totalTime, std::vector<HitRegion>& hits);
    float DrawGarlandPage(ID2D1DeviceContext* ctx, float x, float y, float w, float totalTime, std::vector<HitRegion>& hits);
    float DrawSystemPage(ID2D1DeviceContext* ctx, float x, float y, float w, std::vector<HitRegion>& hits);

    float DrawPresetsPage(ID2D1DeviceContext* ctx, float x, float y, float w, float totalTime, std::vector<HitRegion>& hits);
    void EditPresets(int removeIndex = -1);
    void DrawLandscape(ID2D1DeviceContext* ctx, D2D1_RECT_F bounds, float time, std::vector<HitRegion>& hits);
    void CacheLandscape(float width, float height);
    static D2D1_COLOR_F GetGarlandSwatchColor(GarlandPalette palette, int idx);
    static float ComputeBulbBrightness(GarlandMode mode, int index, int count, float t);
    void DrawDisclosure(ID2D1DeviceContext* ctx, float& y, uint32_t id, bool open, const std::function<void()>& draw);
    void DrawSectionHeader(ID2D1DeviceContext* ctx, float x, float y, float w, const wchar_t* text);
    void DrawCardBackground(ID2D1DeviceContext* ctx, const D2D1_RECT_F& r, float radius, float hoverAmt, float pressAmt, float accentSelectAmt = 0.0f);
    float DrawToggleCard(
        ID2D1DeviceContext* ctx,
        uint32_t id,
        float x, float y, float w,
        int iconKind,
        const wchar_t* title,
        const wchar_t* subtitle,
        bool value,
        int toggleBinding,
        std::vector<HitRegion>& hits
    );
    float DrawSegmentedCard(
        ID2D1DeviceContext* ctx,
        uint32_t baseId,
        float x, float y, float w,
        int iconKind,
        const wchar_t* title,
        const wchar_t* subtitle,
        const std::vector<const wchar_t*>& labels,
        int selectedIndex,
        int bindingGroup,
        std::vector<HitRegion>& hits
    );
    float DrawOpacitySliderCard(
        ID2D1DeviceContext* ctx,
        uint32_t id,
        float x, float y, float w,
        std::vector<HitRegion>& hits
    );
    float DrawActionCard(
        ID2D1DeviceContext* ctx,
        uint32_t id,
        float x, float y, float w,
        int iconKind,
        const wchar_t* title,
        const wchar_t* subtitle,
        const wchar_t* btnLabel,
        int actionId,
        std::vector<HitRegion>& hits
    );
    void DrawToggleSwitch(ID2D1DeviceContext* ctx, uint32_t id, float rightX, float centerY, bool on, float hoverAmt, float pressAmt);
    void DrawCenteredIconText(ID2D1DeviceContext* ctx, const D2D1_RECT_F& r, int iconKind, const wchar_t* label, IDWriteTextFormat* tf, D2D1_COLOR_F color);
    void DrawAnimatedCheckmark(ID2D1DeviceContext* ctx, float cx, float cy, float size, float progress, float strokeW, D2D1_COLOR_F color);
    void DrawFluentButton(ID2D1DeviceContext* ctx, uint32_t id, const D2D1_RECT_F& r, int iconKind, const wchar_t* label, bool accent);
    void DrawVectorIcon(ID2D1DeviceContext* ctx, int iconKind, float cx, float cy, float size, D2D1_COLOR_F color);
    void DrawAppLogoBadge(ID2D1DeviceContext* ctx, float cx, float cy, float size);
    void DrawSnowflakeVector(ID2D1DeviceContext* ctx, float cx, float cy, float r, float strokeW, D2D1_COLOR_F color);
    void DrawSnowShapeVector(ID2D1DeviceContext* ctx, SnowShape shape, float cx, float cy, float r, float rotRad, D2D1_COLOR_F color);
    void DrawHeroBanner(ID2D1DeviceContext* ctx, float x, float y, float w, float h, float totalTime, std::vector<HitRegion>& hits);

    const HitRegion* HitTest(float dipX, float dipY) const;
    void ActivateHit(const HitRegion& hit, float clickDipX, float clickDipY);
    void UpdateSliderFromDipX(float dipX, bool saveToDisk);
    void UpdateScrollbarFromDipY(float dipY);
    void ClampScroll(bool immediate);
    void ChangePage(SettingsPage page);
    void HandleKey(WPARAM key, bool repeat);
    void DrawFocusAndHint(ID2D1DeviceContext* ctx, float width, float height);
    void CommitConfig();
    void UndoReset();
    bool CompactSidebar() const;
    float SidebarWidth() const;
    void TriggerMasterPauseToggle();
    void ResetToDefaults(float clickRelX = 0.5f, float clickRelY = 0.5f);

    void SyncControlTargets();
    float GetHoverAnim(uint32_t id) const;
    float GetPressAnim(uint32_t id) const;
    const Spring1D& GetToggleSpring(uint32_t id, bool logicalOn);
    const Spring1D& GetSegSpring(uint32_t groupId, float targetIndex);
    const Spring1D& GetCardSelectSpring(uint32_t id, bool selected);
    float GetButtonScale(uint32_t id, float pressAmt) const;
    void TriggerFeedback(uint32_t id, int actionId, float clickRelX, float clickRelY);
    void TriggerClickRipple(uint32_t id, float clickRelX, float clickRelY);
    void TriggerButtonBounce(uint32_t id);
    bool StepAnimations(float dt);

    HINSTANCE m_hInstance = nullptr;
    HWND m_hwnd = nullptr;
    HICON m_iconBig = nullptr;
    HICON m_iconSmall = nullptr;
    OverlayRenderer* m_renderer = nullptr;
    AppConfig* m_config = nullptr;

    ConfigChangedCallback m_onConfigChanged;
    ActionCallback m_onAction;
    ExitCallback m_onExit;

    int m_pixelWidth = 800;
    int m_pixelHeight = 580;
    float m_dpiScale = 1.0f;
    bool m_visible = false;
    bool m_isActive = true;
    bool m_hasMicaBackdrop = false;
    bool m_dirty = true;
    bool m_trackingMouse = false;
    bool m_autostartCached = false;
    bool m_isPreviewMode = false;

    SettingsPage m_page = SettingsPage::Overview;
    Spring1D m_navSpring{};
    Spring1D m_masterActiveSpring{};
    Spring1D m_opacitySpring{};
    float m_pageTransition = 1.0f;

    float m_scrollY = 0.0f;
    float m_scrollTargetY = 0.0f;
    float m_contentHeight = 0.0f;
    float m_viewportHeight = 0.0f;
    D2D1_RECT_F m_contentClipRect{};
    D2D1_RECT_F m_lastSliderTrackRect{};
    D2D1_RECT_F m_lastScrollTrackRect{};
    D2D1_RECT_F m_lastScrollThumbRect{};

    uint32_t m_hoverId = 0;
    uint32_t m_pressId = 0;
    HitKind m_hoverKind = HitKind::None;
    bool m_draggingSlider = false;
    bool m_draggingScrollbar = false;
    float m_scrollDragOffsetY = 0.0f;
    int m_hoverResizeEdge = 0;
    int m_activeResizeEdge = 0;
    POINT m_resizeStartPt{};
    RECT m_resizeStartRect{};
    float m_lastTime = 0.0f;
    bool m_hasRunningAnimations = false;

    std::vector<HitRegion> m_hits;
    std::unordered_map<uint32_t, float> m_hoverAnims;
    std::unordered_map<uint32_t, float> m_pressAnims;
    std::unordered_map<uint32_t, Spring1D> m_toggleSprings;
    std::unordered_map<uint32_t, Spring1D> m_segSprings;
    std::unordered_map<uint32_t, Spring1D> m_cardSelectSprings;
    std::unordered_map<uint32_t, Spring1D> m_buttonBounceSprings;
    std::unordered_map<uint32_t, ActionFeedback> m_actionFeedbacks;
    std::unordered_map<uint32_t, ClickRipple> m_clickRipples;
    std::vector<HeroFlake> m_heroFlakes;
    std::unordered_map<uint32_t, Disclosure> m_disclosures;
    std::optional<AppConfig> m_beforeReset;
    std::vector<EffectPreset> m_presets;
    bool m_restoreWindows = true, m_restoreControls = true;
    std::optional<bool> m_sidebarCompact;
    uint32_t m_focusId = 0;
    float m_hoverTime = 0.0f;
    float m_burstStart = -10.0f;
    D2D1_POINT_2F m_burstOrigin{};
    float m_snowClearedAt = -10.0f, m_iceDroppedAt = -30.0f;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> m_landscape;
    Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> m_previewClip;
    D2D1_SIZE_F m_landscapeSize{};
    float m_landscapeDpi = 0;
    ThemePalette m_theme{};

    Microsoft::WRL::ComPtr<ID2D1Factory1> m_d2dFactory;
    Microsoft::WRL::ComPtr<ID2D1Device> m_d2dDevice;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> m_d2dContext;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> m_targetBitmap;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> m_swapChain;
    Microsoft::WRL::ComPtr<IDCompositionTarget> m_dcompTarget;
    Microsoft::WRL::ComPtr<IDCompositionVisual> m_dcompVisual;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> m_roundStrokeStyle;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> m_organicSnowflakeGeom;

    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwriteFactory;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_tfTitleBar;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_tfPageTitle;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_tfHeroTitle;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_tfSection;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_tfCardTitle;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_tfCardDesc;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_tfTrailingDesc;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_tfNav;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_tfNavSelected;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_tfButton;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_tfSmallBold;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_tfCaptionIcon;
};
