#include "config.h"
#include "overlay_window.h"
#include "renderer.h"
#include "scene.h"
#include "settings_window.h"
#include "sound.h"
#include "tray.h"
#include "window_tracker.h"

#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {

using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);

float QueryMonitorDpiScale(HMONITOR hMon) {
    static HMODULE shcore = LoadLibraryW(L"Shcore.dll");
    static auto fn = shcore
        ? reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(shcore, "GetDpiForMonitor"))
        : nullptr;

    if (fn) {
        UINT dpiX = 96;
        UINT dpiY = 96;
        if (SUCCEEDED(fn(hMon, 0, &dpiX, &dpiY)) && dpiX > 0) {
            return static_cast<float>(dpiX) / 96.0f;
        }
    }
    return 1.0f;
}

std::vector<MonitorInfoData> EnumerateAllMonitors() {
    std::vector<MonitorInfoData> list;
    EnumDisplayMonitors(
        nullptr,
        nullptr,
        [](HMONITOR hMon, HDC, LPRECT, LPARAM lParam) -> BOOL {
            auto* out = reinterpret_cast<std::vector<MonitorInfoData>*>(lParam);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hMon, &mi)) {
                MonitorInfoData data{};
                data.handle = hMon;
                data.bounds = mi.rcMonitor;
                data.dpiScale = QueryMonitorDpiScale(hMon);
                data.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
                out->push_back(data);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&list)
    );
    return list;
}

bool IsFullscreenAppActive(DWORD ownPid) {
    HWND fg = GetForegroundWindow();
    if (!fg || !IsWindowVisible(fg) || IsIconic(fg)) {
        return false;
    }

    DWORD fgPid = 0;
    GetWindowThreadProcessId(fg, &fgPid);
    if (fgPid == ownPid) {
        return false;
    }

    wchar_t cls[128]{};
    if (GetClassNameW(fg, cls, _countof(cls)) > 0) {
        if (_wcsicmp(cls, L"Progman") == 0 ||
            _wcsicmp(cls, L"WorkerW") == 0 ||
            _wcsicmp(cls, L"Shell_TrayWnd") == 0 ||
            _wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0) {
            return false;
        }
    }

    if (IsZoomed(fg)) {
        return false;
    }

    HMONITOR hMon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) {
        return false;
    }

    RECT rc{};
    if (FAILED(DwmGetWindowAttribute(fg, DWMWA_EXTENDED_FRAME_BOUNDS, &rc, sizeof(rc)))) {
        if (!GetWindowRect(fg, &rc)) {
            return false;
        }
    }

    const bool coversFullMonitor =
        rc.left <= mi.rcMonitor.left + 1 &&
        rc.top <= mi.rcMonitor.top + 1 &&
        rc.right >= mi.rcMonitor.right - 1 &&
        rc.bottom >= mi.rcMonitor.bottom - 1;
    if (!coversFullMonitor) {
        return false;
    }

    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&state))) {
        return state == QUNS_RUNNING_D3D_FULL_SCREEN;
    }
    return false;
}

struct MonitorInstance {
    MonitorInfoData info;
    std::unique_ptr<OverlayWindow> window;
    std::unique_ptr<MonitorRenderTarget> target;
    MonitorScene scene;
    std::vector<SnowSurface> surfaces;
};

class WinterOverlayApp {
public:
    int Run(HINSTANCE hInstance, bool startInTray) {
        m_hInstance = hInstance;

        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

        m_mutex = CreateMutexW(nullptr, TRUE, L"Local\\WinterOverlay_SingleInstance_Mutex");
        if (!m_mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
            if (!startInTray) {
                if (HWND existingTray = FindWindowW(L"WinterOverlayTrayHostClass", nullptr)) {
                    PostMessageW(existingTray, TrayController::GetShowSettingsMessage(), 0, 0);
                }
            }
            if (m_mutex) CloseHandle(m_mutex);
            return 0;
        }

        if (!OverlayWindow::RegisterWindowClass(m_hInstance)) {
            CloseHandle(m_mutex);
            return 1;
        }

        m_config = ConfigManager::Load();

        std::wstring err;
        if (!m_renderer.Initialize(err)) {
            MessageBoxW(nullptr, err.c_str(), L"WinterOverlay — Ошибка", MB_ICONERROR | MB_OK);
            CloseHandle(m_mutex);
            return 1;
        }

        const int bigIconSize = std::max(32, GetSystemMetrics(SM_CXICON));
        const int smallIconSize = std::max(16, GetSystemMetrics(SM_CXSMICON));
        m_iconBig = TrayController::LoadAppIcon(m_hInstance, bigIconSize);
        m_iconSmall = TrayController::LoadAppIcon(m_hInstance, smallIconSize);

        if (!m_tray.Create(
                m_hInstance,
                &m_config,
                [this]() { OnConfigChanged(); },
                [this]() { m_needMonitorRebuild = true; },
                [this](TrayAction action) { OnTrayAction(action); },
                [this]() { m_settingsWindow.Show(); },
                [this]() { m_running = false; }
            )) {
            m_renderer.Shutdown();
            CloseHandle(m_mutex);
            return 1;
        }

        m_settingsWindow.Initialize(
            m_hInstance,
            &m_renderer,
            &m_config,
            m_iconBig,
            m_iconSmall,
            [this]() { OnConfigChanged(); },
            [this](TrayAction action) { OnTrayAction(action); },
            [this]() { m_running = false; }
        );

        m_windowTracker.SetTrackWindows(m_config.showWindowSnow);
        m_windowTracker.SetTrackUiElements(m_config.showUiElementSnow);
        m_windowTracker.Start();
        m_sound.SetEnabled(m_config.soundEffects);

        RebuildMonitors();
        CreateFrameTimer();

        if (!startInTray) {
            m_settingsWindow.Show();
        }

        MainLoop();

        Shutdown();
        return 0;
    }

private:
    void CreateFrameTimer() {
        m_waitTimer = CreateWaitableTimerExW(
            nullptr,
            nullptr,
            CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
            TIMER_ALL_ACCESS
        );
        if (!m_waitTimer) {
            m_waitTimer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        }
    }

    void RebuildMonitors() {
        for (auto& m : m_monitors) {
            if (m.target) {
                m_renderer.DestroyTarget(*m.target);
            }
            if (m.window) {
                m.window->Destroy();
            }
        }
        m_monitors.clear();

        auto infos = EnumerateAllMonitors();
        uint32_t idx = 1;
        for (const auto& info : infos) {
            auto win = std::make_unique<OverlayWindow>();
            if (!win->Create(m_hInstance, info)) {
                continue;
            }
            auto target = m_renderer.CreateTargetForWindow(win->GetHwnd(), win->GetWidth(), win->GetHeight());
            if (!target) {
                win->Destroy();
                continue;
            }

            win->SetCaptureVisible(m_config.showInScreenshots);

            MonitorInstance inst;
            inst.info = info;
            inst.window = std::move(win);
            inst.target = std::move(target);
            inst.scene.Initialize(
                inst.window->GetWidth(),
                inst.window->GetHeight(),
                inst.window->GetDpiScale(),
                0xA511E9B3u ^ (idx * 0x9E3779B9u),
                m_config
            );
            m_monitors.push_back(std::move(inst));
            ++idx;
        }

        m_renderer.CommitComposition();
        for (auto& m : m_monitors) {
            if (m.window) {
                m.window->EnsureTopmost();
            }
        }
        m_currentlyVisible = true;
        m_needMonitorRebuild = false;
    }

    void RecreateDeviceAndMonitors() {
        m_settingsWindow.ReleaseDeviceResources();
        for (auto& m : m_monitors) {
            if (m.target) {
                m_renderer.DestroyTarget(*m.target);
            }
        }
        m_renderer.Shutdown();

        std::wstring err;
        if (m_renderer.Initialize(err)) {
            RebuildMonitors();
            m_settingsWindow.RecreateDeviceResources();
        }
    }

    void OnConfigChanged() {
        m_windowTracker.SetTrackWindows(m_config.showWindowSnow);
        m_windowTracker.SetTrackUiElements(m_config.showUiElementSnow);
        m_sound.SetEnabled(m_config.soundEffects);
        for (auto& m : m_monitors) {
            m.scene.ApplyConfig(m_config);
            if (m.window) {
                m.window->SetCaptureVisible(m_config.showInScreenshots);
            }
        }
        m_settingsWindow.SyncFromExternalConfig();
    }

    void OnTrayAction(TrayAction action) {
        m_settingsWindow.PreviewAction(action);
        for (auto& m : m_monitors) {
            switch (action) {
            case TrayAction::ClearAllSnow:
                m.scene.ClearAllSnow();
                break;
            case TrayAction::DropAllIcicles:
                m.scene.DropAllIcicles();
                break;
            case TrayAction::RegrowAllIcicles:
                m.scene.RegrowAllIcicles();
                break;
            }
        }
    }

    void SetAllVisible(bool visible) {
        if (m_currentlyVisible == visible) return;
        m_currentlyVisible = visible;
        for (auto& m : m_monitors) {
            if (m.window) {
                m.window->SetVisible(visible);
                if (visible) {
                    m.window->EnsureTopmost();
                }
            }
        }
    }

    void PumpMessages() {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                m_running = false;
                return;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    void WaitUntilTick(int64_t targetTick, double invFreq) {
        while (m_running) {
            LARGE_INTEGER now{};
            QueryPerformanceCounter(&now);
            double remainSec = static_cast<double>(targetTick - now.QuadPart) * invFreq;
            if (remainSec <= 0.0004) {
                break;
            }

            int64_t waitUs = static_cast<int64_t>(remainSec * 1'000'000.0);
            if (m_waitTimer) {
                LARGE_INTEGER dueTime{};
                dueTime.QuadPart = -waitUs * 10;
                SetWaitableTimer(m_waitTimer, &dueTime, 0, nullptr, nullptr, FALSE);
                DWORD res = MsgWaitForMultipleObjectsEx(1, &m_waitTimer, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                if (res == WAIT_OBJECT_0 + 1) {
                    PumpMessages();
                    continue;
                }
                break;
            } else {
                DWORD ms = static_cast<DWORD>(std::max<int64_t>(1, waitUs / 1000));
                DWORD res = MsgWaitForMultipleObjectsEx(0, nullptr, ms, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                if (res == WAIT_OBJECT_0) {
                    PumpMessages();
                    continue;
                }
                break;
            }
        }
    }

    void WaitMicroseconds(int64_t waitUs) {
        if (waitUs <= 0) return;
        LARGE_INTEGER freq{}, now{};
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&now);
        const double invFreq = 1.0 / static_cast<double>(freq.QuadPart);
        const int64_t target = now.QuadPart + static_cast<int64_t>((static_cast<double>(waitUs) / 1'000'000.0) * static_cast<double>(freq.QuadPart));
        WaitUntilTick(target, invFreq);
    }

    void MainLoop() {
        LARGE_INTEGER freq{};
        QueryPerformanceFrequency(&freq);
        const double invFreq = 1.0 / static_cast<double>(freq.QuadPart);

        LARGE_INTEGER startTick{};
        QueryPerformanceCounter(&startTick);
        LARGE_INTEGER lastTick = startTick;

        const DWORD ownPid = GetCurrentProcessId();
        double nextFullscreenCheck = 0.0;
        double nextTopmostCheck = 0.0;
        HWND lastForeground = nullptr;
        bool fullscreenPaused = false;

        POINT prevCursor{};
        bool hasPrevCursor = false;
        bool prevPrimaryDown = false;

        while (m_running) {
            PumpMessages();
            if (!m_running) break;

            if (m_needMonitorRebuild) {
                RebuildMonitors();
            }

            LARGE_INTEGER nowTick{};
            QueryPerformanceCounter(&nowTick);
            double totalSec = static_cast<double>(nowTick.QuadPart - startTick.QuadPart) * invFreq;
            float dt = static_cast<float>(static_cast<double>(nowTick.QuadPart - lastTick.QuadPart) * invFreq);
            lastTick = nowTick;

            HWND curFg = GetForegroundWindow();
            const bool fgChanged = (curFg != lastForeground);
            lastForeground = curFg;

            if (fgChanged || totalSec >= nextFullscreenCheck) {
                nextFullscreenCheck = totalSec + 0.4;
                fullscreenPaused = m_config.pauseInFullscreen && IsFullscreenAppActive(ownPid);
            }

            const bool shouldRender = m_config.EffectCount() > 0 && !m_config.paused &&
                                      !fullscreenPaused && !m_monitors.empty();

            if (!shouldRender) {
                SetAllVisible(false);
                hasPrevCursor = false;
                prevPrimaryDown = false;
                m_settingsWindow.UpdateAndRender(dt, static_cast<float>(totalSec));
                if (m_settingsWindow.NeedsFastTick()) {
                    WaitMicroseconds(16'000);
                } else {
                    WaitMicroseconds(350'000);
                }
                continue;
            }

            SetAllVisible(true);

            if (fgChanged || totalSec >= nextTopmostCheck) {
                nextTopmostCheck = totalSec + 0.25;
                for (auto& m : m_monitors) {
                    if (m.window) {
                        m.window->EnsureTopmostIfNeeded(ownPid, m_config.showAboveTopmost);
                    }
                }
            }

            POINT curPt{};
            POINT lastPt = prevCursor;
            bool hadPrev = hasPrevCursor;
            float cursorVelX = 0.0f;
            float cursorVelY = 0.0f;
            bool cursorValid = false;
            bool overSettings = false;
            bool leftDown = false;
            bool leftClicked = false;

            const bool needCursor = m_config.mouseInteraction || m_config.showClickEffects;
            if (needCursor && GetCursorPos(&curPt)) {
                overSettings = m_settingsWindow.ContainsScreenPoint(curPt);
                cursorValid = true;
                if (hadPrev && dt > 0.0005f) {
                    cursorVelX = static_cast<float>(curPt.x - lastPt.x) / dt;
                    cursorVelY = static_cast<float>(curPt.y - lastPt.y) / dt;
                }

                const int primaryVk = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
                const SHORT keyState = GetAsyncKeyState(primaryVk);
                const bool primaryDown = (keyState & 0x8000) != 0;
                const bool tappedSincePoll = hadPrev && !prevPrimaryDown && ((keyState & 0x0001) != 0);

                if (!overSettings) {
                    leftDown = primaryDown;
                    leftClicked = (primaryDown && !prevPrimaryDown) || tappedSincePoll;

                    if (leftClicked && m_config.showUiElementSnow) {
                        m_windowTracker.RequestUiRescan();
                    }
                }
                prevPrimaryDown = primaryDown;

                prevCursor = curPt;
                hasPrevCursor = true;
            } else {
                hasPrevCursor = false;
                prevPrimaryDown = false;
            }

            m_windowTracker.Update(totalSec);

            bool deviceOk = true;
            for (auto& m : m_monitors) {
                CursorState localCursor{};
                if (cursorValid) {
                    const RECT& b = m.info.bounds;
                    if (curPt.x >= b.left - 150 && curPt.x <= b.right + 150 &&
                        curPt.y >= b.top - 150 && curPt.y <= b.bottom + 150) {
                        localCursor.valid = true;
                        localCursor.hasPrev = hadPrev;
                        localCursor.leftDown = leftDown;
                        localCursor.leftClicked = leftClicked;
                        localCursor.overSettings = overSettings;
                        localCursor.localX = static_cast<float>(curPt.x - b.left);
                        localCursor.localY = static_cast<float>(curPt.y - b.top);
                        localCursor.prevLocalX = static_cast<float>(lastPt.x - b.left);
                        localCursor.prevLocalY = static_cast<float>(lastPt.y - b.top);
                        localCursor.velX = cursorVelX;
                        localCursor.velY = cursorVelY;
                    }
                }

                if (m_config.showWindowSnow || m_config.showUiElementSnow) {
                    m_windowTracker.BuildSurfacesForMonitor(m.info, m.surfaces);
                } else {
                    m.surfaces.clear();
                }

                m.scene.Update(dt, static_cast<float>(totalSec), m_config, localCursor, m.surfaces);

                m_soundEventsScratch.clear();
                m.scene.ConsumeSoundEvents(m_soundEventsScratch);
                if (m_config.soundEffects) {
                    for (const auto& ev : m_soundEventsScratch) {
                        switch (ev.kind) {
                        case SoundEventKind::IcicleSnap:
                            m_sound.PlayIcicleSnap(ev.pitchScale);
                            break;
                        case SoundEventKind::IcicleShatter:
                            m_sound.PlayIcicleShatter(ev.pitchScale, ev.intensity);
                            break;
                        case SoundEventKind::SnowBrush:
                            m_sound.PlaySnowBrush(ev.intensity);
                            break;
                        case SoundEventKind::FireworkBurst:
                            m_sound.PlayFireworkBurst(ev.pitchScale, ev.intensity);
                            break;
                        case SoundEventKind::SnowBurst:
                            m_sound.PlaySnowBurst(ev.pitchScale, ev.intensity);
                            break;
                        }
                    }
                }

                RenderData rd = m.scene.GetRenderData(static_cast<float>(totalSec));
                if (!m_renderer.RenderMonitor(*m.target, rd, m_config)) {
                    deviceOk = false;
                    break;
                }
            }

            if (!deviceOk) {
                RecreateDeviceAndMonitors();
                continue;
            }

            m_renderer.CommitComposition();
            m_settingsWindow.UpdateAndRender(dt, static_cast<float>(totalSec));

            if (m_config.fpsLimit == FpsLimit::VSync) {
                DwmFlush();
            } else {
                const int targetFps = m_config.fpsLimit == FpsLimit::Fps30 ? 30 : 60;
                int64_t frameTicks = static_cast<int64_t>(static_cast<double>(freq.QuadPart) / static_cast<double>(targetFps));
                WaitUntilTick(nowTick.QuadPart + frameTicks, invFreq);
            }
        }
    }

    void Shutdown() {
        m_sound.Shutdown();
        m_windowTracker.Stop();
        m_settingsWindow.Shutdown();
        for (auto& m : m_monitors) {
            if (m.target) {
                m_renderer.DestroyTarget(*m.target);
            }
            if (m.window) {
                m.window->Destroy();
            }
        }
        m_monitors.clear();
        m_tray.Destroy();
        m_renderer.Shutdown();

        if (m_iconBig) {
            DestroyIcon(m_iconBig);
            m_iconBig = nullptr;
        }
        if (m_iconSmall) {
            DestroyIcon(m_iconSmall);
            m_iconSmall = nullptr;
        }
        if (m_waitTimer) {
            CloseHandle(m_waitTimer);
            m_waitTimer = nullptr;
        }
        if (m_mutex) {
            CloseHandle(m_mutex);
            m_mutex = nullptr;
        }
    }

    HINSTANCE m_hInstance = nullptr;
    HANDLE m_mutex = nullptr;
    HANDLE m_waitTimer = nullptr;
    HICON m_iconBig = nullptr;
    HICON m_iconSmall = nullptr;

    AppConfig m_config;
    OverlayRenderer m_renderer;
    SoundEngine m_sound;
    TrayController m_tray;
    SettingsWindow m_settingsWindow;
    WindowTracker m_windowTracker;
    std::vector<MonitorInstance> m_monitors;
    std::vector<SoundEvent> m_soundEventsScratch;

    bool m_running = true;
    bool m_needMonitorRebuild = false;
    bool m_currentlyVisible = true;
};

std::vector<SnowSurface> BuildPreviewMockSurfaces() {
    auto makeSurf = [](uint64_t id, SurfaceKind kind, float x0, float x1, float y, float botY, int zOrder, float maxH) {
        SnowSurface s{};
        s.id = id;
        s.kind = kind;
        s.fullX0 = x0;
        s.fullX1 = x1;
        s.y = y;
        s.bottomY = botY;
        s.zOrder = zOrder;
        s.maxSnowHeight = maxH;
        s.visibleSpans.push_back({ x0, x1 });
        return s;
    };

    return {
        makeSurf(101, SurfaceKind::WindowTop, 116.0f, 644.0f, 210.0f, 590.0f, 0, 20.0f),
        makeSurf(102, SurfaceKind::UiElement, 158.0f, 462.0f, 320.0f, 360.0f, 0, 11.5f),
        makeSurf(103, SurfaceKind::UiElement, 488.0f, 602.0f, 320.0f, 360.0f, 0, 11.5f),
        makeSurf(201, SurfaceKind::WindowTop, 746.0f, 1184.0f, 250.0f, 610.0f, 1, 20.0f),
        makeSurf(202, SurfaceKind::UiElement, 784.0f, 1136.0f, 380.0f, 520.0f, 1, 11.5f),
        makeSurf(301, SurfaceKind::Taskbar,     0.0f, 1280.0f, 672.0f, 720.0f, 2, 24.0f),
    };
}

}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR cmdLine, int) {
    if (cmdLine && wcsncmp(cmdLine, L"--preview-ui ", 13) == 0) {
        std::wstring outDir = cmdLine + 13;
        while (!outDir.empty() && (outDir.front() == L' ' || outDir.front() == L'"')) outDir.erase(outDir.begin());
        while (!outDir.empty() && (outDir.back() == L' ' || outDir.back() == L'"')) outDir.pop_back();

        std::error_code ec;
        std::filesystem::create_directories(outDir, ec);

        OverlayRenderer renderer;
        std::wstring err;
        if (!renderer.Initialize(err)) return 2;

        AppConfig cfg;
        bool ok = true;
        ok &= SettingsWindow::RenderPreviewBmp(renderer, cfg, SettingsPage::Overview, true,  840, 656,  (std::filesystem::path(outDir) / L"ui_overview_dark.bmp").wstring());
        ok &= SettingsWindow::RenderPreviewBmp(renderer, cfg, SettingsPage::Overview, true,  840, 1020, (std::filesystem::path(outDir) / L"ui_overview_full_dark.bmp").wstring());
        ok &= SettingsWindow::RenderPreviewBmp(renderer, cfg, SettingsPage::Snow,     true,  840, 656,  (std::filesystem::path(outDir) / L"ui_snow_dark.bmp").wstring());
        ok &= SettingsWindow::RenderPreviewBmp(renderer, cfg, SettingsPage::Snow,     true,  840, 1340, (std::filesystem::path(outDir) / L"ui_snow_full_dark.bmp").wstring());
        ok &= SettingsWindow::RenderPreviewBmp(renderer, cfg, SettingsPage::Garland,  true,  840, 740,  (std::filesystem::path(outDir) / L"ui_garland_dark.bmp").wstring());
        ok &= SettingsWindow::RenderPreviewBmp(renderer, cfg, SettingsPage::System,   true,  840, 900,  (std::filesystem::path(outDir) / L"ui_system_dark.bmp").wstring());
        ok &= SettingsWindow::RenderPreviewBmp(renderer, cfg, SettingsPage::Overview, false, 840, 656,  (std::filesystem::path(outDir) / L"ui_overview_light.bmp").wstring());
        ok &= SettingsWindow::RenderPreviewBmp(renderer, cfg, SettingsPage::System,   false, 840, 900,  (std::filesystem::path(outDir) / L"ui_system_light.bmp").wstring());

        ok &= SettingsWindow::RenderPreviewBmp(renderer, cfg, SettingsPage::Presets, true, 840, 656, (std::filesystem::path(outDir) / L"ui_presets_dark.bmp").wstring());
        ok &= SettingsWindow::RenderPreviewBmp(renderer, cfg, SettingsPage::Overview, true, 660, 480, (std::filesystem::path(outDir) / L"ui_compact_dark.bmp").wstring());
        AppConfig workCfg;
        static_cast<EffectSettings&>(workCfg) = ConfigManager::BuiltInPresets().back().settings;
        ok &= SettingsWindow::RenderPreviewBmp(renderer, workCfg, SettingsPage::Snow, false, 660, 900, (std::filesystem::path(outDir) / L"ui_work_snow.bmp").wstring());
        ok &= SettingsWindow::RenderPreviewBmp(renderer, workCfg, SettingsPage::Garland, false, 660, 480, (std::filesystem::path(outDir) / L"ui_work_garland.bmp").wstring());
        workCfg.paused = true;
        ok &= SettingsWindow::RenderPreviewBmp(renderer, workCfg, SettingsPage::Overview, false, 840, 656, (std::filesystem::path(outDir) / L"ui_paused_light.bmp").wstring());

        AppConfig shapesCfg = cfg;
        shapesCfg.snowStyle = SnowStyle::Classic;
        shapesCfg.snowShape = SnowShape::Organic;
        ok &= SettingsWindow::RenderPreviewBmp(renderer, shapesCfg, SettingsPage::Overview, true,  840, 720, (std::filesystem::path(outDir) / L"ui_overview_shapes_dark.bmp").wstring());
        ok &= SettingsWindow::RenderPreviewBmp(renderer, shapesCfg, SettingsPage::Snow,     true,  840, 680, (std::filesystem::path(outDir) / L"ui_snow_shapes_dark.bmp").wstring());
        ok &= SettingsWindow::RenderPreviewBmp(renderer, shapesCfg, SettingsPage::Snow,     false, 840, 680, (std::filesystem::path(outDir) / L"ui_snow_shapes_light.bmp").wstring());
        renderer.Shutdown();
        return ok ? 0 : 4;
    }

    if (cmdLine && wcsncmp(cmdLine, L"--preview-ui-anim ", 18) == 0) {
        std::wstring outDir = cmdLine + 18;
        while (!outDir.empty() && (outDir.front() == L' ' || outDir.front() == L'"')) outDir.erase(outDir.begin());
        while (!outDir.empty() && (outDir.back() == L' ' || outDir.back() == L'"')) outDir.pop_back();

        std::error_code ec;
        std::filesystem::create_directories(outDir, ec);

        OverlayRenderer renderer;
        std::wstring err;
        if (!renderer.Initialize(err)) return 2;

        AppConfig cfg;
        bool ok = SettingsWindow::RenderAnimStoryboardBmp(renderer, cfg, true, outDir);
        renderer.Shutdown();
        return ok ? 0 : 7;
    }

    if (cmdLine && wcsncmp(cmdLine, L"--preview-styles ", 17) == 0) {
        std::wstring outDir = cmdLine + 17;
        while (!outDir.empty() && (outDir.front() == L' ' || outDir.front() == L'"')) outDir.erase(outDir.begin());
        while (!outDir.empty() && (outDir.back() == L' ' || outDir.back() == L'"')) outDir.pop_back();

        std::error_code ec;
        std::filesystem::create_directories(outDir, ec);

        OverlayRenderer renderer;
        std::wstring err;
        if (!renderer.Initialize(err)) return 2;

        const auto mockSurfaces = BuildPreviewMockSurfaces();
        const float dt = 1.0f / 60.0f;

        struct StyleJob {
            SnowStyle style;
            SnowShape shape;
            SnowDensity density;
            const wchar_t* filename;
        };
        const StyleJob jobs[] = {
            { SnowStyle::Classic,     SnowShape::Classic,   SnowDensity::Medium,   L"snow_classic.bmp" },
            { SnowStyle::Classic,     SnowShape::Organic,   SnowDensity::Medium,   L"snow_shapes_organic.bmp" },
            { SnowStyle::Classic,     SnowShape::Geometric, SnowDensity::Medium,   L"snow_shapes_geometric.bmp" },
            { SnowStyle::Snowstorm,   SnowShape::Classic,   SnowDensity::Medium,   L"snow_storm.bmp" },
            { SnowStyle::Snowstorm,   SnowShape::Classic,   SnowDensity::Blizzard, L"snow_storm_blizzard.bmp" },
            { SnowStyle::MinimalDots, SnowShape::Classic,   SnowDensity::Medium,   L"snow_minimal_dots.bmp" },
        };

        bool ok = true;
        for (const auto& job : jobs) {
            AppConfig cfg;
            cfg.snowStyle = job.style;
            cfg.snowShape = job.shape;
            cfg.snowDensity = job.density;

            MonitorScene scene;
            scene.Initialize(1280, 720, 1.0f, 0xA511E9B3u, cfg);

            for (int i = 0; i < 420; ++i) {
                CursorState c{};
                if (i >= 392 && i <= 412) {
                    float t0 = static_cast<float>(i - 392) / 20.0f;
                    float t1 = static_cast<float>(i - 391) / 20.0f;
                    c.valid = true;
                    c.hasPrev = true;
                    c.prevLocalX = 320.0f + t0 * 380.0f;
                    c.prevLocalY = 390.0f - std::sin(t0 * 3.14159f) * 90.0f;
                    c.localX = 320.0f + t1 * 380.0f;
                    c.localY = 390.0f - std::sin(t1 * 3.14159f) * 90.0f;
                    c.velX = (c.localX - c.prevLocalX) / dt;
                    c.velY = (c.localY - c.prevLocalY) / dt;
                }
                scene.Update(dt, static_cast<float>(i) * dt, cfg, c, mockSurfaces);
            }

            ok &= renderer.RenderPreviewBmp(
                1280, 720,
                scene.GetRenderData(7.0f),
                cfg,
                (std::filesystem::path(outDir) / job.filename).wstring()
            );
        }

        renderer.Shutdown();
        return ok ? 0 : 5;
    }

    if (cmdLine && wcsncmp(cmdLine, L"--preview-clicks ", 17) == 0) {
        std::wstring outDir = cmdLine + 17;
        while (!outDir.empty() && (outDir.front() == L' ' || outDir.front() == L'"')) outDir.erase(outDir.begin());
        while (!outDir.empty() && (outDir.back() == L' ' || outDir.back() == L'"')) outDir.pop_back();

        std::error_code ec;
        std::filesystem::create_directories(outDir, ec);

        OverlayRenderer renderer;
        std::wstring err;
        if (!renderer.Initialize(err)) return 2;

        const auto mockSurfaces = BuildPreviewMockSurfaces();
        const float dt = 1.0f / 60.0f;

        struct ClickJob {
            ClickEffectStyle style;
            const wchar_t* filename;
        };
        const ClickJob jobs[] = {
            { ClickEffectStyle::Fireworks,  L"click_fireworks.bmp" },
            { ClickEffectStyle::Snowflakes, L"click_snowflakes.bmp" },
            { ClickEffectStyle::Mixed,      L"click_mixed.bmp" },
        };

        bool ok = true;
        for (const auto& job : jobs) {
            AppConfig cfg;
            cfg.snowDensity = SnowDensity::Light;
            cfg.showClickEffects = true;
            cfg.clickEffectStyle = job.style;

            MonitorScene scene;
            scene.Initialize(1280, 720, 1.0f, 0xA511E9B3u, cfg);

            // Warm up snow/drifts, then inject staggered clicks on dark desktop, dark window, and light white window
            for (int i = 0; i < 360; ++i) {
                CursorState c{};
                if (i == 322) {
                    c.valid = true; c.leftClicked = true; c.localX = 360.0f; c.localY = 440.0f;
                } else if (i == 336) {
                    c.valid = true; c.leftClicked = true; c.localX = 960.0f; c.localY = 445.0f;
                } else if (i == 348) {
                    c.valid = true; c.leftClicked = true; c.localX = 685.0f; c.localY = 175.0f;
                } else if (i == 355) {
                    c.valid = true; c.leftClicked = true; c.localX = 520.0f; c.localY = 580.0f;
                }
                scene.Update(dt, static_cast<float>(i) * dt, cfg, c, mockSurfaces);
            }

            ok &= renderer.RenderPreviewBmp(
                1280, 720,
                scene.GetRenderData(6.0f),
                cfg,
                (std::filesystem::path(outDir) / job.filename).wstring()
            );
        }

        AppConfig uiCfg;
        ok &= SettingsWindow::RenderPreviewBmp(renderer, uiCfg, SettingsPage::Overview, true, 840, 920, (std::filesystem::path(outDir) / L"ui_overview_clicks_dark.bmp").wstring());
        ok &= SettingsWindow::RenderPreviewBmp(renderer, uiCfg, SettingsPage::Snow, true, 840, 1220, (std::filesystem::path(outDir) / L"ui_snow_clicks_dark.bmp").wstring());

        renderer.Shutdown();
        return ok ? 0 : 8;
    }

    if (cmdLine && wcsncmp(cmdLine, L"--preview-drag ", 15) == 0) {
        std::wstring outDir = cmdLine + 15;
        while (!outDir.empty() && (outDir.front() == L' ' || outDir.front() == L'"')) outDir.erase(outDir.begin());
        while (!outDir.empty() && (outDir.back() == L' ' || outDir.back() == L'"')) outDir.pop_back();

        std::error_code ec;
        std::filesystem::create_directories(outDir, ec);

        OverlayRenderer renderer;
        std::wstring err;
        if (!renderer.Initialize(err)) return 2;

        const float dt = 1.0f / 60.0f;
        bool ok = true;

        auto makeShifted = [](const std::vector<SnowSurface>& base, float leftDx, float leftDy, float rightDx, float rightDy) {
            auto s = base;
            for (auto& item : s) {
                if (item.id == 101 || item.id == 102 || item.id == 103) {
                    item.fullX0 += leftDx;
                    item.fullX1 += leftDx;
                    item.y += leftDy;
                    for (auto& sp : item.visibleSpans) { sp.x0 += leftDx; sp.x1 += leftDx; }
                } else if (item.id == 201 || item.id == 202) {
                    item.fullX0 += rightDx;
                    item.fullX1 += rightDx;
                    item.y += rightDy;
                    for (auto& sp : item.visibleSpans) { sp.x0 += rightDx; sp.x1 += rightDx; }
                }
            }
            return s;
        };

        const auto baseSurfaces = BuildPreviewMockSurfaces();
        AppConfig cfg;
        cfg.snowDensity = SnowDensity::Medium;
        cfg.showCornerFrost = false;

        {
            MonitorScene scene;
            scene.Initialize(1280, 720, 1.0f, 0xA511E9B3u, cfg);
            CursorState empty{};
            for (int i = 0; i < 900; ++i) {
                scene.Update(dt, static_cast<float>(i) * dt, cfg, empty, baseSurfaces);
            }

            float leftY = 0.0f;
            float rightX = 0.0f;
            for (int f = 0; f < 46; ++f) {
                if (f < 12) {
                    leftY = static_cast<float>(f + 1) * (220.0f / 12.0f);
                } else {
                    leftY = 220.0f;
                }
                if (f < 10) {
                    rightX = -static_cast<float>(f + 1) * 8.5f;
                } else {
                    rightX = -85.0f;
                }

                auto curSurfs = makeShifted(baseSurfaces, 0.0f, leftY, rightX, 0.0f);
                scene.Update(dt, (900.0f + static_cast<float>(f)) * dt, cfg, empty, curSurfs);

                const wchar_t* name = nullptr;
                if (f == 2)  name = L"drag_01_detach.bmp";
                if (f == 11) name = L"drag_02_falling_and_brake.bmp";
                if (f == 22) name = L"drag_03_midair_crumble.bmp";
                if (f == 34) name = L"drag_04_splat_reland.bmp";
                if (name) {
                    ok &= renderer.RenderPreviewBmp(
                        1280, 720,
                        scene.GetRenderData((900.0f + static_cast<float>(f)) * dt),
                        cfg,
                        (std::filesystem::path(outDir) / name).wstring()
                    );
                }
            }
        }

        {
            MonitorScene scene;
            scene.Initialize(1280, 720, 1.0f, 0xB622F1C4u, cfg);
            CursorState empty{};
            auto startSurfs = makeShifted(baseSurfaces, 0.0f, 150.0f, 0.0f, 0.0f);
            for (int i = 0; i < 900; ++i) {
                scene.Update(dt, static_cast<float>(i) * dt, cfg, empty, startSurfs);
            }

            float leftY = 150.0f;
            for (int f = 0; f < 30; ++f) {
                if (f < 10) {
                    leftY = 150.0f - static_cast<float>(f + 1) * 12.5f;
                } else {
                    leftY = 25.0f;
                }
                auto curSurfs = makeShifted(baseSurfaces, 0.0f, leftY, 0.0f, 0.0f);
                if (f >= 10) {
                    curSurfs.erase(
                        std::remove_if(curSurfs.begin(), curSurfs.end(), [](const SnowSurface& s) {
                            return s.id == 201 || s.id == 202;
                        }),
                        curSurfs.end()
                    );
                }
                scene.Update(dt, (900.0f + static_cast<float>(f)) * dt, cfg, empty, curSurfs);

                const wchar_t* name = nullptr;
                if (f == 13) name = L"drag_05_upflick_and_close_early.bmp";
                if (f == 24) name = L"drag_06_upflick_and_close_cascade.bmp";
                if (name) {
                    ok &= renderer.RenderPreviewBmp(
                        1280, 720,
                        scene.GetRenderData((900.0f + static_cast<float>(f)) * dt),
                        cfg,
                        (std::filesystem::path(outDir) / name).wstring()
                    );
                }
            }
        }

        {
            MonitorScene scene;
            scene.Initialize(1280, 720, 1.0f, 0xC733A2D5u, cfg);
            CursorState empty{};

            auto buildPair = [](float frontX0, float frontX1, float frontY, float frontBot,
                                float backX0, float backX1, float backY, float backBot) {
                std::vector<SnowSurface> res;
                SnowSurface front{};
                front.id = 501;
                front.hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0x1001));
                front.kind = SurfaceKind::WindowTop;
                front.fullX0 = frontX0;
                front.fullX1 = frontX1;
                front.y = frontY;
                front.bottomY = frontBot;
                front.zOrder = 0;
                front.maxSnowHeight = 20.0f;
                front.visibleSpans.push_back({ frontX0, frontX1 });
                res.push_back(front);

                SnowSurface back{};
                back.id = 502;
                back.hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0x1002));
                back.kind = SurfaceKind::WindowTop;
                back.fullX0 = backX0;
                back.fullX1 = backX1;
                back.y = backY;
                back.bottomY = backBot;
                back.zOrder = 1;
                back.maxSnowHeight = 20.0f;
                if (frontY <= backY + 4.0f && frontBot >= backY - 6.0f) {
                    float occL = frontX0 - 6.0f;
                    float occR = frontX1 + 6.0f;
                    if (occL > backX0 + 28.0f) back.visibleSpans.push_back({ backX0, std::min(occL, backX1) });
                    if (occR < backX1 - 28.0f) back.visibleSpans.push_back({ std::max(occR, backX0), backX1 });
                } else {
                    back.visibleSpans.push_back({ backX0, backX1 });
                }
                res.push_back(back);
                return res;
            };

            for (int i = 0; i < 900; ++i) {
                auto surfs = buildPair(116.0f, 460.0f, 246.0f, 580.0f, 240.0f, 640.0f, 210.0f, 560.0f);
                scene.Update(dt, static_cast<float>(i) * dt, cfg, empty, surfs);
            }

            for (int f = 0; f < 64; ++f) {
                float fy = 246.0f;
                if (f < 28) {
                    fy = 246.0f - static_cast<float>(f + 1) * (68.0f / 28.0f);
                } else if (f < 36) {
                    fy = 178.0f;
                } else {
                    fy = 178.0f + static_cast<float>(f - 35) * (58.0f / 28.0f);
                }
                auto surfs = buildPair(116.0f, 460.0f, fy, fy + 334.0f, 240.0f, 640.0f, 210.0f, 560.0f);
                scene.Update(dt, (900.0f + static_cast<float>(f)) * dt, cfg, empty, surfs);

                const wchar_t* name = nullptr;
                if (f == 16) name = L"drag_07_scoop_contact.bmp";
                if (f == 30) name = L"drag_08_scoop_piled.bmp";
                if (f == 62) name = L"drag_09_scoop_revealed_clean.bmp";
                if (name) {
                    ok &= renderer.RenderPreviewBmp(
                        1280, 720,
                        scene.GetRenderData((900.0f + static_cast<float>(f)) * dt),
                        cfg,
                        (std::filesystem::path(outDir) / name).wstring()
                    );
                }
            }
        }

        renderer.Shutdown();
        return ok ? 0 : 6;
    }

    if (cmdLine && wcsncmp(cmdLine, L"--preview ", 10) == 0) {
        std::wstring outPath = cmdLine + 10;
        while (!outPath.empty() && (outPath.front() == L' ' || outPath.front() == L'"')) outPath.erase(outPath.begin());
        while (!outPath.empty() && (outPath.back() == L' ' || outPath.back() == L'"')) outPath.pop_back();

        OverlayRenderer renderer;
        std::wstring err;
        if (!renderer.Initialize(err)) return 2;

        AppConfig cfg;
        cfg.snowDensity = SnowDensity::Medium;
        MonitorScene scene;
        scene.Initialize(1280, 720, 1.0f, 0xA511E9B3u, cfg);

        const auto mockSurfaces = BuildPreviewMockSurfaces();
        const float dt = 1.0f / 60.0f;

        for (int i = 0; i < 720; ++i) {
            CursorState c{};
            if (i >= 705 && i <= 714) {
                float t0 = static_cast<float>(i - 705) / 9.0f;
                float t1 = static_cast<float>(i - 704) / 9.0f;
                c.valid = true;
                c.hasPrev = true;
                c.prevLocalX = 270.0f + t0 * 155.0f;
                c.prevLocalY = 203.0f;
                c.localX = 270.0f + t1 * 155.0f;
                c.localY = 201.0f;
                c.velX = (c.localX - c.prevLocalX) / dt;
                c.velY = (c.localY - c.prevLocalY) / dt;
            }
            else if (i >= 684 && i <= 692) {
                float t0 = static_cast<float>(i - 684) / 8.0f;
                float t1 = static_cast<float>(i - 683) / 8.0f;
                c.valid = true;
                c.hasPrev = true;
                c.prevLocalX = 830.0f + t0 * 170.0f;
                c.prevLocalY = 24.0f;
                c.localX = 830.0f + t1 * 170.0f;
                c.localY = 24.0f;
                c.velX = (c.localX - c.prevLocalX) / dt;
                c.velY = 0.0f;
            }
            else if (i == 698) {
                c.valid = true;
                c.hasPrev = true;
                c.prevLocalX = 480.0f;
                c.prevLocalY = 28.0f;
                c.localX = 560.0f;
                c.localY = 28.0f;
                c.velX = 620.0f;
                c.velY = 20.0f;
            }
            else if (i >= 650 && i <= 675) {
                float u = static_cast<float>(i - 650) / 25.0f;
                c.valid = true;
                c.hasPrev = true;
                c.prevLocalX = 48.0f + u * 72.0f;
                c.prevLocalY = 678.0f - u * 48.0f;
                c.localX = c.prevLocalX + 3.0f;
                c.localY = c.prevLocalY - 2.0f;
                c.velX = 90.0f;
                c.velY = -60.0f;
            }

            scene.Update(dt, static_cast<float>(i) * dt, cfg, c, mockSurfaces);
        }

        bool ok = renderer.RenderPreviewBmp(1280, 720, scene.GetRenderData(12.0f), cfg, outPath);
        renderer.Shutdown();
        return ok ? 0 : 3;
    }

    const bool startInTray = (cmdLine != nullptr && wcsstr(cmdLine, L"--tray") != nullptr);
    WinterOverlayApp app;
    return app.Run(hInstance, startInTray);
}
