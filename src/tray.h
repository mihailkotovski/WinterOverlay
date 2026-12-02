#pragma once

#include "config.h"

#include <windows.h>
#include <shellapi.h>
#include <functional>

enum class TrayAction {
    ClearAllSnow,
    DropAllIcicles,
    RegrowAllIcicles
};

class TrayController {
public:
    using ConfigChangedCallback = std::function<void()>;
    using DisplayChangedCallback = std::function<void()>;
    using ActionCallback = std::function<void(TrayAction)>;
    using OpenSettingsCallback = std::function<void()>;
    using ExitCallback = std::function<void()>;

    TrayController() = default;
    ~TrayController();

    TrayController(const TrayController&) = delete;
    TrayController& operator=(const TrayController&) = delete;

    bool Create(
        HINSTANCE hInstance,
        AppConfig* config,
        ConfigChangedCallback onConfigChanged,
        DisplayChangedCallback onDisplayChanged,
        ActionCallback onAction,
        OpenSettingsCallback onOpenSettings,
        ExitCallback onExit
    );
    void Destroy();

    HWND GetHwnd() const { return m_hwnd; }

    static HICON LoadAppIcon(HINSTANCE hInstance, int size = 32);
    static HICON CreateSnowflakeIcon(int size = 32);
    static UINT GetShowSettingsMessage();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void AddTrayIcon();
    void RemoveTrayIcon();
    void ShowContextMenu();
    void HandleMenuCommand(UINT cmdId);

    HWND m_hwnd = nullptr;
    HICON m_icon = nullptr;
    NOTIFYICONDATAW m_nid{};
    bool m_iconAdded = false;
    UINT m_taskbarCreatedMsg = 0;
    UINT m_showSettingsMsg = 0;

    AppConfig* m_config = nullptr;
    ConfigChangedCallback m_onConfigChanged;
    DisplayChangedCallback m_onDisplayChanged;
    ActionCallback m_onAction;
    OpenSettingsCallback m_onOpenSettings;
    ExitCallback m_onExit;
};
