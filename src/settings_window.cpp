#include "settings_window.h"
#include "renderer.h"

#include <windowsx.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kSettingsClassName[] = L"WinterOverlaySettingsWindowClass";

constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
constexpr DWORD kDwmwaWindowCornerPreference = 33;
constexpr DWORD kDwmwaBorderColor = 34;
constexpr DWORD kDwmwaCaptionColor = 35;
constexpr DWORD kDwmwaSystemBackdropType = 38;
constexpr DWORD kDwmwcpRound = 2;
constexpr DWORD kDwmsbtTransientWindow = 3;
constexpr DWORD kDwmwaColorNone = 0xFFFFFFFEu;

constexpr float kDefaultWidthDip = 840.0f;
constexpr float kDefaultHeightDip = 656.0f;
constexpr float kMinWidthDip = 660.0f;
constexpr float kMinHeightDip = 480.0f;
constexpr float kTitleBarH = 44.0f;
constexpr float kSidebarW = 232.0f;
constexpr float kCaptionBtnW = 46.0f;
constexpr float kCaptionBtnH = 34.0f;
constexpr float kResizeBorderDip = 6.0f;
constexpr float kPi = 3.1415926535f;

enum ToggleBinding : int {
    TB_ShowSnow = 1,
    TB_ShowWindowSnow = 2,
    TB_ShowUiElementSnow = 3,
    TB_ShowGarland = 4,
    TB_ShowIcicles = 5,
    TB_PauseInFullscreen = 6,
    TB_MouseInteraction = 7,
    TB_Autostart = 8,
    TB_LiveWeather = 9,
    TB_ShowCornerFrost = 10,
    TB_ShowWindowIcicles = 11,
    TB_SoundEffects = 12,
    TB_DeepCornerFrost = 13,
    TB_ShowClickEffects = 14,
    TB_AllCaps = 15,
    TB_ShowInScreenshots = 16,
    TB_ShowAboveTopmost = 17
};

enum SegGroupBinding : int {
    SG_SnowDensity = 1,
    SG_GarlandMode = 2,
    SG_FpsLimit = 3
};

enum ActionBinding : int {
    AB_ClearSnow = 1,
    AB_DropIcicles = 2,
    AB_RegrowIcicles = 3,
    AB_ResetDefaults = 4,
    AB_UndoReset
};

constexpr float kIconSizeNav = 16.0f;
constexpr float kIconSizeCard = 16.0f;
constexpr float kIconSizeTile = 16.0f;
constexpr float kIconSizeButton = 14.0f;

D2D1_COLOR_F Rgba(float r, float g, float b, float a = 1.0f) {
    return D2D1::ColorF(r, g, b, a);
}

D2D1_COLOR_F HexRgba(uint32_t hexRgb, float a = 1.0f) {
    float r = static_cast<float>((hexRgb >> 16) & 0xFF) / 255.0f;
    float g = static_cast<float>((hexRgb >> 8) & 0xFF) / 255.0f;
    float b = static_cast<float>(hexRgb & 0xFF) / 255.0f;
    return D2D1::ColorF(r, g, b, a);
}

D2D1_COLOR_F LerpColor(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return D2D1::ColorF(
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
        a.a + (b.a - a.a) * t
    );
}

float Clamp01(float v) {
    return std::clamp(v, 0.0f, 1.0f);
}

float Smoothstep01(float v) {
    v = Clamp01(v);
    return v * v * (3.0f - 2.0f * v);
}

float EaseOutCubic(float v) {
    v = Clamp01(v);
    float inv = 1.0f - v;
    return 1.0f - inv * inv * inv;
}

float EaseInOutCubic(float v) {
    v = Clamp01(v);
    if (v < 0.5f) {
        return 4.0f * v * v * v;
    }
    float t = -2.0f * v + 2.0f;
    return 1.0f - (t * t * t) * 0.5f;
}

float EaseOutBack(float v, float overshoot = 1.35f) {
    v = Clamp01(v);
    float c3 = overshoot + 1.0f;
    float u = v - 1.0f;
    return 1.0f + c3 * u * u * u + overshoot * u * u;
}

bool StepSpringState(float& pos, float& vel, float target, bool& initialized, float dt,
                     float stiffness, float damping, float posEps = 0.001f, float velEps = 0.005f) {
    if (!initialized) {
        pos = target;
        vel = 0.0f;
        initialized = true;
        return false;
    }
    if (std::abs(target - pos) <= posEps && std::abs(vel) <= velEps) {
        pos = target;
        vel = 0.0f;
        return false;
    }
    constexpr float kMaxStep = 1.0f / 240.0f;
    float remain = std::clamp(dt, 0.0f, 0.05f);
    while (remain > 1e-6f) {
        float h = std::min(remain, kMaxStep);
        float accel = stiffness * (target - pos) - damping * vel;
        vel += accel * h;
        pos += vel * h;
        remain -= h;
    }
    if (std::abs(target - pos) <= posEps && std::abs(vel) <= velEps) {
        pos = target;
        vel = 0.0f;
        return false;
    }
    return true;
}

bool PtInRectF(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

bool QuerySystemDarkTheme() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0,
            KEY_READ,
            &key) == ERROR_SUCCESS) {
        DWORD val = 0;
        DWORD size = sizeof(val);
        LONG res = RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, nullptr, reinterpret_cast<LPBYTE>(&val), &size);
        RegCloseKey(key);
        if (res == ERROR_SUCCESS) {
            return val == 0;
        }
    }
    return true;
}

bool QuerySystemAccentColor(float& outR, float& outG, float& outB) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\DWM",
            0,
            KEY_READ,
            &key) == ERROR_SUCCESS) {
        DWORD abgr = 0;
        DWORD size = sizeof(abgr);
        LONG res = RegQueryValueExW(key, L"AccentColor", nullptr, nullptr, reinterpret_cast<LPBYTE>(&abgr), &size);
        RegCloseKey(key);
        if (res == ERROR_SUCCESS) {
            outR = static_cast<float>(abgr & 0xFF) / 255.0f;
            outG = static_cast<float>((abgr >> 8) & 0xFF) / 255.0f;
            outB = static_cast<float>((abgr >> 16) & 0xFF) / 255.0f;
            return true;
        }
    }
    return false;
}

bool HasFontFamily(IDWriteFactory* factory, const wchar_t* name) {
    ComPtr<IDWriteFontCollection> collection;
    if (FAILED(factory->GetSystemFontCollection(&collection)) || !collection) {
        return false;
    }
    UINT32 index = 0;
    BOOL exists = FALSE;
    return SUCCEEDED(collection->FindFamilyName(name, &index, &exists)) && exists == TRUE;
}

bool Write24BitBmp(const std::wstring& path, int width, int height, const uint8_t* bgra, UINT rowPitch) {
    if (width <= 0 || height <= 0 || !bgra) return false;
    const int dstStride = ((width * 3) + 3) & ~3;
    const uint32_t pixelBytes = static_cast<uint32_t>(dstStride * height);

    BITMAPFILEHEADER bfh{};
    bfh.bfType = 0x4D42;
    bfh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    bfh.bfSize = bfh.bfOffBits + pixelBytes;

    BITMAPINFOHEADER bih{};
    bih.biSize = sizeof(BITMAPINFOHEADER);
    bih.biWidth = width;
    bih.biHeight = -height;
    bih.biPlanes = 1;
    bih.biBitCount = 24;
    bih.biCompression = BI_RGB;
    bih.biSizeImage = pixelBytes;

    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return false;

    file.write(reinterpret_cast<const char*>(&bfh), sizeof(bfh));
    file.write(reinterpret_cast<const char*>(&bih), sizeof(bih));

    std::vector<uint8_t> row(static_cast<size_t>(dstStride), 0);
    for (int y = 0; y < height; ++y) {
        const uint8_t* src = bgra + static_cast<size_t>(y) * rowPitch;
        for (int x = 0; x < width; ++x) {
            row[static_cast<size_t>(x) * 3 + 0] = src[static_cast<size_t>(x) * 4 + 0];
            row[static_cast<size_t>(x) * 3 + 1] = src[static_cast<size_t>(x) * 4 + 1];
            row[static_cast<size_t>(x) * 3 + 2] = src[static_cast<size_t>(x) * 4 + 2];
        }
        file.write(reinterpret_cast<const char*>(row.data()), dstStride);
    }
    return file.good();
}

}

D2D1_COLOR_F SettingsWindow::GetGarlandSwatchColor(GarlandPalette palette, int idx) {
    static constexpr uint32_t kClassic[5] = { 0xFF453A, 0xFFD60A, 0x32D74B, 0x38B6FF, 0xFF9F0A };
    static constexpr uint32_t kWarm[5]    = { 0xFFF3C4, 0xFFDF85, 0xFFD060, 0xFFE699, 0xFFF7DC };
    static constexpr uint32_t kIce[5]     = { 0xE1F5FE, 0x80D8FF, 0x40C4FF, 0xB3E5FC, 0xFFFFFF };
    int i = ((idx % 5) + 5) % 5;
    switch (palette) {
    case GarlandPalette::WarmWhite: return HexRgba(kWarm[i], 1.0f);
    case GarlandPalette::WinterIce: return HexRgba(kIce[i], 1.0f);
    case GarlandPalette::Classic:
    default:                        return HexRgba(kClassic[i], 1.0f);
    }
}

float SettingsWindow::ComputeBulbBrightness(GarlandMode mode, int index, int count, float t) {
    switch (mode) {
    case GarlandMode::Twinkle: {
        float phase = static_cast<float>(index) * 1.37f;
        float s = 0.5f + 0.5f * std::sin(t * 2.6f + phase);
        return 0.42f + 0.58f * s * s;
    }
    case GarlandMode::Wave: {
        float x = static_cast<float>(index) / static_cast<float>(std::max(1, count - 1));
        float s = 0.5f + 0.5f * std::sin(t * 3.0f - x * 6.2831f);
        return 0.35f + 0.65f * s;
    }
    case GarlandMode::Chase: {
        float pos = std::fmod(t * 3.4f, static_cast<float>(count));
        float dist = std::abs(static_cast<float>(index) - pos);
        dist = std::min(dist, static_cast<float>(count) - dist);
        return 0.28f + 0.72f * std::exp(-dist * dist * 1.15f);
    }
    case GarlandMode::Steady:
    default:
        return 0.92f;
    }
}

SettingsWindow::~SettingsWindow() {
    Shutdown();
}

bool SettingsWindow::Initialize(
    HINSTANCE hInstance,
    OverlayRenderer* renderer,
    AppConfig* config,
    HICON appIconBig,
    HICON appIconSmall,
    ConfigChangedCallback onConfigChanged,
    ActionCallback onAction,
    ExitCallback onExit
) {
    m_hInstance = hInstance;
    m_renderer = renderer;
    m_config = config;
    m_iconBig = appIconBig;
    m_iconSmall = appIconSmall;
    m_onConfigChanged = std::move(onConfigChanged);
    m_onAction = std::move(onAction);
    m_onExit = std::move(onExit);
    m_presets = ConfigManager::LoadPresets();
    m_autostartCached = ConfigManager::IsAutoStartEnabled();

    if (!CreateD2DFactoryAndFonts()) {
        return false;
    }

    InitHeroParticles();
    RefreshSystemTheme(false);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = &SettingsWindow::WndProc;
    wc.hInstance = m_hInstance;
    wc.hIcon = m_iconBig;
    wc.hIconSm = m_iconSmall;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kSettingsClassName;
    RegisterClassExW(&wc);

    POINT pt{ 0, 0 };
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hMon, &mi);

    UINT dpi = 96;
    if (auto fn = reinterpret_cast<UINT(WINAPI*)()>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForSystem"))) {
        dpi = fn();
    }
    m_dpiScale = std::max(1.0f, static_cast<float>(dpi) / 96.0f);

    const int initW = std::min<int>(mi.rcWork.right - mi.rcWork.left, static_cast<int>(std::round(kDefaultWidthDip * m_dpiScale)));
    const int initH = std::min<int>(mi.rcWork.bottom - mi.rcWork.top, static_cast<int>(std::round(kDefaultHeightDip * m_dpiScale)));
    const int workW = mi.rcWork.right - mi.rcWork.left;
    const int workH = mi.rcWork.bottom - mi.rcWork.top;
    const int posX = mi.rcWork.left + std::max(0, (workW - initW) / 2);
    const int posY = mi.rcWork.top + std::max(0, (workH - initH) / 2);

    const DWORD style = WS_POPUP | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    const DWORD exStyle = WS_EX_NOREDIRECTIONBITMAP | WS_EX_APPWINDOW;

    m_hwnd = CreateWindowExW(
        exStyle,
        kSettingsClassName,
        L"WinterOverlay — Настройки",
        style,
        posX,
        posY,
        initW,
        initH,
        nullptr,
        nullptr,
        m_hInstance,
        this
    );
    if (!m_hwnd) {
        return false;
    }

    UpdateDpiScale();
    ApplyWindowDwmAttributes();

    SetWindowPos(
        m_hwnd,
        nullptr,
        0, 0, 0, 0,
        SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE
    );

    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    m_pixelWidth = std::max(1, static_cast<int>(rc.right - rc.left));
    m_pixelHeight = std::max(1, static_cast<int>(rc.bottom - rc.top));

    if (!CreateWindowSurface()) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
        return false;
    }

    m_dirty = true;
    return true;
}

void SettingsWindow::Shutdown() {
    ReleaseWindowSurface();
    m_organicSnowflakeGeom.Reset();
    m_roundStrokeStyle.Reset();
    m_landscape.Reset();
    m_d2dDevice.Reset();
    m_d2dFactory.Reset();
    m_tfTitleBar.Reset();
    m_tfPageTitle.Reset();
    m_tfHeroTitle.Reset();
    m_tfSection.Reset();
    m_tfCardTitle.Reset();
    m_tfCardDesc.Reset();
    m_tfTrailingDesc.Reset();
    m_tfNav.Reset();
    m_tfNavSelected.Reset();
    m_tfButton.Reset();
    m_tfSmallBold.Reset();
    m_tfCaptionIcon.Reset();
    m_dwriteFactory.Reset();

    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    m_visible = false;
}

void SettingsWindow::ReleaseDeviceResources() {
    ReleaseWindowSurface();
    m_landscape.Reset();
    m_d2dDevice.Reset();
}

void SettingsWindow::RecreateDeviceResources() {
    if (!m_hwnd || !m_renderer) return;
    CreateWindowSurface();
    m_dirty = true;
}

void SettingsWindow::Show() {
    if (!m_hwnd) return;
    m_autostartCached = ConfigManager::IsAutoStartEnabled();
    RefreshSystemTheme(true);
    m_visible = true;
    m_dirty = true;

    if (IsIconic(m_hwnd)) {
        ShowWindow(m_hwnd, SW_RESTORE);
    } else {
        ShowWindow(m_hwnd, SW_SHOW);
    }
    SetForegroundWindow(m_hwnd);
    BringWindowToTop(m_hwnd);
    UpdateAndRender(0.0f, m_lastTime);
}

void SettingsWindow::Hide() {
    if (!m_hwnd) return;
    m_visible = false;
    m_draggingSlider = false;
    m_draggingScrollbar = false;
    m_activeResizeEdge = 0;
    m_hoverResizeEdge = 0;
    m_pressId = 0;
    m_hoverId = m_focusId = 0;
    ReleaseCapture();
    ShowWindow(m_hwnd, SW_HIDE);
}

void SettingsWindow::ToggleVisible() {
    if (IsVisible() && !IsIconic(m_hwnd)) {
        if (GetForegroundWindow() == m_hwnd) {
            Hide();
        } else {
            Show();
        }
    } else {
        Show();
    }
}

bool SettingsWindow::IsVisible() const {
    return m_hwnd && m_visible && IsWindowVisible(m_hwnd);
}

bool SettingsWindow::ContainsScreenPoint(POINT pt) const {
    if (!IsVisible() || IsIconic(m_hwnd)) {
        return false;
    }
    RECT rc{};
    if (!GetWindowRect(m_hwnd, &rc)) {
        return false;
    }
    return PtInRect(&rc, pt) == TRUE;
}

void SettingsWindow::SyncFromExternalConfig() {
    m_autostartCached = ConfigManager::IsAutoStartEnabled();
    m_dirty = true;
}

bool SettingsWindow::NeedsFastTick() const {
    if (!IsVisible() || IsIconic(m_hwnd)) {
        return false;
    }
    return m_dirty || m_hasRunningAnimations || m_draggingSlider || m_draggingScrollbar;
}

bool SettingsWindow::CreateD2DFactoryAndFonts() {
    D2D1_FACTORY_OPTIONS opts{};
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &opts, &m_d2dFactory))) {
        return false;
    }

    D2D1_STROKE_STYLE_PROPERTIES strokeProps = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND,
        D2D1_CAP_STYLE_ROUND,
        D2D1_CAP_STYLE_ROUND,
        D2D1_LINE_JOIN_ROUND
    );
    m_d2dFactory->CreateStrokeStyle(&strokeProps, nullptr, 0, &m_roundStrokeStyle);

    // Pre-build unit-radius organic 6-arm snowflake path geometry (smooth Bézier silhouette)
    if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&m_organicSnowflakeGeom))) {
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(m_organicSnowflakeGeom->Open(&sink))) {
            auto armPt = [](int armIdx, float u, float v) -> D2D1_POINT_2F {
                const float ang = static_cast<float>(armIdx) * (kPi / 3.0f) - kPi * 0.5f;
                const float ca = std::cos(ang);
                const float sa = std::sin(ang);
                return D2D1::Point2F(u * ca - v * sa, u * sa + v * ca);
            };
            sink->BeginFigure(armPt(0, 0.178f, -0.103f), D2D1_FIGURE_BEGIN_FILLED);
            for (int k = 0; k < 6; ++k) {
                // Smooth fillet from hub valley into slender hourglass waist
                sink->AddBezier(D2D1::BezierSegment(
                    armPt(k, 0.215f, -0.062f),
                    armPt(k, 0.265f, -0.048f),
                    armPt(k, 0.330f, -0.048f)
                ));
                // Graceful flare from waist out to lower side tine
                sink->AddBezier(D2D1::BezierSegment(
                    armPt(k, 0.435f, -0.048f),
                    armPt(k, 0.560f, -0.120f),
                    armPt(k, 0.705f, -0.308f)
                ));
                // Rounded lower side tine tip
                sink->AddBezier(D2D1::BezierSegment(
                    armPt(k, 0.742f, -0.326f),
                    armPt(k, 0.772f, -0.296f),
                    armPt(k, 0.750f, -0.265f)
                ));
                // Concave webbing into central prong base
                sink->AddBezier(D2D1::BezierSegment(
                    armPt(k, 0.678f, -0.165f),
                    armPt(k, 0.688f, -0.088f),
                    armPt(k, 0.775f, -0.050f)
                ));
                // Central prong rounded tip (left -> apex -> right)
                sink->AddBezier(D2D1::BezierSegment(
                    armPt(k, 0.875f, -0.044f),
                    armPt(k, 0.970f, -0.036f),
                    armPt(k, 0.970f,  0.000f)
                ));
                sink->AddBezier(D2D1::BezierSegment(
                    armPt(k, 0.970f,  0.036f),
                    armPt(k, 0.875f,  0.044f),
                    armPt(k, 0.775f,  0.050f)
                ));
                // Concave webbing out to upper side tine
                sink->AddBezier(D2D1::BezierSegment(
                    armPt(k, 0.688f,  0.088f),
                    armPt(k, 0.678f,  0.165f),
                    armPt(k, 0.750f,  0.265f)
                ));
                // Rounded upper side tine tip
                sink->AddBezier(D2D1::BezierSegment(
                    armPt(k, 0.772f,  0.296f),
                    armPt(k, 0.742f,  0.326f),
                    armPt(k, 0.705f,  0.308f)
                ));
                // Graceful taper back into hourglass waist
                sink->AddBezier(D2D1::BezierSegment(
                    armPt(k, 0.560f,  0.120f),
                    armPt(k, 0.435f,  0.048f),
                    armPt(k, 0.330f,  0.048f)
                ));
                // Smooth fillet from waist to next hub valley
                sink->AddBezier(D2D1::BezierSegment(
                    armPt(k, 0.265f,  0.048f),
                    armPt(k, 0.215f,  0.062f),
                    armPt(k, 0.178f,  0.103f)
                ));
            }
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
        }
    }

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(m_dwriteFactory.GetAddressOf())))) {
        return false;
    }

    const wchar_t* displayFont = HasFontFamily(m_dwriteFactory.Get(), L"Segoe UI Variable Display")
        ? L"Segoe UI Variable Display" : L"Segoe UI";
    const wchar_t* textFont = HasFontFamily(m_dwriteFactory.Get(), L"Segoe UI Variable Text")
        ? L"Segoe UI Variable Text" : L"Segoe UI";
    const wchar_t* iconFont = HasFontFamily(m_dwriteFactory.Get(), L"Segoe Fluent Icons")
        ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";

    auto makeFmt = [&](const wchar_t* family, DWRITE_FONT_WEIGHT weight, float size, ComPtr<IDWriteTextFormat>& out,
                       DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
                       DWRITE_PARAGRAPH_ALIGNMENT pAlign = DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                       bool noWrap = true) -> bool {
        if (FAILED(m_dwriteFactory->CreateTextFormat(
                family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                size, L"ru-RU", &out))) {
            return false;
        }
        out->SetTextAlignment(align);
        out->SetParagraphAlignment(pAlign);
        if (noWrap) {
            out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trim{};
            trim.granularity = DWRITE_TRIMMING_GRANULARITY_CHARACTER;
            ComPtr<IDWriteInlineObject> ellipsis;
            if (SUCCEEDED(m_dwriteFactory->CreateEllipsisTrimmingSign(out.Get(), &ellipsis))) {
                out->SetTrimming(&trim, ellipsis.Get());
            }
        }
        return true;
    };

    return makeFmt(textFont,    DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.5f, m_tfTitleBar) &&
           makeFmt(displayFont, DWRITE_FONT_WEIGHT_SEMI_BOLD, 24.0f, m_tfPageTitle) &&
           makeFmt(displayFont, DWRITE_FONT_WEIGHT_SEMI_BOLD, 20.0f, m_tfHeroTitle) &&
           makeFmt(textFont,    DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.5f, m_tfSection) &&
           makeFmt(textFont,    DWRITE_FONT_WEIGHT_MEDIUM,    14.0f, m_tfCardTitle) &&
           makeFmt(textFont,    DWRITE_FONT_WEIGHT_REGULAR,   12.0f, m_tfCardDesc) &&
           makeFmt(textFont,    DWRITE_FONT_WEIGHT_REGULAR,   12.0f, m_tfTrailingDesc, DWRITE_TEXT_ALIGNMENT_TRAILING) &&
           makeFmt(textFont,    DWRITE_FONT_WEIGHT_REGULAR,   13.5f, m_tfNav) &&
           makeFmt(textFont,    DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.5f, m_tfNavSelected) &&
           makeFmt(textFont,    DWRITE_FONT_WEIGHT_MEDIUM,    13.0f, m_tfButton, DWRITE_TEXT_ALIGNMENT_CENTER) &&
           makeFmt(textFont,    DWRITE_FONT_WEIGHT_SEMI_BOLD, 11.5f, m_tfSmallBold, DWRITE_TEXT_ALIGNMENT_CENTER) &&
           makeFmt(iconFont,    DWRITE_FONT_WEIGHT_REGULAR,   10.5f, m_tfCaptionIcon, DWRITE_TEXT_ALIGNMENT_CENTER);
}

bool SettingsWindow::CreateWindowSurface() {
    ReleaseWindowSurface();
    if (!m_renderer || !m_renderer->GetD3DDevice() || !m_renderer->GetDXGIFactory() || !m_renderer->GetDCompDevice()) {
        return false;
    }

    ComPtr<IDXGIDevice> dxgiDevice;
    if (FAILED(m_renderer->GetD3DDevice()->QueryInterface(IID_PPV_ARGS(&dxgiDevice)))) {
        return false;
    }

    if (!m_d2dDevice) {
        if (FAILED(m_d2dFactory->CreateDevice(dxgiDevice.Get(), &m_d2dDevice))) {
            return false;
        }
    }

    if (FAILED(m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &m_d2dContext))) {
        return false;
    }
    m_d2dContext->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &m_brush);

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = static_cast<UINT>(std::max(1, m_pixelWidth));
    desc.Height = static_cast<UINT>(std::max(1, m_pixelHeight));
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.Stereo = FALSE;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

    if (FAILED(m_renderer->GetDXGIFactory()->CreateSwapChainForComposition(
            m_renderer->GetD3DDevice(), &desc, nullptr, &m_swapChain))) {
        return false;
    }

    ComPtr<IDXGISurface> backSurface;
    if (FAILED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&backSurface)))) {
        return false;
    }

    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f * m_dpiScale,
        96.0f * m_dpiScale
    );
    if (FAILED(m_d2dContext->CreateBitmapFromDxgiSurface(backSurface.Get(), &bp, &m_targetBitmap))) {
        return false;
    }
    m_d2dContext->SetTarget(m_targetBitmap.Get());
    m_d2dContext->SetDpi(96.0f * m_dpiScale, 96.0f * m_dpiScale);

    if (FAILED(m_renderer->GetDCompDevice()->CreateTargetForHwnd(m_hwnd, TRUE, &m_dcompTarget))) {
        return false;
    }
    if (FAILED(m_renderer->GetDCompDevice()->CreateVisual(&m_dcompVisual))) {
        return false;
    }
    if (FAILED(m_dcompVisual->SetContent(m_swapChain.Get()))) {
        return false;
    }
    if (FAILED(m_dcompTarget->SetRoot(m_dcompVisual.Get()))) {
        return false;
    }
    m_renderer->GetDCompDevice()->Commit();
    return true;
}

void SettingsWindow::ReleaseWindowSurface() {
    if (m_d2dContext) {
        m_d2dContext->SetTarget(nullptr);
    }
    m_brush.Reset();
    m_targetBitmap.Reset();
    if (m_dcompVisual) {
        m_dcompVisual->SetContent(nullptr);
        m_dcompVisual.Reset();
    }
    if (m_dcompTarget) {
        m_dcompTarget->SetRoot(nullptr);
        m_dcompTarget.Reset();
    }
    m_swapChain.Reset();
    m_d2dContext.Reset();
}

bool SettingsWindow::ResizeSwapChain(int pixelWidth, int pixelHeight) {
    pixelWidth = std::max(1, pixelWidth);
    pixelHeight = std::max(1, pixelHeight);
    m_pixelWidth = pixelWidth;
    m_pixelHeight = pixelHeight;

    if (!m_swapChain || !m_d2dContext) {
        return CreateWindowSurface();
    }

    m_d2dContext->SetTarget(nullptr);
    m_targetBitmap.Reset();
    m_d2dContext->Flush();

    HRESULT hr = m_swapChain->ResizeBuffers(
        0,
        static_cast<UINT>(pixelWidth),
        static_cast<UINT>(pixelHeight),
        DXGI_FORMAT_UNKNOWN,
        0
    );
    if (FAILED(hr)) {
        return CreateWindowSurface();
    }

    ComPtr<IDXGISurface> backSurface;
    if (FAILED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&backSurface)))) {
        return false;
    }

    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f * m_dpiScale,
        96.0f * m_dpiScale
    );
    if (FAILED(m_d2dContext->CreateBitmapFromDxgiSurface(backSurface.Get(), &bp, &m_targetBitmap))) {
        return false;
    }
    m_d2dContext->SetTarget(m_targetBitmap.Get());
    m_d2dContext->SetDpi(96.0f * m_dpiScale, 96.0f * m_dpiScale);
    m_dirty = true;
    return true;
}

void SettingsWindow::RefreshSystemTheme(bool applyToWindow) {
    const bool dark = QuerySystemDarkTheme();
    m_theme.dark = dark;

    float ar = 0.0f, ag = 0.0f, ab = 0.0f;
    bool hasSysAccent = QuerySystemAccentColor(ar, ag, ab);

    if (dark) {
        if (hasSysAccent) {
            float lum = 0.299f * ar + 0.587f * ag + 0.114f * ab;
            float lift = (lum < 0.52f) ? std::clamp((0.64f - lum) * 0.92f, 0.18f, 0.55f) : 0.08f;
            ar = std::min(1.0f, ar + (1.0f - ar) * lift);
            ag = std::min(1.0f, ag + (1.0f - ag) * lift);
            ab = std::min(1.0f, ab + (1.0f - ab) * lift);
        } else {
            ar = 0.376f; ag = 0.804f; ab = 1.0f;
        }

        m_theme.accent = Rgba(ar, ag, ab, 1.0f);
        m_theme.accentHover = LerpColor(m_theme.accent, Rgba(1, 1, 1, 1), 0.10f);
        m_theme.accentPress = LerpColor(m_theme.accent, Rgba(0, 0, 0, 1), 0.14f);
        float accentLum = 0.299f * ar + 0.587f * ag + 0.114f * ab;
        m_theme.textOnAccent = (accentLum > 0.52f) ? HexRgba(0x0B0F14, 1.0f) : HexRgba(0xFFFFFF, 1.0f);

        m_theme.fallbackBgTop = HexRgba(0x1C2026, 1.0f);
        m_theme.fallbackBgBottom = HexRgba(0x202020, 1.0f);
        m_theme.contentPaneBg = Rgba(0.15f, 0.16f, 0.18f, 0.44f);
        m_theme.contentPaneBorder = Rgba(1.0f, 1.0f, 1.0f, 0.068f);

        m_theme.cardBg = Rgba(1.0f, 1.0f, 1.0f, 0.052f);
        m_theme.cardHoverBg = Rgba(1.0f, 1.0f, 1.0f, 0.084f);
        m_theme.cardPressBg = Rgba(1.0f, 1.0f, 1.0f, 0.036f);
        m_theme.cardBorder = Rgba(0.0f, 0.0f, 0.0f, 0.16f);
        m_theme.cardTopBevel = Rgba(1.0f, 1.0f, 1.0f, 0.082f);

        m_theme.subtleHoverBg = Rgba(1.0f, 1.0f, 1.0f, 0.062f);
        m_theme.subtlePressBg = Rgba(1.0f, 1.0f, 1.0f, 0.042f);
        m_theme.navSelectedBg = Rgba(1.0f, 1.0f, 1.0f, 0.072f);

        m_theme.controlBg = Rgba(1.0f, 1.0f, 1.0f, 0.064f);
        m_theme.controlHoverBg = Rgba(1.0f, 1.0f, 1.0f, 0.095f);
        m_theme.controlPressBg = Rgba(1.0f, 1.0f, 1.0f, 0.038f);
        m_theme.controlBorder = Rgba(1.0f, 1.0f, 1.0f, 0.092f);
        m_theme.controlStrongBorder = Rgba(1.0f, 1.0f, 1.0f, 0.56f);

        m_theme.textPrimary = Rgba(1.0f, 1.0f, 1.0f, 0.96f);
        m_theme.textSecondary = Rgba(1.0f, 1.0f, 1.0f, 0.72f);
        m_theme.textTertiary = Rgba(1.0f, 1.0f, 1.0f, 0.50f);
        m_theme.divider = Rgba(1.0f, 1.0f, 1.0f, 0.085f);
        m_theme.dangerHoverBg = HexRgba(0xC42B1C, 0.92f);
        m_theme.dangerText = HexRgba(0xFF8A80, 1.0f);
    } else {
        if (hasSysAccent) {
            float lum = 0.299f * ar + 0.587f * ag + 0.114f * ab;
            if (lum > 0.62f) {
                ar *= 0.76f; ag *= 0.76f; ab *= 0.76f;
            }
        } else {
            ar = 0.0f; ag = 0.373f; ab = 0.722f;
        }

        m_theme.accent = Rgba(ar, ag, ab, 1.0f);
        m_theme.accentHover = LerpColor(m_theme.accent, Rgba(1, 1, 1, 1), 0.09f);
        m_theme.accentPress = LerpColor(m_theme.accent, Rgba(0, 0, 0, 1), 0.12f);
        float accentLum = 0.299f * ar + 0.587f * ag + 0.114f * ab;
        m_theme.textOnAccent = (accentLum > 0.58f) ? HexRgba(0x111111, 1.0f) : HexRgba(0xFFFFFF, 1.0f);

        m_theme.fallbackBgTop = HexRgba(0xEEF3F9, 1.0f);
        m_theme.fallbackBgBottom = HexRgba(0xF3F3F3, 1.0f);
        m_theme.contentPaneBg = Rgba(1.0f, 1.0f, 1.0f, 0.54f);
        m_theme.contentPaneBorder = Rgba(0.0f, 0.0f, 0.0f, 0.068f);

        m_theme.cardBg = Rgba(1.0f, 1.0f, 1.0f, 0.72f);
        m_theme.cardHoverBg = Rgba(1.0f, 1.0f, 1.0f, 0.88f);
        m_theme.cardPressBg = Rgba(0.96f, 0.96f, 0.96f, 0.65f);
        m_theme.cardBorder = Rgba(0.0f, 0.0f, 0.0f, 0.072f);
        m_theme.cardTopBevel = Rgba(1.0f, 1.0f, 1.0f, 0.85f);

        m_theme.subtleHoverBg = Rgba(0.0f, 0.0f, 0.0f, 0.042f);
        m_theme.subtlePressBg = Rgba(0.0f, 0.0f, 0.0f, 0.028f);
        m_theme.navSelectedBg = Rgba(0.0f, 0.0f, 0.0f, 0.052f);

        m_theme.controlBg = Rgba(1.0f, 1.0f, 1.0f, 0.76f);
        m_theme.controlHoverBg = Rgba(0.98f, 0.98f, 0.98f, 0.92f);
        m_theme.controlPressBg = Rgba(0.94f, 0.94f, 0.94f, 0.70f);
        m_theme.controlBorder = Rgba(0.0f, 0.0f, 0.0f, 0.11f);
        m_theme.controlStrongBorder = Rgba(0.0f, 0.0f, 0.0f, 0.55f);

        m_theme.textPrimary = Rgba(0.0f, 0.0f, 0.0f, 0.90f);
        m_theme.textSecondary = Rgba(0.0f, 0.0f, 0.0f, 0.62f);
        m_theme.textTertiary = Rgba(0.0f, 0.0f, 0.0f, 0.46f);
        m_theme.divider = Rgba(0.0f, 0.0f, 0.0f, 0.075f);
        m_theme.dangerHoverBg = HexRgba(0xC42B1C, 0.94f);
        m_theme.dangerText = HexRgba(0xC42B1C, 1.0f);
    }

    if (applyToWindow && m_hwnd) {
        ApplyWindowDwmAttributes();
    }
    m_dirty = true;
}

void SettingsWindow::ApplyWindowDwmAttributes() {
    if (!m_hwnd) return;

    MARGINS margins{ -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(m_hwnd, &margins);

    BOOL darkVal = m_theme.dark ? TRUE : FALSE;
    DwmSetWindowAttribute(m_hwnd, kDwmwaUseImmersiveDarkMode, &darkVal, sizeof(darkVal));

    DWORD cornerPref = kDwmwcpRound;
    DwmSetWindowAttribute(m_hwnd, kDwmwaWindowCornerPreference, &cornerPref, sizeof(cornerPref));

    DWORD capNone = kDwmwaColorNone;
    DwmSetWindowAttribute(m_hwnd, kDwmwaCaptionColor, &capNone, sizeof(capNone));

    COLORREF borderCol = m_theme.dark ? RGB(58, 62, 70) : RGB(210, 214, 222);
    DwmSetWindowAttribute(m_hwnd, kDwmwaBorderColor, &borderCol, sizeof(borderCol));

    DWORD backdrop = kDwmsbtTransientWindow;
    HRESULT hr = DwmSetWindowAttribute(m_hwnd, kDwmwaSystemBackdropType, &backdrop, sizeof(backdrop));
    m_hasMicaBackdrop = SUCCEEDED(hr);
}

void SettingsWindow::UpdateDpiScale() {
    if (!m_hwnd) return;
    UINT dpi = 96;
    if (auto fn = reinterpret_cast<UINT(WINAPI*)(HWND)>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"))) {
        dpi = fn(m_hwnd);
    }
    m_dpiScale = std::max(1.0f, static_cast<float>(dpi) / 96.0f);
}

void SettingsWindow::InitHeroParticles() {
    m_heroFlakes.clear();
    m_heroFlakes.reserve(160);
    uint32_t s = 0x13579BDFu;
    auto nextF = [&]() -> float {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return static_cast<float>(s & 0xFFFFu) / 65535.0f;
    };
    for (int i = 0; i < 160; ++i) {
        HeroFlake f{};
        f.x = nextF();
        f.y = nextF();
        f.speed = 0.08f + nextF() * 0.14f;
        f.radius = 1.2f + nextF() * 2.2f;
        f.phase = nextF() * 6.2831f;
        f.alpha = 0.35f + nextF() * 0.55f;
        m_heroFlakes.push_back(f);
    }
}

void SettingsWindow::CommitConfig() {
    ConfigManager::Save(*m_config);
    if (m_onConfigChanged) m_onConfigChanged();
    m_dirty = true;
}

void SettingsWindow::TriggerMasterPauseToggle() {
    if (!m_config || (!m_config->paused && !m_config->EffectCount())) return;
    m_config->paused = !m_config->paused;
    m_burstStart = -10.0f;
    if (m_onConfigChanged) m_onConfigChanged();
    m_dirty = true;
}

void SettingsWindow::UndoReset() {
    if (!m_beforeReset) return;
    m_beforeReset->paused = m_config->paused;
    *m_config = *m_beforeReset;
    m_beforeReset.reset();
    m_actionFeedbacks.erase(CID_ACT_RESET_DEFAULTS);
    if (m_focusId == CID_UNDO_RESET) m_focusId = CID_ACT_RESET_DEFAULTS;
    CommitConfig();
}

void SettingsWindow::ResetToDefaults(float clickRelX, float clickRelY) {
    if (!m_config) return;
    AppConfig defaults;
    defaults.paused = m_config->paused;
    if (!m_beforeReset || *m_config != defaults) m_beforeReset = *m_config;
    *m_config = defaults;
    CommitConfig();
    TriggerFeedback(CID_ACT_RESET_DEFAULTS, AB_ResetDefaults, clickRelX, clickRelY);
    m_dirty = true;
}

float SettingsWindow::GetHoverAnim(uint32_t id) const {
    auto it = m_hoverAnims.find(id);
    return (it != m_hoverAnims.end()) ? it->second : 0.0f;
}

float SettingsWindow::GetPressAnim(uint32_t id) const {
    auto it = m_pressAnims.find(id);
    return (it != m_pressAnims.end()) ? it->second : 0.0f;
}

const SettingsWindow::Spring1D& SettingsWindow::GetToggleSpring(uint32_t id, bool logicalOn) {
    const float target = logicalOn ? 1.0f : 0.0f;
    auto [it, inserted] = m_toggleSprings.emplace(id, Spring1D{ target, 0.0f, target, true });
    if (m_isPreviewMode) {
        it->second.pos = target;
        it->second.vel = 0.0f;
        it->second.target = target;
        it->second.initialized = true;
    } else if (std::abs(it->second.target - target) > 0.001f) {
        it->second.target = target;
        m_dirty = true;
    }
    return it->second;
}

const SettingsWindow::Spring1D& SettingsWindow::GetSegSpring(uint32_t groupId, float targetIndex) {
    auto [it, inserted] = m_segSprings.emplace(groupId, Spring1D{ targetIndex, 0.0f, targetIndex, true });
    if (m_isPreviewMode) {
        it->second.pos = targetIndex;
        it->second.vel = 0.0f;
        it->second.target = targetIndex;
        it->second.initialized = true;
    } else if (std::abs(it->second.target - targetIndex) > 0.001f) {
        it->second.target = targetIndex;
        m_dirty = true;
    }
    return it->second;
}

const SettingsWindow::Spring1D& SettingsWindow::GetCardSelectSpring(uint32_t id, bool selected) {
    const float target = selected ? 1.0f : 0.0f;
    auto [it, inserted] = m_cardSelectSprings.emplace(id, Spring1D{ target, 0.0f, target, true });
    if (m_isPreviewMode) {
        it->second.pos = target;
        it->second.vel = 0.0f;
        it->second.target = target;
        it->second.initialized = true;
    } else if (std::abs(it->second.target - target) > 0.001f) {
        it->second.target = target;
        m_dirty = true;
    }
    return it->second;
}

float SettingsWindow::GetButtonScale(uint32_t id, float pressAmt) const {
    float scale = 1.0f - pressAmt * 0.026f;
    auto it = m_buttonBounceSprings.find(id);
    if (it != m_buttonBounceSprings.end()) {
        scale += it->second.pos;
    }
    return std::clamp(scale, 0.94f, 1.04f);
}

void SettingsWindow::TriggerFeedback(uint32_t id, int actionId, float clickRelX, float clickRelY) {
    ActionFeedback fb{};
    fb.elapsed = 0.0f;
    fb.duration = 1.45f;
    fb.clickRelX = Clamp01(clickRelX);
    fb.clickRelY = Clamp01(clickRelY);
    fb.actionId = actionId;
    m_actionFeedbacks[id] = fb;
    TriggerButtonBounce(id);
    m_dirty = true;
}

void SettingsWindow::TriggerClickRipple(uint32_t id, float clickRelX, float clickRelY) {
    ClickRipple rp{};
    rp.elapsed = 0.0f;
    rp.duration = 0.44f;
    rp.clickRelX = Clamp01(clickRelX);
    rp.clickRelY = Clamp01(clickRelY);
    m_clickRipples[id] = rp;
    m_dirty = true;
}

void SettingsWindow::TriggerButtonBounce(uint32_t id) {
    auto& sp = m_buttonBounceSprings[id];
    sp.initialized = true;
    sp.target = 0.0f;
    sp.pos = -0.016f;
    sp.vel = 0.42f;
    m_dirty = true;
}

void SettingsWindow::SyncControlTargets() {
    if (!m_config) return;

    auto setToggleTarget = [&](uint32_t id, bool logicalOn) {
        auto it = m_toggleSprings.find(id);
        if (it != m_toggleSprings.end()) {
            it->second.target = logicalOn ? 1.0f : 0.0f;
        }
    };
    setToggleTarget(CID_OV_SNOW, m_config->showSnow);
    setToggleTarget(CID_OV_WINDOW_SNOW, m_config->HasSnowCaps());
    setToggleTarget(CID_OV_FROST, m_config->showCornerFrost);
    setToggleTarget(CID_OV_CLICK, m_config->showClickEffects);
    setToggleTarget(CID_OV_GARLAND, m_config->showGarland);
    setToggleTarget(CID_OV_ICICLES, m_config->showIcicles);
    setToggleTarget(CID_TOGGLE_SNOW, m_config->showSnow);
    setToggleTarget(CID_TOGGLE_WINDOW_SNOW, m_config->showWindowSnow);
    setToggleTarget(CID_TOGGLE_UI_SNOW, m_config->showUiElementSnow);
    setToggleTarget(CID_TOGGLE_MOUSE, m_config->mouseInteraction);
    setToggleTarget(CID_TOGGLE_CLICK_EFFECT, m_config->showClickEffects);
    setToggleTarget(CID_TOGGLE_LIVE_WEATHER, m_config->liveWeather);
    setToggleTarget(CID_TOGGLE_CORNER_FROST, m_config->showCornerFrost);
    setToggleTarget(CID_TOGGLE_DEEP_CORNER_FROST, m_config->deepCornerFrost);
    setToggleTarget(CID_TOGGLE_GARLAND, m_config->showGarland);
    setToggleTarget(CID_TOGGLE_ICICLES, m_config->showIcicles);
    setToggleTarget(CID_TOGGLE_WINDOW_ICICLES, m_config->showWindowIcicles);
    setToggleTarget(CID_TOGGLE_FULLSCREEN, m_config->pauseInFullscreen);
    setToggleTarget(CID_TOGGLE_AUTOSTART, m_autostartCached);
    setToggleTarget(CID_TOGGLE_SOUND, m_config->soundEffects);
    setToggleTarget(CID_TOGGLE_SCREENSHOTS, m_config->showInScreenshots);
    setToggleTarget(CID_TOGGLE_ABOVE_TOPMOST, m_config->showAboveTopmost);

    auto setSegTarget = [&](uint32_t groupId, int targetIdx) {
        auto it = m_segSprings.find(groupId);
        if (it != m_segSprings.end()) {
            it->second.target = static_cast<float>(targetIdx);
        }
    };
    setSegTarget(CID_SEG_DENSITY, static_cast<int>(m_config->snowDensity));
    for (int i = 0; i < 4; ++i) {
        auto it = m_cardSelectSprings.find(CID_SEG_MODE + i);
        if (it != m_cardSelectSprings.end()) it->second.target = static_cast<int>(m_config->garlandMode) == i ? 1.0f : 0.0f;
    }
    const int fpsIdx = (m_config->fpsLimit == FpsLimit::Fps30) ? 0 : (m_config->fpsLimit == FpsLimit::VSync ? 2 : 1);
    setSegTarget(CID_SEG_FPS, fpsIdx);

    for (int i = 0; i < 3; ++i) {
        auto it = m_cardSelectSprings.find(CID_SNOW_STYLE_BASE + static_cast<uint32_t>(i));
        if (it != m_cardSelectSprings.end()) {
            it->second.target = (static_cast<int>(m_config->snowStyle) == i) ? 1.0f : 0.0f;
        }
    }
    for (int i = 0; i < 3; ++i) {
        auto it = m_cardSelectSprings.find(CID_SNOW_SHAPE_BASE + static_cast<uint32_t>(i));
        if (it != m_cardSelectSprings.end()) {
            it->second.target = (m_config->snowStyle == SnowStyle::Classic && static_cast<int>(m_config->snowShape) == i) ? 1.0f : 0.0f;
        }
    }
    for (int i = 0; i < 3; ++i) {
        auto it = m_cardSelectSprings.find(CID_CLICK_STYLE_BASE + static_cast<uint32_t>(i));
        if (it != m_cardSelectSprings.end()) {
            it->second.target = (m_config->showClickEffects && static_cast<int>(m_config->clickEffectStyle) == i) ? 1.0f : 0.0f;
        }
    }
    for (int i = 0; i < 3; ++i) {
        auto it = m_cardSelectSprings.find(CID_PALETTE_BASE + static_cast<uint32_t>(i));
        if (it != m_cardSelectSprings.end()) {
            it->second.target = (static_cast<int>(m_config->garlandPalette) == i) ? 1.0f : 0.0f;
        }
    }

    m_navSpring.target = kTitleBarH + 14.0f + static_cast<float>(static_cast<int>(m_page)) * 42.0f + 11.0f;
    m_masterActiveSpring.target = !m_config->paused ? 1.0f : 0.0f;
    m_opacitySpring.target = std::clamp(m_config->opacity, 0.25f, 1.0f);
    if (m_draggingSlider) {
        m_opacitySpring.pos = m_opacitySpring.target;
        m_opacitySpring.vel = 0.0f;
        m_opacitySpring.initialized = true;
    }
}

bool SettingsWindow::StepAnimations(float dt) {
    const float clampedDt = std::clamp(dt, 0.0f, 0.05f);
    bool animating = false;

    const float hoverLerp = 1.0f - std::exp(-clampedDt * 20.0f);
    const float pressLerp = 1.0f - std::exp(-clampedDt * 28.0f);

    SyncControlTargets();

    if (m_hoverId != 0 && m_hoverAnims.find(m_hoverId) == m_hoverAnims.end()) {
        m_hoverAnims[m_hoverId] = 0.0f;
    }
    if (m_pressId != 0 && m_pressAnims.find(m_pressId) == m_pressAnims.end()) {
        m_pressAnims[m_pressId] = 0.0f;
    }

    for (auto it = m_hoverAnims.begin(); it != m_hoverAnims.end();) {
        float target = (it->first == m_hoverId) ? 1.0f : 0.0f;
        float diff = target - it->second;
        if (std::abs(diff) > 0.004f) {
            it->second += diff * hoverLerp;
            animating = true;
        } else {
            it->second = target;
        }
        if (it->second == 0.0f && target == 0.0f) {
            it = m_hoverAnims.erase(it);
        } else {
            ++it;
        }
    }

    for (auto it = m_pressAnims.begin(); it != m_pressAnims.end();) {
        float target = (it->first == m_pressId) ? 1.0f : 0.0f;
        float diff = target - it->second;
        if (std::abs(diff) > 0.004f) {
            it->second += diff * pressLerp;
            animating = true;
        } else {
            it->second = target;
        }
        if (it->second == 0.0f && target == 0.0f) {
            it = m_pressAnims.erase(it);
        } else {
            ++it;
        }
    }

    for (auto& [id, sp] : m_toggleSprings) {
        if (StepSpringState(sp.pos, sp.vel, sp.target, sp.initialized, clampedDt, 460.0f, 34.0f, 0.001f, 0.004f)) {
            animating = true;
        }
    }

    for (auto& [groupId, sp] : m_segSprings) {
        if (StepSpringState(sp.pos, sp.vel, sp.target, sp.initialized, clampedDt, 400.0f, 32.8f, 0.0015f, 0.006f)) {
            animating = true;
        }
    }

    for (auto& [id, disclosure] : m_disclosures) {
        auto& sp = disclosure.progress;
        if (StepSpringState(sp.pos, sp.vel, sp.target, sp.initialized, clampedDt, 510.0f, 42.0f, 0.001f, 0.005f))
            animating = true;
    }
    if (m_hoverId && m_hoverTime < 0.6f) {
        m_hoverTime += clampedDt;
        animating = true;
    }

    for (auto& [cid, sp] : m_cardSelectSprings) {
        if (StepSpringState(sp.pos, sp.vel, sp.target, sp.initialized, clampedDt, 420.0f, 32.0f, 0.0015f, 0.005f)) {
            animating = true;
        }
    }

    for (auto it = m_buttonBounceSprings.begin(); it != m_buttonBounceSprings.end();) {
        auto& sp = it->second;
        if (StepSpringState(sp.pos, sp.vel, sp.target, sp.initialized, clampedDt, 520.0f, 26.0f, 0.0005f, 0.002f)) {
            animating = true;
            ++it;
        } else {
            it = m_buttonBounceSprings.erase(it);
        }
    }

    if (StepSpringState(m_navSpring.pos, m_navSpring.vel, m_navSpring.target, m_navSpring.initialized, clampedDt, 420.0f, 34.0f, 0.08f, 0.4f)) {
        animating = true;
    }

    if (StepSpringState(m_masterActiveSpring.pos, m_masterActiveSpring.vel, m_masterActiveSpring.target, m_masterActiveSpring.initialized, clampedDt, 360.0f, 32.0f, 0.001f, 0.005f)) {
        animating = true;
    }

    if (!m_draggingSlider) {
        if (StepSpringState(m_opacitySpring.pos, m_opacitySpring.vel, m_opacitySpring.target, m_opacitySpring.initialized, clampedDt, 460.0f, 38.0f, 0.0008f, 0.004f)) {
            animating = true;
        }
    }

    if (m_pageTransition < 1.0f) {
        m_pageTransition = std::min(1.0f, m_pageTransition + clampedDt * 5.2f);
        animating = true;
    }

    ClampScroll(false);
    if (std::abs(m_scrollTargetY - m_scrollY) > 0.25f) {
        m_scrollY += (m_scrollTargetY - m_scrollY) * (1.0f - std::exp(-clampedDt * 18.0f));
        animating = true;
    } else {
        m_scrollY = m_scrollTargetY;
    }

    for (auto it = m_actionFeedbacks.begin(); it != m_actionFeedbacks.end();) {
        it->second.elapsed += clampedDt;
        if (it->second.elapsed < it->second.duration) {
            animating = true;
            ++it;
        } else {
            it = m_actionFeedbacks.erase(it);
            m_dirty = true;
        }
    }

    for (auto it = m_clickRipples.begin(); it != m_clickRipples.end();) {
        it->second.elapsed += clampedDt;
        if (it->second.elapsed < it->second.duration) {
            animating = true;
            ++it;
        } else {
            it = m_clickRipples.erase(it);
            m_dirty = true;
        }
    }

    if ((m_page == SettingsPage::Snow && (m_config->showSnow || m_config->showClickEffects)) ||
        (m_page == SettingsPage::Garland && m_config->showGarland) ||
        ((m_page == SettingsPage::Overview || m_page == SettingsPage::Presets) && !m_config->paused &&
         (m_config->showSnow || (m_config->showGarland && m_config->garlandMode != GarlandMode::Steady) ||
          m_lastTime - m_burstStart < 1.1f || m_lastTime - m_snowClearedAt < 5.0f || m_lastTime - m_iceDroppedAt < 15.0f))) {
        animating = true;
    }

    return animating;
}

void SettingsWindow::ClampScroll(bool immediate) {
    const float maxScroll = std::max(0.0f, m_contentHeight - m_viewportHeight);
    m_scrollTargetY = std::clamp(m_scrollTargetY, 0.0f, maxScroll);
    if (immediate) {
        m_scrollY = m_scrollTargetY;
    } else {
        m_scrollY = std::clamp(m_scrollY, 0.0f, maxScroll);
    }
}

void SettingsWindow::UpdateAndRender(float dt, float totalTime) {
    m_lastTime = totalTime;
    if (!IsVisible() || IsIconic(m_hwnd) || !m_d2dContext || !m_swapChain || !m_config) {
        return;
    }

    const bool animating = StepAnimations(dt);
    if (m_hasRunningAnimations && !animating) m_dirty = true; // Paint the final, settled frame.
    m_hasRunningAnimations = animating;
    if (!m_dirty && !animating) {
        return;
    }

    m_dirty = false;
    m_d2dContext->BeginDraw();
    RenderToContext(m_d2dContext.Get(), DipWidth(), DipHeight(), totalTime, m_hasMicaBackdrop);
    HRESULT hr = m_d2dContext->EndDraw();

    if (hr == D2DERR_RECREATE_TARGET) {
        CreateWindowSurface();
        m_dirty = true;
        return;
    }

    if (SUCCEEDED(hr)) {
        m_swapChain->Present(0, 0);
        if (m_renderer && m_renderer->GetDCompDevice()) {
            m_renderer->GetDCompDevice()->Commit();
        }
    }
}

void SettingsWindow::RenderToContext(
    ID2D1DeviceContext* ctx,
    float widthDip,
    float heightDip,
    float totalTime,
    bool transparentMica
) {
    m_hits.clear();
    ctx->SetTransform(D2D1::Matrix3x2F::Identity());

    if (transparentMica) {
        ctx->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        m_brush->SetColor(m_theme.dark
            ? Rgba(0.11f, 0.12f, 0.145f, 0.44f)
            : Rgba(0.95f, 0.965f, 0.985f, 0.48f));
        ctx->FillRectangle(D2D1::RectF(0.0f, 0.0f, widthDip, heightDip), m_brush.Get());
    } else {
        D2D1_GRADIENT_STOP stops[2] = {
            { 0.0f, m_theme.fallbackBgTop },
            { 1.0f, m_theme.fallbackBgBottom }
        };
        ComPtr<ID2D1GradientStopCollection> stopCol;
        ComPtr<ID2D1LinearGradientBrush> bgBrush;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 2, &stopCol)) &&
            SUCCEEDED(ctx->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(widthDip, heightDip)),
                stopCol.Get(),
                &bgBrush))) {
            ctx->FillRectangle(D2D1::RectF(0, 0, widthDip, heightDip), bgBrush.Get());
        } else {
            ctx->Clear(m_theme.fallbackBgBottom);
        }

        D2D1_GRADIENT_STOP radStops[2] = {
            { 0.0f, Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, m_theme.dark ? 0.09f : 0.08f) },
            { 1.0f, Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, 0.0f) }
        };
        ComPtr<ID2D1GradientStopCollection> radCol;
        ComPtr<ID2D1RadialGradientBrush> radBrush;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(radStops, 2, &radCol)) &&
            SUCCEEDED(ctx->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(96.0f, 54.0f), D2D1::Point2F(0, 0), 300.0f, 220.0f),
                radCol.Get(),
                &radBrush))) {
            ctx->FillRectangle(D2D1::RectF(0, 0, widthDip, heightDip), radBrush.Get());
        }
    }

    DrawTitleBar(ctx, widthDip, heightDip, m_hits);
    DrawSidebar(ctx, widthDip, heightDip, m_hits);
    DrawContentArea(ctx, widthDip, heightDip, totalTime, m_hits);
    DrawFocusAndHint(ctx, widthDip, heightDip);
}

void SettingsWindow::DrawTitleBar(ID2D1DeviceContext* ctx, float w, float, std::vector<HitRegion>& hits) {
    const float cy = kTitleBarH * 0.5f;

    const auto menu = D2D1::RectF(10, 6, 54, 38);
    const float hovered = GetHoverAnim(CID_SIDEBAR);
    m_brush->SetColor(LerpColor(Rgba(0,0,0,0), m_theme.subtleHoverBg, hovered));
    ctx->FillRoundedRectangle(D2D1::RoundedRect(menu, 6, 6), m_brush.Get());
    m_brush->SetColor(m_theme.textPrimary);
    for (int i = -1; i <= 1; ++i) {
        ctx->DrawLine({25, cy + 5 * i}, {39, cy + 5 * i}, m_brush.Get(), 1.4f, m_roundStrokeStyle.Get());
    }
    hits.push_back({CID_SIDEBAR, HitKind::Sidebar, menu, false, 0, 0,
                    CompactSidebar() ? L"Развернуть меню" : L"Свернуть меню"});

    const float iconCx = 76.0f;
    DrawAppLogoBadge(ctx, iconCx, cy, 24.0f);

    m_brush->SetColor(m_isActive ? m_theme.textPrimary : m_theme.textSecondary);
    const wchar_t* title = L"WinterOverlay";
    ctx->DrawTextW(title, static_cast<UINT32>(wcslen(title)), m_tfTitleBar.Get(),
                   D2D1::RectF(96.0f, 0.0f, 244.0f, kTitleBarH), m_brush.Get());

    const bool maximized = (m_hwnd != nullptr && IsZoomed(m_hwnd) == TRUE);
    struct CapBtn {
        uint32_t id;
        HitKind kind;
        const wchar_t* glyph;
        bool isClose;
    };
    const CapBtn btns[3] = {
        { CID_CAPTION_MIN,   HitKind::CaptionMin,   L"\uE921", false },
        { CID_CAPTION_MAX,   HitKind::CaptionMax,   maximized ? L"\uE923" : L"\uE922", false },
        { CID_CAPTION_CLOSE, HitKind::CaptionClose, L"\uE8BB", true  }
    };

    for (int i = 0; i < 3; ++i) {
        const float bx = w - static_cast<float>(3 - i) * kCaptionBtnW;
        const D2D1_RECT_F r = D2D1::RectF(bx, 0.0f, bx + kCaptionBtnW, kCaptionBtnH);
        const float hov = GetHoverAnim(btns[i].id);
        const float prs = GetPressAnim(btns[i].id);

        if (hov > 0.005f || prs > 0.005f) {
            D2D1_COLOR_F fill{};
            if (btns[i].isClose) {
                fill = Rgba(0.769f, 0.169f, 0.110f, std::max(hov * 0.94f, prs));
            } else {
                fill = LerpColor(Rgba(0, 0, 0, 0), m_theme.subtleHoverBg, hov);
                fill = LerpColor(fill, m_theme.subtlePressBg, prs);
            }
            m_brush->SetColor(fill);
            ctx->FillRectangle(r, m_brush.Get());
        }

        D2D1_COLOR_F glyphCol = (btns[i].isClose && (hov > 0.35f || prs > 0.2f))
            ? Rgba(1.0f, 1.0f, 1.0f, 1.0f)
            : (m_isActive ? m_theme.textPrimary : m_theme.textTertiary);
        m_brush->SetColor(glyphCol);
        ctx->DrawTextW(btns[i].glyph, 1, m_tfCaptionIcon.Get(), r, m_brush.Get());

        hits.push_back({ btns[i].id, btns[i].kind, r, false, 0, 0 });
    }
}

bool SettingsWindow::CompactSidebar() const {
    return m_sidebarCompact.value_or(DipWidth() < 792.0f);
}

float SettingsWindow::SidebarWidth() const {
    return CompactSidebar() ? 64.0f : std::clamp(DipWidth() - 576.0f, 196.0f, kSidebarW);
}

void SettingsWindow::DrawSidebar(ID2D1DeviceContext* ctx, float, float h, std::vector<HitRegion>& hits) {
    struct NavItem {
        SettingsPage page;
        int iconKind;
        const wchar_t* label;
    };
    static constexpr NavItem kNavItems[static_cast<int>(SettingsPage::Count)] = {
        { SettingsPage::Overview, ICON_Home,      L"Главная"             },
        { SettingsPage::Snow,     ICON_Snowflake, L"Снег и сугробы"      },
        { SettingsPage::Garland,  ICON_Garland,   L"Гирлянда и сосульки" },
        { SettingsPage::Presets,  ICON_SnowShape, L"Пресеты"             },
        { SettingsPage::System,   ICON_Settings,  L"Система"             }
    };

    const float padX = 10.0f;
    const float itemW = SidebarWidth() - padX * 2.0f;
    const float itemH = 38.0f;
    const float stepY = 42.0f;
    float y = kTitleBarH + 14.0f;

    for (int i = 0; i < static_cast<int>(SettingsPage::Count); ++i) {
        const uint32_t id = CID_NAV_BASE + static_cast<uint32_t>(i);
        const D2D1_RECT_F r = D2D1::RectF(padX, y, padX + itemW, y + itemH);
        const bool selected = (m_page == kNavItems[i].page);
        const float hov = GetHoverAnim(id);
        const float prs = GetPressAnim(id);

        D2D1_COLOR_F bg = Rgba(0, 0, 0, 0);
        if (selected) {
            bg = LerpColor(m_theme.navSelectedBg, m_theme.subtleHoverBg, hov * 0.5f);
            bg = LerpColor(bg, m_theme.subtlePressBg, prs * 0.65f);
        } else {
            bg = LerpColor(Rgba(0, 0, 0, 0), m_theme.subtleHoverBg, hov);
            bg = LerpColor(bg, m_theme.subtlePressBg, prs);
        }
        if (bg.a > 0.002f) {
            m_brush->SetColor(bg);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 6.0f, 6.0f), m_brush.Get());
        }

        const D2D1_COLOR_F iconCol = selected ? m_theme.accent : LerpColor(m_theme.textSecondary, m_theme.textPrimary, hov * 0.45f);
        DrawVectorIcon(ctx, kNavItems[i].iconKind, r.left + 22.0f, (r.top + r.bottom) * 0.5f, kIconSizeNav, iconCol);

        m_brush->SetColor(selected ? m_theme.textPrimary : LerpColor(m_theme.textSecondary, m_theme.textPrimary, hov * 0.4f));
        IDWriteTextFormat* tf = selected ? m_tfNavSelected.Get() : m_tfNav.Get();
        if (!CompactSidebar()) ctx->DrawTextW(
            kNavItems[i].label,
            static_cast<UINT32>(wcslen(kNavItems[i].label)),
            tf,
            D2D1::RectF(r.left + 40.0f, r.top, r.right - 10.0f, r.bottom),
            m_brush.Get()
        );

        hits.push_back({ id, HitKind::NavTab, r, false, i, 0, kNavItems[i].label });
        y += stepY;
    }

    const float defaultPillY = kTitleBarH + 14.0f + static_cast<float>(static_cast<int>(m_page)) * stepY + 11.0f;
    const float pillY = (!m_isPreviewMode && m_navSpring.initialized) ? m_navSpring.pos : defaultPillY;
    const float navVel = (!m_isPreviewMode && m_navSpring.initialized) ? m_navSpring.vel : 0.0f;
    const float pillStretch = std::min(std::abs(navVel) * 0.032f, 20.0f);
    const float pillCenterY = pillY + 8.0f;
    const float pillHalfH = 8.0f + pillStretch * 0.5f;
    const float minNavY = kTitleBarH + 18.0f;
    const float maxNavY = kTitleBarH + 14.0f + (static_cast<int>(SettingsPage::Count) - 1) * stepY + itemH - 4.0f;
    const float pTop = std::max(minNavY, pillCenterY - pillHalfH);
    const float pBot = std::min(maxNavY, pillCenterY + pillHalfH);
    m_brush->SetColor(m_theme.accent);
    ctx->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(padX + 1.0f, pTop, padX + 4.2f, pBot), 1.6f, 1.6f),
        m_brush.Get()
    );

    const float footerBottom = h - 12.0f;
    const float exitTop = footerBottom - 36.0f;
    const float hideTop = exitTop - 40.0f;
    const float divY = hideTop - 10.0f;

    m_brush->SetColor(m_theme.divider);
    ctx->DrawLine(D2D1::Point2F(padX + 6.0f, divY), D2D1::Point2F(SidebarWidth() - padX - 6.0f, divY), m_brush.Get(), 1.0f);

    {
        const D2D1_RECT_F r = D2D1::RectF(padX, hideTop, padX + itemW, hideTop + 36.0f);
        const float hov = GetHoverAnim(CID_FOOTER_HIDE);
        const float prs = GetPressAnim(CID_FOOTER_HIDE);
        if (hov > 0.01f || prs > 0.01f) {
            D2D1_COLOR_F bg = LerpColor(Rgba(0, 0, 0, 0), m_theme.subtleHoverBg, hov);
            bg = LerpColor(bg, m_theme.subtlePressBg, prs);
            m_brush->SetColor(bg);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 6.0f, 6.0f), m_brush.Get());
        }
        DrawVectorIcon(ctx, ICON_MinimizeToTray, r.left + 22.0f, (r.top + r.bottom) * 0.5f, kIconSizeNav, m_theme.textSecondary);
        m_brush->SetColor(m_theme.textSecondary);
        const wchar_t* lbl = L"Свернуть в трей";
        if (!CompactSidebar()) ctx->DrawTextW(lbl, static_cast<UINT32>(wcslen(lbl)), m_tfNav.Get(),
                       D2D1::RectF(r.left + 40.0f, r.top, r.right - 10.0f, r.bottom), m_brush.Get());
        hits.push_back({ CID_FOOTER_HIDE, HitKind::FooterHide, r, false, 0, 0, lbl });
    }

    {
        const D2D1_RECT_F r = D2D1::RectF(padX, exitTop, padX + itemW, exitTop + 36.0f);
        const float hov = GetHoverAnim(CID_FOOTER_EXIT);
        const float prs = GetPressAnim(CID_FOOTER_EXIT);
        if (hov > 0.01f || prs > 0.01f) {
            m_brush->SetColor(Rgba(0.769f, 0.169f, 0.110f, std::max(hov * 0.16f, prs * 0.24f)));
            ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 6.0f, 6.0f), m_brush.Get());
        }
        const D2D1_COLOR_F col = LerpColor(m_theme.textSecondary, m_theme.dangerText, hov);
        DrawVectorIcon(ctx, ICON_Power, r.left + 22.0f, (r.top + r.bottom) * 0.5f, kIconSizeNav, col);
        m_brush->SetColor(col);
        const wchar_t* lbl = L"Выйти из программы";
        if (!CompactSidebar()) ctx->DrawTextW(lbl, static_cast<UINT32>(wcslen(lbl)), m_tfNav.Get(),
                       D2D1::RectF(r.left + 40.0f, r.top, r.right - 10.0f, r.bottom), m_brush.Get());
        hits.push_back({ CID_FOOTER_EXIT, HitKind::FooterExit, r, false, 0, 0, lbl });
    }
}

void SettingsWindow::DrawContentArea(ID2D1DeviceContext* ctx, float w, float h, float totalTime, std::vector<HitRegion>& hits) {
    const D2D1_RECT_F paneRect = D2D1::RectF(SidebarWidth(), kTitleBarH, w, h);
    const D2D1_ROUNDED_RECT paneRounded = D2D1::RoundedRect(
        D2D1::RectF(SidebarWidth(), kTitleBarH, w + 18.0f, h + 18.0f),
        9.0f, 9.0f
    );

    ctx->PushAxisAlignedClip(paneRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    m_brush->SetColor(m_theme.contentPaneBg);
    ctx->FillRoundedRectangle(paneRounded, m_brush.Get());
    m_brush->SetColor(m_theme.contentPaneBorder);
    ctx->DrawRoundedRectangle(paneRounded, m_brush.Get(), 1.0f);

    m_contentClipRect = paneRect;
    m_viewportHeight = std::max(100.0f, paneRect.bottom - paneRect.top);

    const float paneW = paneRect.right - paneRect.left;
    const float padX = (paneW >= 540.0f) ? 28.0f : 16.0f;
    const float maxColW = 680.0f;
    const float availW = std::max(260.0f, paneW - padX * 2.0f);
    const float colW = std::min(availW, maxColW);
    const float startX = paneRect.left + padX + (availW - colW) * 0.5f;
    const float pageEase = m_isPreviewMode ? 1.0f : EaseOutCubic(m_pageTransition);
    const float pageOffsetY = (1.0f - pageEase) * 10.0f;
    const float startY = paneRect.top + 22.0f - m_scrollY + pageOffsetY;
    const bool usePageLayer = (!m_isPreviewMode && pageEase < 0.998f);

    if (usePageLayer) {
        ctx->PushLayer(
            D2D1::LayerParameters(
                paneRect,
                nullptr,
                D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                D2D1::IdentityMatrix(),
                std::clamp(0.15f + pageEase * 0.85f, 0.0f, 1.0f)
            ),
            nullptr
        );
    }

    float endY = startY;
    switch (m_page) {
    case SettingsPage::Overview:
        endY = DrawOverviewPage(ctx, startX, startY, colW, totalTime, hits);
        break;
    case SettingsPage::Snow:
        endY = DrawSnowPage(ctx, startX, startY, colW, totalTime, hits);
        break;
    case SettingsPage::Garland:
        endY = DrawGarlandPage(ctx, startX, startY, colW, totalTime, hits);
        break;
    case SettingsPage::Presets:
        endY = DrawPresetsPage(ctx, startX, startY, colW, totalTime, hits);
        break;
    case SettingsPage::Count:
        break;
    case SettingsPage::System:
        endY = DrawSystemPage(ctx, startX, startY, colW, hits);
        break;
    }

    for (auto& hit : hits) {
        if (!hit.inScrollArea) continue;
        if (hit.kind == HitKind::ActionButton && hit.paramA <= AB_RegrowIcicles) {
            hit.enabled = !m_config->paused && (hit.paramA == AB_ClearSnow ? m_config->HasSnowCaps() : m_config->showIcicles);
            if (hit.paramA == AB_ClearSnow) hit.hint = L"Убрать сугробы со всех мониторов";
            else if (hit.paramA == AB_DropIcicles) hit.hint = L"Сбить все сосульки";
            else hit.hint = L"Восстановить сосульки на всех мониторах";
        }
        if (hit.id == CID_TOGGLE_WINDOW_ICICLES) hit.enabled = m_config->showWindowSnow;
        if (hit.id == CID_TOGGLE_MOUSE)
            hit.enabled = m_config->showSnow || m_config->HasSnowCaps() || m_config->showIcicles ||
                          m_config->showGarland || m_config->showCornerFrost;
        if (!hit.enabled) {
            m_brush->SetColor(m_theme.dark ? HexRgba(0x222427, 0.60f) : HexRgba(0xF5F7FA, 0.58f));
            auto disabled = hit.rect;
            if (hit.id == CID_TOGGLE_WINDOW_ICICLES) disabled.left = disabled.right - 100;
            ctx->FillRoundedRectangle(D2D1::RoundedRect(disabled, 7, 7), m_brush.Get());
        }
    }
    if (usePageLayer) {
        ctx->PopLayer();
    }

    m_contentHeight = (endY - startY) + 42.0f;
    const float oldScroll = m_scrollY;
    ClampScroll(false);
    if (oldScroll != m_scrollY) m_dirty = true;

    if (m_contentHeight > m_viewportHeight + 2.0f) {
        const float trackTop = paneRect.top + 8.0f;
        const float trackBottom = paneRect.bottom - 8.0f;
        const float trackH = std::max(20.0f, trackBottom - trackTop);
        const float ratio = m_viewportHeight / m_contentHeight;
        const float thumbH = std::max(34.0f, trackH * ratio);
        const float maxScroll = std::max(1.0f, m_contentHeight - m_viewportHeight);
        const float thumbTop = trackTop + (m_scrollY / maxScroll) * (trackH - thumbH);

        const float sbHover = std::max(GetHoverAnim(CID_SCROLLBAR), m_draggingScrollbar ? 1.0f : 0.0f);
        const float barW = 3.0f + sbHover * 3.0f;
        const float rightEdge = paneRect.right - 5.0f;

        m_lastScrollTrackRect = D2D1::RectF(rightEdge - 10.0f, trackTop, paneRect.right, trackBottom);
        m_lastScrollThumbRect = D2D1::RectF(rightEdge - barW, thumbTop, rightEdge, thumbTop + thumbH);

        if (sbHover > 0.05f) {
            m_brush->SetColor(Rgba(m_theme.textPrimary.r, m_theme.textPrimary.g, m_theme.textPrimary.b, sbHover * 0.06f));
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rightEdge - 7.0f, trackTop, rightEdge + 1.0f, trackBottom), 4.0f, 4.0f), m_brush.Get());
        }

        m_brush->SetColor(Rgba(m_theme.textSecondary.r, m_theme.textSecondary.g, m_theme.textSecondary.b, 0.34f + sbHover * 0.30f));
        ctx->FillRoundedRectangle(D2D1::RoundedRect(m_lastScrollThumbRect, barW * 0.5f, barW * 0.5f), m_brush.Get());

        hits.push_back({ CID_SCROLLBAR, HitKind::ScrollbarTrack, m_lastScrollTrackRect, false, 0, 0 });
        hits.push_back({ CID_SCROLLBAR, HitKind::ScrollbarThumb, D2D1::RectF(rightEdge - 12.0f, thumbTop, paneRect.right, thumbTop + thumbH), false, 0, 0 });
    } else {
        m_lastScrollTrackRect = {};
        m_lastScrollThumbRect = {};
    }

    ctx->PopAxisAlignedClip();
}

void SettingsWindow::DrawHeroBanner(
    ID2D1DeviceContext* ctx,
    float x, float y, float w, float h,
    float /*totalTime*/,
    std::vector<HitRegion>& hits
) {
    const bool active = !m_config->paused;
    const float activeT = m_isPreviewMode
        ? (active ? 1.0f : 0.0f)
        : (m_masterActiveSpring.initialized ? Clamp01(m_masterActiveSpring.pos) : (active ? 1.0f : 0.0f));

    const float cy = y + 22.0f;

    // 1. Clean monochrome app logo squircle (reuses brand mark, no banner box)
    DrawAppLogoBadge(ctx, x + 21.0f, cy, 42.0f);

    // 2. Right-aligned tactile master button
    const float btnW = 144.0f;
    const float btnH = 34.0f;
    const float btnRight = x + w;
    const float btnLeft = btnRight - btnW;
    const float btnTop = cy - btnH * 0.5f;
    const D2D1_RECT_F btnR = D2D1::RectF(btnLeft, btnTop, btnRight, btnTop + btnH);
    const float textX = x + 56.0f;
    const float textRight = btnLeft - 16.0f;

    // 3. Crisp two-line editorial title + quiet unboxed status line
    m_brush->SetColor(m_theme.textPrimary);
    const wchar_t* title = L"Зимний оверлей";
    ctx->DrawTextW(title, static_cast<UINT32>(wcslen(title)), m_tfHeroTitle.Get(),
                   D2D1::RectF(textX, y + 1.0f, textRight, y + 26.0f), m_brush.Get());

    const int activeCount = m_config->EffectCount();
    std::wstring statusLine = active ? L"Работает · " : L"На паузе · ";
    statusLine += std::to_wstring(activeCount) + L" из 6 эффектов";
    if (!activeCount && active) statusLine = L"Все эффекты выключены";

    const D2D1_COLOR_F activeDot = m_theme.dark ? HexRgba(0x34D399, 1.0f) : HexRgba(0x16A34A, 1.0f);
    const auto idleDot = m_config->paused ? HexRgba(m_theme.dark ? 0xFFCA72 : 0x996000) : m_theme.textTertiary;
    m_brush->SetColor(LerpColor(idleDot, activeDot, activeCount ? activeT : 0.0f));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(textX + 3.5f, y + 35.0f), 3.0f, 3.0f), m_brush.Get());

    m_brush->SetColor(m_theme.textSecondary);
    ctx->DrawTextW(statusLine.c_str(), static_cast<UINT32>(statusLine.size()), m_tfCardDesc.Get(),
                   D2D1::RectF(textX + 12.5f, y + 26.0f, textRight, y + 44.0f), m_brush.Get());

    // 4. Tactile monochrome master button (zero neon, native material contrast)
    const float hov = GetHoverAnim(CID_HERO_MASTER);
    const float prs = GetPressAnim(CID_HERO_MASTER);
    const float btnScale = GetButtonScale(CID_HERO_MASTER, prs);

    D2D1_MATRIX_3X2_F savedHeroTx{};
    ctx->GetTransform(&savedHeroTx);
    if (std::abs(btnScale - 1.0f) > 0.0005f) {
        const D2D1_POINT_2F center = D2D1::Point2F((btnR.left + btnR.right) * 0.5f, (btnR.top + btnR.bottom) * 0.5f);
        ctx->SetTransform(D2D1::Matrix3x2F::Scale(btnScale, btnScale, center) * savedHeroTx);
    }

    const D2D1_COLOR_F activeBg = m_theme.dark
        ? LerpColor(LerpColor(HexRgba(0x272A31, 1.0f), HexRgba(0x31353E, 1.0f), hov), HexRgba(0x202228, 1.0f), prs)
        : LerpColor(LerpColor(HexRgba(0xFFFFFF, 0.94f), HexRgba(0xF6F7F9, 1.0f), hov), HexRgba(0xECEEF2, 1.0f), prs);
    const D2D1_COLOR_F pausedBg = m_theme.dark
        ? LerpColor(LerpColor(HexRgba(0xF3F4F6, 1.0f), HexRgba(0xFFFFFF, 1.0f), hov), HexRgba(0xDFE2E8, 1.0f), prs)
        : LerpColor(LerpColor(HexRgba(0x181A1F, 1.0f), HexRgba(0x272A32, 1.0f), hov), HexRgba(0x0E1014, 1.0f), prs);

    const D2D1_ROUNDED_RECT btnRR = D2D1::RoundedRect(btnR, 8.0f, 8.0f);
    m_brush->SetColor(LerpColor(pausedBg, activeBg, activeT));
    ctx->FillRoundedRectangle(btnRR, m_brush.Get());

    // Subtle top hairline bevel (dark active) + click ripple
    {
        ComPtr<ID2D1RoundedRectangleGeometry> btnClip;
        if (SUCCEEDED(m_d2dFactory->CreateRoundedRectangleGeometry(btnRR, &btnClip))) {
            ctx->PushLayer(D2D1::LayerParameters(btnR, btnClip.Get()), nullptr);

            if (m_theme.dark && activeT > 0.05f) {
                m_brush->SetColor(Rgba(1.0f, 1.0f, 1.0f, 0.065f * activeT));
                ctx->FillRectangle(D2D1::RectF(btnR.left + 6.0f, btnR.top + 0.5f, btnR.right - 6.0f, btnR.top + 1.5f), m_brush.Get());
            }

            auto rpIt = m_clickRipples.find(CID_HERO_MASTER);
            if (rpIt != m_clickRipples.end()) {
                const float u = Clamp01(rpIt->second.elapsed / std::max(0.01f, rpIt->second.duration));
                const float eased = EaseOutCubic(u);
                const float rx = btnR.left + rpIt->second.clickRelX * (btnR.right - btnR.left);
                const float ry = btnR.top + rpIt->second.clickRelY * (btnR.bottom - btnR.top);
                const float maxR = std::hypot(btnR.right - btnR.left, btnR.bottom - btnR.top) * 0.95f;
                const float curR = std::max(4.0f, eased * maxR);
                const float alpha = std::pow(1.0f - u, 1.5f) * 0.22f;
                const bool darkInkRipple = (m_theme.dark ? (activeT < 0.5f) : (activeT >= 0.5f));
                const float rc = darkInkRipple ? 0.0f : 1.0f;
                D2D1_GRADIENT_STOP rStops[3] = {
                    { 0.0f,  Rgba(rc, rc, rc, alpha * 0.35f) },
                    { 0.72f, Rgba(rc, rc, rc, alpha) },
                    { 1.0f,  Rgba(rc, rc, rc, 0.0f) }
                };
                ComPtr<ID2D1GradientStopCollection> rSc;
                ComPtr<ID2D1RadialGradientBrush> rBrush;
                if (SUCCEEDED(ctx->CreateGradientStopCollection(rStops, 3, &rSc)) &&
                    SUCCEEDED(ctx->CreateRadialGradientBrush(
                        D2D1::RadialGradientBrushProperties(D2D1::Point2F(rx, ry), D2D1::Point2F(0, 0), curR, curR),
                        rSc.Get(), &rBrush))) {
                    ctx->FillRectangle(btnR, rBrush.Get());
                }
            }
            ctx->PopLayer();
        }
    }

    const D2D1_COLOR_F activeBrd = m_theme.dark
        ? Rgba(1.0f, 1.0f, 1.0f, 0.10f + 0.05f * hov)
        : Rgba(0.0f, 0.0f, 0.0f, 0.11f + 0.05f * hov);
    const D2D1_COLOR_F pausedBrd = m_theme.dark
        ? Rgba(1.0f, 1.0f, 1.0f, 0.85f)
        : Rgba(0.0f, 0.0f, 0.0f, 0.85f);
    m_brush->SetColor(LerpColor(pausedBrd, activeBrd, activeT));
    ctx->DrawRoundedRectangle(btnRR, m_brush.Get(), 1.0f);

    if (activeT < 0.99f) {
        const float a = (1.0f - activeT);
        const float dy = -activeT * 5.0f;
        const D2D1_RECT_F tr = D2D1::RectF(btnR.left, btnR.top + dy, btnR.right, btnR.bottom + dy);
        D2D1_COLOR_F fg = m_theme.dark ? HexRgba(0x111317, 1.0f) : HexRgba(0xFFFFFF, 1.0f);
        fg.a *= a;
        DrawCenteredIconText(ctx, tr, ICON_Play, L"Возобновить", m_tfButton.Get(), fg);
    }
    if (activeT > 0.01f) {
        const float a = activeT;
        const float dy = (1.0f - activeT) * 5.0f;
        const D2D1_RECT_F tr = D2D1::RectF(btnR.left, btnR.top + dy, btnR.right, btnR.bottom + dy);
        D2D1_COLOR_F fg = m_theme.textPrimary;
        fg.a *= a;
        DrawCenteredIconText(ctx, tr, ICON_Pause, L"Приостановить", m_tfButton.Get(), fg);
    }

    ctx->SetTransform(savedHeroTx);
    hits.push_back({ CID_HERO_MASTER, HitKind::HeroMasterToggle, btnR, true, 0, 0,
        active ? L"Приостановить показ, сохранив выбор эффектов" : L"Продолжить показ выбранных эффектов",
        activeCount > 0 || !active });

    // 5. Crisp 1px hairline separator before section cards
    m_brush->SetColor(m_theme.divider);
    ctx->DrawLine(D2D1::Point2F(x, y + h - 0.5f), D2D1::Point2F(x + w, y + h - 0.5f), m_brush.Get(), 1.0f);
}

float SettingsWindow::DrawOverviewPage(ID2D1DeviceContext* ctx, float x, float y, float w, float totalTime, std::vector<HitRegion>& hits) {
    DrawHeroBanner(ctx, x, y, w, 54.0f, totalTime, hits);
    y += 65.0f;
    DrawLandscape(ctx, {x, y, x + w, y + 136}, totalTime, hits);
    y += 142;
    y = DrawOpacitySliderCard(ctx, CID_SLIDER_OPACITY_OV, x, y, w, hits) + 15;
    DrawSectionHeader(ctx, x, y, w, L"Эффекты на рабочем столе");
    y += 26;

    const auto& c = *m_config;
    static constexpr const wchar_t* styles[] = {L"Снежинки", L"Пурга", L"Точки"};
    static constexpr const wchar_t* densities[] = {L"Лёгкий", L"Средний", L"Метель"};
    static constexpr const wchar_t* palettes[] = {L"Классика", L"Тёплый белый", L"Зимний лёд"};
    static constexpr const wchar_t* modes[] = {L"Мерцание", L"Волна", L"Бегущие", L"Статичный"};
    static constexpr const wchar_t* clicks[] = {L"Фейерверк", L"Снежинки", L"Микс"};
    struct Tile {
        uint32_t id;
        int icon, binding;
        const wchar_t* label;
        std::wstring value;
        bool on;
        uint32_t dark, light;
    };
    const Tile tiles[] = {
        {CID_OV_SNOW, ICON_Snowflake, TB_ShowSnow, L"Снегопад",
         std::wstring(styles[static_cast<int>(c.snowStyle)]) + L" · " + densities[static_cast<int>(c.snowDensity)],
         c.showSnow, 0x72C8FF, 0x0769B3},
        {CID_OV_WINDOW_SNOW, ICON_WindowSnow, TB_AllCaps, L"Сугробы",
         c.showUiElementSnow ? (c.showWindowSnow ? L"На окнах и кнопках" : L"Внутри окон") : L"Окна и панель задач",
         c.HasSnowCaps(), 0x77DFCE, 0x007B6A},
        {CID_OV_GARLAND, ICON_Garland, TB_ShowGarland, L"Гирлянда",
         std::wstring(palettes[static_cast<int>(c.garlandPalette)]) + L" · " + modes[static_cast<int>(c.garlandMode)],
         c.showGarland, 0xFFCA72, 0xA05B00},
        {CID_OV_ICICLES, ICON_Icicles, TB_ShowIcicles, L"Сосульки",
         c.showWindowIcicles && c.showWindowSnow ? L"Сверху и на окнах" : L"По верхнему краю",
         c.showIcicles, 0xA7BDFF, 0x435BC3},
        {CID_OV_FROST, ICON_CornerFrost, TB_ShowCornerFrost, L"Иней",
         c.deepCornerFrost ? L"Широкий узор" : L"По углам экрана", c.showCornerFrost, 0xBDA3FF, 0x7640B3},
        {CID_OV_CLICK, ICON_Firework, TB_ShowClickEffects, L"Эффект при клике",
         clicks[static_cast<int>(c.clickEffectStyle)], c.showClickEffects, 0xFF9AAB, 0xB53B58}
    };

    const float tileW = (w - 8) * 0.5f;
    for (int i = 0; i < 6; ++i) {
        const auto& tile = tiles[i];
        const float tx = x + (i % 2) * (tileW + 8);
        const float ty = y + (i / 2) * 66.0f;
        const auto r = D2D1::RectF(tx, ty, tx + tileW, ty + 58);
        const float hover = GetHoverAnim(tile.id), press = GetPressAnim(tile.id);
        const float on = Clamp01(GetToggleSpring(tile.id, tile.on).pos);
        DrawCardBackground(ctx, r, 8, hover, press);
        auto color = LerpColor(m_theme.textTertiary, HexRgba(m_theme.dark ? tile.dark : tile.light), on);
        m_brush->SetColor(Rgba(color.r, color.g, color.b, 0.13f));
        ctx->FillRoundedRectangle(D2D1::RoundedRect({tx + 11, ty + 14, tx + 41, ty + 44}, 7, 7), m_brush.Get());
        DrawVectorIcon(ctx, tile.icon, tx + 26, ty + 29, kIconSizeTile + 2, color);
        DrawToggleSwitch(ctx, tile.id, r.right - 12, ty + 29, tile.on, hover, press);
        m_brush->SetColor(m_theme.textPrimary);
        const wchar_t* label = (tileW < 235 && tile.id == CID_OV_CLICK) ? L"При клике" : tile.label;
        ctx->DrawTextW(label, static_cast<UINT32>(wcslen(label)), m_tfCardTitle.Get(),
                       {tx + 51, ty + 9, r.right - 58, ty + 29}, m_brush.Get());
        m_brush->SetColor(m_theme.textSecondary);
        const wchar_t* value = tile.on ? tile.value.c_str() : L"Выключено";
        ctx->DrawTextW(value, static_cast<UINT32>(wcslen(value)), m_tfCardDesc.Get(),
                       {tx + 51, ty + 29, r.right - 58, ty + 48}, m_brush.Get());
        hits.push_back({tile.id, HitKind::ToggleSwitch, r, true, tile.binding, 0,
                        std::wstring(tile.label) + L" · " + value});
    }
    y += 204;
    DrawSectionHeader(ctx, x, y, w, L"Быстрые действия");
    y += 26.0f;

    const float actGap = 10.0f;
    const float actW = (w - actGap * 2.0f) / 3.0f;
    const float actH = 38.0f;
    struct QuickAct {
        uint32_t id;
        int iconKind;
        const wchar_t* label;
        int action;
    };
    const QuickAct acts[3] = {
        { CID_ACT_CLEAR_SNOW,     ICON_Sweep,    L"Смахнуть снег",     AB_ClearSnow },
        { CID_ACT_DROP_ICICLES,   ICON_DropDown, L"Сбить сосульки",    AB_DropIcicles },
        { CID_ACT_REGROW_ICICLES, ICON_Refresh,  L"Вырастить заново",  AB_RegrowIcicles }
    };
    for (int i = 0; i < 3; ++i) {
        const float ax = x + static_cast<float>(i) * (actW + actGap);
        const D2D1_RECT_F ar = D2D1::RectF(ax, y, ax + actW, y + actH);
        DrawFluentButton(ctx, acts[i].id, ar, acts[i].iconKind, acts[i].label, false);
        hits.push_back({ acts[i].id, HitKind::ActionButton, ar, true, acts[i].action, 0 });
    }
    return y + actH;
}

void SettingsWindow::DrawDisclosure(ID2D1DeviceContext* ctx, float& y, uint32_t id,
                                    bool open, const std::function<void()>& draw) {
    auto& section = m_disclosures[id];
    auto& sp = section.progress;
    const float target = open ? 1.0f : 0.0f;
    if (sp.target != target) m_dirty = true;
    sp.target = target;
    if (!sp.initialized || m_isPreviewMode) sp = {sp.target, 0, sp.target, true};
    const float t = Clamp01(sp.pos);
    if (!open && t <= 0.001f) return;

    const float top = y;
    const size_t firstHit = m_hits.size();
    if (t < 1) {
        const float visible = std::max(0.01f, section.height * t);
        ctx->PushAxisAlignedClip({m_contentClipRect.left, top, m_contentClipRect.right, top + visible},
                                 D2D1_ANTIALIAS_MODE_ALIASED);
    }
    draw();
    section.height = y - top;
    if (t < 1) {
        ctx->PopAxisAlignedClip();
        y = top + section.height * t;
    }
    // A clipped descendant must not intercept clicks on the next section.
    if (!open || t < 0.999f) m_hits.resize(firstHit);
}

float SettingsWindow::DrawSnowPage(ID2D1DeviceContext* ctx, float x, float y, float w, float totalTime, std::vector<HitRegion>& hits) {
    m_brush->SetColor(m_theme.textPrimary);
    const wchar_t* pageTitle = L"Снег и сугробы";
    ctx->DrawTextW(pageTitle, static_cast<UINT32>(wcslen(pageTitle)), m_tfPageTitle.Get(),
                   D2D1::RectF(x, y, x + w, y + 32.0f), m_brush.Get());
    y += 44.0f;

    DrawSectionHeader(ctx, x, y, w, L"Снегопад и вид снега");
    y += 26.0f;

    y = DrawToggleCard(
        ctx, CID_TOGGLE_SNOW, x, y, w,
        ICON_Snowflake,
        L"Снег на экране",
        L"Снежинки, пурга или точки на рабочем столе",
        m_config->showSnow, TB_ShowSnow, hits
    );
    y += 10.0f;

    auto drawPreviewRadial = [&](const D2D1_RECT_F& bounds, float gx, float gy, float rx, float ry, D2D1_COLOR_F col) {
        D2D1_GRADIENT_STOP gs[2] = {
            { 0.0f, col },
            { 1.0f, Rgba(col.r, col.g, col.b, 0.0f) }
        };
        ComPtr<ID2D1GradientStopCollection> sc;
        ComPtr<ID2D1RadialGradientBrush> rb;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(gs, 2, &sc)) &&
            SUCCEEDED(ctx->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(gx, gy), D2D1::Point2F(0, 0), rx, ry),
                sc.Get(),
                &rb))) {
            ctx->FillRectangle(bounds, rb.Get());
        }
    };

    DrawDisclosure(ctx, y, CID_TOGGLE_SNOW, m_config->showSnow, [&] {
        struct SnowStyleCardSpec {
            SnowStyle style;
            const wchar_t* name;
            const wchar_t* hint;
        };
        static constexpr SnowStyleCardSpec kSnowStyles[3] = {
            { SnowStyle::Classic,     L"Снежинки", L"3 формы на выбор"  },
            { SnowStyle::Snowstorm,   L"Пурга",    L"Живой вихрь снега" },
            { SnowStyle::MinimalDots, L"Точки",    L"Чистый минимализм" }
        };

        const float sGap = 10.0f;
        const float sW = (w - sGap * 2.0f) / 3.0f;
        const float sH = 92.0f;

        for (int i = 0; i < 3; ++i) {
            const uint32_t cid = CID_SNOW_STYLE_BASE + static_cast<uint32_t>(i);
            const float px = x + static_cast<float>(i) * (sW + sGap);
            const float py = y;
            const D2D1_RECT_F sr = D2D1::RectF(px, py, px + sW, py + sH);
            const bool selected = (m_config->snowStyle == kSnowStyles[i].style);
            const float hov = GetHoverAnim(cid);
            const float prs = GetPressAnim(cid);
            const float selRaw = GetCardSelectSpring(cid, selected).pos;
            const float selT = Clamp01(selRaw);

            DrawCardBackground(ctx, sr, 8.0f, hov, prs, selT);

            const D2D1_RECT_F stripR = D2D1::RectF(px + 8.0f, py + 8.0f, px + sW - 8.0f, py + 44.0f);
            const D2D1_ROUNDED_RECT stripRR = D2D1::RoundedRect(stripR, 6.0f, 6.0f);

            ComPtr<ID2D1RoundedRectangleGeometry> stripClip;
            if (SUCCEEDED(m_d2dFactory->CreateRoundedRectangleGeometry(stripRR, &stripClip))) {
                ctx->PushLayer(D2D1::LayerParameters(stripR, stripClip.Get()), nullptr);
            }

            D2D1_GRADIENT_STOP bgStops[2] = {
                { 0.0f, HexRgba(0x0D192B, 0.96f) },
                { 1.0f, HexRgba(0x162C4A, 0.96f) }
            };
            ComPtr<ID2D1GradientStopCollection> bgSc;
            ComPtr<ID2D1LinearGradientBrush> bgBrush;
            if (SUCCEEDED(ctx->CreateGradientStopCollection(bgStops, 2, &bgSc)) &&
                SUCCEEDED(ctx->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(stripR.left, stripR.top), D2D1::Point2F(stripR.right, stripR.bottom)),
                    bgSc.Get(), &bgBrush))) {
                ctx->FillRectangle(stripR, bgBrush.Get());
            } else {
                m_brush->SetColor(HexRgba(0x0E1826, 0.95f));
                ctx->FillRectangle(stripR, m_brush.Get());
            }

            const float sw = stripR.right - stripR.left;
            const float sh = stripR.bottom - stripR.top;
            const SnowStyle st = kSnowStyles[i].style;

            if (st == SnowStyle::Classic) {
                for (int k = 0; k < 12 && k < static_cast<int>(m_heroFlakes.size()); ++k) {
                    const auto& f = m_heroFlakes[static_cast<size_t>(k)];
                    float fy = std::fmod(f.y + totalTime * f.speed * 0.95f, 1.0f);
                    float fx = std::fmod(f.x + std::sin(totalTime * 1.1f + f.phase) * 0.04f + 1.0f, 1.0f);
                    float cx = stripR.left + fx * sw;
                    float cy = stripR.top + fy * sh;
                    if (m_config->snowShape != SnowShape::Classic) {
                        if (k % 3 == 0) {
                            m_brush->SetColor(Rgba(0.84f, 0.93f, 1.0f, 0.52f));
                            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 1.2f, 1.2f), m_brush.Get());
                        } else {
                            float rot = totalTime * ((k % 2 == 0) ? 0.45f : -0.35f) + f.phase;
                            DrawSnowShapeVector(ctx, m_config->snowShape, cx, cy, 4.4f + f.radius * 1.1f, rot, Rgba(0.95f, 0.99f, 1.0f, 0.88f));
                        }
                    } else if (k % 2 == 0) {
                        DrawSnowflakeVector(ctx, cx, cy, 3.8f + f.radius * 0.85f, 0.92f, Rgba(0.95f, 0.99f, 1.0f, 0.86f));
                    } else {
                        m_brush->SetColor(Rgba(0.84f, 0.93f, 1.0f, 0.58f));
                        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 1.35f, 1.35f), m_brush.Get());
                    }
                }
            } else if (st == SnowStyle::Snowstorm) {
                // Lively swirling blizzard: fine powder + multi-lobe fluffy puffs + tumbling snow stars
                for (int k = 0; k < 26 && k < static_cast<int>(m_heroFlakes.size()); ++k) {
                    const auto& f = m_heroFlakes[static_cast<size_t>(k)];
                    const float speedLayer = (k % 4 == 0) ? 1.85f : ((k % 3 == 0) ? 1.50f : 1.18f);
                    float fy = std::fmod(f.y + totalTime * f.speed * speedLayer, 1.0f);
                    float swirl = std::sin(totalTime * 2.2f + f.phase + fy * 4.8f) * 0.055f;
                    float fx = std::fmod(f.x + totalTime * 0.19f + fy * 0.30f + swirl + 2.0f, 1.0f);
                    float cx = stripR.left + fx * sw;
                    float cy = stripR.top + fy * sh;

                    if (k % 9 == 0) {
                        DrawSnowflakeVector(ctx, cx, cy, 3.4f + f.radius * 0.65f, 0.85f, Rgba(0.96f, 0.99f, 1.0f, 0.86f));
                    } else if (k % 3 == 0) {
                        float pr = 1.65f + f.radius * 0.72f;
                        drawPreviewRadial(stripR, cx, cy, pr * 1.65f, pr * 1.65f, Rgba(0.88f, 0.95f, 1.0f, 0.34f));
                        m_brush->SetColor(Rgba(0.97f, 0.99f, 1.0f, 0.82f));
                        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), pr * 0.75f, pr * 0.68f), m_brush.Get());
                        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + pr * 0.36f, cy - pr * 0.16f), pr * 0.56f, pr * 0.52f), m_brush.Get());
                        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - pr * 0.32f, cy + pr * 0.18f), pr * 0.50f, pr * 0.48f), m_brush.Get());
                    } else {
                        float dr = (k % 2 == 0) ? 1.25f : 0.85f;
                        float al = (k % 2 == 0) ? 0.80f : 0.52f;
                        m_brush->SetColor(Rgba(0.93f, 0.97f, 1.0f, al));
                        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), dr, dr), m_brush.Get());
                    }
                }
            } else {
                for (int k = 0; k < 16 && k < static_cast<int>(m_heroFlakes.size()); ++k) {
                    const auto& f = m_heroFlakes[static_cast<size_t>(k)];
                    float fy = std::fmod(f.y + totalTime * f.speed * 0.85f, 1.0f);
                    float fx = std::fmod(f.x + std::sin(totalTime * 0.7f + f.phase) * 0.02f + 1.0f, 1.0f);
                    float cx = stripR.left + fx * sw;
                    float cy = stripR.top + fy * sh;
                    float dr = (k % 3 == 0) ? 2.0f : ((k % 3 == 1) ? 1.4f : 0.9f);
                    float al = (k % 3 == 0) ? 0.92f : ((k % 3 == 1) ? 0.68f : 0.44f);
                    m_brush->SetColor(Rgba(0.98f, 0.99f, 1.0f, al));
                    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), dr, dr), m_brush.Get());
                }
            }

            if (stripClip) {
                ctx->PopLayer();
            }

            m_brush->SetColor(Rgba(0.76f, 0.90f, 1.0f, 0.12f + selT * 0.16f));
            ctx->DrawRoundedRectangle(stripRR, m_brush.Get(), 1.0f);

            const float lblRight = (selT > 0.1f) ? (px + sW - 28.0f) : (px + sW - 10.0f);
            m_brush->SetColor(m_theme.textPrimary);
            ctx->DrawTextW(kSnowStyles[i].name, static_cast<UINT32>(wcslen(kSnowStyles[i].name)), m_tfCardTitle.Get(),
                           D2D1::RectF(px + 11.0f, py + 48.0f, lblRight, py + 67.0f), m_brush.Get());
            m_brush->SetColor(m_theme.textSecondary);
            ctx->DrawTextW(kSnowStyles[i].hint, static_cast<UINT32>(wcslen(kSnowStyles[i].hint)), m_tfCardDesc.Get(),
                           D2D1::RectF(px + 11.0f, py + 67.0f, lblRight, py + 84.0f), m_brush.Get());

            if (selT > 0.01f) {
                const float cx = px + sW - 18.0f;
                const float cy = py + 66.0f;
                const float popScale = std::clamp(selRaw, 0.0f, 1.12f);
                const float badgeR = 8.0f * popScale;
                m_brush->SetColor(Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, m_theme.accent.a * selT));
                ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), badgeR, badgeR), m_brush.Get());
                D2D1_COLOR_F chkCol = m_theme.textOnAccent;
                chkCol.a *= selT;
                DrawAnimatedCheckmark(ctx, cx, cy, 8.4f * popScale, Clamp01((selT - 0.18f) / 0.82f), 1.55f, chkCol);
            }

            hits.push_back({ cid, HitKind::SnowStyleCard, sr, true, i, 0 });
        }
        y += sH + 14.0f;

        DrawDisclosure(ctx, y, CID_SNOW_SHAPE_BASE, m_config->snowStyle == SnowStyle::Classic, [&] {
            m_brush->SetColor(m_theme.textSecondary);
            const wchar_t* shapeHdr = L"Форма снежинок";
            ctx->DrawTextW(shapeHdr, static_cast<UINT32>(wcslen(shapeHdr)), m_tfCardDesc.Get(),
                           D2D1::RectF(x + 2.0f, y, x + w, y + 18.0f), m_brush.Get());
            y += 22.0f;

            struct SnowShapeCardSpec {
                SnowShape shape;
                const wchar_t* name;
                const wchar_t* hint;
            };
            static constexpr SnowShapeCardSpec kSnowShapes[3] = {
                { SnowShape::Classic,   L"Классическая",   L"6-лучевой кристалл" },
                { SnowShape::Organic,   L"Плавная",        L"Мягкие лепестки"    },
                { SnowShape::Geometric, L"Геометрическая", L"Модерн · 3 луча"    }
            };

            const float shGap = 10.0f;
            const float shW = (w - shGap * 2.0f) / 3.0f;
            const float shH = 98.0f;
            const float dimMul = (m_config->snowStyle == SnowStyle::Classic) ? 1.0f : 0.62f;

            for (int i = 0; i < 3; ++i) {
                const uint32_t cid = CID_SNOW_SHAPE_BASE + static_cast<uint32_t>(i);
                const float px = x + static_cast<float>(i) * (shW + shGap);
                const D2D1_RECT_F cr = D2D1::RectF(px, y, px + shW, y + shH);
                const bool selected = (m_config->snowStyle == SnowStyle::Classic) && (m_config->snowShape == kSnowShapes[i].shape);
                const float hov = GetHoverAnim(cid);
                const float prs = GetPressAnim(cid);
                const float selRaw = GetCardSelectSpring(cid, selected).pos;
                const float selT = Clamp01(selRaw);

                DrawCardBackground(ctx, cr, 8.0f, hov, prs, selT);

                const D2D1_RECT_F stripR = D2D1::RectF(px + 8.0f, y + 8.0f, px + shW - 8.0f, y + 50.0f);
                const D2D1_ROUNDED_RECT stripRR = D2D1::RoundedRect(stripR, 6.0f, 6.0f);

                ComPtr<ID2D1RoundedRectangleGeometry> stripClip;
                if (SUCCEEDED(m_d2dFactory->CreateRoundedRectangleGeometry(stripRR, &stripClip))) {
                    ctx->PushLayer(D2D1::LayerParameters(stripR, stripClip.Get()), nullptr);
                }

                D2D1_GRADIENT_STOP bgStops[2] = {
                    { 0.0f, HexRgba(0x0C1729, 0.96f) },
                    { 1.0f, HexRgba(0x162C4A, 0.96f) }
                };
                ComPtr<ID2D1GradientStopCollection> bgSc;
                ComPtr<ID2D1LinearGradientBrush> bgBrush;
                if (SUCCEEDED(ctx->CreateGradientStopCollection(bgStops, 2, &bgSc)) &&
                    SUCCEEDED(ctx->CreateLinearGradientBrush(
                        D2D1::LinearGradientBrushProperties(D2D1::Point2F(stripR.left, stripR.top), D2D1::Point2F(stripR.right, stripR.bottom)),
                        bgSc.Get(), &bgBrush))) {
                    ctx->FillRectangle(stripR, bgBrush.Get());
                } else {
                    m_brush->SetColor(HexRgba(0x0E1826, 0.95f));
                    ctx->FillRectangle(stripR, m_brush.Get());
                }

                const float sw = stripR.right - stripR.left;
                const float sh = stripR.bottom - stripR.top;
                const SnowShape curShape = kSnowShapes[i].shape;

                // Subtle ambient drifting mini-copies in background
                for (int k = 0; k < 5 && k < static_cast<int>(m_heroFlakes.size()); ++k) {
                    const auto& f = m_heroFlakes[static_cast<size_t>(k * 3 + i)];
                    float fy = std::fmod(f.y + totalTime * f.speed * 0.72f, 1.0f);
                    float fx = std::fmod(f.x + std::sin(totalTime * 0.8f + f.phase) * 0.03f + 1.0f, 1.0f);
                    if (fx > 0.34f && fx < 0.66f) fx = (fx < 0.50f) ? (fx - 0.24f) : (fx + 0.24f);
                    float sx = stripR.left + fx * sw;
                    float sy = stripR.top + fy * sh;
                    float sRot = totalTime * ((k % 2 == 0) ? 0.5f : -0.4f) + f.phase;
                    DrawSnowShapeVector(ctx, curShape, sx, sy, 4.6f + (k % 2) * 1.4f, sRot,
                                        Rgba(0.84f, 0.94f, 1.0f, 0.40f * dimMul));
                }

                // Crisp centered hero showcase of the exact figure
                const float heroX = stripR.left + sw * 0.50f;
                const float heroY = stripR.top + sh * 0.50f;
                drawPreviewRadial(stripR, heroX, heroY, 22.0f, 22.0f, Rgba(0.45f, 0.82f, 1.0f, (0.16f + selT * 0.14f) * dimMul));
                const float heroRot = totalTime * 0.28f + static_cast<float>(i) * 0.25f;
                DrawSnowShapeVector(ctx, curShape, heroX, heroY, 13.8f, heroRot,
                                    Rgba(0.98f, 0.995f, 1.0f, 0.95f * dimMul));

                if (stripClip) {
                    ctx->PopLayer();
                }

                m_brush->SetColor(Rgba(0.76f, 0.90f, 1.0f, 0.12f + selT * 0.16f));
                ctx->DrawRoundedRectangle(stripRR, m_brush.Get(), 1.0f);

                const float lblRight = (selT > 0.1f) ? (px + shW - 28.0f) : (px + shW - 10.0f);
                m_brush->SetColor(m_theme.textPrimary);
                ctx->DrawTextW(kSnowShapes[i].name, static_cast<UINT32>(wcslen(kSnowShapes[i].name)), m_tfCardTitle.Get(),
                               D2D1::RectF(px + 11.0f, y + 54.0f, lblRight, y + 73.0f), m_brush.Get());
                m_brush->SetColor(m_theme.textSecondary);
                ctx->DrawTextW(kSnowShapes[i].hint, static_cast<UINT32>(wcslen(kSnowShapes[i].hint)), m_tfCardDesc.Get(),
                               D2D1::RectF(px + 11.0f, y + 73.0f, lblRight, y + 90.0f), m_brush.Get());

                if (selT > 0.01f) {
                    const float cx = px + shW - 18.0f;
                    const float cy = y + 72.0f;
                    const float popScale = std::clamp(selRaw, 0.0f, 1.12f);
                    const float badgeR = 8.0f * popScale;
                    m_brush->SetColor(Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, m_theme.accent.a * selT));
                    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), badgeR, badgeR), m_brush.Get());
                    D2D1_COLOR_F chkCol = m_theme.textOnAccent;
                    chkCol.a *= selT;
                    DrawAnimatedCheckmark(ctx, cx, cy, 8.4f * popScale, Clamp01((selT - 0.18f) / 0.82f), 1.55f, chkCol);
                }

                hits.push_back({ cid, HitKind::SnowShapeCard, cr, true, i, 0 });
            }
            y += shH + 10.0f;
        });

        y = DrawSegmentedCard(
            ctx, CID_SEG_DENSITY, x, y, w,
            ICON_Wind,
            L"Интенсивность снегопада",
            L"Плотность снежинок и сила ветра",
            { L"Лёгкий", L"Средний", L"Метель" },
            static_cast<int>(m_config->snowDensity),
            SG_SnowDensity,
            hits
        );
        y += 6.0f;

        y = DrawToggleCard(
            ctx, CID_TOGGLE_LIVE_WEATHER, x, y, w,
            ICON_CloudWeather,
            L"Живая погода",
            L"Плавные циклы затишья, порывов метели и алмазной пыли",
            m_config->liveWeather, TB_LiveWeather, hits
        );
    });
    y += 20.0f;

    DrawSectionHeader(ctx, x, y, w, L"Накопление снега и иней");
    y += 26.0f;

    y = DrawToggleCard(
        ctx, CID_TOGGLE_WINDOW_SNOW, x, y, w,
        ICON_WindowSnow,
        L"Сугробы на окнах и панели задач",
        L"Снег плавно оседает на верхних гранях открытых окон",
        m_config->showWindowSnow, TB_ShowWindowSnow, hits
    );
    y += 6.0f;

    y = DrawToggleCard(
        ctx, CID_TOGGLE_UI_SNOW, x, y, w,
        ICON_UiElements,
        L"Снег на элементах внутри окон",
        L"Поля ввода, кнопки и панели в активном приложении",
        m_config->showUiElementSnow, TB_ShowUiElementSnow, hits
    );
    y += 6.0f;

    y = DrawToggleCard(
        ctx, CID_TOGGLE_CORNER_FROST, x, y, w,
        ICON_CornerFrost,
        L"Иней по углам экрана",
        L"Морозные узоры на стекле, тающие от тепла курсора",
        m_config->showCornerFrost, TB_ShowCornerFrost, hits
    );
    y += 6.0f;

    DrawDisclosure(ctx, y, CID_TOGGLE_CORNER_FROST, m_config->showCornerFrost, [&] {
        y = DrawToggleCard(
            ctx, CID_TOGGLE_DEEP_CORNER_FROST, x, y, w,
            ICON_Expand,
            L"Широкий узор",
            L"Иней распространяется дальше от углов",
            m_config->deepCornerFrost, TB_DeepCornerFrost, hits
        );
    });
    y += 20.0f;

    DrawSectionHeader(ctx, x, y, w, L"Интерактивность");
    y += 26.0f;

    y = DrawToggleCard(
        ctx, CID_TOGGLE_CLICK_EFFECT, x, y, w,
        ICON_Firework,
        L"Эффект при клике",
        L"Выпускать фейерверки или снежинки из точки клика мышью",
        m_config->showClickEffects, TB_ShowClickEffects, hits
    );
    y += 10.0f;

    DrawDisclosure(ctx, y, CID_TOGGLE_CLICK_EFFECT, m_config->showClickEffects, [&] {
        struct ClickCardSpec {
            ClickEffectStyle style;
            const wchar_t* name;
            const wchar_t* hint;
        };
        static constexpr ClickCardSpec kClickStyles[3] = {
            { ClickEffectStyle::Fireworks,  L"Фейерверк", L"Яркие салюты"    },
            { ClickEffectStyle::Snowflakes, L"Снежинки",  L"Вихрь кристаллов" },
            { ClickEffectStyle::Mixed,      L"Микс",      L"Салют + снег"    }
        };

        const float cGap = 10.0f;
        const float cW = (w - cGap * 2.0f) / 3.0f;
        const float cH = 92.0f;

        for (int i = 0; i < 3; ++i) {
            const uint32_t cid = CID_CLICK_STYLE_BASE + static_cast<uint32_t>(i);
            const float px = x + static_cast<float>(i) * (cW + cGap);
            const D2D1_RECT_F cr = D2D1::RectF(px, y, px + cW, y + cH);
            const bool selected = m_config->showClickEffects && (m_config->clickEffectStyle == kClickStyles[i].style);
            const float hov = GetHoverAnim(cid);
            const float prs = GetPressAnim(cid);
            const float selRaw = GetCardSelectSpring(cid, selected).pos;
            const float selT = Clamp01(selRaw);

            DrawCardBackground(ctx, cr, 8.0f, hov, prs, selT);

            const D2D1_RECT_F stripR = D2D1::RectF(px + 8.0f, y + 8.0f, px + cW - 8.0f, y + 44.0f);
            const D2D1_ROUNDED_RECT stripRR = D2D1::RoundedRect(stripR, 6.0f, 6.0f);

            ComPtr<ID2D1RoundedRectangleGeometry> stripClip;
            if (SUCCEEDED(m_d2dFactory->CreateRoundedRectangleGeometry(stripRR, &stripClip))) {
                ctx->PushLayer(D2D1::LayerParameters(stripR, stripClip.Get()), nullptr);
            }

            D2D1_GRADIENT_STOP bgStops[2] = {
                { 0.0f, HexRgba(0x0B1526, 0.96f) },
                { 1.0f, HexRgba(0x162945, 0.96f) }
            };
            ComPtr<ID2D1GradientStopCollection> bgSc;
            ComPtr<ID2D1LinearGradientBrush> bgBrush;
            if (SUCCEEDED(ctx->CreateGradientStopCollection(bgStops, 2, &bgSc)) &&
                SUCCEEDED(ctx->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(stripR.left, stripR.top), D2D1::Point2F(stripR.right, stripR.bottom)),
                    bgSc.Get(), &bgBrush))) {
                ctx->FillRectangle(stripR, bgBrush.Get());
            } else {
                m_brush->SetColor(HexRgba(0x0E1826, 0.95f));
                ctx->FillRectangle(stripR, m_brush.Get());
            }

            const float sw = stripR.right - stripR.left;
            const float sh = stripR.bottom - stripR.top;
            const float dimMul = m_config->showClickEffects ? 1.0f : 0.45f;

            auto drawMiniFirework = [&](float bx, float by, float phase, D2D1_COLOR_F c1, D2D1_COLOR_F c2, float maxR) {
                const float u = std::fmod(phase, 1.0f);
                const float ease = EaseOutCubic(u);
                const float fade = (1.0f - Smoothstep01((u - 0.35f) / 0.65f)) * Smoothstep01(u / 0.10f) * dimMul;
                if (fade <= 0.01f) return;

                drawPreviewRadial(stripR, bx, by, maxR * 0.95f, maxR * 0.95f, Rgba(c1.r, c1.g, c1.b, 0.24f * fade));

                for (int r = 0; r < 10; ++r) {
                    const float ang = static_cast<float>(r) * (kPi * 2.0f / 10.0f) + 0.22f;
                    const float rOuter = maxR * (0.30f + 0.70f * ease) * ((r % 2 == 0) ? 1.0f : 0.78f);
                    const float rInner = std::max(0.0f, rOuter - maxR * (0.42f * (1.0f - u * 0.55f)));
                    const float droop = u * u * 5.0f;
                    const float x0 = bx + std::cos(ang) * rInner;
                    const float y0 = by + std::sin(ang) * rInner + droop * 0.55f;
                    const float x1 = bx + std::cos(ang) * rOuter;
                    const float y1 = by + std::sin(ang) * rOuter + droop;
                    const D2D1_COLOR_F sc = (r % 2 == 0) ? c1 : c2;
                    m_brush->SetColor(Rgba(sc.r, sc.g, sc.b, 0.92f * fade));
                    ctx->DrawLine(D2D1::Point2F(x0, y0), D2D1::Point2F(x1, y1), m_brush.Get(), 1.35f, m_roundStrokeStyle.Get());
                    m_brush->SetColor(Rgba(1.0f, 0.99f, 0.94f, 0.95f * fade));
                    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x1, y1), 1.05f, 1.05f), m_brush.Get());
                }
            };

            auto drawMiniSnowBurst = [&](float bx, float by, float phase, float maxR, D2D1_COLOR_F tint) {
                const float u = std::fmod(phase, 1.0f);
                const float ease = EaseOutCubic(u);
                const float fade = (1.0f - Smoothstep01((u - 0.42f) / 0.58f)) * Smoothstep01(u / 0.12f) * dimMul;
                if (fade <= 0.01f) return;

                const float ringR = 3.0f + ease * maxR * 0.85f;
                const float ringA = (1.0f - Smoothstep01(u / 0.55f)) * 0.55f * dimMul;
                if (ringA > 0.01f) {
                    m_brush->SetColor(Rgba(0.74f, 0.92f, 1.0f, ringA));
                    ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by), ringR, ringR), m_brush.Get(), 1.1f);
                }

                for (int k = 0; k < 6; ++k) {
                    const float ang = static_cast<float>(k) * (kPi * 2.0f / 6.0f) + 0.35f + u * 0.25f;
                    const float rad = (3.5f + ease * maxR * ((k % 2 == 0) ? 0.95f : 0.62f));
                    const float sx = bx + std::cos(ang) * rad;
                    const float sy = by + std::sin(ang) * rad + u * u * 3.5f;
                    const float fSize = (k % 2 == 0) ? 4.3f : 3.1f;
                    DrawSnowflakeVector(ctx, sx, sy, fSize, 0.95f, Rgba(tint.r, tint.g, tint.b, 0.90f * fade));
                }
            };

            const ClickEffectStyle cs = kClickStyles[i].style;
            if (cs == ClickEffectStyle::Fireworks) {
                drawMiniFirework(stripR.left + sw * 0.32f, stripR.top + sh * 0.50f, totalTime * 0.56f + 0.08f,
                                 HexRgba(0xFFCC33, 1.0f), HexRgba(0xFF4757, 1.0f), 14.5f);
                drawMiniFirework(stripR.left + sw * 0.70f, stripR.top + sh * 0.48f, totalTime * 0.56f + 0.38f,
                                 HexRgba(0x38D9FF, 1.0f), HexRgba(0xC084FC, 1.0f), 13.0f);
            } else if (cs == ClickEffectStyle::Snowflakes) {
                drawMiniSnowBurst(stripR.left + sw * 0.33f, stripR.top + sh * 0.50f, totalTime * 0.46f + 0.20f, 14.5f,
                                  Rgba(0.95f, 0.99f, 1.0f, 1.0f));
                drawMiniSnowBurst(stripR.left + sw * 0.71f, stripR.top + sh * 0.50f, totalTime * 0.46f + 0.54f, 13.5f,
                                  Rgba(0.84f, 0.95f, 1.0f, 1.0f));
            } else {
                drawMiniFirework(stripR.left + sw * 0.50f, stripR.top + sh * 0.50f, totalTime * 0.52f + 0.14f,
                                 HexRgba(0xFFD040, 1.0f), HexRgba(0x38D9FF, 1.0f), 15.0f);
                drawMiniSnowBurst(stripR.left + sw * 0.50f, stripR.top + sh * 0.50f, totalTime * 0.52f + 0.24f, 15.5f,
                                  Rgba(0.98f, 0.97f, 0.94f, 1.0f));
            }

            if (stripClip) {
                ctx->PopLayer();
            }

            m_brush->SetColor(Rgba(0.76f, 0.90f, 1.0f, 0.12f + selT * 0.16f));
            ctx->DrawRoundedRectangle(stripRR, m_brush.Get(), 1.0f);

            const float lblRight = (selT > 0.1f) ? (px + cW - 28.0f) : (px + cW - 10.0f);
            m_brush->SetColor(m_theme.textPrimary);
            ctx->DrawTextW(kClickStyles[i].name, static_cast<UINT32>(wcslen(kClickStyles[i].name)), m_tfCardTitle.Get(),
                           D2D1::RectF(px + 11.0f, y + 48.0f, lblRight, y + 67.0f), m_brush.Get());
            m_brush->SetColor(m_theme.textSecondary);
            ctx->DrawTextW(kClickStyles[i].hint, static_cast<UINT32>(wcslen(kClickStyles[i].hint)), m_tfCardDesc.Get(),
                           D2D1::RectF(px + 11.0f, y + 67.0f, lblRight, y + 84.0f), m_brush.Get());

            if (selT > 0.01f) {
                const float cx = px + cW - 18.0f;
                const float cy = y + 66.0f;
                const float popScale = std::clamp(selRaw, 0.0f, 1.12f);
                const float badgeR = 8.0f * popScale;
                m_brush->SetColor(Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, m_theme.accent.a * selT));
                ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), badgeR, badgeR), m_brush.Get());
                D2D1_COLOR_F chkCol = m_theme.textOnAccent;
                chkCol.a *= selT;
                DrawAnimatedCheckmark(ctx, cx, cy, 8.4f * popScale, Clamp01((selT - 0.18f) / 0.82f), 1.55f, chkCol);
            }

            hits.push_back({ cid, HitKind::ClickStyleCard, cr, true, i, 0 });
        }
        y += cH + 8.0f;
    });

    y = DrawToggleCard(
        ctx, CID_TOGGLE_MOUSE, x, y, w,
        ICON_Cursor,
        L"Реакция на движение курсора",
        L"Вихри снега, таяние инея и касания гирлянды и сосулек",
        m_config->mouseInteraction, TB_MouseInteraction, hits
    );
    y += 6.0f;

    y = DrawActionCard(
        ctx, CID_ACT_CLEAR_SNOW, x, y, w,
        ICON_Sweep,
        L"Очистить накопившийся снег",
        L"Мгновенно смахнуть все сугробы со всех мониторов",
        L"Смахнуть снег",
        AB_ClearSnow,
        hits
    );
    return y;
}

float SettingsWindow::DrawGarlandPage(ID2D1DeviceContext* ctx, float x, float y, float w, float totalTime, std::vector<HitRegion>& hits) {
    m_brush->SetColor(m_theme.textPrimary);
    const wchar_t* pageTitle = L"Гирлянда и сосульки";
    ctx->DrawTextW(pageTitle, static_cast<UINT32>(wcslen(pageTitle)), m_tfPageTitle.Get(),
                   D2D1::RectF(x, y, x + w, y + 32.0f), m_brush.Get());
    y += 44.0f;

    DrawSectionHeader(ctx, x, y, w, L"Новогодняя гирлянда");
    y += 26.0f;

    y = DrawToggleCard(
        ctx, CID_TOGGLE_GARLAND, x, y, w,
        ICON_Garland,
        L"Отображать гирлянду",
        L"Провисающий провод со стеклянными лампочками сверху",
        m_config->showGarland, TB_ShowGarland, hits
    );
    y += 10.0f;

    DrawDisclosure(ctx, y, CID_TOGGLE_GARLAND, m_config->showGarland, [&] {
        struct PalCard {
            GarlandPalette palette;
            const wchar_t* name;
            const wchar_t* hint;
        };
        static constexpr PalCard kPalettes[3] = {
            { GarlandPalette::Classic,   L"Классическая", L"Яркие цвета"  },
            { GarlandPalette::WarmWhite, L"Тёплый белый", L"Уютный свет"  },
            { GarlandPalette::WinterIce, L"Зимний лёд",   L"Холодный тон" }
        };

        const float pGap = 10.0f;
        const float pW = (w - pGap * 2.0f) / 3.0f;
        const float pH = 92.0f;

        for (int i = 0; i < 3; ++i) {
            const uint32_t cid = CID_PALETTE_BASE + static_cast<uint32_t>(i);
            const float px = x + static_cast<float>(i) * (pW + pGap);
            const D2D1_RECT_F pr = D2D1::RectF(px, y, px + pW, y + pH);
            const bool selected = (m_config->garlandPalette == kPalettes[i].palette);
            const float hov = GetHoverAnim(cid);
            const float prs = GetPressAnim(cid);
            const float selRaw = GetCardSelectSpring(cid, selected).pos;
            const float selT = Clamp01(selRaw);

            DrawCardBackground(ctx, pr, 8.0f, hov, prs, selT);

            const D2D1_RECT_F stripR = D2D1::RectF(px + 8.0f, y + 8.0f, px + pW - 8.0f, y + 44.0f);
            m_brush->SetColor(HexRgba(0x0E1826, 0.92f));
            ctx->FillRoundedRectangle(D2D1::RoundedRect(stripR, 6.0f, 6.0f), m_brush.Get());

            const float sw = stripR.right - stripR.left;
            m_brush->SetColor(Rgba(0.35f, 0.45f, 0.58f, 0.55f));
            D2D1_POINT_2F pPrev = D2D1::Point2F(stripR.left + 6.0f, stripR.top + 8.0f);
            for (int s = 1; s <= 10; ++s) {
                float t = static_cast<float>(s) / 10.0f;
                float wy = stripR.top + 8.0f + std::sin(t * kPi) * 6.5f;
                D2D1_POINT_2F pCur = D2D1::Point2F(stripR.left + 6.0f + t * (sw - 12.0f), wy);
                ctx->DrawLine(pPrev, pCur, m_brush.Get(), 1.1f);
                pPrev = pCur;
            }

            for (int b = 0; b < 5; ++b) {
                float t = (static_cast<float>(b) + 0.5f) / 5.0f;
                float bx = stripR.left + 8.0f + t * (sw - 16.0f);
                float by = stripR.top + 11.5f + std::sin(t * kPi) * 6.5f;
                D2D1_COLOR_F bc = GetGarlandSwatchColor(kPalettes[i].palette, b);
                float br = ComputeBulbBrightness(m_config->garlandMode, b, 5, totalTime);

                m_brush->SetColor(Rgba(bc.r, bc.g, bc.b, 0.22f * br));
                ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by), 9.0f, 9.0f), m_brush.Get());
                m_brush->SetColor(Rgba(bc.r, bc.g, bc.b, 0.65f + 0.35f * br));
                ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by), 3.4f, 4.1f), m_brush.Get());
                m_brush->SetColor(Rgba(1.0f, 1.0f, 1.0f, 0.75f * br));
                ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx - 0.8f, by - 0.9f), 1.1f, 1.3f), m_brush.Get());
            }

            const float lblRight = (selT > 0.1f) ? (px + pW - 28.0f) : (px + pW - 10.0f);
            m_brush->SetColor(m_theme.textPrimary);
            ctx->DrawTextW(kPalettes[i].name, static_cast<UINT32>(wcslen(kPalettes[i].name)), m_tfCardTitle.Get(),
                           D2D1::RectF(px + 11.0f, y + 48.0f, lblRight, y + 67.0f), m_brush.Get());
            m_brush->SetColor(m_theme.textSecondary);
            ctx->DrawTextW(kPalettes[i].hint, static_cast<UINT32>(wcslen(kPalettes[i].hint)), m_tfCardDesc.Get(),
                           D2D1::RectF(px + 11.0f, y + 67.0f, lblRight, y + 84.0f), m_brush.Get());

            if (selT > 0.01f) {
                const float cx = px + pW - 18.0f;
                const float cy = y + 66.0f;
                const float popScale = std::clamp(selRaw, 0.0f, 1.12f);
                const float badgeR = 8.0f * popScale;
                m_brush->SetColor(Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, m_theme.accent.a * selT));
                ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), badgeR, badgeR), m_brush.Get());
                D2D1_COLOR_F chkCol = m_theme.textOnAccent;
                chkCol.a *= selT;
                DrawAnimatedCheckmark(ctx, cx, cy, 8.4f * popScale, Clamp01((selT - 0.18f) / 0.82f), 1.55f, chkCol);
            }

            hits.push_back({ cid, HitKind::PaletteCard, pr, true, i, 0 });
        }
        y += pH + 8.0f;

        DrawSectionHeader(ctx, x, y, w, L"Режим свечения");
        y += 26;
        static constexpr const wchar_t* names[] = {L"Мерцание", L"Волна", L"Бегущие", L"Статичный"};
        static constexpr const wchar_t* hints[] = {
            L"Лампочки мерцают независимо", L"Яркость меняется плавной волной",
            L"Свет бежит от лампочки к лампочке", L"Постоянный свет без анимации"
        };
        const float modeW = (w - 24) / 4;
        for (int i = 0; i < 4; ++i) {
            const auto mode = static_cast<GarlandMode>(i);
            const uint32_t id = CID_SEG_MODE + i;
            const float left = x + i * (modeW + 8);
            const auto r = D2D1::RectF(left, y, left + modeW, y + 66);
            const float sel = Clamp01(GetCardSelectSpring(id, mode == m_config->garlandMode).pos);
            DrawCardBackground(ctx, r, 8, GetHoverAnim(id), GetPressAnim(id), sel);
            m_brush->SetColor(HexRgba(0x101D2D));
            ctx->FillRoundedRectangle(D2D1::RoundedRect({left + 6, y + 6, r.right - 6, y + 36}, 5, 5), m_brush.Get());
            for (int j = 0; j < 6; ++j) {
                const float bx = left + 9 + (j + 0.5f) * (modeW - 18) / 6;
                const auto color = GetGarlandSwatchColor(m_config->garlandPalette, j);
                const float br = ComputeBulbBrightness(mode, j, 6, totalTime);
                m_brush->SetColor(Rgba(color.r, color.g, color.b, 0.24f * br * br));
                ctx->FillEllipse(D2D1::Ellipse({bx, y + 21}, 7, 7), m_brush.Get());
                m_brush->SetColor(Rgba(color.r, color.g, color.b, br));
                ctx->FillEllipse(D2D1::Ellipse({bx, y + 21}, 2 + br, 2 + br), m_brush.Get());
            }
            DrawCenteredIconText(ctx, {left, y + 36, r.right, r.bottom}, ICON_None, names[i],
                                 m_tfButton.Get(), m_theme.textPrimary);
            hits.push_back({id, HitKind::SegmentedOption, r, true, SG_GarlandMode, i, hints[i]});
        }
        y += 66;
    });
    y += 20.0f;

    DrawSectionHeader(ctx, x, y, w, L"Сосульки");
    y += 26.0f;

    y = DrawToggleCard(
        ctx, CID_TOGGLE_ICICLES, x, y, w,
        ICON_Icicles,
        L"Отображать сосульки",
        L"Лёд с бликами и каплями по верхнему краю экрана",
        m_config->showIcicles, TB_ShowIcicles, hits
    );
    y += 6.0f;

    DrawDisclosure(ctx, y, CID_TOGGLE_ICICLES, m_config->showIcicles, [&] {
        y = DrawToggleCard(
            ctx, CID_TOGGLE_WINDOW_ICICLES, x, y, w,
            ICON_WindowIcicles,
            L"Сосульки на окнах",
            m_config->showWindowSnow ? L"Растут под сугробами на окнах" : L"Сначала включите сугробы на окнах",
            m_config->showWindowIcicles, TB_ShowWindowIcicles, hits
        );
        y += 6.0f;

        {
            const float cardH = 66.0f;
            const D2D1_RECT_F cr = D2D1::RectF(x, y, x + w, y + cardH);
            DrawCardBackground(ctx, cr, 8.0f, 0.0f, 0.0f, 0.0f);

            DrawVectorIcon(ctx, ICON_Refresh, x + 28.0f, y + cardH * 0.5f, kIconSizeCard, m_theme.textSecondary);

            const float btnW = 112.0f;
            const float btnH = 32.0f;
            const float btnGap = 8.0f;
            const float btnsLeft = cr.right - 16.0f - btnW * 2.0f - btnGap;

            m_brush->SetColor(m_theme.textPrimary);
            const wchar_t* t = L"Управление сосульками";
            ctx->DrawTextW(t, static_cast<UINT32>(wcslen(t)), m_tfCardTitle.Get(),
                           D2D1::RectF(x + 52.0f, y + 13.0f, btnsLeft - 12.0f, y + 33.0f), m_brush.Get());
            m_brush->SetColor(m_theme.textSecondary);
            const wchar_t* d = L"Сбросить или вырастить заново";
            ctx->DrawTextW(d, static_cast<UINT32>(wcslen(d)), m_tfCardDesc.Get(),
                           D2D1::RectF(x + 52.0f, y + 34.0f, btnsLeft - 12.0f, y + 52.0f), m_brush.Get());

            const D2D1_RECT_F b1 = D2D1::RectF(btnsLeft, y + (cardH - btnH) * 0.5f, btnsLeft + btnW, y + (cardH + btnH) * 0.5f);
            const D2D1_RECT_F b2 = D2D1::RectF(b1.right + btnGap, b1.top, b1.right + btnGap + btnW, b1.bottom);

            DrawFluentButton(ctx, CID_ACT_DROP_ICICLES_2, b1, ICON_DropDown, L"Сбросить", false);
            DrawFluentButton(ctx, CID_ACT_REGROW_ICICLES_2, b2, ICON_Refresh, L"Вырастить", false);

            hits.push_back({ CID_ACT_DROP_ICICLES_2, HitKind::ActionButton, b1, true, AB_DropIcicles, 0 });
            hits.push_back({ CID_ACT_REGROW_ICICLES_2, HitKind::ActionButton, b2, true, AB_RegrowIcicles, 0 });
            y += cardH;
        }
    });
    return y;
}

float SettingsWindow::DrawSystemPage(ID2D1DeviceContext* ctx, float x, float y, float w, std::vector<HitRegion>& hits) {
    m_brush->SetColor(m_theme.textPrimary);
    const wchar_t* pageTitle = L"Система";
    ctx->DrawTextW(pageTitle, static_cast<UINT32>(wcslen(pageTitle)), m_tfPageTitle.Get(),
                   D2D1::RectF(x, y, x + w, y + 32.0f), m_brush.Get());
    y += 44.0f;

    DrawSectionHeader(ctx, x, y, w, L"Отображение и производительность");
    y += 26.0f;

    y = DrawOpacitySliderCard(ctx, CID_SLIDER_OPACITY, x, y, w, hits);
    y += 6.0f;

    int fpsIdx = (m_config->fpsLimit == FpsLimit::Fps30) ? 0 : (m_config->fpsLimit == FpsLimit::VSync ? 2 : 1);
    y = DrawSegmentedCard(
        ctx, CID_SEG_FPS, x, y, w,
        ICON_FpsGauge,
        L"Частота кадров",
        L"Плавность анимации и нагрузка GPU",
        { L"30 FPS", L"60 FPS", L"VSync" },
        fpsIdx,
        SG_FpsLimit,
        hits
    );
    y += 20.0f;

    DrawSectionHeader(ctx, x, y, w, L"Поведение приложения");
    y += 26.0f;

    y = DrawToggleCard(
        ctx, CID_TOGGLE_SOUND, x, y, w,
        ICON_Sound,
        L"Звуковые эффекты",
        L"Реалистичный звон сосулек, хруст снега и хлопки при клике",
        m_config->soundEffects, TB_SoundEffects, hits
    );
    y += 6.0f;

    y = DrawToggleCard(
        ctx, CID_TOGGLE_FULLSCREEN, x, y, w,
        ICON_Gamepad,
        L"Пауза в полноэкранных играх",
        L"Скрывать оверлей при запуске игр на весь экран",
        m_config->pauseInFullscreen, TB_PauseInFullscreen, hits
    );
    y += 6.0f;

    y = DrawToggleCard(
        ctx, CID_TOGGLE_SCREENSHOTS, x, y, w,
        ICON_Capture,
        L"Оверлей на скриншотах и записях",
        L"Выключите, чтобы скрыть эффекты при захвате экрана",
        m_config->showInScreenshots, TB_ShowInScreenshots, hits
    );
    y += 6.0f;

    y = DrawToggleCard(
        ctx, CID_TOGGLE_ABOVE_TOPMOST, x, y, w,
        ICON_WindowStack,
        L"Поверх закреплённых окон",
        L"Выключите, если окна в режиме «Поверх всех» мигают",
        m_config->showAboveTopmost, TB_ShowAboveTopmost, hits
    );
    y += 6.0f;

    y = DrawToggleCard(
        ctx, CID_TOGGLE_AUTOSTART, x, y, w,
        ICON_Autostart,
        L"Автозапуск с Windows",
        L"Автоматически запускать в системном трее при входе",
        m_autostartCached, TB_Autostart, hits
    );
    y += 20.0f;

    DrawSectionHeader(ctx, x, y, w, L"Обслуживание");
    y += 26.0f;

    y = DrawActionCard(
        ctx, CID_ACT_RESET_DEFAULTS, x, y, w,
        ICON_Reset,
        L"Сброс настроек",
        m_beforeReset ? L"Отмена сброса · Ctrl+Z" : L"Пресеты и автозапуск сохранятся",
        L"Сбросить",
        AB_ResetDefaults,
        hits
    );
    y += 6.0f;

    {
        const float cardH = 64.0f;
        const D2D1_RECT_F r = D2D1::RectF(x, y, x + w, y + cardH);
        const float hov = GetHoverAnim(CID_LINK_GITHUB);
        const float prs = GetPressAnim(CID_LINK_GITHUB);
        DrawCardBackground(ctx, r, 8.0f, hov, prs, 0.0f);

        DrawVectorIcon(
            ctx, ICON_GitHub,
            x + 28.0f, y + cardH * 0.5f, kIconSizeCard,
            LerpColor(m_theme.textSecondary, m_theme.accent, hov)
        );

        const float btnW = 136.0f;
        const float btnH = 32.0f;
        const D2D1_RECT_F br = D2D1::RectF(r.right - 16.0f - btnW, y + (cardH - btnH) * 0.5f, r.right - 16.0f, y + (cardH + btnH) * 0.5f);

        m_brush->SetColor(m_theme.textPrimary);
        const wchar_t* authorTitle = L"Автор проекта";
        ctx->DrawTextW(authorTitle, static_cast<UINT32>(wcslen(authorTitle)), m_tfCardTitle.Get(),
                       D2D1::RectF(x + 52.0f, y + 12.0f, br.left - 14.0f, y + 32.0f), m_brush.Get());
        m_brush->SetColor(LerpColor(m_theme.textSecondary, m_theme.accent, hov * 0.70f));
        const wchar_t* authorUrl = L"github.com/mihailkotovski";
        ctx->DrawTextW(authorUrl, static_cast<UINT32>(wcslen(authorUrl)), m_tfCardDesc.Get(),
                       D2D1::RectF(x + 52.0f, y + 33.0f, br.left - 14.0f, y + 51.0f), m_brush.Get());

        DrawFluentButton(ctx, CID_LINK_GITHUB, br, ICON_ExternalLink, L"GitHub", false);
        hits.push_back({ CID_LINK_GITHUB, HitKind::ExternalLink, r, true, 0, 0 });
        y += cardH;
    }

    return y;
}

void SettingsWindow::DrawSectionHeader(ID2D1DeviceContext* ctx, float x, float y, float w, const wchar_t* text) {
    m_brush->SetColor(m_theme.textPrimary);
    ctx->DrawTextW(text, static_cast<UINT32>(wcslen(text)), m_tfSection.Get(),
                   D2D1::RectF(x + 2.0f, y, x + w, y + 20.0f), m_brush.Get());
}

void SettingsWindow::DrawCardBackground(
    ID2D1DeviceContext* ctx,
    const D2D1_RECT_F& r,
    float radius,
    float hoverAmt,
    float pressAmt,
    float accentSelectAmt
) {
    const float sel = Clamp01(accentSelectAmt);
    D2D1_COLOR_F fill = LerpColor(m_theme.cardBg, m_theme.cardHoverBg, hoverAmt);
    fill = LerpColor(fill, m_theme.cardPressBg, pressAmt);

    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, radius, radius);
    m_brush->SetColor(fill);
    ctx->FillRoundedRectangle(rr, m_brush.Get());

    if (sel > 0.005f) {
        m_brush->SetColor(Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, sel * (m_theme.dark ? 0.065f : 0.045f)));
        ctx->FillRoundedRectangle(rr, m_brush.Get());
    }

    const D2D1_COLOR_F borderCol = LerpColor(m_theme.cardBorder, m_theme.accent, sel);
    m_brush->SetColor(borderCol);
    ctx->DrawRoundedRectangle(rr, m_brush.Get(), 1.0f + sel * 0.65f);

    if (sel < 0.99f) {
        D2D1_COLOR_F bevel = m_theme.cardTopBevel;
        bevel.a *= (1.0f - sel);
        m_brush->SetColor(bevel);
        ctx->DrawLine(
            D2D1::Point2F(r.left + radius, r.top + 0.5f),
            D2D1::Point2F(r.right - radius, r.top + 0.5f),
            m_brush.Get(),
            1.0f
        );
    }
}

float SettingsWindow::DrawToggleCard(
    ID2D1DeviceContext* ctx,
    uint32_t id,
    float x, float y, float w,
    int iconKind,
    const wchar_t* title,
    const wchar_t* subtitle,
    bool value,
    int toggleBinding,
    std::vector<HitRegion>& hits
) {
    const float cardH = 64.0f;
    const D2D1_RECT_F r = D2D1::RectF(x, y, x + w, y + cardH);
    const float hov = GetHoverAnim(id);
    const float prs = GetPressAnim(id);
    const float togT = Clamp01(GetToggleSpring(id, value).pos);

    DrawCardBackground(ctx, r, 8.0f, hov, prs, 0.0f);
    DrawVectorIcon(ctx, iconKind, x + 28.0f, y + cardH * 0.5f, kIconSizeCard, LerpColor(m_theme.textSecondary, m_theme.accent, togT));

    const float switchRight = r.right - 16.0f;
    const float statusRight = switchRight - 50.0f;
    if (togT < 0.99f) {
        const float a = (1.0f - togT) * m_theme.textSecondary.a;
        const float dy = -togT * 4.5f;
        m_brush->SetColor(Rgba(m_theme.textSecondary.r, m_theme.textSecondary.g, m_theme.textSecondary.b, a));
        const wchar_t* offLabel = L"Выкл";
        ctx->DrawTextW(offLabel, static_cast<UINT32>(wcslen(offLabel)), m_tfTrailingDesc.Get(),
                       D2D1::RectF(statusRight - 42.0f, y + dy, statusRight, y + cardH + dy), m_brush.Get());
    }
    if (togT > 0.01f) {
        const float a = togT * m_theme.textPrimary.a;
        const float dy = (1.0f - togT) * 4.5f;
        m_brush->SetColor(Rgba(m_theme.textPrimary.r, m_theme.textPrimary.g, m_theme.textPrimary.b, a));
        const wchar_t* onLabel = L"Вкл";
        ctx->DrawTextW(onLabel, static_cast<UINT32>(wcslen(onLabel)), m_tfTrailingDesc.Get(),
                       D2D1::RectF(statusRight - 42.0f, y + dy, statusRight, y + cardH + dy), m_brush.Get());
    }

    DrawToggleSwitch(ctx, id, switchRight, y + cardH * 0.5f, value, hov, prs);

    const float textRight = statusRight - 42.0f;
    m_brush->SetColor(m_theme.textPrimary);
    ctx->DrawTextW(title, static_cast<UINT32>(wcslen(title)), m_tfCardTitle.Get(),
                   D2D1::RectF(x + 52.0f, y + 12.0f, textRight, y + 32.0f), m_brush.Get());
    m_brush->SetColor(m_theme.textSecondary);
    ctx->DrawTextW(subtitle, static_cast<UINT32>(wcslen(subtitle)), m_tfCardDesc.Get(),
                   D2D1::RectF(x + 52.0f, y + 33.0f, textRight, y + 51.0f), m_brush.Get());

    hits.push_back({ id, HitKind::ToggleSwitch, r, true, toggleBinding, 0, subtitle });
    return y + cardH;
}

float SettingsWindow::DrawSegmentedCard(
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
) {
    const int count = static_cast<int>(labels.size());
    const bool stacked = (count >= 4) || (w < 460.0f);
    const float cardH = stacked ? 100.0f : 66.0f;
    const D2D1_RECT_F r = D2D1::RectF(x, y, x + w, y + cardH);

    DrawCardBackground(ctx, r, 8.0f, 0.0f, 0.0f, 0.0f);

    const float headerCenterY = stacked ? (y + 30.0f) : (y + cardH * 0.5f);
    DrawVectorIcon(ctx, iconKind, x + 28.0f, headerCenterY, kIconSizeCard, m_theme.textSecondary);

    D2D1_RECT_F segBox{};
    if (stacked) {
        segBox = D2D1::RectF(x + 14.0f, y + 56.0f, x + w - 14.0f, y + 88.0f);
    } else {
        const float segW = std::min(244.0f, w * 0.46f);
        segBox = D2D1::RectF(r.right - 16.0f - segW, y + 17.0f, r.right - 16.0f, y + 49.0f);
    }

    const float textRight = stacked ? (r.right - 16.0f) : (segBox.left - 14.0f);
    const float titleTop = stacked ? (y + 10.0f) : (y + 13.0f);
    m_brush->SetColor(m_theme.textPrimary);
    ctx->DrawTextW(title, static_cast<UINT32>(wcslen(title)), m_tfCardTitle.Get(),
                   D2D1::RectF(x + 52.0f, titleTop, textRight, titleTop + 20.0f), m_brush.Get());
    m_brush->SetColor(m_theme.textSecondary);
    ctx->DrawTextW(subtitle, static_cast<UINT32>(wcslen(subtitle)), m_tfCardDesc.Get(),
                   D2D1::RectF(x + 52.0f, titleTop + 20.0f, textRight, titleTop + 38.0f), m_brush.Get());

    const D2D1_ROUNDED_RECT segBoxRR = D2D1::RoundedRect(segBox, 6.0f, 6.0f);
    m_brush->SetColor(m_theme.dark ? Rgba(0.0f, 0.0f, 0.0f, 0.25f) : Rgba(0.0f, 0.0f, 0.0f, 0.055f));
    ctx->FillRoundedRectangle(segBoxRR, m_brush.Get());
    m_brush->SetColor(m_theme.controlBorder);
    ctx->DrawRoundedRectangle(segBoxRR, m_brush.Get(), 1.0f);

    const float pad = 3.5f;
    const float segGap = 5.0f;
    const float innerLeft = segBox.left + pad;
    const float innerRight = segBox.right - pad;
    const float innerTop = segBox.top + pad;
    const float innerBottom = segBox.bottom - pad;
    const float innerW = std::max(1.0f, innerRight - innerLeft);
    const float totalGaps = segGap * static_cast<float>(std::max(0, count - 1));
    const float itemW = std::max(8.0f, (innerW - totalGaps) / static_cast<float>(std::max(1, count)));
    const float segStep = itemW + segGap;

    const Spring1D& sp = GetSegSpring(baseId, static_cast<float>(selectedIndex));
    const float animIdx = sp.pos;
    const float vel = m_isPreviewMode ? 0.0f : sp.vel;
    const float speedNorm = std::tanh(std::abs(vel) * 0.22f);

    const uint32_t selCid = baseId + static_cast<uint32_t>(std::clamp(selectedIndex, 0, std::max(0, count - 1)));
    const float selHov = GetHoverAnim(selCid);
    const float selPrs = GetPressAnim(selCid);

    for (int i = 0; i < count; ++i) {
        const uint32_t cid = baseId + static_cast<uint32_t>(i);
        const float slotL = innerLeft + static_cast<float>(i) * segStep;
        const D2D1_RECT_F ir = D2D1::RectF(slotL, innerTop, slotL + itemW, innerBottom);
        const float pillOverlap = Smoothstep01(1.0f - std::abs(animIdx - static_cast<float>(i)));
        const float hov = GetHoverAnim(cid);
        const float prs = GetPressAnim(cid);
        const float slotMask = 1.0f - pillOverlap;
        if (slotMask > 0.01f && (hov > 0.01f || prs > 0.01f)) {
            D2D1_COLOR_F slotBg = LerpColor(Rgba(0, 0, 0, 0), m_theme.subtleHoverBg, hov);
            slotBg = LerpColor(slotBg, m_theme.subtlePressBg, prs);
            slotBg.a *= slotMask;
            m_brush->SetColor(slotBg);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(ir, 4.5f, 4.5f), m_brush.Get());
        }
    }

    const float stretchPx = speedNorm * std::min(itemW * 0.16f, 15.0f);
    float rawLeft = innerLeft + animIdx * segStep;
    float rawRight = rawLeft + itemW;
    if (vel > 0.02f) {
        rawLeft -= stretchPx * 0.60f;
        rawRight += stretchPx * 0.40f;
    } else if (vel < -0.02f) {
        rawLeft -= stretchPx * 0.40f;
        rawRight += stretchPx * 0.60f;
    }
    const float pressInsetX = selPrs * 1.4f;
    const float pressInsetY = selPrs * 0.85f;
    const float pillLeft = std::clamp(rawLeft + pressInsetX, innerLeft, innerRight - std::min(itemW * 0.5f, 24.0f));
    const float pillRight = std::clamp(rawRight - pressInsetX, pillLeft + std::min(itemW * 0.5f, 24.0f), innerRight);
    const D2D1_RECT_F pillR = D2D1::RectF(pillLeft, innerTop + pressInsetY, pillRight, innerBottom - pressInsetY);
    const D2D1_ROUNDED_RECT pillRR = D2D1::RoundedRect(pillR, 4.5f, 4.5f);

    m_brush->SetColor(Rgba(0.0f, 0.0f, 0.0f, m_theme.dark ? 0.24f : 0.09f));
    ctx->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(pillR.left, pillR.top + 1.0f, pillR.right, pillR.bottom + 1.1f), 4.5f, 4.5f),
        m_brush.Get()
    );

    D2D1_COLOR_F pillFill = m_theme.dark
        ? LerpColor(Rgba(1.0f, 1.0f, 1.0f, 0.125f), Rgba(1.0f, 1.0f, 1.0f, 0.155f), selHov * 0.8f + speedNorm * 0.35f)
        : LerpColor(Rgba(1.0f, 1.0f, 1.0f, 0.96f), Rgba(1.0f, 1.0f, 1.0f, 1.0f), selHov);
    pillFill = LerpColor(pillFill, m_theme.dark ? Rgba(1.0f, 1.0f, 1.0f, 0.09f) : Rgba(0.95f, 0.96f, 0.98f, 0.92f), selPrs);
    m_brush->SetColor(pillFill);
    ctx->FillRoundedRectangle(pillRR, m_brush.Get());

    m_brush->SetColor(m_theme.dark ? Rgba(1.0f, 1.0f, 1.0f, 0.13f + speedNorm * 0.06f) : Rgba(0.0f, 0.0f, 0.0f, 0.08f));
    ctx->DrawRoundedRectangle(pillRR, m_brush.Get(), 1.0f);

    if (pillR.right - pillR.left > 12.0f) {
        m_brush->SetColor(m_theme.dark ? Rgba(1.0f, 1.0f, 1.0f, 0.13f) : Rgba(1.0f, 1.0f, 1.0f, 0.85f));
        ctx->DrawLine(
            D2D1::Point2F(pillR.left + 4.5f, pillR.top + 0.6f),
            D2D1::Point2F(pillR.right - 4.5f, pillR.top + 0.6f),
            m_brush.Get(),
            1.0f
        );
    }

    const float pillW = std::max(8.0f, pillR.right - pillR.left);
    const float baseBarW = std::min(22.0f, itemW * 0.36f) + selHov * 3.5f - selPrs * 3.0f;
    const float barStretch = speedNorm * std::min(itemW * 0.44f, 46.0f);
    const float barW = std::clamp(baseBarW + barStretch, 10.0f, std::max(10.0f, pillW - 10.0f));
    const float barLead = std::clamp(vel * 0.95f, -6.0f, 6.0f);
    const float pillCx = (pillR.left + pillR.right) * 0.5f + barLead;
    const float barLeft = std::clamp(pillCx - barW * 0.5f, pillR.left + 5.0f, pillR.right - 5.0f - barW);
    const float barRight = barLeft + barW;

    m_brush->SetColor(Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, (m_theme.dark ? 0.22f : 0.15f) + speedNorm * 0.14f));
    ctx->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(barLeft - 2.0f, pillR.bottom - 3.6f, barRight + 2.0f, pillR.bottom - 0.1f), 1.8f, 1.8f),
        m_brush.Get()
    );
    m_brush->SetColor(LerpColor(m_theme.accent, m_theme.accentHover, selHov * 0.5f + speedNorm * 0.4f));
    ctx->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(barLeft, pillR.bottom - 2.7f, barRight, pillR.bottom - 0.6f), 1.05f, 1.05f),
        m_brush.Get()
    );

    for (int i = 0; i < count; ++i) {
        const uint32_t cid = baseId + static_cast<uint32_t>(i);
        const float slotL = innerLeft + static_cast<float>(i) * segStep;
        const D2D1_RECT_F ir = D2D1::RectF(slotL, innerTop, slotL + itemW, innerBottom);
        const float pillOverlap = Smoothstep01(1.0f - std::abs(animIdx - static_cast<float>(i)));
        const float hov = GetHoverAnim(cid);
        const float prs = GetPressAnim(cid);

        D2D1_COLOR_F idleCol = LerpColor(m_theme.textSecondary, m_theme.textPrimary, hov * 0.45f);
        D2D1_COLOR_F textCol = LerpColor(idleCol, m_theme.textPrimary, pillOverlap);
        m_brush->SetColor(textCol);

        D2D1_MATRIX_3X2_F savedSegTx{};
        ctx->GetTransform(&savedSegTx);
        const float txtScale = 1.0f - prs * 0.032f;
        if (std::abs(txtScale - 1.0f) > 0.0005f) {
            const D2D1_POINT_2F center = D2D1::Point2F((ir.left + ir.right) * 0.5f, (ir.top + ir.bottom) * 0.5f);
            ctx->SetTransform(D2D1::Matrix3x2F::Scale(txtScale, txtScale, center) * savedSegTx);
        }

        ctx->DrawTextW(labels[static_cast<size_t>(i)], static_cast<UINT32>(wcslen(labels[static_cast<size_t>(i)])),
                       m_tfButton.Get(), D2D1::RectF(ir.left + 2.0f, ir.top - 1.0f, ir.right - 2.0f, ir.bottom - 1.0f), m_brush.Get());

        ctx->SetTransform(savedSegTx);
        hits.push_back({ cid, HitKind::SegmentedOption, ir, true, bindingGroup, i });
    }

    return y + cardH;
}

float SettingsWindow::DrawOpacitySliderCard(ID2D1DeviceContext* ctx, uint32_t id, float x, float y, float w, std::vector<HitRegion>& hits) {
    const float cardH = 46.0f;
    const D2D1_RECT_F r = D2D1::RectF(x, y, x + w, y + cardH);
    DrawCardBackground(ctx, r, 8.0f, 0.0f, 0.0f, 0.0f);

    DrawVectorIcon(ctx, ICON_Brightness, x + 28.0f, y + cardH * 0.5f, kIconSizeCard, m_theme.textSecondary);

    const float pctW = 44.0f;
    const float trackW = w - 260.0f;
    const float pctRight = r.right - 16.0f;
    const float pctLeft = pctRight - pctW;
    const float trackRight = pctLeft - 12.0f;
    const float trackLeft = trackRight - trackW;
    const float cy = y + cardH * 0.5f;

    m_brush->SetColor(m_theme.textPrimary);
    const wchar_t* title = L"Непрозрачность";
    ctx->DrawTextW(title, static_cast<UINT32>(wcslen(title)), m_tfCardTitle.Get(),
                   {x + 48, y, trackLeft - 10, y + cardH}, m_brush.Get());

    const float logicalOpacity = std::clamp(m_config ? m_config->opacity : 1.0f, 0.25f, 1.0f);
    const float visualOpacity = (m_isPreviewMode || m_draggingSlider || !m_opacitySpring.initialized)
        ? logicalOpacity
        : std::clamp(m_opacitySpring.pos, 0.25f, 1.0f);
    const float norm = (visualOpacity - 0.25f) / 0.75f;
    const float thumbX = trackLeft + norm * trackW;

    m_brush->SetColor(m_theme.dark ? Rgba(1.0f, 1.0f, 1.0f, 0.26f) : Rgba(0.0f, 0.0f, 0.0f, 0.20f));
    ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(trackLeft, cy - 2.0f, trackRight, cy + 2.0f), 2.0f, 2.0f), m_brush.Get());

    m_brush->SetColor(m_theme.accent);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(trackLeft, cy - 2.0f, thumbX, cy + 2.0f), 2.0f, 2.0f), m_brush.Get());

    const float hov = std::max(GetHoverAnim(id), m_draggingSlider ? 1.0f : 0.0f);
    const float prs = std::max(GetPressAnim(id), m_draggingSlider ? 1.0f : 0.0f);
    const float outerR = 9.5f;
    const float innerR = 5.2f + hov * 1.4f - prs * 1.7f;

    if (hov > 0.02f) {
        m_brush->SetColor(Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, hov * (m_theme.dark ? 0.16f : 0.12f)));
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumbX, cy), outerR + 3.5f * hov, outerR + 3.5f * hov), m_brush.Get());
    }

    m_brush->SetColor(Rgba(0.0f, 0.0f, 0.0f, 0.22f));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumbX, cy + 1.0f), outerR + 0.5f, outerR + 0.5f), m_brush.Get());

    m_brush->SetColor(m_theme.dark ? HexRgba(0x454545, 1.0f) : HexRgba(0xFFFFFF, 1.0f));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumbX, cy), outerR, outerR), m_brush.Get());
    m_brush->SetColor(m_theme.controlBorder);
    ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(thumbX, cy), outerR, outerR), m_brush.Get(), 1.0f);

    D2D1_COLOR_F coreCol = LerpColor(m_theme.accent, m_theme.accentHover, hov);
    coreCol = LerpColor(coreCol, m_theme.accentPress, prs);
    m_brush->SetColor(coreCol);
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumbX, cy), innerR, innerR), m_brush.Get());

    wchar_t pctBuf[16]{};
    swprintf_s(pctBuf, L"%d%%", static_cast<int>(std::round(logicalOpacity * 100.0f)));
    const D2D1_RECT_F pctR = D2D1::RectF(pctLeft, cy - 12.0f, pctRight, cy + 12.0f);
    m_brush->SetColor(m_theme.controlBg);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(pctR, 5.0f, 5.0f), m_brush.Get());
    m_brush->SetColor(m_theme.textPrimary);
    ctx->DrawTextW(pctBuf, static_cast<UINT32>(wcslen(pctBuf)), m_tfSmallBold.Get(), pctR, m_brush.Get());

    m_lastSliderTrackRect = D2D1::RectF(trackLeft, cy - 14.0f, trackRight, cy + 14.0f);
    hits.push_back({ id, HitKind::SliderTrack, D2D1::RectF(trackLeft - 10.0f, cy - 16.0f, trackRight + 10.0f, cy + 16.0f), true, 0, 0, L"Непрозрачность эффектов · 25–100 %" });
    return y + cardH;
}

float SettingsWindow::DrawActionCard(
    ID2D1DeviceContext* ctx,
    uint32_t id,
    float x, float y, float w,
    int iconKind,
    const wchar_t* title,
    const wchar_t* subtitle,
    const wchar_t* btnLabel,
    int actionId,
    std::vector<HitRegion>& hits
) {
    const float cardH = 64.0f;
    const D2D1_RECT_F r = D2D1::RectF(x, y, x + w, y + cardH);
    DrawCardBackground(ctx, r, 8.0f, 0.0f, 0.0f, 0.0f);

    DrawVectorIcon(ctx, iconKind, x + 28.0f, y + cardH * 0.5f, kIconSizeCard, m_theme.textSecondary);

    const bool canUndo = actionId == AB_ResetDefaults && m_beforeReset.has_value();
    const float btnW = canUndo ? 98.0f : 136.0f;
    const float btnH = 32.0f;
    const D2D1_RECT_F br = D2D1::RectF(r.right - 16.0f - btnW, y + (cardH - btnH) * 0.5f, r.right - 16.0f, y + (cardH + btnH) * 0.5f);

    const float textEnd = br.left - 14 - (canUndo ? btnW + 8 : 0);
    m_brush->SetColor(m_theme.textPrimary);
    ctx->DrawTextW(title, static_cast<UINT32>(wcslen(title)), m_tfCardTitle.Get(),
                   D2D1::RectF(x + 52.0f, y + 12.0f, textEnd, y + 32.0f), m_brush.Get());
    m_brush->SetColor(m_theme.textSecondary);
    ctx->DrawTextW(subtitle, static_cast<UINT32>(wcslen(subtitle)), m_tfCardDesc.Get(),
                   D2D1::RectF(x + 52.0f, y + 33.0f, textEnd, y + 51.0f), m_brush.Get());

    DrawFluentButton(ctx, id, br, ICON_None, btnLabel, false);
    hits.push_back({id, HitKind::ActionButton, br, true, actionId, 0, subtitle});
    if (canUndo) {
        const auto undo = D2D1::RectF(br.left-8-btnW, br.top, br.left-8, br.bottom);
        DrawFluentButton(ctx, CID_UNDO_RESET, undo, ICON_None, L"Отменить", true);
        hits.push_back({CID_UNDO_RESET, HitKind::ActionButton, undo, true, AB_UndoReset, 0,
                        L"Восстановить значения до сброса · Ctrl+Z"});
    }
    return y + cardH;
}

void SettingsWindow::DrawToggleSwitch(
    ID2D1DeviceContext* ctx,
    uint32_t id,
    float rightX,
    float centerY,
    bool on,
    float hoverAmt,
    float pressAmt
) {
    const float swW = 40.0f;
    const float swH = 20.0f;
    const D2D1_RECT_F trackR = D2D1::RectF(rightX - swW, centerY - swH * 0.5f, rightX, centerY + swH * 0.5f);
    const D2D1_ROUNDED_RECT trackRR = D2D1::RoundedRect(trackR, 10.0f, 10.0f);
    const Spring1D& sp = GetToggleSpring(id, on);
    const float rawPos = sp.pos;
    const float vel = m_isPreviewMode ? 0.0f : sp.vel;
    const float t = Clamp01(rawPos);

    D2D1_COLOR_F offBg = LerpColor(Rgba(0, 0, 0, 0), m_theme.subtleHoverBg, hoverAmt);
    offBg = LerpColor(offBg, m_theme.subtlePressBg, pressAmt);
    D2D1_COLOR_F onBg = LerpColor(m_theme.accent, m_theme.accentHover, hoverAmt);
    onBg = LerpColor(onBg, m_theme.accentPress, pressAmt);
    D2D1_COLOR_F trackBg = LerpColor(offBg, onBg, t);

    m_brush->SetColor(trackBg);
    ctx->FillRoundedRectangle(trackRR, m_brush.Get());

    const float motionGlow = std::min(std::abs(vel) * 0.04f, 0.25f);
    if (t > 0.05f && (hoverAmt > 0.02f || motionGlow > 0.01f)) {
        m_brush->SetColor(Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, t * (hoverAmt * 0.14f + motionGlow * 0.24f)));
        ctx->DrawRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(trackR.left - 1.2f, trackR.top - 1.2f, trackR.right + 1.2f, trackR.bottom + 1.2f), 11.2f, 11.2f),
            m_brush.Get(),
            1.6f
        );
    }

    if (t < 0.99f) {
        D2D1_COLOR_F bc = LerpColor(m_theme.controlStrongBorder, m_theme.textPrimary, hoverAmt * 0.25f);
        bc.a *= (1.0f - t);
        m_brush->SetColor(bc);
        ctx->DrawRoundedRectangle(trackRR, m_brush.Get(), 1.0f);
    }

    const float thumbH = 12.0f + hoverAmt * 1.6f - pressAmt * 0.35f;
    const float pressStretch = pressAmt * 4.4f;
    const float velStretch = std::min(std::abs(vel) * 0.72f, 5.4f);
    const float thumbW = thumbH + std::max(pressStretch, velStretch);

    const float cxOff = trackR.left + 10.0f;
    const float cxOn = trackR.right - 10.0f;
    float cx = cxOff + (cxOn - cxOff) * rawPos;
    cx += (0.5f - t) * 2.0f * pressStretch * 0.35f;

    const float innerMinX = trackR.left + 3.2f;
    const float innerMaxX = trackR.right - 3.2f;
    float thumbL = cx - thumbW * 0.5f;
    float thumbR = cx + thumbW * 0.5f;
    if (thumbL < innerMinX) {
        thumbL = innerMinX;
        thumbR = std::min(innerMaxX, thumbL + thumbW);
    } else if (thumbR > innerMaxX) {
        thumbR = innerMaxX;
        thumbL = std::max(innerMinX, thumbR - thumbW);
    }

    const D2D1_RECT_F thumbRect = D2D1::RectF(thumbL, centerY - thumbH * 0.5f, thumbR, centerY + thumbH * 0.5f);
    const float thumbRadius = thumbH * 0.5f;

    m_brush->SetColor(Rgba(0.0f, 0.0f, 0.0f, 0.16f + t * 0.08f));
    ctx->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(thumbRect.left, thumbRect.top + 0.9f, thumbRect.right, thumbRect.bottom + 0.9f), thumbRadius, thumbRadius),
        m_brush.Get()
    );

    D2D1_COLOR_F thumbOffCol = m_theme.dark
        ? Rgba(1.0f, 1.0f, 1.0f, 0.78f + hoverAmt * 0.16f)
        : Rgba(0.0f, 0.0f, 0.0f, 0.60f + hoverAmt * 0.18f);
    m_brush->SetColor(LerpColor(thumbOffCol, m_theme.textOnAccent, t));
    ctx->FillRoundedRectangle(D2D1::RoundedRect(thumbRect, thumbRadius, thumbRadius), m_brush.Get());
}

void SettingsWindow::DrawCenteredIconText(
    ID2D1DeviceContext* ctx,
    const D2D1_RECT_F& r,
    int iconKind,
    const wchar_t* label,
    IDWriteTextFormat* tf,
    D2D1_COLOR_F color
) {
    m_brush->SetColor(color);
    const UINT32 len = static_cast<UINT32>(wcslen(label));

    if (iconKind == ICON_None) {
        ctx->DrawTextW(label, len, tf, D2D1::RectF(r.left + 6.0f, r.top, r.right - 6.0f, r.bottom), m_brush.Get());
        return;
    }

    const float maxTextW = std::max(10.0f, (r.right - r.left) - 28.0f);
    const float h = std::max(10.0f, r.bottom - r.top);
    ComPtr<IDWriteTextLayout> layout;
    if (SUCCEEDED(m_dwriteFactory->CreateTextLayout(label, len, tf, maxTextW, h, &layout))) {
        layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        DWRITE_TEXT_METRICS metrics{};
        layout->GetMetrics(&metrics);
        const float textW = std::min(metrics.width, maxTextW);
        const float iconSlot = kIconSizeButton;
        const float gap = 6.5f;
        const float totalW = iconSlot + gap + textW;
        const float startX = (r.left + r.right) * 0.5f - totalW * 0.5f;
        const float cy = (r.top + r.bottom) * 0.5f;

        DrawVectorIcon(ctx, iconKind, startX + iconSlot * 0.5f, cy, kIconSizeButton, color);
        m_brush->SetColor(color);
        ctx->DrawTextLayout(D2D1::Point2F(startX + iconSlot + gap, r.top), layout.Get(), m_brush.Get());
    } else {
        ctx->DrawTextW(label, len, tf, D2D1::RectF(r.left + 6.0f, r.top, r.right - 6.0f, r.bottom), m_brush.Get());
    }
}

void SettingsWindow::DrawAnimatedCheckmark(
    ID2D1DeviceContext* ctx,
    float cx,
    float cy,
    float size,
    float progress,
    float strokeW,
    D2D1_COLOR_F color
) {
    const float p = Clamp01(progress);
    if (p <= 0.005f || color.a <= 0.005f) return;

    const float s = size * 0.5f;
    const D2D1_POINT_2F p0 = D2D1::Point2F(cx - s * 0.88f, cy + s * 0.05f);
    const D2D1_POINT_2F p1 = D2D1::Point2F(cx - s * 0.22f, cy + s * 0.72f);
    const D2D1_POINT_2F p2 = D2D1::Point2F(cx + s * 0.92f, cy - s * 0.68f);

    m_brush->SetColor(color);
    constexpr float kSplit = 0.36f;

    if (p <= kSplit) {
        const float u = p / kSplit;
        const D2D1_POINT_2F cur = D2D1::Point2F(p0.x + (p1.x - p0.x) * u, p0.y + (p1.y - p0.y) * u);
        ctx->DrawLine(p0, cur, m_brush.Get(), strokeW, m_roundStrokeStyle.Get());
    } else {
        const float u = (p - kSplit) / (1.0f - kSplit);
        const D2D1_POINT_2F cur = D2D1::Point2F(p1.x + (p2.x - p1.x) * u, p1.y + (p2.y - p1.y) * u);
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&path)) && SUCCEEDED(path->Open(&sink))) {
            sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(p1);
            sink->AddLine(cur);
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            ctx->DrawGeometry(path.Get(), m_brush.Get(), strokeW, m_roundStrokeStyle.Get());
        } else {
            ctx->DrawLine(p0, p1, m_brush.Get(), strokeW, m_roundStrokeStyle.Get());
            ctx->DrawLine(p1, cur, m_brush.Get(), strokeW, m_roundStrokeStyle.Get());
        }
    }
}

void SettingsWindow::DrawFluentButton(
    ID2D1DeviceContext* ctx,
    uint32_t id,
    const D2D1_RECT_F& r,
    int iconKind,
    const wchar_t* label,
    bool accent
) {
    const float hov = GetHoverAnim(id);
    const float prs = GetPressAnim(id);
    const float scale = GetButtonScale(id, prs);

    auto fbIt = m_actionFeedbacks.find(id);
    const bool hasFb = (fbIt != m_actionFeedbacks.end());
    const ActionFeedback fb = hasFb ? fbIt->second : ActionFeedback{};

    float env = 0.0f;
    float enterFlash = 0.0f;
    if (hasFb) {
        const float enterT = EaseOutCubic(Clamp01(fb.elapsed / 0.22f));
        const float exitStart = std::max(0.45f, fb.duration - 0.30f);
        const float exitT = 1.0f - EaseInOutCubic(Clamp01((fb.elapsed - exitStart) / 0.30f));
        env = enterT * exitT;
        enterFlash = std::sin(Clamp01(fb.elapsed / 0.26f) * kPi);
    }

    D2D1_MATRIX_3X2_F savedTx{};
    ctx->GetTransform(&savedTx);
    if (std::abs(scale - 1.0f) > 0.0005f) {
        const D2D1_POINT_2F center = D2D1::Point2F((r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f);
        ctx->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, center) * savedTx);
    }

    D2D1_COLOR_F baseBg{};
    if (accent) {
        baseBg = LerpColor(m_theme.accent, m_theme.accentHover, hov);
        baseBg = LerpColor(baseBg, m_theme.accentPress, prs);
    } else {
        baseBg = LerpColor(m_theme.controlBg, m_theme.controlHoverBg, hov);
        baseBg = LerpColor(baseBg, m_theme.controlPressBg, prs);
    }

    const D2D1_COLOR_F fbBg = Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, m_theme.dark ? 0.23f : 0.16f);
    const D2D1_COLOR_F bg = LerpColor(baseBg, fbBg, env);

    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 6.0f, 6.0f);
    m_brush->SetColor(bg);
    ctx->FillRoundedRectangle(rr, m_brush.Get());

    ComPtr<ID2D1RoundedRectangleGeometry> clipGeom;
    const bool clipped = SUCCEEDED(m_d2dFactory->CreateRoundedRectangleGeometry(rr, &clipGeom));
    if (clipped) {
        ctx->PushLayer(D2D1::LayerParameters(r, clipGeom.Get()), nullptr);
    }

    const float btnW = std::max(1.0f, r.right - r.left);
    const float btnH = std::max(1.0f, r.bottom - r.top);

    if (hasFb) {
        if (fb.elapsed < 0.48f) {
            const float u = Clamp01(fb.elapsed / 0.48f);
            const float eased = EaseOutCubic(u);
            const float rx = r.left + fb.clickRelX * btnW;
            const float ry = r.top + fb.clickRelY * btnH;
            const float maxR = std::hypot(btnW, btnH) * 0.95f;
            const float curR = std::max(6.0f, eased * maxR);
            const float alpha = std::pow(1.0f - u, 1.55f) * (m_theme.dark ? 0.34f : 0.26f);

            D2D1_GRADIENT_STOP rStops[3] = {
                { 0.0f, Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, alpha * 0.28f) },
                { 0.70f, Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, alpha) },
                { 1.0f, Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, 0.0f) }
            };
            ComPtr<ID2D1GradientStopCollection> rSc;
            ComPtr<ID2D1RadialGradientBrush> rBrush;
            if (SUCCEEDED(ctx->CreateGradientStopCollection(rStops, 3, &rSc)) &&
                SUCCEEDED(ctx->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties(D2D1::Point2F(rx, ry), D2D1::Point2F(0, 0), curR, curR),
                    rSc.Get(), &rBrush))) {
                ctx->FillRectangle(r, rBrush.Get());
            }
        }

        if (fb.elapsed >= 0.02f && fb.elapsed < 0.54f) {
            const float su = Clamp01((fb.elapsed - 0.02f) / 0.52f);
            const float se = EaseOutCubic(su);
            const float sAlpha = std::sin(su * kPi) * (m_theme.dark ? 0.25f : 0.34f);
            const float bandW = btnW * 0.46f;
            const float centerX = (r.left - bandW * 0.5f) + se * (btnW + bandW);
            const D2D1_COLOR_F sheenCol = m_theme.dark ? Rgba(0.92f, 0.97f, 1.0f, sAlpha) : Rgba(1.0f, 1.0f, 1.0f, sAlpha);

            D2D1_GRADIENT_STOP sStops[3] = {
                { 0.0f, Rgba(sheenCol.r, sheenCol.g, sheenCol.b, 0.0f) },
                { 0.5f, sheenCol },
                { 1.0f, Rgba(sheenCol.r, sheenCol.g, sheenCol.b, 0.0f) }
            };
            ComPtr<ID2D1GradientStopCollection> sSc;
            ComPtr<ID2D1LinearGradientBrush> sBrush;
            if (SUCCEEDED(ctx->CreateGradientStopCollection(sStops, 3, &sSc)) &&
                SUCCEEDED(ctx->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(
                        D2D1::Point2F(centerX - bandW * 0.5f, r.top),
                        D2D1::Point2F(centerX + bandW * 0.5f, r.bottom)),
                    sSc.Get(), &sBrush))) {
                ctx->FillRectangle(r, sBrush.Get());
            }

            if (fb.actionId == AB_ClearSnow) {
                static constexpr float kDustY[7]   = { 0.22f, 0.74f, 0.42f, 0.62f, 0.30f, 0.80f, 0.50f };
                static constexpr float kDustLag[7] = { 0.00f, 0.06f, 0.11f, 0.03f, 0.15f, 0.09f, 0.18f };
                static constexpr float kDustR[7]   = { 2.2f,  1.6f,  2.5f,  1.5f,  1.9f,  1.4f,  2.1f  };
                for (int k = 0; k < 7; ++k) {
                    const float pu = Clamp01((su - kDustLag[k]) / 0.75f);
                    if (pu <= 0.01f || pu >= 0.99f) continue;
                    const float pe = EaseOutCubic(pu);
                    const float px = r.left + (0.06f + pe * 0.98f) * btnW;
                    const float py = r.top + (kDustY[k] - pe * 0.22f + std::sin(pu * 5.2f + static_cast<float>(k)) * 0.07f) * btnH;
                    const float pa = std::sin(pu * kPi) * (m_theme.dark ? 0.70f : 0.52f);
                    const float pr = kDustR[k] * (1.0f - pu * 0.45f);
                    m_brush->SetColor(Rgba(0.92f, 0.97f, 1.0f, pa));
                    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(px, py), pr, pr), m_brush.Get());
                }
            } else if (fb.actionId == AB_DropIcicles) {
                static constexpr float kDropX[5]   = { 0.16f, 0.34f, 0.54f, 0.72f, 0.86f };
                static constexpr float kDropLag[5] = { 0.00f, 0.07f, 0.03f, 0.10f, 0.05f };
                for (int k = 0; k < 5; ++k) {
                    const float pu = Clamp01((su - kDropLag[k]) / 0.72f);
                    if (pu <= 0.01f || pu >= 0.99f) continue;
                    const float px = r.left + kDropX[k] * btnW;
                    const float py = r.top + (pu * pu * 1.15f) * btnH;
                    const float pa = std::sin(pu * kPi) * 0.65f;
                    m_brush->SetColor(Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, pa));
                    ctx->DrawLine(D2D1::Point2F(px, py - 3.5f), D2D1::Point2F(px, py + 3.5f), m_brush.Get(), 1.5f, m_roundStrokeStyle.Get());
                }
            } else if (fb.actionId == AB_RegrowIcicles) {
                static constexpr float kRiseX[5]   = { 0.18f, 0.36f, 0.52f, 0.70f, 0.84f };
                static constexpr float kRiseLag[5] = { 0.02f, 0.09f, 0.00f, 0.12f, 0.05f };
                for (int k = 0; k < 5; ++k) {
                    const float pu = Clamp01((su - kRiseLag[k]) / 0.76f);
                    if (pu <= 0.01f || pu >= 0.99f) continue;
                    const float pe = EaseOutCubic(pu);
                    const float px = r.left + kRiseX[k] * btnW;
                    const float py = r.bottom - pe * btnH * 0.92f;
                    const float pa = std::sin(pu * kPi) * 0.65f;
                    const float sr = 2.0f * (0.5f + 0.5f * std::sin(pu * kPi));
                    m_brush->SetColor(Rgba(0.84f, 0.96f, 1.0f, pa));
                    ctx->DrawLine(D2D1::Point2F(px - sr, py), D2D1::Point2F(px + sr, py), m_brush.Get(), 1.2f, m_roundStrokeStyle.Get());
                    ctx->DrawLine(D2D1::Point2F(px, py - sr), D2D1::Point2F(px, py + sr), m_brush.Get(), 1.2f, m_roundStrokeStyle.Get());
                }
            }
        }

        const float barStart = 0.14f;
        const float barEnd = std::max(0.55f, fb.duration - 0.36f);
        if (fb.elapsed >= barStart && fb.elapsed < barEnd) {
            const float remain = 1.0f - Clamp01((fb.elapsed - barStart) / (barEnd - barStart));
            const float barHalfW = (btnW - 14.0f) * 0.5f * remain;
            if (barHalfW > 1.5f) {
                const float midX = (r.left + r.right) * 0.5f;
                const float barAlpha = Clamp01((fb.elapsed - barStart) / 0.14f) * (m_theme.dark ? 0.72f : 0.65f);
                m_brush->SetColor(Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, barAlpha));
                ctx->FillRoundedRectangle(
                    D2D1::RoundedRect(D2D1::RectF(midX - barHalfW, r.bottom - 2.3f, midX + barHalfW, r.bottom - 0.5f), 0.9f, 0.9f),
                    m_brush.Get()
                );
            }
        }
    }

    const D2D1_COLOR_F baseFg = accent ? m_theme.textOnAccent : m_theme.textPrimary;
    if (!hasFb) {
        DrawCenteredIconText(ctx, r, iconKind, label, m_tfButton.Get(), baseFg);
    } else {
        const float returnStart = std::max(0.55f, fb.duration - 0.24f);
        if (fb.elapsed < 0.20f) {
            const float outU = EaseOutCubic(Clamp01(fb.elapsed / 0.18f));
            const float alpha = 1.0f - outU;
            if (alpha > 0.01f) {
                float dx = 0.0f;
                float dy = 0.0f;
                if (fb.actionId == AB_ClearSnow) {
                    dx = outU * 14.0f;
                } else if (fb.actionId == AB_DropIcicles) {
                    dy = outU * 9.0f;
                } else {
                    dy = -outU * 8.0f;
                }
                D2D1_COLOR_F col = baseFg;
                col.a *= alpha;
                DrawCenteredIconText(ctx, D2D1::RectF(r.left + dx, r.top + dy, r.right + dx, r.bottom + dy), iconKind, label, m_tfButton.Get(), col);
            }
        } else if (fb.elapsed >= returnStart) {
            const float inU = EaseOutCubic(Clamp01((fb.elapsed - returnStart) / 0.24f));
            if (inU > 0.01f) {
                const float dy = -(1.0f - inU) * 6.5f;
                D2D1_COLOR_F col = baseFg;
                col.a *= inU;
                DrawCenteredIconText(ctx, D2D1::RectF(r.left, r.top + dy, r.right, r.bottom + dy), iconKind, label, m_tfButton.Get(), col);
            }
        }

        const float doneExitStart = std::max(0.50f, fb.duration - 0.40f);
        const float doneIn = EaseOutCubic(Clamp01((fb.elapsed - 0.11f) / 0.20f));
        const float doneOut = 1.0f - EaseInOutCubic(Clamp01((fb.elapsed - doneExitStart) / 0.18f));
        const float doneAlpha = doneIn * doneOut;
        if (doneAlpha > 0.01f) {
            const float enterDy = (1.0f - doneIn) * 8.0f;
            const float exitDy = (1.0f - doneOut) * 6.0f;
            const float dy = enterDy + exitDy;
            const wchar_t* doneLabel = L"Готово";
            const UINT32 doneLen = static_cast<UINT32>(wcslen(doneLabel));
            const float maxTextW = std::max(10.0f, btnW - 30.0f);

            ComPtr<IDWriteTextLayout> layout;
            if (SUCCEEDED(m_dwriteFactory->CreateTextLayout(doneLabel, doneLen, m_tfButton.Get(), maxTextW, btnH, &layout))) {
                layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                DWRITE_TEXT_METRICS metrics{};
                layout->GetMetrics(&metrics);
                const float textW = std::min(metrics.width, maxTextW);
                const float iconSlot = 16.0f;
                const float gap = 5.5f;
                const float totalW = iconSlot + gap + textW;
                const float startX = (r.left + r.right) * 0.5f - totalW * 0.5f;
                const float chkCx = startX + iconSlot * 0.5f;
                const float chkCy = (r.top + r.bottom) * 0.5f + dy;

                if (fb.elapsed >= 0.18f && fb.elapsed < 0.62f) {
                    const float ru = Clamp01((fb.elapsed - 0.18f) / 0.44f);
                    const float re = EaseOutCubic(ru);
                    const float ringR = 5.0f + re * 7.5f;
                    const float ringA = (1.0f - ru) * (1.0f - ru) * 0.55f * doneAlpha;
                    m_brush->SetColor(Rgba(m_theme.accent.r, m_theme.accent.g, m_theme.accent.b, ringA));
                    ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(chkCx, chkCy), ringR, ringR), m_brush.Get(), 1.2f);
                }

                const float checkProg = EaseOutCubic(Clamp01((fb.elapsed - 0.14f) / 0.27f));
                const float checkPop = (fb.elapsed < 0.45f)
                    ? (0.86f + 0.14f * EaseOutBack(Clamp01((fb.elapsed - 0.14f) / 0.28f), 1.4f))
                    : 1.0f;
                D2D1_COLOR_F fg = m_theme.dark
                    ? LerpColor(m_theme.accent, Rgba(1.0f, 1.0f, 1.0f, 1.0f), 0.28f)
                    : m_theme.accent;
                fg.a *= doneAlpha;
                DrawAnimatedCheckmark(ctx, chkCx, chkCy, 11.2f * checkPop, checkProg, 1.9f, fg);

                m_brush->SetColor(fg);
                ctx->DrawTextLayout(D2D1::Point2F(startX + iconSlot + gap, r.top + dy), layout.Get(), m_brush.Get());
            }
        }
    }

    if (clipped) {
        ctx->PopLayer();
    }

    D2D1_COLOR_F borderCol = LerpColor(m_theme.controlBorder, m_theme.accent, env);
    if (enterFlash > 0.01f) {
        borderCol = LerpColor(borderCol, Rgba(1.0f, 1.0f, 1.0f, 0.92f), enterFlash * 0.35f);
    }
    m_brush->SetColor(borderCol);
    ctx->DrawRoundedRectangle(rr, m_brush.Get(), 1.0f + env * 0.25f + enterFlash * 0.35f);

    if (!accent && env < 0.99f) {
        D2D1_COLOR_F bevel = m_theme.cardTopBevel;
        bevel.a *= (1.0f - env);
        m_brush->SetColor(bevel);
        ctx->DrawLine(D2D1::Point2F(r.left + 6.0f, r.top + 0.5f), D2D1::Point2F(r.right - 6.0f, r.top + 0.5f), m_brush.Get(), 1.0f);
    }

    ctx->SetTransform(savedTx);
}

void SettingsWindow::DrawVectorIcon(
    ID2D1DeviceContext* ctx,
    int iconKind,
    float cx, float cy, float size,
    D2D1_COLOR_F color
) {
    if (iconKind == ICON_None || size <= 0.5f || color.a <= 0.002f) {
        return;
    }

    // Unified 24x24 canonical icon grid with consistent rounded monoline outline grammar
    // (optical live area ~[3..21], stroke = 1.95 units => ~1.30px at 16px, ~1.14px at 14px).
    const float scale = size / 24.0f;
    constexpr float sw = 1.95f;

    D2D1_MATRIX_3X2_F savedTx{};
    ctx->GetTransform(&savedTx);
    ctx->SetTransform(
        D2D1::Matrix3x2F::Translation(-12.0f, -12.0f) *
        D2D1::Matrix3x2F::Scale(scale, scale) *
        D2D1::Matrix3x2F::Translation(cx, cy) *
        savedTx
    );
    m_brush->SetColor(color);

    auto pt = [](float x, float y) -> D2D1_POINT_2F {
        return D2D1::Point2F(x, y);
    };
    auto line = [&](float x1, float y1, float x2, float y2, float w = 1.95f) {
        ctx->DrawLine(pt(x1, y1), pt(x2, y2), m_brush.Get(), w, m_roundStrokeStyle.Get());
    };
    auto circle = [&](float x, float y, float r, float w = 1.95f) {
        ctx->DrawEllipse(D2D1::Ellipse(pt(x, y), r, r), m_brush.Get(), w, m_roundStrokeStyle.Get());
    };
    auto ellipse = [&](float x, float y, float rx, float ry, float w = 1.95f) {
        ctx->DrawEllipse(D2D1::Ellipse(pt(x, y), rx, ry), m_brush.Get(), w, m_roundStrokeStyle.Get());
    };
    auto dot = [&](float x, float y, float r = 1.0f) {
        ctx->FillEllipse(D2D1::Ellipse(pt(x, y), r, r), m_brush.Get());
    };
    auto rrect = [&](float l, float t, float r, float b, float rx, float w = 1.95f) {
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(l, t, r, b), rx, rx), m_brush.Get(), w, m_roundStrokeStyle.Get());
    };
    auto drawPath = [&](const auto& buildFn, float w = 1.95f) {
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&path)) && SUCCEEDED(path->Open(&sink))) {
            buildFn(sink.Get());
            sink->Close();
            ctx->DrawGeometry(path.Get(), m_brush.Get(), w, m_roundStrokeStyle.Get());
        }
    };
    auto drawPoly = [&](const std::vector<D2D1_POINT_2F>& pts, bool closed, float w = 1.95f) {
        if (pts.size() < 2) return;
        drawPath([&](ID2D1GeometrySink* sink) {
            sink->BeginFigure(pts[0], D2D1_FIGURE_BEGIN_HOLLOW);
            for (size_t i = 1; i < pts.size(); ++i) {
                sink->AddLine(pts[i]);
            }
            sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
        }, w);
    };
    auto drawArc = [&](float acx, float acy, float r, float startDeg, float sweepDeg, float w = 1.95f) {
        const float a0 = startDeg * (kPi / 180.0f);
        const float a1 = (startDeg + sweepDeg) * (kPi / 180.0f);
        const D2D1_POINT_2F p0 = pt(acx + std::cos(a0) * r, acy + std::sin(a0) * r);
        const D2D1_POINT_2F p1 = pt(acx + std::cos(a1) * r, acy + std::sin(a1) * r);
        const D2D1_SWEEP_DIRECTION dir = (sweepDeg >= 0.0f)
            ? D2D1_SWEEP_DIRECTION_CLOCKWISE
            : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE;
        const D2D1_ARC_SIZE arcSz = (std::abs(sweepDeg) > 180.0f)
            ? D2D1_ARC_SIZE_LARGE
            : D2D1_ARC_SIZE_SMALL;
        drawPath([&](ID2D1GeometrySink* sink) {
            sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(p1, D2D1::SizeF(r, r), 0.0f, dir, arcSz));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
        }, w);
    };

    switch (iconKind) {
    case ICON_Home:
        drawPoly({ pt(3.2f, 10.8f), pt(12.0f, 3.4f), pt(20.8f, 10.8f) }, false);
        drawPath([&](ID2D1GeometrySink* s) {
            s->BeginFigure(pt(5.5f, 9.2f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddLine(pt(5.5f, 18.6f));
            s->AddArc(D2D1::ArcSegment(pt(7.1f, 20.2f), D2D1::SizeF(1.6f, 1.6f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->AddLine(pt(16.9f, 20.2f));
            s->AddArc(D2D1::ArcSegment(pt(18.5f, 18.6f), D2D1::SizeF(1.6f, 1.6f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->AddLine(pt(18.5f, 9.2f));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
        });
        drawPoly({ pt(9.5f, 20.2f), pt(9.5f, 14.2f), pt(14.5f, 14.2f), pt(14.5f, 20.2f) }, false);
        break;

    case ICON_Snowflake:
        for (int i = 0; i < 6; ++i) {
            const float ang = static_cast<float>(i) * (kPi / 3.0f) - kPi * 0.5f;
            const float ca = std::cos(ang);
            const float sa = std::sin(ang);
            line(12.0f, 12.0f, 12.0f + ca * 9.0f, 12.0f + sa * 9.0f);
            const float bx = 12.0f + ca * 5.3f;
            const float by = 12.0f + sa * 5.3f;
            const float bLen = 2.9f;
            for (int side : { -1, 1 }) {
                const float ba = ang + static_cast<float>(side) * 0.85f;
                line(bx, by, bx + std::cos(ba) * bLen, by + std::sin(ba) * bLen, sw * 0.92f);
            }
        }
        break;

    case ICON_SnowShape:
        // Faceted crystalline gem / star shape (distinct from classic snowflake)
        drawPath([&](ID2D1GeometrySink* s) {
            s->BeginFigure(pt(12.0f, 3.0f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddBezier(D2D1::BezierSegment(pt(12.8f, 8.6f), pt(15.4f, 11.2f), pt(21.0f, 12.0f)));
            s->AddBezier(D2D1::BezierSegment(pt(15.4f, 12.8f), pt(12.8f, 15.4f), pt(12.0f, 21.0f)));
            s->AddBezier(D2D1::BezierSegment(pt(11.2f, 15.4f), pt(8.6f, 12.8f), pt(3.0f, 12.0f)));
            s->AddBezier(D2D1::BezierSegment(pt(8.6f, 11.2f), pt(11.2f, 8.6f), pt(12.0f, 3.0f)));
            s->EndFigure(D2D1_FIGURE_END_CLOSED);
        });
        dot(18.4f, 5.6f, 1.15f);
        dot(5.6f, 18.4f, 1.0f);
        break;

    case ICON_Wind:
        line(3.0f, 8.2f, 14.0f, 8.2f);
        drawArc(14.0f, 6.1f, 2.1f, 90.0f, -235.0f);
        line(3.0f, 12.2f, 18.0f, 12.2f);
        drawArc(18.0f, 9.8f, 2.4f, 90.0f, -235.0f);
        line(5.2f, 16.2f, 15.0f, 16.2f);
        drawArc(15.0f, 18.2f, 2.0f, -90.0f, 235.0f);
        break;

    case ICON_CloudWeather:
        drawPath([&](ID2D1GeometrySink* s) {
            s->BeginFigure(pt(6.6f, 15.6f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddLine(pt(17.6f, 15.6f));
            s->AddArc(D2D1::ArcSegment(pt(18.0f, 8.8f), D2D1::SizeF(3.5f, 3.5f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->AddArc(D2D1::ArcSegment(pt(7.8f, 8.0f), D2D1::SizeF(5.2f, 5.2f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->AddArc(D2D1::ArcSegment(pt(6.6f, 15.6f), D2D1::SizeF(3.9f, 3.9f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->EndFigure(D2D1_FIGURE_END_CLOSED);
        });
        dot(7.4f, 19.3f, 1.1f);
        dot(12.0f, 20.3f, 1.1f);
        dot(16.6f, 19.3f, 1.1f);
        break;

    case ICON_WindowSnow:
        // Outlined window with unmistakable fluffy snowdrift resting across the top edge
        drawPath([&](ID2D1GeometrySink* s) {
            s->BeginFigure(pt(4.0f, 10.2f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddLine(pt(4.0f, 18.0f));
            s->AddArc(D2D1::ArcSegment(pt(6.2f, 20.2f), D2D1::SizeF(2.2f, 2.2f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->AddLine(pt(17.8f, 20.2f));
            s->AddArc(D2D1::ArcSegment(pt(20.0f, 18.0f), D2D1::SizeF(2.2f, 2.2f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->AddLine(pt(20.0f, 10.2f));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
        });
        // Puffy overhanging snowdrift cap (outline only)
        drawPath([&](ID2D1GeometrySink* s) {
            s->BeginFigure(pt(3.0f, 9.8f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddBezier(D2D1::BezierSegment(pt(2.8f, 6.2f), pt(6.2f, 4.4f), pt(9.0f, 5.8f)));
            s->AddBezier(D2D1::BezierSegment(pt(11.4f, 3.2f), pt(16.6f, 3.4f), pt(18.0f, 6.4f)));
            s->AddBezier(D2D1::BezierSegment(pt(20.2f, 6.4f), pt(21.2f, 8.0f), pt(21.0f, 9.8f)));
            s->AddBezier(D2D1::BezierSegment(pt(19.0f, 11.4f), pt(16.0f, 9.4f), pt(12.2f, 10.8f)));
            s->AddBezier(D2D1::BezierSegment(pt(8.6f, 11.8f), pt(5.4f, 11.0f), pt(3.0f, 9.8f)));
            s->EndFigure(D2D1_FIGURE_END_CLOSED);
        });
        break;

    case ICON_UiElements:
        rrect(3.5f, 3.5f, 10.3f, 10.3f, 1.8f);
        rrect(13.7f, 3.5f, 20.5f, 10.3f, 1.8f);
        rrect(3.5f, 13.7f, 10.3f, 20.5f, 1.8f);
        rrect(13.7f, 13.7f, 20.5f, 20.5f, 1.8f);
        break;

    case ICON_CornerFrost:
        // Screen corner brackets framing a crisp frost crystal
        drawPoly({ pt(3.8f, 9.2f), pt(3.8f, 4.8f), pt(4.8f, 3.8f), pt(9.2f, 3.8f) }, false);
        drawPoly({ pt(14.8f, 3.8f), pt(19.2f, 3.8f), pt(20.2f, 4.8f), pt(20.2f, 9.2f) }, false);
        drawPoly({ pt(20.2f, 14.8f), pt(20.2f, 19.2f), pt(19.2f, 20.2f), pt(14.8f, 20.2f) }, false);
        drawPoly({ pt(9.2f, 20.2f), pt(4.8f, 20.2f), pt(3.8f, 19.2f), pt(3.8f, 14.8f) }, false);
        // Inner frost crystal star
        line(12.0f, 7.6f, 12.0f, 16.4f, sw * 0.92f);
        line(7.6f, 12.0f, 16.4f, 12.0f, sw * 0.92f);
        line(9.0f, 9.0f, 15.0f, 15.0f, sw * 0.88f);
        line(15.0f, 9.0f, 9.0f, 15.0f, sw * 0.88f);
        break;

    case ICON_Expand:
        drawPoly({ pt(14.5f, 4.0f), pt(20.0f, 4.0f), pt(20.0f, 9.5f) }, false);
        line(13.8f, 10.2f, 19.8f, 4.2f);
        drawPoly({ pt(9.5f, 20.0f), pt(4.0f, 20.0f), pt(4.0f, 14.5f) }, false);
        line(10.2f, 13.8f, 4.2f, 19.8f);
        break;

    case ICON_Garland:
        // Graceful drooping wire with 3 cleanly separated outline fairy bulbs
        drawPath([&](ID2D1GeometrySink* s) {
            s->BeginFigure(pt(2.4f, 5.2f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddBezier(D2D1::BezierSegment(pt(8.0f, 10.2f), pt(16.0f, 10.2f), pt(21.6f, 5.2f)));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
        });
        line(5.4f, 7.1f, 5.4f, 9.2f, sw * 0.9f);
        ellipse(5.4f, 12.2f, 1.85f, 2.75f, sw * 0.94f);
        line(12.0f, 9.0f, 12.0f, 11.3f, sw * 0.9f);
        ellipse(12.0f, 14.7f, 2.05f, 3.05f, sw * 0.94f);
        line(18.6f, 7.1f, 18.6f, 9.2f, sw * 0.9f);
        ellipse(18.6f, 12.2f, 1.85f, 2.75f, sw * 0.94f);
        break;

    case ICON_GarlandMode:
        // Radiant outline sparkles (twinkle / wave / chase animation modes)
        drawPath([&](ID2D1GeometrySink* s) {
            s->BeginFigure(pt(10.4f, 4.0f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddBezier(D2D1::BezierSegment(pt(11.1f, 9.5f), pt(13.2f, 11.6f), pt(18.4f, 12.3f)));
            s->AddBezier(D2D1::BezierSegment(pt(13.2f, 13.0f), pt(11.1f, 15.1f), pt(10.4f, 20.6f)));
            s->AddBezier(D2D1::BezierSegment(pt(9.7f, 15.1f), pt(7.6f, 13.0f), pt(2.6f, 12.3f)));
            s->AddBezier(D2D1::BezierSegment(pt(7.6f, 11.6f), pt(9.7f, 9.5f), pt(10.4f, 4.0f)));
            s->EndFigure(D2D1_FIGURE_END_CLOSED);
        });
        line(18.5f, 3.8f, 18.5f, 8.2f, sw * 0.9f);
        line(16.3f, 6.0f, 20.7f, 6.0f, sw * 0.9f);
        dot(18.2f, 18.0f, 1.1f);
        break;

    case ICON_Icicles:
        // Crisp horizontal ledge with 3 cleanly spaced outline crystal icicles
        line(2.8f, 4.6f, 21.2f, 4.6f);
        drawPoly({ pt(4.0f, 4.6f), pt(6.0f, 14.6f), pt(8.0f, 4.6f) }, false);
        drawPoly({ pt(9.5f, 4.6f), pt(12.0f, 20.4f), pt(14.5f, 4.6f) }, false);
        drawPoly({ pt(16.0f, 4.6f), pt(18.0f, 13.4f), pt(20.0f, 4.6f) }, false);
        break;

    case ICON_WindowIcicles:
        // Dedicated icon: outlined window frame with mini icicles hanging from top bar
        rrect(3.5f, 4.4f, 20.5f, 19.6f, 2.4f);
        line(3.5f, 8.8f, 20.5f, 8.8f);
        drawPoly({ pt(5.4f, 8.8f), pt(7.0f, 13.8f), pt(8.6f, 8.8f) }, false, sw * 0.90f);
        drawPoly({ pt(10.2f, 8.8f), pt(12.0f, 16.4f), pt(13.8f, 8.8f) }, false, sw * 0.90f);
        drawPoly({ pt(15.4f, 8.8f), pt(17.0f, 13.0f), pt(18.6f, 8.8f) }, false, sw * 0.90f);
        break;

    case ICON_Firework:
        // Clean balanced radial burst strictly contained within [3..21]
        dot(12.0f, 12.0f, 1.35f);
        for (int i = 0; i < 8; ++i) {
            const float ang = static_cast<float>(i) * (kPi * 0.25f) - kPi * 0.5f;
            const float ca = std::cos(ang);
            const float sa = std::sin(ang);
            const bool major = (i % 2 == 0);
            const float r0 = major ? 3.5f : 4.2f;
            const float r1 = major ? 8.8f : 7.0f;
            line(12.0f + ca * r0, 12.0f + sa * r0, 12.0f + ca * r1, 12.0f + sa * r1, major ? sw : sw * 0.92f);
        }
        break;

    case ICON_Cursor:
        drawPoly({
            pt(5.8f, 3.6f),
            pt(5.8f, 18.6f),
            pt(10.0f, 14.6f),
            pt(13.0f, 20.4f),
            pt(15.4f, 19.2f),
            pt(12.4f, 13.4f),
            pt(18.2f, 13.4f)
        }, true);
        break;

    case ICON_Sweep:
        // Angled clean outline broom / snow sweeper
        line(19.6f, 4.4f, 12.6f, 11.4f);
        drawPoly({
            pt(10.0f, 8.8f),
            pt(15.2f, 14.0f),
            pt(10.0f, 20.0f),
            pt(4.0f, 14.0f)
        }, true);
        line(8.2f, 13.4f, 6.2f, 15.8f, sw * 0.88f);
        line(10.8f, 15.8f, 8.8f, 18.2f, sw * 0.88f);
        break;

    case ICON_Settings: {
        // Symmetric 8-tooth Fluent outline gear
        constexpr int kTeeth = 8;
        const float outerR = 9.1f;
        const float innerR = 6.9f;
        drawPath([&](ID2D1GeometrySink* s) {
            const float step = (2.0f * kPi) / static_cast<float>(kTeeth);
            bool first = true;
            for (int i = 0; i < kTeeth; ++i) {
                const float base = static_cast<float>(i) * step - kPi * 0.5f;
                const float a0 = base - step * 0.19f;
                const float a1 = base + step * 0.19f;
                const float a2 = base + step * 0.34f;
                const float a3 = base + step * 0.66f;
                const D2D1_POINT_2F p0 = pt(12.0f + std::cos(a0) * outerR, 12.0f + std::sin(a0) * outerR);
                const D2D1_POINT_2F p1 = pt(12.0f + std::cos(a1) * outerR, 12.0f + std::sin(a1) * outerR);
                const D2D1_POINT_2F p2 = pt(12.0f + std::cos(a2) * innerR, 12.0f + std::sin(a2) * innerR);
                const D2D1_POINT_2F p3 = pt(12.0f + std::cos(a3) * innerR, 12.0f + std::sin(a3) * innerR);
                if (first) {
                    s->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
                    first = false;
                } else {
                    s->AddLine(p0);
                }
                s->AddLine(p1);
                s->AddLine(p2);
                s->AddLine(p3);
            }
            s->EndFigure(D2D1_FIGURE_END_CLOSED);
        }, sw * 0.94f);
        circle(12.0f, 12.0f, 2.8f, sw * 0.94f);
        break;
    }

    case ICON_Brightness:
        circle(12.0f, 12.0f, 4.1f);
        for (int i = 0; i < 8; ++i) {
            const float ang = static_cast<float>(i) * (kPi * 0.25f);
            const float ca = std::cos(ang);
            const float sa = std::sin(ang);
            line(12.0f + ca * 7.0f, 12.0f + sa * 7.0f, 12.0f + ca * 9.1f, 12.0f + sa * 9.1f);
        }
        break;

    case ICON_FpsGauge:
        // Performance / FPS speedometer gauge
        drawArc(12.0f, 13.4f, 8.6f, 145.0f, 250.0f);
        circle(12.0f, 14.4f, 1.5f);
        line(13.1f, 13.3f, 16.9f, 9.5f);
        break;

    case ICON_Sound:
        drawPoly({
            pt(3.5f, 9.5f),
            pt(7.2f, 9.5f),
            pt(11.8f, 5.4f),
            pt(11.8f, 18.6f),
            pt(7.2f, 14.5f),
            pt(3.5f, 14.5f)
        }, true);
        drawArc(12.6f, 12.0f, 3.8f, -42.0f, 84.0f);
        drawArc(12.6f, 12.0f, 7.2f, -46.0f, 92.0f);
        break;

    case ICON_Gamepad:
        // Full-sized balanced outline game controller
        drawPath([&](ID2D1GeometrySink* s) {
            s->BeginFigure(pt(7.2f, 6.2f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddLine(pt(16.8f, 6.2f));
            s->AddBezier(D2D1::BezierSegment(pt(19.8f, 6.2f), pt(21.4f, 9.2f), pt(21.2f, 14.2f)));
            s->AddBezier(D2D1::BezierSegment(pt(21.0f, 17.5f), pt(18.6f, 18.4f), pt(16.8f, 16.6f)));
            s->AddLine(pt(15.2f, 15.0f));
            s->AddLine(pt(8.8f, 15.0f));
            s->AddLine(pt(7.2f, 16.6f));
            s->AddBezier(D2D1::BezierSegment(pt(5.4f, 18.4f), pt(3.0f, 17.5f), pt(2.8f, 14.2f)));
            s->AddBezier(D2D1::BezierSegment(pt(2.6f, 9.2f), pt(4.2f, 6.2f), pt(7.2f, 6.2f)));
            s->EndFigure(D2D1_FIGURE_END_CLOSED);
        });
        line(6.2f, 10.6f, 9.8f, 10.6f, sw * 0.9f);
        line(8.0f, 8.8f, 8.0f, 12.4f, sw * 0.9f);
        dot(15.4f, 11.7f, 1.0f);
        dot(17.7f, 9.7f, 1.0f);
        break;

    case ICON_Capture:
        rrect(2.5f, 6.5f, 21.5f, 20.0f, 2.5f);
        drawPoly({ pt(7, 6.5f), pt(9, 3.5f), pt(15, 3.5f), pt(17, 6.5f) }, false);
        circle(12, 13.2f, 3.7f);
        break;

    case ICON_WindowStack:
        rrect(8, 3.5f, 21, 15, 2);
        drawPoly({ pt(5, 9), pt(3, 9), pt(3, 20.5f), pt(16, 20.5f), pt(16, 18) }, false);
        break;

    case ICON_Autostart:
        rrect(3.4f, 4.4f, 20.6f, 16.0f, 2.2f);
        line(12.0f, 16.0f, 12.0f, 19.6f);
        line(8.0f, 19.6f, 16.0f, 19.6f);
        break;

    case ICON_Reset:
        // Counter-clockwise reset circular arrow (tip at 220 deg => (5.72, 6.73))
        drawArc(12.0f, 12.0f, 8.2f, 135.0f, -275.0f);
        drawPoly({ pt(5.7f, 2.9f), pt(5.7f, 6.8f), pt(9.6f, 6.8f) }, false);
        break;

    case ICON_Refresh:
        // Clockwise refresh circular arrow (tip at -40 deg => (18.28, 6.73))
        drawArc(12.0f, 12.0f, 8.2f, 45.0f, 275.0f);
        drawPoly({ pt(18.3f, 2.9f), pt(18.3f, 6.8f), pt(14.4f, 6.8f) }, false);
        break;

    case ICON_DropDown:
        line(12.0f, 4.0f, 12.0f, 15.2f);
        drawPoly({ pt(7.6f, 11.2f), pt(12.0f, 15.6f), pt(16.4f, 11.2f) }, false);
        line(5.0f, 19.6f, 19.0f, 19.6f);
        break;

    case ICON_GitHub:
        // Clean monoline outline GitHub Octocat matching exact stroke weight & optical scale
        drawPath([&](ID2D1GeometrySink* s) {
            s->BeginFigure(pt(15.0f, 20.8f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddLine(pt(15.0f, 17.4f));
            s->AddBezier(D2D1::BezierSegment(pt(15.0f, 16.4f), pt(15.1f, 15.9f), pt(14.5f, 15.3f)));
            s->AddBezier(D2D1::BezierSegment(pt(17.3f, 15.0f), pt(19.9f, 13.8f), pt(19.9f, 9.5f)));
            s->AddBezier(D2D1::BezierSegment(pt(19.9f, 8.2f), pt(19.4f, 7.1f), pt(18.6f, 6.2f)));
            s->AddBezier(D2D1::BezierSegment(pt(18.9f, 5.2f), pt(18.8f, 4.0f), pt(18.5f, 3.2f)));
            s->AddBezier(D2D1::BezierSegment(pt(18.5f, 3.2f), pt(17.4f, 2.9f), pt(15.1f, 4.5f)));
            s->AddBezier(D2D1::BezierSegment(pt(13.1f, 4.0f), pt(10.9f, 4.0f), pt(8.9f, 4.5f)));
            s->AddBezier(D2D1::BezierSegment(pt(6.6f, 2.9f), pt(5.5f, 3.2f), pt(5.5f, 3.2f)));
            s->AddBezier(D2D1::BezierSegment(pt(5.2f, 4.0f), pt(5.1f, 5.2f), pt(5.4f, 6.2f)));
            s->AddBezier(D2D1::BezierSegment(pt(4.6f, 7.1f), pt(4.1f, 8.2f), pt(4.1f, 9.5f)));
            s->AddBezier(D2D1::BezierSegment(pt(4.1f, 13.8f), pt(6.7f, 15.0f), pt(9.5f, 15.3f)));
            s->AddBezier(D2D1::BezierSegment(pt(8.9f, 15.9f), pt(9.0f, 16.4f), pt(9.0f, 17.4f)));
            s->AddLine(pt(9.0f, 20.8f));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
        }, sw * 0.94f);
        drawPath([&](ID2D1GeometrySink* s) {
            s->BeginFigure(pt(9.0f, 18.2f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddBezier(D2D1::BezierSegment(pt(5.6f, 19.5f), pt(5.2f, 16.6f), pt(3.2f, 16.4f)));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
        }, sw * 0.94f);
        break;

    case ICON_MinimizeToTray:
        // Window minimizing down into taskbar tray corner
        rrect(3.5f, 4.2f, 20.5f, 19.8f, 2.4f);
        rrect(12.6f, 13.0f, 20.5f, 19.8f, 1.6f);
        line(7.4f, 8.0f, 10.6f, 11.2f, sw * 0.92f);
        drawPoly({ pt(7.6f, 11.2f), pt(10.6f, 11.2f), pt(10.6f, 8.2f) }, false, sw * 0.92f);
        break;

    case ICON_Power:
        drawArc(12.0f, 12.6f, 8.0f, -44.0f, 268.0f);
        line(12.0f, 3.4f, 12.0f, 11.6f);
        break;

    case ICON_Play:
        drawPoly({ pt(7.2f, 4.8f), pt(18.8f, 12.0f), pt(7.2f, 19.2f) }, true);
        break;

    case ICON_Pause:
        line(8.6f, 5.2f, 8.6f, 18.8f, 2.35f);
        line(15.4f, 5.2f, 15.4f, 18.8f, 2.35f);
        break;

    case ICON_ExternalLink:
        drawPath([&](ID2D1GeometrySink* s) {
            s->BeginFigure(pt(11.6f, 5.4f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddLine(pt(6.6f, 5.4f));
            s->AddArc(D2D1::ArcSegment(pt(4.6f, 7.4f), D2D1::SizeF(2.0f, 2.0f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->AddLine(pt(4.6f, 17.4f));
            s->AddArc(D2D1::ArcSegment(pt(6.6f, 19.4f), D2D1::SizeF(2.0f, 2.0f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->AddLine(pt(16.6f, 19.4f));
            s->AddArc(D2D1::ArcSegment(pt(18.6f, 17.4f), D2D1::SizeF(2.0f, 2.0f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->AddLine(pt(18.6f, 12.4f));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
        });
        drawPoly({ pt(14.0f, 4.6f), pt(19.4f, 4.6f), pt(19.4f, 10.0f) }, false);
        line(11.2f, 12.8f, 19.2f, 4.8f);
        break;

    default:
        break;
    }

    ctx->SetTransform(savedTx);
}

void SettingsWindow::DrawAppLogoBadge(ID2D1DeviceContext* ctx, float cx, float cy, float size) {
    const float half = size * 0.5f;
    const float rad = size * 0.255f;
    const D2D1_RECT_F r = D2D1::RectF(cx - half, cy - half, cx + half, cy + half);
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, rad, rad);

    // Pure flat matte monochrome squircle (no gradients, no glows)
    m_brush->SetColor(HexRgba(0x161618, 1.0f));
    ctx->FillRoundedRectangle(rr, m_brush.Get());

    // Subtle tactile hairline rim
    const D2D1_ROUNDED_RECT rimRR = D2D1::RoundedRect(
        D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f),
        std::max(1.0f, rad - 0.5f),
        std::max(1.0f, rad - 0.5f)
    );
    m_brush->SetColor(Rgba(1.0f, 1.0f, 1.0f, m_theme.dark ? 0.14f : 0.10f));
    ctx->DrawRoundedRectangle(rimRR, m_brush.Get(), 0.95f);

    // Exact WinterOverlay organic smooth 6-arm snowflake
    const float flakeR = size * 0.365f;
    DrawSnowShapeVector(ctx, SnowShape::Organic, cx, cy, flakeR, 0.0f, HexRgba(0xF5F5F5, 1.0f));
}

void SettingsWindow::DrawSnowflakeVector(ID2D1DeviceContext* ctx, float cx, float cy, float r, float strokeW, D2D1_COLOR_F color) {
    m_brush->SetColor(color);
    for (int i = 0; i < 6; ++i) {
        float ang = static_cast<float>(i) * (kPi / 3.0f) - kPi * 0.5f;
        float ca = std::cos(ang);
        float sa = std::sin(ang);
        ctx->DrawLine(
            D2D1::Point2F(cx, cy),
            D2D1::Point2F(cx + ca * r, cy + sa * r),
            m_brush.Get(),
            strokeW
        );
        float bx = cx + ca * (r * 0.56f);
        float by = cy + sa * (r * 0.56f);
        float bLen = r * 0.34f;
        for (int side : { -1, 1 }) {
            float ba = ang + static_cast<float>(side) * 0.72f;
            ctx->DrawLine(
                D2D1::Point2F(bx, by),
                D2D1::Point2F(bx + std::cos(ba) * bLen, by + std::sin(ba) * bLen),
                m_brush.Get(),
                strokeW * 0.82f
            );
        }
    }
}

void SettingsWindow::DrawSnowShapeVector(
    ID2D1DeviceContext* ctx,
    SnowShape shape,
    float cx,
    float cy,
    float r,
    float rotRad,
    D2D1_COLOR_F color
) {
    if (r <= 0.5f || color.a <= 0.005f) return;

    D2D1_MATRIX_3X2_F savedTx{};
    ctx->GetTransform(&savedTx);
    const float rotDeg = rotRad * (180.0f / kPi);
    m_brush->SetColor(color);

    if (shape == SnowShape::Organic) {
        if (m_organicSnowflakeGeom) {
            ctx->SetTransform(
                D2D1::Matrix3x2F::Scale(r, r) *
                D2D1::Matrix3x2F::Rotation(rotDeg) *
                D2D1::Matrix3x2F::Translation(cx, cy) *
                savedTx
            );
            ctx->FillGeometry(m_organicSnowflakeGeom.Get(), m_brush.Get());
            ctx->SetTransform(savedTx);
            return;
        }
    } else if (shape == SnowShape::Geometric) {
        ctx->SetTransform(
            D2D1::Matrix3x2F::Rotation(rotDeg) *
            D2D1::Matrix3x2F::Translation(cx, cy) *
            savedTx
        );
        const float strokeW = std::max(1.05f, r * 0.168f);
        constexpr float kBrRad = -68.0f * (kPi / 180.0f);
        const float spokeLen = 0.83f * r;
        const float brStart  = 0.355f * r;
        const float brLen    = 0.61f * r;
        const float subOff   = 0.355f * r;
        const float subLen   = 0.345f * r;
        const float detStart = 0.335f * r;
        const float detLen   = 0.85f * r;

        for (int k = 0; k < 3; ++k) {
            const float ang = static_cast<float>(k) * (2.0f * kPi / 3.0f) + kPi * 0.53f;
            const float ux = std::cos(ang);
            const float uy = std::sin(ang);
            const float vx = std::cos(ang + kBrRad);
            const float vy = std::sin(ang + kBrRad);

            // 1) Main radial spoke
            ctx->DrawLine(D2D1::Point2F(0.0f, 0.0f), D2D1::Point2F(ux * spokeLen, uy * spokeLen),
                          m_brush.Get(), strokeW, m_roundStrokeStyle.Get());
            // 2) Primary branch from main spoke
            const float b0x = ux * brStart;
            const float b0y = uy * brStart;
            ctx->DrawLine(D2D1::Point2F(b0x, b0y), D2D1::Point2F(b0x + vx * brLen, b0y + vy * brLen),
                          m_brush.Get(), strokeW, m_roundStrokeStyle.Get());
            // 3) Secondary parallel stub
            const float s0x = b0x + vx * subOff;
            const float s0y = b0y + vy * subOff;
            ctx->DrawLine(D2D1::Point2F(s0x, s0y), D2D1::Point2F(s0x + ux * subLen, s0y + uy * subLen),
                          m_brush.Get(), strokeW, m_roundStrokeStyle.Get());
            // 4) Detached pill parallel to primary branch
            ctx->DrawLine(D2D1::Point2F(vx * detStart, vy * detStart), D2D1::Point2F(vx * detLen, vy * detLen),
                          m_brush.Get(), strokeW, m_roundStrokeStyle.Get());
        }
        ctx->SetTransform(savedTx);
        return;
    }

    // Classic 6-ray dendritic crystal
    ctx->SetTransform(
        D2D1::Matrix3x2F::Rotation(rotDeg) *
        D2D1::Matrix3x2F::Translation(cx, cy) *
        savedTx
    );
    const float sw = std::max(0.9f, r * 0.11f);
    for (int i = 0; i < 6; ++i) {
        const float ang = static_cast<float>(i) * (kPi / 3.0f) - kPi * 0.5f;
        const float ca = std::cos(ang);
        const float sa = std::sin(ang);
        ctx->DrawLine(D2D1::Point2F(0.0f, 0.0f), D2D1::Point2F(ca * r, sa * r),
                      m_brush.Get(), sw, m_roundStrokeStyle.Get());

        // Inner hex ring edge
        const float angNext = static_cast<float>(i + 1) * (kPi / 3.0f) - kPi * 0.5f;
        const float hexR = r * 0.28f;
        ctx->DrawLine(
            D2D1::Point2F(ca * hexR, sa * hexR),
            D2D1::Point2F(std::cos(angNext) * hexR, std::sin(angNext) * hexR),
            m_brush.Get(), sw * 0.78f, m_roundStrokeStyle.Get()
        );

        // Two tiers of 60-deg chevron branches
        for (int tier = 0; tier < 2; ++tier) {
            const float dist = (tier == 0) ? (r * 0.42f) : (r * 0.68f);
            const float bLen = (tier == 0) ? (r * 0.34f) : (r * 0.22f);
            const float bx = ca * dist;
            const float by = sa * dist;
            for (int side : { -1, 1 }) {
                const float ba = ang + static_cast<float>(side) * (kPi / 3.0f);
                ctx->DrawLine(
                    D2D1::Point2F(bx, by),
                    D2D1::Point2F(bx + std::cos(ba) * bLen, by + std::sin(ba) * bLen),
                    m_brush.Get(), sw * 0.78f, m_roundStrokeStyle.Get()
                );
            }
        }
    }
    ctx->SetTransform(savedTx);
}

const SettingsWindow::HitRegion* SettingsWindow::HitTest(float dipX, float dipY) const {
    for (auto it = m_hits.rbegin(); it != m_hits.rend(); ++it) {
        if (it->inScrollArea && !PtInRectF(m_contentClipRect, dipX, dipY)) {
            continue;
        }
        if (PtInRectF(it->rect, dipX, dipY)) {
            return it->enabled ? &(*it) : nullptr;
        }
    }
    return nullptr;
}

void SettingsWindow::ActivateHit(const HitRegion& hit, float clickDipX, float clickDipY) {
    if (!m_config || !hit.enabled) return;
    m_hoverTime = 0;

    const float rw = std::max(1.0f, hit.rect.right - hit.rect.left);
    const float rh = std::max(1.0f, hit.rect.bottom - hit.rect.top);
    const float relX = Clamp01((clickDipX - hit.rect.left) / rw);
    const float relY = Clamp01((clickDipY - hit.rect.top) / rh);

    bool configChanged = false;

    switch (hit.kind) {
    case HitKind::CaptionMin:
        ShowWindow(m_hwnd, SW_MINIMIZE);
        return;
    case HitKind::CaptionMax:
        ShowWindow(m_hwnd, IsZoomed(m_hwnd) ? SW_RESTORE : SW_MAXIMIZE);
        return;
    case HitKind::CaptionClose:
    case HitKind::FooterHide:
        Hide();
        return;
    case HitKind::FooterExit:
        if (m_onExit) m_onExit();
        return;
    case HitKind::NavTab:
        ChangePage(static_cast<SettingsPage>(hit.paramA));
        return;
    case HitKind::Sidebar:
        m_sidebarCompact = !CompactSidebar();
        m_dirty = true;
        return;
    case HitKind::Preview:
        if (m_config->showClickEffects && !m_config->paused) {
            m_burstOrigin = {relX, relY};
            m_burstStart = m_lastTime;
            m_dirty = true;
        }
        return;
    case HitKind::ApplyPreset: {
        const auto& list = hit.paramB ? m_presets : ConfigManager::BuiltInPresets();
        if (static_cast<size_t>(hit.paramA) >= list.size()) return;
        static_cast<EffectSettings&>(*m_config) = list[hit.paramA].settings;
        m_snowClearedAt = -10;
        m_iceDroppedAt = -30;
        m_burstStart = -10;
        configChanged = true;
        break;
    }
    case HitKind::SavePreset: EditPresets(); return;
    case HitKind::DeletePreset: EditPresets(hit.paramA); return;
    case HitKind::HeroMasterToggle:
        TriggerClickRipple(CID_HERO_MASTER, relX, relY);
        TriggerButtonBounce(CID_HERO_MASTER);
        TriggerMasterPauseToggle();
        return;
    case HitKind::ToggleSwitch:
        switch (hit.paramA) {
        case TB_AllCaps:
            if (m_config->HasSnowCaps()) {
                m_restoreWindows = m_config->showWindowSnow;
                m_restoreControls = m_config->showUiElementSnow;
                m_config->showUiElementSnow = m_config->showWindowSnow = false;
            } else {
                m_config->showWindowSnow = m_restoreWindows;
                m_config->showUiElementSnow = m_restoreControls;
            }
            configChanged = true;
            break;
        case TB_ShowSnow:          m_config->showSnow = !m_config->showSnow; configChanged = true; break;
        case TB_ShowWindowSnow:    m_config->showWindowSnow = !m_config->showWindowSnow; configChanged = true; break;
        case TB_ShowUiElementSnow: m_config->showUiElementSnow = !m_config->showUiElementSnow; configChanged = true; break;
        case TB_ShowGarland:       m_config->showGarland = !m_config->showGarland; configChanged = true; break;
        case TB_ShowIcicles:       m_config->showIcicles = !m_config->showIcicles; configChanged = true; break;
        case TB_PauseInFullscreen: m_config->pauseInFullscreen = !m_config->pauseInFullscreen; configChanged = true; break;
        case TB_MouseInteraction:  m_config->mouseInteraction = !m_config->mouseInteraction; configChanged = true; break;
        case TB_LiveWeather:       m_config->liveWeather = !m_config->liveWeather; configChanged = true; break;
        case TB_ShowCornerFrost:   m_config->showCornerFrost = !m_config->showCornerFrost; configChanged = true; break;
        case TB_DeepCornerFrost:
            if (!m_config->showCornerFrost) return;
            m_config->deepCornerFrost = !m_config->deepCornerFrost;
            configChanged = true;
            break;
        case TB_ShowWindowIcicles: m_config->showWindowIcicles = !m_config->showWindowIcicles; configChanged = true; break;
        case TB_SoundEffects:      m_config->soundEffects = !m_config->soundEffects; configChanged = true; break;
        case TB_ShowClickEffects:  m_config->showClickEffects = !m_config->showClickEffects; configChanged = true; break;
        case TB_ShowInScreenshots: m_config->showInScreenshots = !m_config->showInScreenshots; configChanged = true; break;
        case TB_ShowAboveTopmost:  m_config->showAboveTopmost = !m_config->showAboveTopmost; configChanged = true; break;
        case TB_Autostart:
            ConfigManager::SetAutoStartEnabled(!m_autostartCached);
            m_autostartCached = ConfigManager::IsAutoStartEnabled();
            m_dirty = true;
            break;
        default: break;
        }
        break;
    case HitKind::SegmentedOption:
        if (hit.paramA == SG_SnowDensity) {
            m_config->snowDensity = static_cast<SnowDensity>(std::clamp(hit.paramB, 0, 2));
            configChanged = true;
        } else if (hit.paramA == SG_GarlandMode) {
            m_config->garlandMode = static_cast<GarlandMode>(std::clamp(hit.paramB, 0, 3));
            configChanged = true;
        } else if (hit.paramA == SG_FpsLimit) {
            if (hit.paramB == 0) m_config->fpsLimit = FpsLimit::Fps30;
            else if (hit.paramB == 2) m_config->fpsLimit = FpsLimit::VSync;
            else m_config->fpsLimit = FpsLimit::Fps60;
            configChanged = true;
        }
        break;
    case HitKind::PaletteCard:
        m_config->garlandPalette = static_cast<GarlandPalette>(std::clamp(hit.paramA, 0, 2));
        configChanged = true;
        break;
    case HitKind::SnowStyleCard:
        m_config->snowStyle = static_cast<SnowStyle>(std::clamp(hit.paramA, 0, 2));
        configChanged = true;
        break;
    case HitKind::SnowShapeCard:
        if (!m_config->showSnow || m_config->snowStyle != SnowStyle::Classic) return;
        m_config->snowShape = static_cast<SnowShape>(std::clamp(hit.paramA, 0, 2));
        configChanged = true;
        break;
    case HitKind::ClickStyleCard:
        if (!m_config->showClickEffects) return;
        m_config->clickEffectStyle = static_cast<ClickEffectStyle>(std::clamp(hit.paramA, 0, 2));
        configChanged = true;
        break;
    case HitKind::ActionButton:
        switch (hit.paramA) {
        case AB_ClearSnow:
            if (m_onAction) m_onAction(TrayAction::ClearAllSnow);
            TriggerFeedback(hit.id, AB_ClearSnow, relX, relY);
            break;
        case AB_DropIcicles:
            if (m_onAction) m_onAction(TrayAction::DropAllIcicles);
            TriggerFeedback(hit.id, AB_DropIcicles, relX, relY);
            break;
        case AB_RegrowIcicles:
            if (m_onAction) m_onAction(TrayAction::RegrowAllIcicles);
            TriggerFeedback(hit.id, AB_RegrowIcicles, relX, relY);
            break;
        case AB_UndoReset:
            UndoReset();
            break;
        case AB_ResetDefaults:
            ResetToDefaults(relX, relY);
            break;
        default: break;
        }
        return;
    case HitKind::ExternalLink:
        TriggerButtonBounce(hit.id);
        ShellExecuteW(nullptr, L"open", L"https://github.com/mihailkotovski/", nullptr, nullptr, SW_SHOWNORMAL);
        return;
    default:
        return;
    }

    if (configChanged) CommitConfig();
}

void SettingsWindow::UpdateSliderFromDipX(float dipX, bool saveToDisk) {
    if (!m_config) return;
    const float w = m_lastSliderTrackRect.right - m_lastSliderTrackRect.left;
    if (w <= 1.0f) return;

    float norm = std::clamp((dipX - m_lastSliderTrackRect.left) / w, 0.0f, 1.0f);
    int pct = static_cast<int>(std::round(25.0f + norm * 75.0f));
    float newOpacity = static_cast<float>(std::clamp(pct, 25, 100)) / 100.0f;

    if (std::abs(newOpacity - m_config->opacity) > 0.002f) {
        m_config->opacity = newOpacity;
        if (m_onConfigChanged) m_onConfigChanged();
        m_dirty = true;
    }
    if (saveToDisk) {
        ConfigManager::Save(*m_config);
    }
}

void SettingsWindow::UpdateScrollbarFromDipY(float dipY) {
    const float trackH = m_lastScrollTrackRect.bottom - m_lastScrollTrackRect.top;
    const float thumbH = m_lastScrollThumbRect.bottom - m_lastScrollThumbRect.top;
    const float avail = std::max(1.0f, trackH - thumbH);
    const float maxScroll = std::max(0.0f, m_contentHeight - m_viewportHeight);

    float rel = std::clamp((dipY - m_lastScrollTrackRect.top - m_scrollDragOffsetY) / avail, 0.0f, 1.0f);
    m_scrollTargetY = rel * maxScroll;
    m_scrollY = m_scrollTargetY;
    m_dirty = true;
}

LRESULT CALLBACK SettingsWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<SettingsWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SettingsWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NCCALCSIZE: {
        if (wParam == TRUE) {
            if (IsZoomed(m_hwnd)) {
                auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
                HMONITOR hMon = MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                if (GetMonitorInfoW(hMon, &mi)) {
                    params->rgrc[0] = mi.rcWork;
                }
            }
            return 0;
        }
        return DefWindowProcW(m_hwnd, msg, wParam, lParam);
    }

    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
        mmi->ptMinTrackSize.x = static_cast<LONG>(std::round(kMinWidthDip * m_dpiScale));
        mmi->ptMinTrackSize.y = static_cast<LONG>(std::round(kMinHeightDip * m_dpiScale));

        HMONITOR hMon = m_hwnd
            ? MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST)
            : MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hMon, &mi)) {
            mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
            mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
            mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
            mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
        }
        return 0;
    }

    case WM_NCHITTEST: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        RECT wr{};
        GetWindowRect(m_hwnd, &wr);
        const float lx = static_cast<float>(pt.x - wr.left) / m_dpiScale;
        const float ly = static_cast<float>(pt.y - wr.top) / m_dpiScale;
        const float ww = static_cast<float>(wr.right - wr.left) / m_dpiScale;
        const float wh = static_cast<float>(wr.bottom - wr.top) / m_dpiScale;

        if (!IsZoomed(m_hwnd)) {
            const bool onEdge = (lx < kResizeBorderDip) || (lx >= ww - kResizeBorderDip) ||
                                (ly < kResizeBorderDip) || (ly >= wh - kResizeBorderDip);
            if (onEdge) {
                return HTCLIENT;
            }
        }

        if (ly < kTitleBarH) {
            if (lx >= 10 && lx <= 54 && ly >= 6 && ly <= 38) return HTCLIENT;
            if (lx >= ww - kCaptionBtnW * 3.0f && ly < kCaptionBtnH) {
                return HTCLIENT;
            }
            return HTCAPTION;
        }
        return HTCLIENT;
    }

    case WM_NCLBUTTONDBLCLK: {
        if (wParam == HTCAPTION) {
            ShowWindow(m_hwnd, IsZoomed(m_hwnd) ? SW_RESTORE : SW_MAXIMIZE);
            return 0;
        }
        return DefWindowProcW(m_hwnd, msg, wParam, lParam);
    }

    case WM_SIZE: {
        if (wParam != SIZE_MINIMIZED) {
            int nw = LOWORD(lParam);
            int nh = HIWORD(lParam);
            if (nw > 0 && nh > 0 && (nw != m_pixelWidth || nh != m_pixelHeight)) {
                ResizeSwapChain(nw, nh);
                UpdateAndRender(0.0f, m_lastTime);
            }
        }
        return 0;
    }

    case WM_DPICHANGED: {
        UINT newDpi = HIWORD(wParam);
        m_dpiScale = std::max(1.0f, static_cast<float>(newDpi) / 96.0f);
        const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
        if (suggested) {
            SetWindowPos(
                m_hwnd,
                nullptr,
                suggested->left,
                suggested->top,
                suggested->right - suggested->left,
                suggested->bottom - suggested->top,
                SWP_NOZORDER | SWP_NOACTIVATE
            );
        }
        m_dirty = true;
        return 0;
    }

    case WM_ACTIVATE: {
        m_isActive = (LOWORD(wParam) != WA_INACTIVE);
        m_dirty = true;
        return 0;
    }

    case WM_SETTINGCHANGE:
    case WM_DWMCOLORIZATIONCOLORCHANGED: {
        RefreshSystemTheme(true);
        return 0;
    }

    case WM_MOUSEMOVE: {
        if (!m_trackingMouse) {
            TRACKMOUSEEVENT tme{};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = m_hwnd;
            TrackMouseEvent(&tme);
            m_trackingMouse = true;
        }

        const float dx = static_cast<float>(GET_X_LPARAM(lParam)) / m_dpiScale;
        const float dy = static_cast<float>(GET_Y_LPARAM(lParam)) / m_dpiScale;

        if (m_activeResizeEdge != 0) {
            POINT screenPt{};
            if (GetCursorPos(&screenPt)) {
                const int dpx = screenPt.x - m_resizeStartPt.x;
                const int dpy = screenPt.y - m_resizeStartPt.y;
                const int minW = static_cast<int>(std::round(kMinWidthDip * m_dpiScale));
                const int minH = static_cast<int>(std::round(kMinHeightDip * m_dpiScale));

                RECT nr = m_resizeStartRect;
                if (m_activeResizeEdge & 1) {
                    nr.left = std::min(m_resizeStartRect.right - minW, m_resizeStartRect.left + dpx);
                }
                if (m_activeResizeEdge & 2) {
                    nr.right = std::max(m_resizeStartRect.left + minW, m_resizeStartRect.right + dpx);
                }
                if (m_activeResizeEdge & 4) {
                    nr.top = std::min(m_resizeStartRect.bottom - minH, m_resizeStartRect.top + dpy);
                }
                if (m_activeResizeEdge & 8) {
                    nr.bottom = std::max(m_resizeStartRect.top + minH, m_resizeStartRect.bottom + dpy);
                }
                SetWindowPos(
                    m_hwnd,
                    nullptr,
                    nr.left,
                    nr.top,
                    nr.right - nr.left,
                    nr.bottom - nr.top,
                    SWP_NOZORDER | SWP_NOACTIVATE
                );
            }
            return 0;
        }

        if (m_draggingSlider) {
            UpdateSliderFromDipX(dx, false);
            return 0;
        }
        if (m_draggingScrollbar) {
            UpdateScrollbarFromDipY(dy);
            return 0;
        }

        int edge = 0;
        if (!IsZoomed(m_hwnd)) {
            const float ww = DipWidth();
            const float wh = DipHeight();
            const bool inCapBtns = (dx >= ww - kCaptionBtnW * 3.0f && dy < kCaptionBtnH);
            const float topThresh = inCapBtns ? 2.0f : kResizeBorderDip;
            const float rightThresh = inCapBtns ? 2.0f : kResizeBorderDip;
            if (dx < kResizeBorderDip) edge |= 1;
            if (dx >= ww - rightThresh) edge |= 2;
            if (dy < topThresh) edge |= 4;
            if (dy >= wh - kResizeBorderDip) edge |= 8;
        }
        m_hoverResizeEdge = edge;

        const HitRegion* hit = (edge == 0) ? HitTest(dx, dy) : nullptr;
        uint32_t newHoverId = hit ? hit->id : 0;
        HitKind newHoverKind = hit ? hit->kind : HitKind::None;
        if (newHoverId != m_hoverId || newHoverKind != m_hoverKind) {
            m_hoverTime = 0.0f;
            m_hoverId = newHoverId;
            m_hoverKind = newHoverKind;
            m_dirty = true;
        }
        return 0;
    }

    case WM_MOUSELEAVE: {
        m_trackingMouse = false;
        m_hoverResizeEdge = 0;
        if (m_hoverId != 0) {
            m_hoverId = 0;
            m_hoverKind = HitKind::None;
            m_dirty = true;
        }
        return 0;
    }

    case WM_SETCURSOR: {
        if (LOWORD(lParam) == HTCLIENT) {
            const int edge = m_activeResizeEdge ? m_activeResizeEdge : m_hoverResizeEdge;
            if (edge != 0) {
                LPCWSTR cur = IDC_ARROW;
                if ((edge == (1 | 4)) || (edge == (2 | 8))) cur = IDC_SIZENWSE;
                else if ((edge == (2 | 4)) || (edge == (1 | 8))) cur = IDC_SIZENESW;
                else if (edge & (1 | 2)) cur = IDC_SIZEWE;
                else if (edge & (4 | 8)) cur = IDC_SIZENS;
                SetCursor(LoadCursorW(nullptr, cur));
                return TRUE;
            }
            bool interactive = (m_hoverId != 0 &&
                                m_hoverKind != HitKind::CaptionMin &&
                                m_hoverKind != HitKind::CaptionMax &&
                                m_hoverKind != HitKind::CaptionClose) ||
                               m_draggingSlider || m_draggingScrollbar;
            SetCursor(LoadCursorW(nullptr, interactive ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        return DefWindowProcW(m_hwnd, msg, wParam, lParam);
    }

    case WM_LBUTTONDOWN: {
        m_focusId = 0;
        m_hoverTime = 0.0f;
        m_dirty = true;
        const float dx = static_cast<float>(GET_X_LPARAM(lParam)) / m_dpiScale;
        const float dy = static_cast<float>(GET_Y_LPARAM(lParam)) / m_dpiScale;

        if (m_hoverResizeEdge != 0 && !IsZoomed(m_hwnd)) {
            m_activeResizeEdge = m_hoverResizeEdge;
            GetCursorPos(&m_resizeStartPt);
            GetWindowRect(m_hwnd, &m_resizeStartRect);
            SetCapture(m_hwnd);
            return 0;
        }

        const HitRegion* hit = HitTest(dx, dy);
        if (hit) {
            m_pressId = hit->id;
            m_dirty = true;

            if (hit->kind == HitKind::SliderTrack) {
                m_draggingSlider = true;
                SetCapture(m_hwnd);
                UpdateSliderFromDipX(dx, false);
            } else if (hit->kind == HitKind::ScrollbarThumb) {
                m_draggingScrollbar = true;
                m_scrollDragOffsetY = dy - m_lastScrollThumbRect.top;
                SetCapture(m_hwnd);
            } else if (hit->kind == HitKind::ScrollbarTrack) {
                m_draggingScrollbar = true;
                m_scrollDragOffsetY = (m_lastScrollThumbRect.bottom - m_lastScrollThumbRect.top) * 0.5f;
                SetCapture(m_hwnd);
                UpdateScrollbarFromDipY(dy);
            } else {
                SetCapture(m_hwnd);
            }
        }
        return 0;
    }

    case WM_LBUTTONUP: {
        const float dx = static_cast<float>(GET_X_LPARAM(lParam)) / m_dpiScale;
        const float dy = static_cast<float>(GET_Y_LPARAM(lParam)) / m_dpiScale;

        if (m_activeResizeEdge != 0) {
            m_activeResizeEdge = 0;
            ReleaseCapture();
            return 0;
        }
        if (m_draggingSlider) {
            m_draggingSlider = false;
            m_pressId = 0;
            ReleaseCapture();
            UpdateSliderFromDipX(dx, true);
            return 0;
        }
        if (m_draggingScrollbar) {
            m_draggingScrollbar = false;
            m_pressId = 0;
            ReleaseCapture();
            return 0;
        }

        const uint32_t pressed = m_pressId;
        m_pressId = 0;
        ReleaseCapture();
        m_dirty = true;

        if (pressed != 0) {
            const HitRegion* hit = HitTest(dx, dy);
            if (hit && hit->id == pressed) {
                ActivateHit(*hit, dx, dy);
            }
        }
        return 0;
    }

    case WM_CAPTURECHANGED: {
        m_activeResizeEdge = 0;
        m_draggingSlider = false;
        m_draggingScrollbar = false;
        m_pressId = 0;
        m_dirty = true;
        return 0;
    }

    case WM_MOUSEWHEEL: {
        m_hoverId = m_focusId = 0;
        const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        m_scrollTargetY -= (static_cast<float>(delta) / 120.0f) * 56.0f;
        ClampScroll(false);
        m_dirty = true;
        return 0;
    }

    case WM_KEYDOWN:
        HandleKey(wParam, (lParam & (1LL << 30)) != 0);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(m_hwnd, &ps);
        EndPaint(m_hwnd, &ps);
        m_dirty = true;
        UpdateAndRender(0.0f, m_lastTime);
        return 0;
    }

    case WM_CLOSE:
        Hide();
        return 0;

    default:
        return DefWindowProcW(m_hwnd, msg, wParam, lParam);
    }
}

bool SettingsWindow::RenderPreviewBmp(
    OverlayRenderer& renderer,
    const AppConfig& cfg,
    SettingsPage page,
    bool darkTheme,
    int width,
    int height,
    const std::wstring& bmpPath
) {
    if (!renderer.GetD3DDevice() || width <= 0 || height <= 0) return false;

    SettingsWindow temp;
    AppConfig localCfg = cfg;
    temp.m_renderer = &renderer;
    temp.m_config = &localCfg;
    temp.m_page = page;
    temp.m_dpiScale = 1.0f;
    temp.m_pixelWidth = width;
    temp.m_pixelHeight = height;
    temp.m_isPreviewMode = true;
    temp.m_autostartCached = ConfigManager::IsAutoStartEnabled();

    if (!temp.CreateD2DFactoryAndFonts()) return false;
    temp.InitHeroParticles();

    temp.RefreshSystemTheme(false);
    if (temp.m_theme.dark != darkTheme) {
        temp.m_theme.dark = darkTheme;
        if (darkTheme) {
            temp.m_theme.accent = HexRgba(0x60CDFF, 1.0f);
            temp.m_theme.accentHover = HexRgba(0x7AD6FF, 1.0f);
            temp.m_theme.accentPress = HexRgba(0x4AB8EB, 1.0f);
            temp.m_theme.textOnAccent = HexRgba(0x0B0F14, 1.0f);
            temp.m_theme.fallbackBgTop = HexRgba(0x1C2026, 1.0f);
            temp.m_theme.fallbackBgBottom = HexRgba(0x202020, 1.0f);
            temp.m_theme.contentPaneBg = Rgba(0.15f, 0.16f, 0.18f, 0.44f);
            temp.m_theme.contentPaneBorder = Rgba(1.0f, 1.0f, 1.0f, 0.068f);
            temp.m_theme.cardBg = Rgba(1.0f, 1.0f, 1.0f, 0.052f);
            temp.m_theme.cardHoverBg = Rgba(1.0f, 1.0f, 1.0f, 0.084f);
            temp.m_theme.cardPressBg = Rgba(1.0f, 1.0f, 1.0f, 0.036f);
            temp.m_theme.cardBorder = Rgba(0.0f, 0.0f, 0.0f, 0.16f);
            temp.m_theme.cardTopBevel = Rgba(1.0f, 1.0f, 1.0f, 0.082f);
            temp.m_theme.subtleHoverBg = Rgba(1.0f, 1.0f, 1.0f, 0.062f);
            temp.m_theme.subtlePressBg = Rgba(1.0f, 1.0f, 1.0f, 0.042f);
            temp.m_theme.navSelectedBg = Rgba(1.0f, 1.0f, 1.0f, 0.072f);
            temp.m_theme.controlBg = Rgba(1.0f, 1.0f, 1.0f, 0.064f);
            temp.m_theme.controlHoverBg = Rgba(1.0f, 1.0f, 1.0f, 0.095f);
            temp.m_theme.controlPressBg = Rgba(1.0f, 1.0f, 1.0f, 0.038f);
            temp.m_theme.controlBorder = Rgba(1.0f, 1.0f, 1.0f, 0.092f);
            temp.m_theme.controlStrongBorder = Rgba(1.0f, 1.0f, 1.0f, 0.56f);
            temp.m_theme.textPrimary = Rgba(1.0f, 1.0f, 1.0f, 0.96f);
            temp.m_theme.textSecondary = Rgba(1.0f, 1.0f, 1.0f, 0.72f);
            temp.m_theme.textTertiary = Rgba(1.0f, 1.0f, 1.0f, 0.50f);
            temp.m_theme.divider = Rgba(1.0f, 1.0f, 1.0f, 0.085f);
        } else {
            temp.m_theme.accent = HexRgba(0x005FB8, 1.0f);
            temp.m_theme.accentHover = HexRgba(0x1870C4, 1.0f);
            temp.m_theme.accentPress = HexRgba(0x004E98, 1.0f);
            temp.m_theme.textOnAccent = HexRgba(0xFFFFFF, 1.0f);
            temp.m_theme.fallbackBgTop = HexRgba(0xEEF3F9, 1.0f);
            temp.m_theme.fallbackBgBottom = HexRgba(0xF3F3F3, 1.0f);
            temp.m_theme.contentPaneBg = Rgba(1.0f, 1.0f, 1.0f, 0.54f);
            temp.m_theme.contentPaneBorder = Rgba(0.0f, 0.0f, 0.0f, 0.068f);
            temp.m_theme.cardBg = Rgba(1.0f, 1.0f, 1.0f, 0.72f);
            temp.m_theme.cardHoverBg = Rgba(1.0f, 1.0f, 1.0f, 0.88f);
            temp.m_theme.cardPressBg = Rgba(0.96f, 0.96f, 0.96f, 0.65f);
            temp.m_theme.cardBorder = Rgba(0.0f, 0.0f, 0.0f, 0.072f);
            temp.m_theme.cardTopBevel = Rgba(1.0f, 1.0f, 1.0f, 0.85f);
            temp.m_theme.subtleHoverBg = Rgba(0.0f, 0.0f, 0.0f, 0.042f);
            temp.m_theme.subtlePressBg = Rgba(0.0f, 0.0f, 0.0f, 0.028f);
            temp.m_theme.navSelectedBg = Rgba(0.0f, 0.0f, 0.0f, 0.052f);
            temp.m_theme.controlBg = Rgba(1.0f, 1.0f, 1.0f, 0.76f);
            temp.m_theme.controlHoverBg = Rgba(0.98f, 0.98f, 0.98f, 0.92f);
            temp.m_theme.controlPressBg = Rgba(0.94f, 0.94f, 0.94f, 0.70f);
            temp.m_theme.controlBorder = Rgba(0.0f, 0.0f, 0.0f, 0.11f);
            temp.m_theme.controlStrongBorder = Rgba(0.0f, 0.0f, 0.0f, 0.55f);
            temp.m_theme.textPrimary = Rgba(0.0f, 0.0f, 0.0f, 0.90f);
            temp.m_theme.textSecondary = Rgba(0.0f, 0.0f, 0.0f, 0.62f);
            temp.m_theme.textTertiary = Rgba(0.0f, 0.0f, 0.0f, 0.46f);
            temp.m_theme.divider = Rgba(0.0f, 0.0f, 0.0f, 0.075f);
        }
    }

    ComPtr<IDXGIDevice> dxgiDevice;
    if (FAILED(renderer.GetD3DDevice()->QueryInterface(IID_PPV_ARGS(&dxgiDevice)))) return false;
    if (FAILED(temp.m_d2dFactory->CreateDevice(dxgiDevice.Get(), &temp.m_d2dDevice))) return false;
    if (FAILED(temp.m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &temp.m_d2dContext))) return false;
    temp.m_d2dContext->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    temp.m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &temp.m_brush);

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(width);
    td.Height = static_cast<UINT>(height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;

    ComPtr<ID3D11Texture2D> rtTex;
    if (FAILED(renderer.GetD3DDevice()->CreateTexture2D(&td, nullptr, &rtTex))) return false;

    ComPtr<IDXGISurface> surf;
    if (FAILED(rtTex.As(&surf))) return false;

    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f,
        96.0f
    );
    ComPtr<ID2D1Bitmap1> targetBmp;
    if (FAILED(temp.m_d2dContext->CreateBitmapFromDxgiSurface(surf.Get(), &bp, &targetBmp))) return false;
    temp.m_d2dContext->SetTarget(targetBmp.Get());

    temp.m_d2dContext->BeginDraw();
    temp.RenderToContext(temp.m_d2dContext.Get(), static_cast<float>(width), static_cast<float>(height), 2.4f, false);
    if (FAILED(temp.m_d2dContext->EndDraw())) return false;

    D3D11_TEXTURE2D_DESC sd = td;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(renderer.GetD3DDevice()->CreateTexture2D(&sd, nullptr, &staging))) return false;

    ComPtr<ID3D11DeviceContext> d3dCtx;
    renderer.GetD3DDevice()->GetImmediateContext(&d3dCtx);
    d3dCtx->CopyResource(staging.Get(), rtTex.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(d3dCtx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
    bool ok = Write24BitBmp(bmpPath, width, height, static_cast<const uint8_t*>(mapped.pData), mapped.RowPitch);
    d3dCtx->Unmap(staging.Get(), 0);
    return ok;
}

bool SettingsWindow::RenderAnimStoryboardBmp(
    OverlayRenderer& renderer,
    const AppConfig& cfg,
    bool darkTheme,
    const std::wstring& outDir
) {
    if (!renderer.GetD3DDevice()) return false;
    const int width = 840;
    const int height = 656;

    SettingsWindow temp;
    AppConfig localCfg = cfg;
    localCfg.snowStyle = SnowStyle::Classic;
    localCfg.showSnow = true;
    localCfg.showGarland = true;

    temp.m_renderer = &renderer;
    temp.m_config = &localCfg;
    temp.m_page = SettingsPage::Overview;
    temp.m_dpiScale = 1.0f;
    temp.m_pixelWidth = width;
    temp.m_pixelHeight = height;
    temp.m_isPreviewMode = false;
    temp.m_autostartCached = ConfigManager::IsAutoStartEnabled();

    if (!temp.CreateD2DFactoryAndFonts()) return false;
    temp.InitHeroParticles();
    temp.RefreshSystemTheme(false);
    if (temp.m_theme.dark != darkTheme) {
        temp.m_theme.dark = darkTheme;
        if (darkTheme) {
            temp.m_theme.accent = HexRgba(0x60CDFF, 1.0f);
            temp.m_theme.accentHover = HexRgba(0x7AD6FF, 1.0f);
            temp.m_theme.accentPress = HexRgba(0x4AB8EB, 1.0f);
            temp.m_theme.textOnAccent = HexRgba(0x0B0F14, 1.0f);
            temp.m_theme.fallbackBgTop = HexRgba(0x1C2026, 1.0f);
            temp.m_theme.fallbackBgBottom = HexRgba(0x202020, 1.0f);
            temp.m_theme.contentPaneBg = Rgba(0.15f, 0.16f, 0.18f, 0.44f);
            temp.m_theme.contentPaneBorder = Rgba(1.0f, 1.0f, 1.0f, 0.068f);
            temp.m_theme.cardBg = Rgba(1.0f, 1.0f, 1.0f, 0.052f);
            temp.m_theme.cardHoverBg = Rgba(1.0f, 1.0f, 1.0f, 0.084f);
            temp.m_theme.cardPressBg = Rgba(1.0f, 1.0f, 1.0f, 0.036f);
            temp.m_theme.cardBorder = Rgba(0.0f, 0.0f, 0.0f, 0.16f);
            temp.m_theme.cardTopBevel = Rgba(1.0f, 1.0f, 1.0f, 0.082f);
            temp.m_theme.subtleHoverBg = Rgba(1.0f, 1.0f, 1.0f, 0.062f);
            temp.m_theme.subtlePressBg = Rgba(1.0f, 1.0f, 1.0f, 0.042f);
            temp.m_theme.navSelectedBg = Rgba(1.0f, 1.0f, 1.0f, 0.072f);
            temp.m_theme.controlBg = Rgba(1.0f, 1.0f, 1.0f, 0.064f);
            temp.m_theme.controlHoverBg = Rgba(1.0f, 1.0f, 1.0f, 0.095f);
            temp.m_theme.controlPressBg = Rgba(1.0f, 1.0f, 1.0f, 0.038f);
            temp.m_theme.controlBorder = Rgba(1.0f, 1.0f, 1.0f, 0.092f);
            temp.m_theme.controlStrongBorder = Rgba(1.0f, 1.0f, 1.0f, 0.56f);
            temp.m_theme.textPrimary = Rgba(1.0f, 1.0f, 1.0f, 0.96f);
            temp.m_theme.textSecondary = Rgba(1.0f, 1.0f, 1.0f, 0.72f);
            temp.m_theme.textTertiary = Rgba(1.0f, 1.0f, 1.0f, 0.50f);
            temp.m_theme.divider = Rgba(1.0f, 1.0f, 1.0f, 0.085f);
        } else {
            temp.m_theme.accent = HexRgba(0x005FB8, 1.0f);
            temp.m_theme.accentHover = HexRgba(0x1870C4, 1.0f);
            temp.m_theme.accentPress = HexRgba(0x004E98, 1.0f);
            temp.m_theme.textOnAccent = HexRgba(0xFFFFFF, 1.0f);
            temp.m_theme.fallbackBgTop = HexRgba(0xEEF3F9, 1.0f);
            temp.m_theme.fallbackBgBottom = HexRgba(0xF3F3F3, 1.0f);
            temp.m_theme.contentPaneBg = Rgba(1.0f, 1.0f, 1.0f, 0.54f);
            temp.m_theme.contentPaneBorder = Rgba(0.0f, 0.0f, 0.0f, 0.068f);
            temp.m_theme.cardBg = Rgba(1.0f, 1.0f, 1.0f, 0.72f);
            temp.m_theme.cardHoverBg = Rgba(1.0f, 1.0f, 1.0f, 0.88f);
            temp.m_theme.cardPressBg = Rgba(0.96f, 0.96f, 0.96f, 0.65f);
            temp.m_theme.cardBorder = Rgba(0.0f, 0.0f, 0.0f, 0.072f);
            temp.m_theme.cardTopBevel = Rgba(1.0f, 1.0f, 1.0f, 0.85f);
            temp.m_theme.subtleHoverBg = Rgba(0.0f, 0.0f, 0.0f, 0.042f);
            temp.m_theme.subtlePressBg = Rgba(0.0f, 0.0f, 0.0f, 0.028f);
            temp.m_theme.navSelectedBg = Rgba(0.0f, 0.0f, 0.0f, 0.052f);
            temp.m_theme.controlBg = Rgba(1.0f, 1.0f, 1.0f, 0.76f);
            temp.m_theme.controlHoverBg = Rgba(0.98f, 0.98f, 0.98f, 0.92f);
            temp.m_theme.controlPressBg = Rgba(0.94f, 0.94f, 0.94f, 0.70f);
            temp.m_theme.controlBorder = Rgba(0.0f, 0.0f, 0.0f, 0.11f);
            temp.m_theme.controlStrongBorder = Rgba(0.0f, 0.0f, 0.0f, 0.55f);
            temp.m_theme.textPrimary = Rgba(0.0f, 0.0f, 0.0f, 0.90f);
            temp.m_theme.textSecondary = Rgba(0.0f, 0.0f, 0.0f, 0.62f);
            temp.m_theme.textTertiary = Rgba(0.0f, 0.0f, 0.0f, 0.46f);
            temp.m_theme.divider = Rgba(0.0f, 0.0f, 0.0f, 0.075f);
        }
    }

    ComPtr<IDXGIDevice> dxgiDevice;
    if (FAILED(renderer.GetD3DDevice()->QueryInterface(IID_PPV_ARGS(&dxgiDevice)))) return false;
    if (FAILED(temp.m_d2dFactory->CreateDevice(dxgiDevice.Get(), &temp.m_d2dDevice))) return false;
    if (FAILED(temp.m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &temp.m_d2dContext))) return false;
    temp.m_d2dContext->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    temp.m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &temp.m_brush);

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(width);
    td.Height = static_cast<UINT>(height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;

    ComPtr<ID3D11Texture2D> rtTex;
    if (FAILED(renderer.GetD3DDevice()->CreateTexture2D(&td, nullptr, &rtTex))) return false;

    ComPtr<IDXGISurface> surf;
    if (FAILED(rtTex.As(&surf))) return false;

    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f,
        96.0f
    );
    ComPtr<ID2D1Bitmap1> targetBmp;
    if (FAILED(temp.m_d2dContext->CreateBitmapFromDxgiSurface(surf.Get(), &bp, &targetBmp))) return false;
    temp.m_d2dContext->SetTarget(targetBmp.Get());

    D3D11_TEXTURE2D_DESC sd = td;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(renderer.GetD3DDevice()->CreateTexture2D(&sd, nullptr, &staging))) return false;

    ComPtr<ID3D11DeviceContext> d3dCtx;
    renderer.GetD3DDevice()->GetImmediateContext(&d3dCtx);

    auto capture = [&](const std::wstring& file, float totalT) -> bool {
        temp.m_d2dContext->BeginDraw();
        temp.RenderToContext(temp.m_d2dContext.Get(), static_cast<float>(width), static_cast<float>(height), totalT, false);
        if (FAILED(temp.m_d2dContext->EndDraw())) return false;
        d3dCtx->CopyResource(staging.Get(), rtTex.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(d3dCtx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
        bool ok = Write24BitBmp(outDir + L"\\" + file, width, height, static_cast<const uint8_t*>(mapped.pData), mapped.RowPitch);
        d3dCtx->Unmap(staging.Get(), 0);
        return ok;
    };

    temp.StepAnimations(0.0f);
    temp.m_d2dContext->BeginDraw();
    temp.RenderToContext(temp.m_d2dContext.Get(), static_cast<float>(width), static_cast<float>(height), 2.0f, false);
    temp.m_d2dContext->EndDraw();

    localCfg.showSnow = false;
    localCfg.showGarland = false;
    localCfg.snowStyle = SnowStyle::MinimalDots;
    temp.m_hoverId = CID_OV_SNOW;
    temp.TriggerFeedback(CID_ACT_CLEAR_SNOW, AB_ClearSnow, 0.35f, 0.52f);
    temp.TriggerFeedback(CID_ACT_DROP_ICICLES, AB_DropIcicles, 0.50f, 0.50f);
    temp.TriggerFeedback(CID_ACT_REGROW_ICICLES, AB_RegrowIcicles, 0.60f, 0.50f);

    bool ok = true;
    const float dt = 1.0f / 60.0f;
    for (int f = 1; f <= 85; ++f) {
        temp.StepAnimations(dt);
        const float t = 2.0f + static_cast<float>(f) * dt;
        if (f == 4)  ok &= capture(L"anim_01_early_sweep_midflight.bmp", t);
        if (f == 12) ok &= capture(L"anim_02_check_drawin.bmp", t);
        if (f == 22) ok &= capture(L"anim_03_settled_done.bmp", t);
        if (f == 76) ok &= capture(L"anim_04_smooth_return.bmp", t);
    }
    return ok;
}
