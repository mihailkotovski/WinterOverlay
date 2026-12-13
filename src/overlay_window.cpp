#include "overlay_window.h"

#include <dwmapi.h>
#include <algorithm>
#include <cwchar>

namespace {

constexpr wchar_t kOverlayClassName[] = L"WinterOverlayWindowClass";

// Missing in older SDKs; supported since Windows 10 version 2004.
#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

bool IsTaskbarClass(const wchar_t* cls) {
    return _wcsicmp(cls, L"Shell_TrayWnd") == 0 ||
           _wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0;
}

bool IsTransientPopupClass(const wchar_t* cls) {
    static constexpr const wchar_t* kTransient[] = {
        L"#32768",
        L"tooltips_class32",
        L"ComboLBox",
        L"DropDown",
        L"SysShadow",
        L"Xaml_WindowedPopupClass",
        L"TopLevelWindowForOverflowXamlIsland",
        L"NotifyIconOverflowWindow",
        L"Windows.UI.Core.CoreWindow",
        L"Shell_InputSwitchTopLevelWindow",
        L"WinterOverlayTrayHostClass",
        L"WinterOverlaySettingsWindowClass",
        L"WinterOverlayWindowClass",
    };
    for (const wchar_t* name : kTransient) {
        if (_wcsicmp(cls, name) == 0) {
            return true;
        }
    }
    return false;
}

}

OverlayWindow::~OverlayWindow() {
    Destroy();
}

bool OverlayWindow::RegisterWindowClass(HINSTANCE hInstance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &OverlayWindow::WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = kOverlayClassName;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    return RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

bool OverlayWindow::Create(HINSTANCE hInstance, const MonitorInfoData& mon) {
    Destroy();

    m_bounds = mon.bounds;
    m_dpiScale = mon.dpiScale;

    const int monWidth = m_bounds.right - m_bounds.left;
    const int monHeight = m_bounds.bottom - m_bounds.top;
    if (monWidth <= 0 || monHeight <= 1) {
        return false;
    }

    m_width = monWidth;
    m_height = monHeight - 1;

    const DWORD exStyle =
        WS_EX_NOREDIRECTIONBITMAP |
        WS_EX_LAYERED |
        WS_EX_TRANSPARENT |
        WS_EX_TOPMOST |
        WS_EX_TOOLWINDOW |
        WS_EX_NOACTIVATE;

    m_hwnd = CreateWindowExW(
        exStyle,
        kOverlayClassName,
        L"WinterOverlay",
        WS_POPUP,
        m_bounds.left,
        m_bounds.top,
        m_width,
        m_height,
        nullptr,
        nullptr,
        hInstance,
        this
    );

    if (!m_hwnd) {
        return false;
    }

    SetWindowPos(
        m_hwnd,
        HWND_TOPMOST,
        m_bounds.left,
        m_bounds.top,
        m_width,
        m_height,
        SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSENDCHANGING
    );
    m_visible = true;
    return true;
}

void OverlayWindow::Destroy() {
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    m_width = 0;
    m_height = 0;
    m_visible = false;
}

void OverlayWindow::SetVisible(bool visible) {
    if (!m_hwnd || m_visible == visible) {
        return;
    }
    m_visible = visible;
    if (visible) {
        SetWindowPos(
            m_hwnd,
            HWND_TOPMOST,
            m_bounds.left,
            m_bounds.top,
            m_width,
            m_height,
            SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSENDCHANGING
        );
    } else {
        ShowWindow(m_hwnd, SW_HIDE);
    }
}

void OverlayWindow::EnsureTopmost() {
    if (!m_hwnd || !m_visible) {
        return;
    }
    SetWindowPos(
        m_hwnd,
        HWND_TOPMOST,
        0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOSENDCHANGING
    );
}

void OverlayWindow::SetCaptureVisible(bool visible) {
    if (m_hwnd) {
        SetWindowDisplayAffinity(m_hwnd, visible ? WDA_NONE : WDA_EXCLUDEFROMCAPTURE);
    }
}

void OverlayWindow::EnsureTopmostIfNeeded(DWORD ownPid, bool aboveOtherTopmost) {
    if (!m_hwnd || !m_visible) {
        return;
    }

    const LONG_PTR exStyle = GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TOPMOST) == 0) {
        EnsureTopmost();
        return;
    }

    HWND cur = GetWindow(m_hwnd, GW_HWNDPREV);
    int steps = 0;
    while (cur && steps < 48) {
        ++steps;
        if (IsWindowVisible(cur)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(cur, &pid);
            if (pid != ownPid) {
                BOOL cloaked = FALSE;
                DwmGetWindowAttribute(cur, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
                if (!cloaked) {
                    const LONG_PTR prevEx = GetWindowLongPtrW(cur, GWL_EXSTYLE);
                    if ((prevEx & WS_EX_LAYERED) && (prevEx & WS_EX_TRANSPARENT)) {
                        cur = GetWindow(cur, GW_HWNDPREV);
                        continue;
                    }
                    wchar_t cls[128]{};
                    // Every window above a topmost overlay is topmost itself. Unless the user wants
                    // to stay above those, only re-raise over the taskbar to avoid z-order fights.
                    if (GetClassNameW(cur, cls, _countof(cls)) > 0 && !IsTransientPopupClass(cls) &&
                        (aboveOtherTopmost || IsTaskbarClass(cls))) {
                        RECT rc{};
                        if (GetWindowRect(cur, &rc) &&
                            (rc.right - rc.left) >= 60 &&
                            (rc.bottom - rc.top) >= 24) {
                            EnsureTopmost();
                            return;
                        }
                    }
                }
            }
        }
        cur = GetWindow(cur, GW_HWNDPREV);
    }
}

LRESULT CALLBACK OverlayWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_WINDOWPOSCHANGING: {
        auto* wp = reinterpret_cast<WINDOWPOS*>(lParam);
        if (wp && !(wp->flags & SWP_HIDEWINDOW) && !(wp->flags & SWP_NOZORDER)) {
            if (wp->hwndInsertAfter == HWND_NOTOPMOST || wp->hwndInsertAfter == HWND_BOTTOM) {
                wp->hwndInsertAfter = HWND_TOPMOST;
            }
        }
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        return 0;
    }
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}
