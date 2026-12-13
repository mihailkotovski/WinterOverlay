#include "tray.h"
#include "resource.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace {

constexpr wchar_t kTrayClassName[] = L"WinterOverlayTrayHostClass";
constexpr UINT kTrayCallbackMsg = WM_APP + 10;
constexpr UINT kTrayIconId = 1001;

enum MenuCmd : UINT {
    ID_OPEN_SETTINGS = 1999,
    ID_PAUSE,

    ID_TOGGLE_SNOW = 2001,
    ID_TOGGLE_WINDOW_SNOW,
    ID_TOGGLE_UI_SNOW,
    ID_TOGGLE_CORNER_FROST,
    ID_TOGGLE_DEEP_CORNER_FROST,
    ID_TOGGLE_GARLAND,
    ID_TOGGLE_ICICLES,
    ID_TOGGLE_WINDOW_ICICLES,
    ID_TOGGLE_LIVE_WEATHER,

    ID_ACTION_CLEAR_SNOW = 2051,
    ID_ACTION_DROP_ICICLES,
    ID_ACTION_REGROW_ICICLES,

    ID_SNOW_LIGHT = 2101,
    ID_SNOW_MEDIUM,
    ID_SNOW_BLIZZARD,

    ID_SNOW_STYLE_CLASSIC = 2151,
    ID_SNOW_STYLE_SNOWSTORM,
    ID_SNOW_STYLE_MINIMAL_DOTS,

    ID_SNOW_SHAPE_CLASSIC = 2161,
    ID_SNOW_SHAPE_ORGANIC,
    ID_SNOW_SHAPE_GEOMETRIC,

    ID_CLICK_OFF = 2171,
    ID_CLICK_FIREWORKS,
    ID_CLICK_SNOWFLAKES,
    ID_CLICK_MIXED,

    ID_PALETTE_CLASSIC = 2201,
    ID_PALETTE_WARM_WHITE,
    ID_PALETTE_WINTER_ICE,

    ID_MODE_TWINKLE = 2301,
    ID_MODE_WAVE,
    ID_MODE_CHASE,
    ID_MODE_STEADY,

    ID_OPACITY_100 = 2401,
    ID_OPACITY_75,
    ID_OPACITY_50,

    ID_FPS_30 = 2501,
    ID_FPS_60,
    ID_FPS_VSYNC,

    ID_TOGGLE_FULLSCREEN_PAUSE = 2601,
    ID_TOGGLE_MOUSE_INTERACT,
    ID_TOGGLE_SOUND,
    ID_TOGGLE_AUTOSTART,
    ID_TOGGLE_SCREENSHOTS,
    ID_TOGGLE_ABOVE_TOPMOST,

    ID_EXIT = 2999
};

float SdSegment2D(float px, float py, float ax, float ay, float bx, float by) {
    float pax = px - ax;
    float pay = py - ay;
    float bax = bx - ax;
    float bay = by - ay;
    float denom = bax * bax + bay * bay;
    float h = (denom > 1e-6f) ? std::clamp((pax * bax + pay * bay) / denom, 0.0f, 1.0f) : 0.0f;
    float dx = pax - bax * h;
    float dy = pay - bay * h;
    return std::hypot(dx, dy);
}

}

TrayController::~TrayController() {
    Destroy();
}

UINT TrayController::GetShowSettingsMessage() {
    static UINT msg = RegisterWindowMessageW(L"WinterOverlay_ShowSettingsWindow");
    return msg;
}

HICON TrayController::LoadAppIcon(HINSTANCE hInstance, int size) {
    const int kSize = std::clamp(size, 16, 256);
    if (hInstance) {
        HICON resIcon = static_cast<HICON>(LoadImageW(
            hInstance,
            MAKEINTRESOURCEW(IDI_APP_ICON),
            IMAGE_ICON,
            kSize,
            kSize,
            LR_DEFAULTCOLOR
        ));
        if (resIcon) {
            return resIcon;
        }
    }
    return CreateSnowflakeIcon(kSize);
}

HICON TrayController::CreateSnowflakeIcon(int size) {
    const int kSize = std::clamp(size, 16, 128);

    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = kSize;
    bi.bV5Height = -kSize;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask   = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask  = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC hdc = GetDC(nullptr);
    HBITMAP colorBmp = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, hdc);
    if (!colorBmp || !bits) {
        return LoadIconW(nullptr, IDI_APPLICATION);
    }

    auto* pixels = static_cast<uint32_t*>(bits);
    constexpr float kPi = 3.14159265f;
    constexpr float kSector = kPi / 3.0f;

    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            float nx = ((static_cast<float>(x) + 0.5f) / static_cast<float>(kSize)) * 2.0f - 1.0f;
            float ny = ((static_cast<float>(y) + 0.5f) / static_cast<float>(kSize)) * 2.0f - 1.0f;
            float r = std::hypot(nx, ny);

            float bgMask = std::clamp((0.94f - r) / 0.08f, 0.0f, 1.0f);
            float rimMask = std::clamp((0.94f - std::abs(r - 0.87f) * 14.0f), 0.0f, 1.0f) * bgMask;

            float bgR = 0.14f + 0.12f * (1.0f - r) + 0.25f * rimMask;
            float bgG = 0.36f + 0.22f * (1.0f - r) + 0.30f * rimMask;
            float bgB = 0.66f + 0.26f * (1.0f - r) + 0.24f * rimMask;

            float angle = std::atan2(ny, nx);
            float folded = std::fmod(angle / kSector + 6.5f, 1.0f) * kSector - kSector * 0.5f;
            float a = std::abs(folded);
            float qx = std::cos(a) * r;
            float qy = std::sin(a) * r;

            float d = SdSegment2D(qx, qy, 0.0f, 0.0f, 0.68f, 0.0f) - 0.055f;
            d = std::min(d, SdSegment2D(qx, qy, 0.32f, 0.0f, 0.45f, 0.22f) - 0.042f);
            d = std::min(d, SdSegment2D(qx, qy, 0.50f, 0.0f, 0.59f, 0.15f) - 0.038f);

            float snowMask = std::clamp((0.03f - d) / 0.06f, 0.0f, 1.0f);

            float outR = bgR * (1.0f - snowMask) + 1.0f * snowMask;
            float outG = bgG * (1.0f - snowMask) + 1.0f * snowMask;
            float outB = bgB * (1.0f - snowMask) + 1.0f * snowMask;
            float outA = std::max(bgMask * 0.95f, snowMask);

            uint8_t cr = static_cast<uint8_t>(std::clamp(outR, 0.0f, 1.0f) * 255.0f);
            uint8_t cg = static_cast<uint8_t>(std::clamp(outG, 0.0f, 1.0f) * 255.0f);
            uint8_t cb = static_cast<uint8_t>(std::clamp(outB, 0.0f, 1.0f) * 255.0f);
            uint8_t ca = static_cast<uint8_t>(std::clamp(outA, 0.0f, 1.0f) * 255.0f);

            pixels[y * kSize + x] = (static_cast<uint32_t>(ca) << 24) |
                                    (static_cast<uint32_t>(cr) << 16) |
                                    (static_cast<uint32_t>(cg) << 8) |
                                    static_cast<uint32_t>(cb);
        }
    }

    HBITMAP maskBmp = CreateBitmap(kSize, kSize, 1, 1, nullptr);

    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = maskBmp;
    ii.hbmColor = colorBmp;
    HICON icon = CreateIconIndirect(&ii);

    DeleteObject(maskBmp);
    DeleteObject(colorBmp);
    return icon ? icon : LoadIconW(nullptr, IDI_APPLICATION);
}

bool TrayController::Create(
    HINSTANCE hInstance,
    AppConfig* config,
    ConfigChangedCallback onConfigChanged,
    DisplayChangedCallback onDisplayChanged,
    ActionCallback onAction,
    OpenSettingsCallback onOpenSettings,
    ExitCallback onExit
) {
    m_config = config;
    m_onConfigChanged = std::move(onConfigChanged);
    m_onDisplayChanged = std::move(onDisplayChanged);
    m_onAction = std::move(onAction);
    m_onOpenSettings = std::move(onOpenSettings);
    m_onExit = std::move(onExit);

    m_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");
    m_showSettingsMsg = GetShowSettingsMessage();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &TrayController::WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = kTrayClassName;
    RegisterClassExW(&wc);

    m_hwnd = CreateWindowExW(
        0,
        kTrayClassName,
        L"WinterOverlayTrayHost",
        WS_OVERLAPPED,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        hInstance,
        this
    );
    if (!m_hwnd) {
        return false;
    }

    const int trayIconSize = std::max(16, GetSystemMetrics(SM_CXSMICON));
    m_icon = LoadAppIcon(hInstance, trayIconSize);
    AddTrayIcon();
    return true;
}

void TrayController::Destroy() {
    RemoveTrayIcon();
    if (m_icon) {
        DestroyIcon(m_icon);
        m_icon = nullptr;
    }
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
}

void TrayController::AddTrayIcon() {
    if (!m_hwnd) return;
    std::memset(&m_nid, 0, sizeof(m_nid));
    m_nid.cbSize = sizeof(m_nid);
    m_nid.hWnd = m_hwnd;
    m_nid.uID = kTrayIconId;
    m_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    m_nid.uCallbackMessage = kTrayCallbackMsg;
    m_nid.hIcon = m_icon;
    wcscpy_s(m_nid.szTip, L"WinterOverlay — Снег, гирлянда и сосульки");

    m_iconAdded = Shell_NotifyIconW(NIM_ADD, &m_nid) == TRUE;
}

void TrayController::RemoveTrayIcon() {
    if (m_iconAdded) {
        Shell_NotifyIconW(NIM_DELETE, &m_nid);
        m_iconAdded = false;
    }
}

void TrayController::ShowContextMenu() {
    if (!m_config || !m_hwnd) return;

    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    auto addToggle = [](HMENU m, UINT id, const wchar_t* text, bool checked) {
        AppendMenuW(m, MF_STRING | (checked ? MF_CHECKED : MF_UNCHECKED), id, text);
    };

    AppendMenuW(menu, MF_STRING, ID_OPEN_SETTINGS, L"Открыть настройки...");
    SetMenuDefaultItem(menu, ID_OPEN_SETTINGS, FALSE);
    AppendMenuW(menu, MF_STRING, ID_PAUSE, m_config->paused ? L"Возобновить" : L"Приостановить");
    if (!m_config->paused && !m_config->EffectCount()) EnableMenuItem(menu, ID_PAUSE, MF_GRAYED);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    addToggle(menu, ID_TOGGLE_SNOW,           L"Снег",                             m_config->showSnow);
    addToggle(menu, ID_TOGGLE_LIVE_WEATHER,   L"Живая погода (циклы ветра)",       m_config->liveWeather);
    addToggle(menu, ID_TOGGLE_WINDOW_SNOW,    L"Сугробы на окнах и панели задач",  m_config->showWindowSnow);
    addToggle(menu, ID_TOGGLE_UI_SNOW,        L"Снег на элементах внутри окон",    m_config->showUiElementSnow);
    addToggle(menu, ID_TOGGLE_CORNER_FROST,      L"Иней по углам экрана",             m_config->showCornerFrost);
    addToggle(menu, ID_TOGGLE_DEEP_CORNER_FROST, L"Широкое распространение инея",     m_config->deepCornerFrost);
    addToggle(menu, ID_TOGGLE_GARLAND,        L"Гирлянда",                         m_config->showGarland);
    addToggle(menu, ID_TOGGLE_ICICLES,        L"Сосульки",                         m_config->showIcicles);
    addToggle(menu, ID_TOGGLE_WINDOW_ICICLES, L"Сосульки на окнах",                m_config->showWindowIcicles);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    AppendMenuW(menu, MF_STRING, ID_ACTION_CLEAR_SNOW,     L"Смахнуть весь снег");
    AppendMenuW(menu, MF_STRING, ID_ACTION_DROP_ICICLES,   L"Сбросить все сосульки");
    AppendMenuW(menu, MF_STRING, ID_ACTION_REGROW_ICICLES, L"Вырастить сосульки заново");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    HMENU snowStyleMenu = CreatePopupMenu();
    addToggle(snowStyleMenu, ID_SNOW_STYLE_CLASSIC,      L"Снежинки (Классика)", m_config->snowStyle == SnowStyle::Classic);
    addToggle(snowStyleMenu, ID_SNOW_STYLE_SNOWSTORM,    L"Пурга (Вихрь снега)", m_config->snowStyle == SnowStyle::Snowstorm);
    addToggle(snowStyleMenu, ID_SNOW_STYLE_MINIMAL_DOTS, L"Точки (Минимализм)",  m_config->snowStyle == SnowStyle::MinimalDots);
    AppendMenuW(menu, MF_POPUP | (m_config->showSnow ? 0 : MF_GRAYED), reinterpret_cast<UINT_PTR>(snowStyleMenu), L"Вид снега");

    HMENU snowShapeMenu = CreatePopupMenu();
    const bool inClassic = (m_config->snowStyle == SnowStyle::Classic);
    addToggle(snowShapeMenu, ID_SNOW_SHAPE_CLASSIC,   L"Классическая (Кристалл)", inClassic && m_config->snowShape == SnowShape::Classic);
    addToggle(snowShapeMenu, ID_SNOW_SHAPE_ORGANIC,   L"Плавная (6 лучей)",       inClassic && m_config->snowShape == SnowShape::Organic);
    addToggle(snowShapeMenu, ID_SNOW_SHAPE_GEOMETRIC, L"Геометрическая (3 луча)", inClassic && m_config->snowShape == SnowShape::Geometric);
    AppendMenuW(menu, MF_POPUP | (m_config->showSnow && inClassic ? 0 : MF_GRAYED), reinterpret_cast<UINT_PTR>(snowShapeMenu), L"Форма снежинок");

    HMENU snowMenu = CreatePopupMenu();
    addToggle(snowMenu, ID_SNOW_LIGHT,    L"Лёгкий",  m_config->snowDensity == SnowDensity::Light);
    addToggle(snowMenu, ID_SNOW_MEDIUM,   L"Средний", m_config->snowDensity == SnowDensity::Medium);
    addToggle(snowMenu, ID_SNOW_BLIZZARD, L"Метель",  m_config->snowDensity == SnowDensity::Blizzard);
    AppendMenuW(menu, MF_POPUP | (m_config->showSnow ? 0 : MF_GRAYED), reinterpret_cast<UINT_PTR>(snowMenu), L"Интенсивность снега");

    HMENU clickMenu = CreatePopupMenu();
    addToggle(clickMenu, ID_CLICK_OFF,        L"Выкл",                    !m_config->showClickEffects);
    addToggle(clickMenu, ID_CLICK_FIREWORKS,  L"Фейерверк",               m_config->showClickEffects && m_config->clickEffectStyle == ClickEffectStyle::Fireworks);
    addToggle(clickMenu, ID_CLICK_SNOWFLAKES, L"Снежинки",                m_config->showClickEffects && m_config->clickEffectStyle == ClickEffectStyle::Snowflakes);
    addToggle(clickMenu, ID_CLICK_MIXED,      L"Микс (фейерверк + снег)", m_config->showClickEffects && m_config->clickEffectStyle == ClickEffectStyle::Mixed);
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(clickMenu), L"Эффект при клике");

    HMENU palMenu = CreatePopupMenu();
    addToggle(palMenu, ID_PALETTE_CLASSIC,    L"Классическая", m_config->garlandPalette == GarlandPalette::Classic);
    addToggle(palMenu, ID_PALETTE_WARM_WHITE, L"Тёплый белый", m_config->garlandPalette == GarlandPalette::WarmWhite);
    addToggle(palMenu, ID_PALETTE_WINTER_ICE, L"Зимний лёд",   m_config->garlandPalette == GarlandPalette::WinterIce);
    AppendMenuW(menu, MF_POPUP | (m_config->showGarland ? 0 : MF_GRAYED), reinterpret_cast<UINT_PTR>(palMenu), L"Цвета гирлянды");

    HMENU modeMenu = CreatePopupMenu();
    addToggle(modeMenu, ID_MODE_TWINKLE, L"Мерцание",     m_config->garlandMode == GarlandMode::Twinkle);
    addToggle(modeMenu, ID_MODE_WAVE,    L"Волна",        m_config->garlandMode == GarlandMode::Wave);
    addToggle(modeMenu, ID_MODE_CHASE,   L"Бегущие огни", m_config->garlandMode == GarlandMode::Chase);
    addToggle(modeMenu, ID_MODE_STEADY,  L"Статичный",    m_config->garlandMode == GarlandMode::Steady);
    AppendMenuW(menu, MF_POPUP | (m_config->showGarland ? 0 : MF_GRAYED), reinterpret_cast<UINT_PTR>(modeMenu), L"Режим гирлянды");

    HMENU opMenu = CreatePopupMenu();
    int opPct = static_cast<int>(m_config->opacity * 100.0f + 0.5f);
    addToggle(opMenu, ID_OPACITY_100, L"100%", opPct == 100);
    addToggle(opMenu, ID_OPACITY_75,  L"75%",  opPct == 75);
    addToggle(opMenu, ID_OPACITY_50,  L"50%",  opPct == 50);
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(opMenu), L"Непрозрачность");

    HMENU fpsMenu = CreatePopupMenu();
    addToggle(fpsMenu, ID_FPS_30,    L"30 FPS (Экономный)",     m_config->fpsLimit == FpsLimit::Fps30);
    addToggle(fpsMenu, ID_FPS_60,    L"60 FPS (Рекомендуется)", m_config->fpsLimit == FpsLimit::Fps60);
    addToggle(fpsMenu, ID_FPS_VSYNC, L"VSync (Частота экрана)", m_config->fpsLimit == FpsLimit::VSync);
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(fpsMenu), L"Частота кадров");

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    addToggle(menu, ID_TOGGLE_FULLSCREEN_PAUSE, L"Пауза в полноэкранных играх",         m_config->pauseInFullscreen);
    addToggle(menu, ID_TOGGLE_MOUSE_INTERACT,   L"Интерактив с курсором (снег/сосульки)", m_config->mouseInteraction);
    addToggle(menu, ID_TOGGLE_SOUND,            L"Звуковые эффекты (хрусталь/снег)",    m_config->soundEffects);
    addToggle(menu, ID_TOGGLE_SCREENSHOTS,      L"Оверлей на скриншотах и записях",       m_config->showInScreenshots);
    addToggle(menu, ID_TOGGLE_ABOVE_TOPMOST,    L"Поверх закреплённых окон",              m_config->showAboveTopmost);
    addToggle(menu, ID_TOGGLE_AUTOSTART,        L"Автозапуск с Windows",                 ConfigManager::IsAutoStartEnabled());

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_EXIT, L"Выход");

    if (!m_config->showSnow) EnableMenuItem(menu, ID_TOGGLE_LIVE_WEATHER, MF_GRAYED);
    if (!m_config->showSnow && !m_config->HasSnowCaps() && !m_config->showGarland &&
        !m_config->showIcicles && !m_config->showCornerFrost)
        EnableMenuItem(menu, ID_TOGGLE_MOUSE_INTERACT, MF_GRAYED);
    if (!m_config->showCornerFrost) EnableMenuItem(menu, ID_TOGGLE_DEEP_CORNER_FROST, MF_GRAYED);
    if (!m_config->showIcicles || !m_config->showWindowSnow)
        EnableMenuItem(menu, ID_TOGGLE_WINDOW_ICICLES, MF_GRAYED);
    if (!m_config->HasSnowCaps() || m_config->paused) EnableMenuItem(menu, ID_ACTION_CLEAR_SNOW, MF_GRAYED);
    if (!m_config->showIcicles || m_config->paused) {
        EnableMenuItem(menu, ID_ACTION_DROP_ICICLES, MF_GRAYED);
        EnableMenuItem(menu, ID_ACTION_REGROW_ICICLES, MF_GRAYED);
    }

    POINT pt{};
    GetCursorPos(&pt);

    SetForegroundWindow(m_hwnd);
    UINT cmd = TrackPopupMenuEx(
        menu,
        TPM_RIGHTALIGN | TPM_BOTTOMALIGN | TPM_RETURNCMD | TPM_NONOTIFY,
        pt.x,
        pt.y,
        m_hwnd,
        nullptr
    );
    PostMessageW(m_hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);

    if (cmd != 0) {
        HandleMenuCommand(cmd);
    }
}

void TrayController::HandleMenuCommand(UINT cmdId) {
    if (!m_config) return;

    bool changed = true;
    switch (cmdId) {
    case ID_PAUSE:
        m_config->paused = !m_config->paused;
        if (m_onConfigChanged) m_onConfigChanged();
        return;
    case ID_OPEN_SETTINGS:
        changed = false;
        if (m_onOpenSettings) m_onOpenSettings();
        break;
    case ID_TOGGLE_SNOW:           m_config->showSnow = !m_config->showSnow; break;
    case ID_TOGGLE_LIVE_WEATHER:   m_config->liveWeather = !m_config->liveWeather; break;
    case ID_TOGGLE_WINDOW_SNOW:    m_config->showWindowSnow = !m_config->showWindowSnow; break;
    case ID_TOGGLE_UI_SNOW:        m_config->showUiElementSnow = !m_config->showUiElementSnow; break;
    case ID_TOGGLE_CORNER_FROST:   m_config->showCornerFrost = !m_config->showCornerFrost; break;
    case ID_TOGGLE_DEEP_CORNER_FROST:
        m_config->deepCornerFrost = !m_config->deepCornerFrost;
        if (m_config->deepCornerFrost) {
            m_config->showCornerFrost = true;
        }
        break;
    case ID_TOGGLE_GARLAND:        m_config->showGarland = !m_config->showGarland; break;
    case ID_TOGGLE_ICICLES:        m_config->showIcicles = !m_config->showIcicles; break;
    case ID_TOGGLE_WINDOW_ICICLES: m_config->showWindowIcicles = !m_config->showWindowIcicles; break;

    case ID_ACTION_CLEAR_SNOW:
        changed = false;
        if (m_onAction) m_onAction(TrayAction::ClearAllSnow);
        break;
    case ID_ACTION_DROP_ICICLES:
        changed = false;
        if (m_onAction) m_onAction(TrayAction::DropAllIcicles);
        break;
    case ID_ACTION_REGROW_ICICLES:
        changed = false;
        if (m_onAction) m_onAction(TrayAction::RegrowAllIcicles);
        break;

    case ID_SNOW_LIGHT:    m_config->snowDensity = SnowDensity::Light; break;
    case ID_SNOW_MEDIUM:   m_config->snowDensity = SnowDensity::Medium; break;
    case ID_SNOW_BLIZZARD: m_config->snowDensity = SnowDensity::Blizzard; break;

    case ID_SNOW_STYLE_CLASSIC:      m_config->snowStyle = SnowStyle::Classic; break;
    case ID_SNOW_STYLE_SNOWSTORM:    m_config->snowStyle = SnowStyle::Snowstorm; break;
    case ID_SNOW_STYLE_MINIMAL_DOTS: m_config->snowStyle = SnowStyle::MinimalDots; break;

    case ID_SNOW_SHAPE_CLASSIC:
        m_config->snowStyle = SnowStyle::Classic;
        m_config->snowShape = SnowShape::Classic;
        break;
    case ID_SNOW_SHAPE_ORGANIC:
        m_config->snowStyle = SnowStyle::Classic;
        m_config->snowShape = SnowShape::Organic;
        break;
    case ID_SNOW_SHAPE_GEOMETRIC:
        m_config->snowStyle = SnowStyle::Classic;
        m_config->snowShape = SnowShape::Geometric;
        break;

    case ID_CLICK_OFF:
        m_config->showClickEffects = false;
        break;
    case ID_CLICK_FIREWORKS:
        m_config->showClickEffects = true;
        m_config->clickEffectStyle = ClickEffectStyle::Fireworks;
        break;
    case ID_CLICK_SNOWFLAKES:
        m_config->showClickEffects = true;
        m_config->clickEffectStyle = ClickEffectStyle::Snowflakes;
        break;
    case ID_CLICK_MIXED:
        m_config->showClickEffects = true;
        m_config->clickEffectStyle = ClickEffectStyle::Mixed;
        break;

    case ID_PALETTE_CLASSIC:    m_config->garlandPalette = GarlandPalette::Classic; break;
    case ID_PALETTE_WARM_WHITE: m_config->garlandPalette = GarlandPalette::WarmWhite; break;
    case ID_PALETTE_WINTER_ICE: m_config->garlandPalette = GarlandPalette::WinterIce; break;

    case ID_MODE_TWINKLE: m_config->garlandMode = GarlandMode::Twinkle; break;
    case ID_MODE_WAVE:    m_config->garlandMode = GarlandMode::Wave; break;
    case ID_MODE_CHASE:   m_config->garlandMode = GarlandMode::Chase; break;
    case ID_MODE_STEADY:  m_config->garlandMode = GarlandMode::Steady; break;

    case ID_OPACITY_100: m_config->opacity = 1.0f; break;
    case ID_OPACITY_75:  m_config->opacity = 0.75f; break;
    case ID_OPACITY_50:  m_config->opacity = 0.50f; break;

    case ID_FPS_30:    m_config->fpsLimit = FpsLimit::Fps30; break;
    case ID_FPS_60:    m_config->fpsLimit = FpsLimit::Fps60; break;
    case ID_FPS_VSYNC: m_config->fpsLimit = FpsLimit::VSync; break;

    case ID_TOGGLE_FULLSCREEN_PAUSE:
        m_config->pauseInFullscreen = !m_config->pauseInFullscreen;
        break;
    case ID_TOGGLE_MOUSE_INTERACT:
        m_config->mouseInteraction = !m_config->mouseInteraction;
        break;
    case ID_TOGGLE_SOUND:
        m_config->soundEffects = !m_config->soundEffects;
        break;
    case ID_TOGGLE_SCREENSHOTS:
        m_config->showInScreenshots = !m_config->showInScreenshots;
        break;
    case ID_TOGGLE_ABOVE_TOPMOST:
        m_config->showAboveTopmost = !m_config->showAboveTopmost;
        break;
    case ID_TOGGLE_AUTOSTART:
        ConfigManager::SetAutoStartEnabled(!ConfigManager::IsAutoStartEnabled());
        changed = false;
        if (m_onConfigChanged) m_onConfigChanged();
        break;
    case ID_EXIT:
        changed = false;
        if (m_onExit) m_onExit();
        break;
    default:
        changed = false;
        break;
    }

    if (changed) {
        ConfigManager::Save(*m_config);
        if (m_onConfigChanged) {
            m_onConfigChanged();
        }
    }
}

LRESULT CALLBACK TrayController::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    TrayController* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<TrayController*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<TrayController*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT TrayController::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == m_taskbarCreatedMsg && m_taskbarCreatedMsg != 0) {
        AddTrayIcon();
        return 0;
    }
    if (msg == m_showSettingsMsg && m_showSettingsMsg != 0) {
        if (m_onOpenSettings) {
            m_onOpenSettings();
        }
        return 0;
    }

    switch (msg) {
    case kTrayCallbackMsg:
        if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
            if (m_onOpenSettings) {
                m_onOpenSettings();
            }
        } else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
            ShowContextMenu();
        }
        return 0;
    case WM_DISPLAYCHANGE:
        if (m_onDisplayChanged) {
            m_onDisplayChanged();
        }
        return 0;
    case WM_CLOSE:
        if (m_onExit) m_onExit();
        return 0;
    default:
        return DefWindowProcW(m_hwnd, msg, wParam, lParam);
    }
}
