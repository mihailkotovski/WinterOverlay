#pragma once

#include "overlay_window.h"

#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

enum class SurfaceKind : uint8_t {
    WindowTop = 0,
    Taskbar   = 1,
    UiElement = 2
};

struct VisibleSpan {
    float x0 = 0.0f;
    float x1 = 0.0f;
};

struct SnowSurface {
    uint64_t    id = 0;
    HWND        hwnd = nullptr;
    SurfaceKind kind = SurfaceKind::WindowTop;

    float fullX0 = 0.0f;
    float fullX1 = 0.0f;
    float y = 0.0f;
    float bottomY = 0.0f;
    float maxSnowHeight = 18.0f;
    int   zOrder = 0;

    std::vector<VisibleSpan> visibleSpans;
};

class WindowTracker {
public:
    WindowTracker();
    ~WindowTracker();

    WindowTracker(const WindowTracker&) = delete;
    WindowTracker& operator=(const WindowTracker&) = delete;

    void Start();
    void Stop();

    void SetTrackWindows(bool enabled) { m_trackWindows = enabled; }
    void SetTrackUiElements(bool enabled);
    void RequestUiRescan();

    void Update(double totalSec);

    void BuildSurfacesForMonitor(
        const MonitorInfoData& monitor,
        std::vector<SnowSurface>& outSurfaces
    ) const;

private:
    struct TrackedWindow {
        HWND hwnd = nullptr;
        RECT rect{};
        bool isTaskbar = false;
        bool isDesktop = false;
    };

    struct CachedUiRect {
        uint64_t id = 0;
        float relLeft = 0.0f;
        float relRight = 0.0f;
        float relTop = 0.0f;
        float height = 0.0f;
    };

    void RefreshWindowList();
    void RefreshLiveRects();

    static bool QueryWindowVisualRect(HWND hwnd, RECT& outRect);
    static bool IsRelevantWindow(HWND hwnd, DWORD ownPid, bool& outIsTaskbar, bool& outIsDesktop);
    static void SubtractRectFromSpans(
        std::vector<VisibleSpan>& spans,
        float cutLeft,
        float cutRight
    );

    void UiWorkerThread();

    DWORD m_ownPid = 0;
    bool  m_trackWindows = true;
    std::atomic<bool> m_trackUiElements{ true };

    double m_nextEnumTime = 0.0;
    HWND   m_lastForeground = nullptr;

    std::vector<TrackedWindow> m_windows;

    std::thread m_uiThread;
    mutable std::mutex m_uiMutex;
    std::condition_variable m_uiCv;
    bool m_uiStop = false;
    bool m_uiRescanRequested = false;
    HWND m_uiTargetHwnd = nullptr;
    RECT m_uiTargetRect{};
    bool m_uiTargetIsDesktop = false;

    HWND m_cachedUiHwnd = nullptr;
    bool m_cachedUiIsDesktop = false;
    std::vector<CachedUiRect> m_cachedUiRects;
};
