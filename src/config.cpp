#include "config.h"

#include <windows.h>
#include <shlobj.h>
#include <filesystem>
#include <algorithm>

namespace {

constexpr wchar_t kSection[] = L"Settings";
constexpr wchar_t kRunRegPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"WinterOverlay";

int ReadInt(const std::wstring& path, const wchar_t* key, int defVal) {
    return static_cast<int>(GetPrivateProfileIntW(kSection, key, defVal, path.c_str()));
}

void WriteInt(const std::wstring& path, const wchar_t* key, int val) {
    std::wstring str = std::to_wstring(val);
    WritePrivateProfileStringW(kSection, key, str.c_str(), path.c_str());
}

}

std::wstring ConfigManager::GetConfigFilePath() {
    PWSTR appData = nullptr;
    std::filesystem::path dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData)) && appData) {
        dir = std::filesystem::path(appData) / L"WinterOverlay";
        CoTaskMemFree(appData);
    } else {
        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        dir = std::filesystem::path(exePath).parent_path();
    }

    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return (dir / L"settings.ini").wstring();
}

AppConfig ConfigManager::Load() {
    AppConfig cfg;
    const std::wstring path = GetConfigFilePath();

    cfg.showSnow = ReadInt(path, L"ShowSnow", 1) != 0;
    cfg.showGarland = ReadInt(path, L"ShowGarland", 1) != 0;
    cfg.showIcicles = ReadInt(path, L"ShowIcicles", 1) != 0;
    cfg.showWindowSnow = ReadInt(path, L"ShowWindowSnow", 1) != 0;
    cfg.showUiElementSnow = ReadInt(path, L"ShowUiElementSnow", 1) != 0;
    cfg.showCornerFrost = ReadInt(path, L"ShowCornerFrost", 1) != 0;
    cfg.deepCornerFrost = ReadInt(path, L"DeepCornerFrost", 0) != 0;
    cfg.showWindowIcicles = ReadInt(path, L"ShowWindowIcicles", 1) != 0;
    cfg.showClickEffects = ReadInt(path, L"ShowClickEffects", 1) != 0;

    int density = std::clamp(ReadInt(path, L"SnowDensity", static_cast<int>(SnowDensity::Medium)), 0, 2);
    cfg.snowDensity = static_cast<SnowDensity>(density);

    int snowStyle = ReadInt(path, L"SnowStyle", static_cast<int>(SnowStyle::Classic));
    if (snowStyle < 0 || snowStyle > 2) {
        snowStyle = static_cast<int>(SnowStyle::Classic);
    }
    cfg.snowStyle = static_cast<SnowStyle>(snowStyle);
    int snowShape = std::clamp(ReadInt(path, L"SnowShape", static_cast<int>(SnowShape::Classic)), 0, 2);
    cfg.snowShape = static_cast<SnowShape>(snowShape);
    cfg.liveWeather = ReadInt(path, L"LiveWeather", 1) != 0;

    int clickStyle = std::clamp(ReadInt(path, L"ClickEffectStyle", static_cast<int>(ClickEffectStyle::Fireworks)), 0, 2);
    cfg.clickEffectStyle = static_cast<ClickEffectStyle>(clickStyle);

    int palette = std::clamp(ReadInt(path, L"GarlandPalette", static_cast<int>(GarlandPalette::Classic)), 0, 2);
    cfg.garlandPalette = static_cast<GarlandPalette>(palette);

    int mode = std::clamp(ReadInt(path, L"GarlandMode", static_cast<int>(GarlandMode::Twinkle)), 0, 3);
    cfg.garlandMode = static_cast<GarlandMode>(mode);

    int opacityPct = std::clamp(ReadInt(path, L"OpacityPercent", 100), 25, 100);
    cfg.opacity = static_cast<float>(opacityPct) / 100.0f;

    int fps = ReadInt(path, L"FpsLimit", 60);
    if (fps == 30) {
        cfg.fpsLimit = FpsLimit::Fps30;
    } else if (fps == 0) {
        cfg.fpsLimit = FpsLimit::VSync;
    } else {
        cfg.fpsLimit = FpsLimit::Fps60;
    }

    cfg.pauseInFullscreen = ReadInt(path, L"PauseInFullscreen", 1) != 0;
    cfg.mouseInteraction = ReadInt(path, L"MouseInteraction", 1) != 0;
    cfg.soundEffects = ReadInt(path, L"SoundEffects", 0) != 0;
    cfg.showInScreenshots = ReadInt(path, L"ShowInScreenshots", 1) != 0;
    cfg.showAboveTopmost = ReadInt(path, L"ShowAboveTopmost", 1) != 0;

    return cfg;
}

void ConfigManager::Save(const AppConfig& cfg) {
    const std::wstring path = GetConfigFilePath();

    WriteInt(path, L"ShowSnow", cfg.showSnow ? 1 : 0);
    WriteInt(path, L"ShowGarland", cfg.showGarland ? 1 : 0);
    WriteInt(path, L"ShowIcicles", cfg.showIcicles ? 1 : 0);
    WriteInt(path, L"ShowWindowSnow", cfg.showWindowSnow ? 1 : 0);
    WriteInt(path, L"ShowUiElementSnow", cfg.showUiElementSnow ? 1 : 0);
    WriteInt(path, L"ShowCornerFrost", cfg.showCornerFrost ? 1 : 0);
    WriteInt(path, L"DeepCornerFrost", cfg.deepCornerFrost ? 1 : 0);
    WriteInt(path, L"ShowWindowIcicles", cfg.showWindowIcicles ? 1 : 0);
    WriteInt(path, L"ShowClickEffects", cfg.showClickEffects ? 1 : 0);
    WriteInt(path, L"SnowDensity", static_cast<int>(cfg.snowDensity));
    WriteInt(path, L"SnowStyle", static_cast<int>(cfg.snowStyle));
    WriteInt(path, L"SnowShape", static_cast<int>(cfg.snowShape));
    WriteInt(path, L"LiveWeather", cfg.liveWeather ? 1 : 0);
    WriteInt(path, L"ClickEffectStyle", static_cast<int>(cfg.clickEffectStyle));
    WriteInt(path, L"GarlandPalette", static_cast<int>(cfg.garlandPalette));
    WriteInt(path, L"GarlandMode", static_cast<int>(cfg.garlandMode));
    WriteInt(path, L"OpacityPercent", static_cast<int>(cfg.opacity * 100.0f + 0.5f));
    WriteInt(path, L"FpsLimit", static_cast<int>(cfg.fpsLimit));
    WriteInt(path, L"PauseInFullscreen", cfg.pauseInFullscreen ? 1 : 0);
    WriteInt(path, L"MouseInteraction", cfg.mouseInteraction ? 1 : 0);
    WriteInt(path, L"SoundEffects", cfg.soundEffects ? 1 : 0);
    WriteInt(path, L"ShowInScreenshots", cfg.showInScreenshots ? 1 : 0);
    WriteInt(path, L"ShowAboveTopmost", cfg.showAboveTopmost ? 1 : 0);
}

bool ConfigManager::IsAutoStartEnabled() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegPath, 0, KEY_READ, &key) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    LONG res = RegQueryValueExW(key, kRunValueName, nullptr, &type, nullptr, &size);
    RegCloseKey(key);
    return res == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && size > sizeof(wchar_t);
}

bool ConfigManager::SetAutoStartEnabled(bool enable) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegPath, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }

    LONG res = ERROR_SUCCESS;
    if (enable) {
        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        std::wstring value = L"\"";
        value += exePath;
        value += L"\" --tray";
        res = RegSetValueExW(
            key,
            kRunValueName,
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(value.c_str()),
            static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))
        );
    } else {
        res = RegDeleteValueW(key, kRunValueName);
        if (res == ERROR_FILE_NOT_FOUND) {
            res = ERROR_SUCCESS;
        }
    }

    RegCloseKey(key);
    return res == ERROR_SUCCESS;
}
