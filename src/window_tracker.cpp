#include "window_tracker.h"

#include <dwmapi.h>
#include <objbase.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <queue>
#include <string>

using Microsoft::WRL::ComPtr;

namespace {

uint64_t Fnv1aMix(uint64_t h, uint64_t v) {
    h ^= v;
    h *= 1099511628211ull;
    return h;
}

uint64_t HashWideString(uint64_t seed, const wchar_t* str) {
    uint64_t h = seed;
    if (!str) return h;
    for (size_t i = 0; str[i] != L'\0' && i < 64; ++i) {
        h = Fnv1aMix(h, static_cast<uint64_t>(str[i]));
    }
    return h;
}

uint64_t MakeWindowSurfaceId(HWND hwnd, SurfaceKind kind) {
    uint64_t h = 14695981039346656037ull;
    h = Fnv1aMix(h, reinterpret_cast<uintptr_t>(hwnd));
    h = Fnv1aMix(h, static_cast<uint64_t>(kind));
    return h;
}

bool ClassEquals(const wchar_t* cls, const wchar_t* target) {
    return _wcsicmp(cls, target) == 0;
}

bool IsIgnoredSystemClass(const wchar_t* cls) {
    static constexpr const wchar_t* kIgnored[] = {
        L"Windows.UI.Core.CoreWindow",
        L"ApplicationManager_ImmersiveShellWindow",
        L"Shell_InputSwitchTopLevelWindow",
        L"EdgeUiInputTopWndClass",
        L"EdgeUiInputWndClass",
        L"NarratorHelperWindow",
        L"ForegroundStaging",
        L"DummyDWMListenerWindow",
        L"Windows.Internal.Shell.TabProxyWindow",
        L"MultitaskingViewFrame",
        L"tooltips_class32",
        L"SysShadow",
        L"#32768",
        L"ComboLBox",
        L"IME",
        L"MSCTFIME UI",
        L"Xaml_WindowedPopupClass",
        L"TaskListThumbnailWnd",
        L"NotifyIconOverflowWindow",
        L"TopLevelWindowForOverflowXamlIsland",
        L"XamlExplorerHostIslandWindow",
        L"Windows.UI.Input.InputSite.WindowClass",
        L"Shell_Dim",
        L"WinterOverlayWindowClass",
        L"WinterOverlayTrayHostClass",
        L"WinterOverlaySettingsWindowClass",
    };

    for (const wchar_t* name : kIgnored) {
        if (ClassEquals(cls, name)) {
            return true;
        }
    }
    return false;
}

HWND FindDesktopListViewHwnd() {
    HWND defView = nullptr;
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (progman) {
        defView = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
    }
    if (!defView) {
        HWND worker = nullptr;
        while ((worker = FindWindowExW(nullptr, worker, L"WorkerW", nullptr)) != nullptr) {
            defView = FindWindowExW(worker, nullptr, L"SHELLDLL_DefView", nullptr);
            if (defView) break;
        }
    }
    if (!defView) return nullptr;
    return FindWindowExW(defView, nullptr, L"SysListView32", nullptr);
}

int ScoreUiControlType(CONTROLTYPEID ct, float w, float h, float winW, float winH) {
    if (w > winW * 0.91f && h > winH * 0.80f) {
        return -1;
    }

    switch (ct) {
    case UIA_ToolBarControlTypeId:     return 95;
    case UIA_EditControlTypeId:        return 92;
    case UIA_ComboBoxControlTypeId:    return 88;
    case UIA_ButtonControlTypeId:      return (w >= 72.0f && h <= 84.0f) ? 84 : 60;
    case UIA_SplitButtonControlTypeId: return 82;
    case UIA_TabControlTypeId:         return 80;
    case UIA_TabItemControlTypeId:     return 76;
    case UIA_HeaderControlTypeId:      return 74;
    case UIA_GroupControlTypeId:       return 72;
    case UIA_MenuBarControlTypeId:     return 70;
    case UIA_PaneControlTypeId:        return (w >= 120.0f && h >= 44.0f) ? 58 : -1;
    case UIA_ListControlTypeId:        return (w >= 140.0f && h >= 64.0f) ? 55 : -1;
    case UIA_TreeControlTypeId:        return (w >= 120.0f && h >= 64.0f) ? 54 : -1;
    case UIA_CustomControlTypeId:      return (w >= 110.0f && w <= winW * 0.78f && h >= 32.0f && h <= 240.0f) ? 52 : -1;
    default:
        return -1;
    }
}

}

WindowTracker::WindowTracker()
    : m_ownPid(GetCurrentProcessId()) {}

WindowTracker::~WindowTracker() {
    Stop();
}

void WindowTracker::Start() {
    if (m_uiThread.joinable()) return;
    {
        std::lock_guard<std::mutex> lock(m_uiMutex);
        m_uiStop = false;
    }
    m_uiThread = std::thread([this]() { UiWorkerThread(); });
    SetThreadPriority(m_uiThread.native_handle(), THREAD_PRIORITY_BELOW_NORMAL);
}

void WindowTracker::Stop() {
    if (m_uiThread.joinable()) {
        {
            std::lock_guard<std::mutex> lock(m_uiMutex);
            m_uiStop = true;
        }
        m_uiCv.notify_all();
        m_uiThread.join();
    }
}

void WindowTracker::SetTrackUiElements(bool enabled) {
    bool prev = m_trackUiElements.exchange(enabled);
    if (prev != enabled) {
        {
            std::lock_guard<std::mutex> lock(m_uiMutex);
            if (!enabled) {
                m_cachedUiRects.clear();
                m_cachedUiHwnd = nullptr;
                m_cachedUiIsDesktop = false;
            } else {
                m_uiRescanRequested = true;
            }
        }
        m_uiCv.notify_one();
    }
}

void WindowTracker::RequestUiRescan() {
    if (!m_trackUiElements.load()) return;
    {
        std::lock_guard<std::mutex> lock(m_uiMutex);
        m_uiRescanRequested = true;
    }
    m_uiCv.notify_one();
}

bool WindowTracker::QueryWindowVisualRect(HWND hwnd, RECT& outRect) {
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &outRect, sizeof(outRect)))) {
        if (outRect.right > outRect.left && outRect.bottom > outRect.top) {
            return true;
        }
    }
    if (GetWindowRect(hwnd, &outRect)) {
        return outRect.right > outRect.left && outRect.bottom > outRect.top;
    }
    return false;
}

bool WindowTracker::IsRelevantWindow(HWND hwnd, DWORD ownPid, bool& outIsTaskbar, bool& outIsDesktop) {
    outIsTaskbar = false;
    outIsDesktop = false;

    if (!hwnd || !IsWindowVisible(hwnd) || IsIconic(hwnd)) {
        return false;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == ownPid) {
        return false;
    }

    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) {
        return false;
    }

    wchar_t cls[128]{};
    if (GetClassNameW(hwnd, cls, _countof(cls)) <= 0) {
        return false;
    }

    if (ClassEquals(cls, L"Shell_TrayWnd") || ClassEquals(cls, L"Shell_SecondaryTrayWnd")) {
        outIsTaskbar = true;
        return true;
    }

    if (ClassEquals(cls, L"Progman") || ClassEquals(cls, L"WorkerW")) {
        outIsDesktop = true;
        return false;
    }

    if (IsIgnoredSystemClass(cls)) {
        return false;
    }

    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);

    if ((exStyle & WS_EX_LAYERED) && (exStyle & WS_EX_TRANSPARENT)) {
        return false;
    }

    if (exStyle & WS_EX_LAYERED) {
        BYTE alpha = 255;
        DWORD flags = 0;
        if (GetLayeredWindowAttributes(hwnd, nullptr, &alpha, &flags)) {
            if ((flags & LWA_ALPHA) && alpha < 25) {
                return false;
            }
        }
    }

    if (exStyle & WS_EX_NOACTIVATE) {
        return false;
    }

    RECT rc{};
    if (!QueryWindowVisualRect(hwnd, rc)) {
        return false;
    }

    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w < 96 || h < 36) {
        return false;
    }

    if ((exStyle & WS_EX_TOOLWINDOW) && (w < 180 || h < 80)) {
        return false;
    }

    return true;
}

void WindowTracker::RefreshWindowList() {
    struct EnumCtx {
        DWORD ownPid;
        std::vector<TrackedWindow>* out;
    };

    m_windows.clear();
    m_windows.reserve(32);

    EnumCtx ctx{ m_ownPid, &m_windows };
    EnumWindows(
        [](HWND hwnd, LPARAM lParam) -> BOOL {
            auto* c = reinterpret_cast<EnumCtx*>(lParam);
            bool isTaskbar = false;
            bool isDesktop = false;
            if (!IsRelevantWindow(hwnd, c->ownPid, isTaskbar, isDesktop)) {
                return TRUE;
            }

            RECT rc{};
            if (!QueryWindowVisualRect(hwnd, rc)) {
                return TRUE;
            }

            TrackedWindow tw{};
            tw.hwnd = hwnd;
            tw.rect = rc;
            tw.isTaskbar = isTaskbar;
            tw.isDesktop = isDesktop;
            c->out->push_back(tw);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx)
    );
}

void WindowTracker::RefreshLiveRects() {
    bool needsFullRefresh = false;
    for (auto& w : m_windows) {
        if (!IsWindow(w.hwnd) || !IsWindowVisible(w.hwnd) || IsIconic(w.hwnd)) {
            needsFullRefresh = true;
            continue;
        }
        RECT rc{};
        if (QueryWindowVisualRect(w.hwnd, rc)) {
            w.rect = rc;
        } else {
            needsFullRefresh = true;
        }
    }
    if (needsFullRefresh) {
        RefreshWindowList();
    }
}

void WindowTracker::Update(double totalSec) {
    if (!m_trackWindows && !m_trackUiElements.load()) {
        m_windows.clear();
        return;
    }

    HWND fg = GetForegroundWindow();
    const bool fgChanged = (fg != m_lastForeground);
    m_lastForeground = fg;

    if (fgChanged || totalSec >= m_nextEnumTime || m_windows.empty()) {
        RefreshWindowList();
        m_nextEnumTime = totalSec + 0.12;
    } else {
        RefreshLiveRects();
    }

    if (m_trackUiElements.load()) {
        HWND targetHwnd = nullptr;
        RECT targetRect{};
        bool targetIsDesktop = false;

        if (fg && IsWindowVisible(fg) && !IsIconic(fg)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(fg, &pid);
            if (pid != m_ownPid) {
                wchar_t cls[128]{};
                GetClassNameW(fg, cls, _countof(cls));
                if (ClassEquals(cls, L"Progman") || ClassEquals(cls, L"WorkerW")) {
                    targetHwnd = fg;
                    targetIsDesktop = true;
                    GetWindowRect(fg, &targetRect);
                } else if (!ClassEquals(cls, L"Shell_TrayWnd") &&
                           !ClassEquals(cls, L"Shell_SecondaryTrayWnd") &&
                           !IsIgnoredSystemClass(cls)) {
                    if (QueryWindowVisualRect(fg, targetRect)) {
                        targetHwnd = fg;
                    }
                }
            }
        }

        bool notify = false;
        {
            std::lock_guard<std::mutex> lock(m_uiMutex);
            if (m_uiTargetHwnd != targetHwnd) {
                m_uiTargetHwnd = targetHwnd;
                m_uiTargetIsDesktop = targetIsDesktop;
                m_uiTargetRect = targetRect;
                m_uiRescanRequested = true;
                notify = true;
            } else {
                m_uiTargetRect = targetRect;
            }
        }
        if (notify) {
            m_uiCv.notify_one();
        }
    }
}

void WindowTracker::SubtractRectFromSpans(std::vector<VisibleSpan>& spans, float cutLeft, float cutRight) {
    if (cutRight <= cutLeft || spans.empty()) return;

    std::vector<VisibleSpan> next;
    next.reserve(spans.size() + 2);

    for (const auto& s : spans) {
        if (cutRight <= s.x0 || cutLeft >= s.x1) {
            next.push_back(s);
            continue;
        }
        if (cutLeft > s.x0) {
            next.push_back({ s.x0, cutLeft });
        }
        if (cutRight < s.x1) {
            next.push_back({ cutRight, s.x1 });
        }
    }

    spans = std::move(next);
}

void WindowTracker::BuildSurfacesForMonitor(
    const MonitorInfoData& monitor,
    std::vector<SnowSurface>& outSurfaces
) const {
    outSurfaces.clear();
    if (!m_trackWindows && !m_trackUiElements.load()) {
        return;
    }

    const float monL = static_cast<float>(monitor.bounds.left);
    const float monT = static_cast<float>(monitor.bounds.top);
    const float monR = static_cast<float>(monitor.bounds.right);
    const float monB = static_cast<float>(monitor.bounds.bottom);
    const float monW = monR - monL;
    const float monH = monB - monT;
    const float dpi = monitor.dpiScale;

    if (monW <= 1.0f || monH <= 1.0f) return;

    HWND uiHwnd = nullptr;
    bool uiIsDesktop = false;
    std::vector<CachedUiRect> uiRects;
    if (m_trackUiElements.load()) {
        std::lock_guard<std::mutex> lock(m_uiMutex);
        uiHwnd = m_cachedUiHwnd;
        uiIsDesktop = m_cachedUiIsDesktop;
        uiRects = m_cachedUiRects;
    }

    std::vector<RECT> occluders;
    occluders.reserve(m_windows.size());

    const float minSpanW = 28.0f * dpi;

    auto emitClippedSurface = [&](uint64_t id, HWND hwnd, SurfaceKind kind,
                                  float worldX0, float worldX1, float worldY,
                                  float worldBottomY, int zOrder,
                                  float maxSnowH, float minYMargin) {
        const float localY = worldY - monT;
        if (localY < minYMargin || localY > monH - 4.0f * dpi) {
            return;
        }

        const float fullX0 = worldX0 - monL;
        const float fullX1 = worldX1 - monL;
        if (fullX1 <= 0.0f || fullX0 >= monW || (fullX1 - fullX0) < minSpanW) {
            return;
        }

        std::vector<VisibleSpan> spans;
        spans.push_back({ std::max(fullX0, 0.0f), std::min(fullX1, monW) });

        for (const auto& occ : occluders) {
            if (static_cast<float>(occ.top) <= worldY + 4.0f * dpi &&
                static_cast<float>(occ.bottom) >= worldY - 6.0f * dpi) {
                SubtractRectFromSpans(
                    spans,
                    static_cast<float>(occ.left) - monL,
                    static_cast<float>(occ.right) - monL
                );
                if (spans.empty()) break;
            }
        }

        spans.erase(
            std::remove_if(spans.begin(), spans.end(), [&](const VisibleSpan& s) {
                return (s.x1 - s.x0) < minSpanW;
            }),
            spans.end()
        );

        SnowSurface surf{};
        surf.id = id;
        surf.hwnd = hwnd;
        surf.kind = kind;
        surf.fullX0 = fullX0;
        surf.fullX1 = fullX1;
        surf.y = localY;
        surf.bottomY = worldBottomY - monT;
        surf.maxSnowHeight = maxSnowH;
        surf.zOrder = zOrder;
        surf.visibleSpans = std::move(spans);
        outSurfaces.push_back(std::move(surf));
    };

    int zOrder = 0;
    for (const auto& w : m_windows) {
        if (m_trackWindows) {
            const float cornerInset = w.isTaskbar ? 0.0f : (6.0f * dpi);
            const float x0 = static_cast<float>(w.rect.left) + cornerInset;
            const float x1 = static_cast<float>(w.rect.right) - cornerInset;
            const float y = static_cast<float>(w.rect.top);
            const float botY = static_cast<float>(w.rect.bottom);
            const SurfaceKind kind = w.isTaskbar ? SurfaceKind::Taskbar : SurfaceKind::WindowTop;
            const float maxH = w.isTaskbar ? (24.0f * dpi) : (20.0f * dpi);
            const float minY = w.isTaskbar ? (14.0f * dpi) : (16.0f * dpi);

            emitClippedSurface(MakeWindowSurfaceId(w.hwnd, kind), w.hwnd, kind, x0, x1, y, botY, zOrder, maxH, minY);
        }

        if (!uiIsDesktop && uiHwnd && w.hwnd == uiHwnd && !uiRects.empty()) {
            const float winL = static_cast<float>(w.rect.left);
            const float winT = static_cast<float>(w.rect.top);
            const float winR = static_cast<float>(w.rect.right);
            const float winB = static_cast<float>(w.rect.bottom);

            for (const auto& ui : uiRects) {
                float ux0 = std::clamp(winL + ui.relLeft + 3.0f * dpi, winL + 4.0f * dpi, winR - 4.0f * dpi);
                float ux1 = std::clamp(winL + ui.relRight - 3.0f * dpi, winL + 4.0f * dpi, winR - 4.0f * dpi);
                float uy = winT + ui.relTop;
                if (uy < winT + 26.0f * dpi || uy > winB - 12.0f * dpi) continue;
                if (ux1 - ux0 < 48.0f * dpi) continue;

                emitClippedSurface(
                    ui.id,
                    w.hwnd,
                    SurfaceKind::UiElement,
                    ux0,
                    ux1,
                    uy,
                    uy + ui.height,
                    zOrder,
                    11.5f * dpi,
                    30.0f * dpi
                );
            }
        }

        occluders.push_back(w.rect);
        ++zOrder;
    }

    if (uiIsDesktop && uiHwnd && !uiRects.empty()) {
        for (const auto& ui : uiRects) {
            emitClippedSurface(
                ui.id,
                uiHwnd,
                SurfaceKind::UiElement,
                ui.relLeft + 4.0f * dpi,
                ui.relRight - 4.0f * dpi,
                ui.relTop + 2.0f * dpi,
                ui.relTop + ui.height,
                zOrder + 100,
                9.5f * dpi,
                22.0f * dpi
            );
        }
    }
}

void WindowTracker::UiWorkerThread() {
    HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comInit = SUCCEEDED(coHr);

    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationTreeWalker> walker;
    ComPtr<IUIAutomationCacheRequest> cacheReq;

    if (comInit) {
        if (SUCCEEDED(CoCreateInstance(
                CLSID_CUIAutomation,
                nullptr,
                CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(&automation)
            )) && automation) {
            automation->get_ControlViewWalker(&walker);
            if (SUCCEEDED(automation->CreateCacheRequest(&cacheReq)) && cacheReq) {
                cacheReq->AddProperty(UIA_BoundingRectanglePropertyId);
                cacheReq->AddProperty(UIA_ControlTypePropertyId);
                cacheReq->AddProperty(UIA_IsOffscreenPropertyId);
                cacheReq->AddProperty(UIA_AutomationIdPropertyId);
                cacheReq->AddProperty(UIA_NamePropertyId);
            }
        }
    }

    LARGE_INTEGER qpcFreq{};
    QueryPerformanceFrequency(&qpcFreq);
    const double invFreqMs = 1000.0 / static_cast<double>(qpcFreq.QuadPart);

    while (true) {
        HWND targetHwnd = nullptr;
        bool isDesktop = false;

        {
            std::unique_lock<std::mutex> lock(m_uiMutex);
            m_uiCv.wait_for(lock, std::chrono::milliseconds(380), [this]() {
                return m_uiStop || m_uiRescanRequested;
            });
            if (m_uiStop) break;
            m_uiRescanRequested = false;
            targetHwnd = m_uiTargetHwnd;
            isDesktop = m_uiTargetIsDesktop;
        }

        if (!m_trackUiElements.load() || !automation || !walker || !cacheReq || !targetHwnd || !IsWindow(targetHwnd)) {
            std::lock_guard<std::mutex> lock(m_uiMutex);
            m_cachedUiRects.clear();
            m_cachedUiHwnd = nullptr;
            m_cachedUiIsDesktop = false;
            continue;
        }

        LARGE_INTEGER scanStart{};
        QueryPerformanceCounter(&scanStart);

        std::vector<CachedUiRect> results;

        if (isDesktop) {
            HWND listHwnd = FindDesktopListViewHwnd();
            if (listHwnd && IsWindowVisible(listHwnd)) {
                ComPtr<IUIAutomationElement> listEl;
                if (SUCCEEDED(automation->ElementFromHandleBuildCache(listHwnd, cacheReq.Get(), &listEl)) && listEl) {
                    ComPtr<IUIAutomationElement> child;
                    walker->GetFirstChildElementBuildCache(listEl.Get(), cacheReq.Get(), &child);
                    int visited = 0;
                    while (child && visited < 48 && results.size() < 28) {
                        ++visited;
                        LARGE_INTEGER now{};
                        QueryPerformanceCounter(&now);
                        if ((now.QuadPart - scanStart.QuadPart) * invFreqMs > 16.0) break;

                        BOOL offscreen = FALSE;
                        child->get_CachedIsOffscreen(&offscreen);
                        CONTROLTYPEID ct = 0;
                        child->get_CachedControlType(&ct);
                        RECT rc{};
                        if (!offscreen && ct == UIA_ListItemControlTypeId &&
                            SUCCEEDED(child->get_CachedBoundingRectangle(&rc))) {
                            float w = static_cast<float>(rc.right - rc.left);
                            float h = static_cast<float>(rc.bottom - rc.top);
                            if (w >= 40.0f && w <= 220.0f && h >= 40.0f && h <= 220.0f) {
                                BSTR nameBstr = nullptr;
                                child->get_CachedName(&nameBstr);
                                uint64_t id = 14695981039346656037ull;
                                id = Fnv1aMix(id, 0xDE5C709u);
                                if (nameBstr && nameBstr[0] != L'\0') {
                                    id = HashWideString(id, nameBstr);
                                } else {
                                    id = Fnv1aMix(id, static_cast<uint64_t>(rc.left / 32));
                                    id = Fnv1aMix(id, static_cast<uint64_t>(rc.top / 32));
                                }
                                if (nameBstr) SysFreeString(nameBstr);

                                CachedUiRect cr{};
                                cr.id = id;
                                cr.relLeft = static_cast<float>(rc.left);
                                cr.relRight = static_cast<float>(rc.right);
                                cr.relTop = static_cast<float>(rc.top);
                                cr.height = h;
                                results.push_back(cr);
                            }
                        }

                        ComPtr<IUIAutomationElement> next;
                        walker->GetNextSiblingElementBuildCache(child.Get(), cacheReq.Get(), &next);
                        child = std::move(next);
                    }
                }
            }
        } else {
            RECT winRect{};
            if (QueryWindowVisualRect(targetHwnd, winRect)) {
                const float winW = static_cast<float>(winRect.right - winRect.left);
                const float winH = static_cast<float>(winRect.bottom - winRect.top);
                const UINT rawDpi = GetDpiForWindow(targetHwnd);
                const float winDpi = (rawDpi >= 72) ? (static_cast<float>(rawDpi) / 96.0f) : 1.0f;

                if (winW >= 240.0f * winDpi && winH >= 160.0f * winDpi) {
                    ComPtr<IUIAutomationElement> root;
                    if (SUCCEEDED(automation->ElementFromHandleBuildCache(targetHwnd, cacheReq.Get(), &root)) && root) {
                        struct Candidate {
                            CachedUiRect rect;
                            int score;
                        };
                        std::vector<Candidate> candidates;
                        candidates.reserve(64);

                        struct QueueItem {
                            ComPtr<IUIAutomationElement> el;
                            int depth;
                        };
                        std::queue<QueueItem> q;
                        q.push({ root, 0 });

                        constexpr int kMaxDepth = 6;
                        constexpr int kMaxVisited = 180;
                        constexpr int kMaxChildrenPerNode = 24;
                        constexpr double kMaxScanMs = 15.0;

                        int visited = 0;
                        while (!q.empty() && visited < kMaxVisited) {
                            LARGE_INTEGER now{};
                            QueryPerformanceCounter(&now);
                            if ((now.QuadPart - scanStart.QuadPart) * invFreqMs > kMaxScanMs) {
                                break;
                            }

                            QueueItem item = std::move(q.front());
                            q.pop();
                            ++visited;

                            if (item.depth > 0) {
                                BOOL offscreen = FALSE;
                                item.el->get_CachedIsOffscreen(&offscreen);
                                if (offscreen) {
                                    continue;
                                }

                                RECT rc{};
                                if (SUCCEEDED(item.el->get_CachedBoundingRectangle(&rc))) {
                                    const float w = static_cast<float>(rc.right - rc.left);
                                    const float h = static_cast<float>(rc.bottom - rc.top);

                                    if (rc.right <= winRect.left || rc.left >= winRect.right ||
                                        rc.bottom <= winRect.top || rc.top >= winRect.bottom) {
                                        continue;
                                    }

                                    CONTROLTYPEID ct = 0;
                                    item.el->get_CachedControlType(&ct);

                                    const float relL = static_cast<float>(rc.left - winRect.left);
                                    const float relR = static_cast<float>(rc.right - winRect.left);
                                    const float relT = static_cast<float>(rc.top - winRect.top);

                                    if (w >= 64.0f * winDpi && h >= 22.0f * winDpi &&
                                        relT >= 32.0f * winDpi && relT <= winH - 22.0f * winDpi &&
                                        relL >= -4.0f * winDpi && relR <= winW + 4.0f * winDpi) {
                                        int score = ScoreUiControlType(ct, w / winDpi, h / winDpi, winW / winDpi, winH / winDpi);
                                        if (score > 0) {
                                            float logW = w / winDpi;
                                            if (logW >= 85.0f && logW <= 560.0f) score += 8;
                                            if (relT < winH * 0.45f) score += 4;

                                            uint64_t id = 14695981039346656037ull;
                                            id = Fnv1aMix(id, reinterpret_cast<uintptr_t>(targetHwnd));
                                            id = Fnv1aMix(id, static_cast<uint64_t>(ct));

                                            BSTR autoId = nullptr;
                                            BSTR nameBstr = nullptr;
                                            item.el->get_CachedAutomationId(&autoId);
                                            item.el->get_CachedName(&nameBstr);
                                            if (autoId && autoId[0] != L'\0') {
                                                id = HashWideString(id, autoId);
                                            } else if (nameBstr && nameBstr[0] != L'\0') {
                                                id = HashWideString(id, nameBstr);
                                                id = Fnv1aMix(id, static_cast<uint64_t>(std::max(0, static_cast<int>(relL / (48.0f * winDpi)))));
                                            } else {
                                                id = Fnv1aMix(id, static_cast<uint64_t>(std::max(0, static_cast<int>(relL / (32.0f * winDpi)))));
                                                id = Fnv1aMix(id, static_cast<uint64_t>(std::max(0, static_cast<int>(relT / (32.0f * winDpi)))));
                                                id = Fnv1aMix(id, static_cast<uint64_t>(std::max(0, static_cast<int>(w / (40.0f * winDpi)))));
                                            }
                                            if (autoId) SysFreeString(autoId);
                                            if (nameBstr) SysFreeString(nameBstr);

                                            CachedUiRect cr{};
                                            cr.id = id;
                                            cr.relLeft = relL;
                                            cr.relRight = relR;
                                            cr.relTop = relT;
                                            cr.height = h;
                                            candidates.push_back({ cr, score });
                                        }
                                    }
                                }
                            }

                            if (item.depth < kMaxDepth) {
                                ComPtr<IUIAutomationElement> child;
                                walker->GetFirstChildElementBuildCache(item.el.Get(), cacheReq.Get(), &child);
                                int childCount = 0;
                                while (child && childCount < kMaxChildrenPerNode && visited + static_cast<int>(q.size()) < kMaxVisited) {
                                    q.push({ child, item.depth + 1 });
                                    ++childCount;
                                    ComPtr<IUIAutomationElement> next;
                                    walker->GetNextSiblingElementBuildCache(child.Get(), cacheReq.Get(), &next);
                                    child = std::move(next);
                                }
                            }
                        }

                        std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
                            if (a.score != b.score) return a.score > b.score;
                            return a.rect.relTop < b.rect.relTop;
                        });

                        results.reserve(14);
                        for (const auto& c : candidates) {
                            if (results.size() >= 14) break;

                            bool overlapsExisting = false;
                            for (const auto& r : results) {
                                float overlapX = std::min(c.rect.relRight, r.relRight) - std::max(c.rect.relLeft, r.relLeft);
                                float dy = std::abs(c.rect.relTop - r.relTop);
                                if (overlapX > 10.0f * winDpi && dy < 28.0f * winDpi) {
                                    overlapsExisting = true;
                                    break;
                                }
                                if (c.rect.id == r.id) {
                                    overlapsExisting = true;
                                    break;
                                }
                            }
                            if (!overlapsExisting) {
                                results.push_back(c.rect);
                            }
                        }
                    }
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(m_uiMutex);
            if (!m_uiStop && m_uiTargetHwnd == targetHwnd) {
                m_cachedUiHwnd = targetHwnd;
                m_cachedUiIsDesktop = isDesktop;
                m_cachedUiRects = std::move(results);
            }
        }
    }

    cacheReq.Reset();
    walker.Reset();
    automation.Reset();
    if (comInit) {
        CoUninitialize();
    }
}
