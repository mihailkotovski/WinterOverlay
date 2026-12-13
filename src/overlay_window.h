#pragma once

#include <windows.h>

struct MonitorInfoData {
    HMONITOR handle = nullptr;
    RECT bounds{};
    float dpiScale = 1.0f;
    bool isPrimary = false;
};

class OverlayWindow {
public:
    OverlayWindow() = default;
    ~OverlayWindow();

    OverlayWindow(const OverlayWindow&) = delete;
    OverlayWindow& operator=(const OverlayWindow&) = delete;

    static bool RegisterWindowClass(HINSTANCE hInstance);

    bool Create(HINSTANCE hInstance, const MonitorInfoData& mon);
    void Destroy();

    void SetVisible(bool visible);
    void EnsureTopmost();
    void EnsureTopmostIfNeeded(DWORD ownPid, bool aboveOtherTopmost);
    void SetCaptureVisible(bool visible);

    HWND GetHwnd() const { return m_hwnd; }
    RECT GetBounds() const { return m_bounds; }
    int GetWidth() const { return m_width; }
    int GetHeight() const { return m_height; }
    float GetDpiScale() const { return m_dpiScale; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND m_hwnd = nullptr;
    RECT m_bounds{};
    int m_width = 0;
    int m_height = 0;
    float m_dpiScale = 1.0f;
    bool m_visible = false;
    bool m_captureVisible = true;
};
