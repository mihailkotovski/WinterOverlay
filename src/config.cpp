#include "config.h"

#include <windows.h>
#include <shlobj.h>
#include <filesystem>
#include <fstream>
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

namespace {

void ReadEffects(const std::wstring& path, const wchar_t* section, EffectSettings& cfg) {
    auto read = [&](const wchar_t* key, int fallback) {
        return static_cast<int>(GetPrivateProfileIntW(section, key, fallback, path.c_str()));
    };
    cfg.showSnow = read(L"ShowSnow", 1) != 0;
    cfg.showGarland = read(L"ShowGarland", 1) != 0;
    cfg.showIcicles = read(L"ShowIcicles", 1) != 0;
    cfg.showWindowSnow = read(L"ShowWindowSnow", 1) != 0;
    cfg.showUiElementSnow = read(L"ShowUiElementSnow", 1) != 0;
    cfg.showCornerFrost = read(L"ShowCornerFrost", 1) != 0;
    cfg.deepCornerFrost = read(L"DeepCornerFrost", 0) != 0;
    cfg.showWindowIcicles = read(L"ShowWindowIcicles", 1) != 0;
    cfg.showClickEffects = read(L"ShowClickEffects", 1) != 0;

    int density = std::clamp(read(L"SnowDensity", static_cast<int>(SnowDensity::Medium)), 0, 2);
    cfg.snowDensity = static_cast<SnowDensity>(density);

    int snowStyle = read(L"SnowStyle", static_cast<int>(SnowStyle::Classic));
    if (snowStyle < 0 || snowStyle > 2) {
        snowStyle = static_cast<int>(SnowStyle::Classic);
    }
    cfg.snowStyle = static_cast<SnowStyle>(snowStyle);
    int snowShape = std::clamp(read(L"SnowShape", static_cast<int>(SnowShape::Classic)), 0, 2);
    cfg.snowShape = static_cast<SnowShape>(snowShape);
    cfg.liveWeather = read(L"LiveWeather", 1) != 0;

    int clickStyle = std::clamp(read(L"ClickEffectStyle", static_cast<int>(ClickEffectStyle::Fireworks)), 0, 2);
    cfg.clickEffectStyle = static_cast<ClickEffectStyle>(clickStyle);

    int palette = std::clamp(read(L"GarlandPalette", static_cast<int>(GarlandPalette::Classic)), 0, 2);
    cfg.garlandPalette = static_cast<GarlandPalette>(palette);

    int mode = std::clamp(read(L"GarlandMode", static_cast<int>(GarlandMode::Twinkle)), 0, 3);
    cfg.garlandMode = static_cast<GarlandMode>(mode);

    int opacityPct = std::clamp(read(L"OpacityPercent", 100), 25, 100);
    cfg.opacity = static_cast<float>(opacityPct) / 100.0f;

    int fps = read(L"FpsLimit", 60);
    if (fps == 30) {
        cfg.fpsLimit = FpsLimit::Fps30;
    } else if (fps == 0) {
        cfg.fpsLimit = FpsLimit::VSync;
    } else {
        cfg.fpsLimit = FpsLimit::Fps60;
    }
}

template<class Writer>
void WriteEffects(const EffectSettings& cfg, Writer write) {
    write(L"ShowSnow", cfg.showSnow ? 1 : 0);
    write(L"ShowGarland", cfg.showGarland ? 1 : 0);
    write(L"ShowIcicles", cfg.showIcicles ? 1 : 0);
    write(L"ShowWindowSnow", cfg.showWindowSnow ? 1 : 0);
    write(L"ShowUiElementSnow", cfg.showUiElementSnow ? 1 : 0);
    write(L"ShowCornerFrost", cfg.showCornerFrost ? 1 : 0);
    write(L"DeepCornerFrost", cfg.deepCornerFrost ? 1 : 0);
    write(L"ShowWindowIcicles", cfg.showWindowIcicles ? 1 : 0);
    write(L"ShowClickEffects", cfg.showClickEffects ? 1 : 0);
    write(L"SnowDensity", static_cast<int>(cfg.snowDensity));
    write(L"SnowStyle", static_cast<int>(cfg.snowStyle));
    write(L"SnowShape", static_cast<int>(cfg.snowShape));
    write(L"LiveWeather", cfg.liveWeather ? 1 : 0);
    write(L"ClickEffectStyle", static_cast<int>(cfg.clickEffectStyle));
    write(L"GarlandPalette", static_cast<int>(cfg.garlandPalette));
    write(L"GarlandMode", static_cast<int>(cfg.garlandMode));
    write(L"OpacityPercent", static_cast<int>(cfg.opacity * 100.0f + 0.5f));
    write(L"FpsLimit", static_cast<int>(cfg.fpsLimit));
}

} // namespace

AppConfig ConfigManager::Load() {
    AppConfig cfg;
    const std::wstring path = GetConfigFilePath();

    ReadEffects(path, kSection, cfg);
    cfg.pauseInFullscreen = ReadInt(path, L"PauseInFullscreen", 1) != 0;
    cfg.mouseInteraction = ReadInt(path, L"MouseInteraction", 1) != 0;
    cfg.soundEffects = ReadInt(path, L"SoundEffects", 0) != 0;
    cfg.showInScreenshots = ReadInt(path, L"ShowInScreenshots", 1) != 0;
    cfg.showAboveTopmost = ReadInt(path, L"ShowAboveTopmost", 1) != 0;

    return cfg;
}

void ConfigManager::Save(const AppConfig& cfg) {
    const std::wstring path = GetConfigFilePath();

    WriteEffects(cfg, [&](const wchar_t* key, int value) { WriteInt(path, key, value); });
    WriteInt(path, L"PauseInFullscreen", cfg.pauseInFullscreen ? 1 : 0);
    WriteInt(path, L"MouseInteraction", cfg.mouseInteraction ? 1 : 0);
    WriteInt(path, L"SoundEffects", cfg.soundEffects ? 1 : 0);
    WriteInt(path, L"ShowInScreenshots", cfg.showInScreenshots ? 1 : 0);
    WriteInt(path, L"ShowAboveTopmost", cfg.showAboveTopmost ? 1 : 0);
}

const std::vector<EffectPreset>& ConfigManager::BuiltInPresets() {
    static const std::vector<EffectPreset> presets = [] {
        EffectSettings festive;
        EffectSettings calm;
        calm.garlandPalette = GarlandPalette::WarmWhite;
        calm.garlandMode = GarlandMode::Steady;
        calm.snowDensity = SnowDensity::Light;
        calm.showClickEffects = calm.showIcicles = calm.liveWeather = false;
        calm.opacity = 0.75f;

        EffectSettings storm;
        storm.snowStyle = SnowStyle::Snowstorm;
        storm.snowDensity = SnowDensity::Blizzard;
        storm.deepCornerFrost = true;
        storm.showClickEffects = storm.showGarland = false;

        EffectSettings work;
        work.snowStyle = SnowStyle::MinimalDots;
        work.snowDensity = SnowDensity::Light;
        work.showWindowSnow = work.showUiElementSnow = work.showCornerFrost = false;
        work.showGarland = work.showIcicles = work.showClickEffects = work.liveWeather = false;
        work.opacity = 0.45f;
        work.fpsLimit = FpsLimit::Fps30;
        return std::vector<EffectPreset>{{L"Новый год", festive}, {L"Тихий вечер", calm},
                                         {L"Метель", storm}, {L"Работа", work}};
    }();
    return presets;
}

std::vector<EffectPreset> ConfigManager::LoadPresets() {
    auto path = std::filesystem::path(GetConfigFilePath()).replace_filename(L"presets.ini");
    std::vector<EffectPreset> result;
    for (size_t i = 0; ; ++i) {
        const auto section = L"Preset" + std::to_wstring(i);
        wchar_t name[80]{};
        if (!GetPrivateProfileStringW(section.c_str(), L"Name", L"", name, 80, path.c_str())) break;
        EffectPreset preset{name, {}};
        ReadEffects(path.wstring(), section.c_str(), preset.settings);
        result.push_back(std::move(preset));
    }
    return result;
}

bool ConfigManager::SavePresets(const std::vector<EffectPreset>& presets) {
    auto path = std::filesystem::path(GetConfigFilePath()).replace_filename(L"presets.ini");
    // Write UTF-16 for the Windows profile API, replacing the collection only after a complete write.
    std::wstring data(1, L'\uFEFF');
    for (size_t i = 0; i < presets.size(); ++i) {
        const auto& preset = presets[i];
        if (preset.name.empty() || preset.name.size() > 64 ||
            preset.name.find_first_of(L"\r\n") != std::wstring::npos) return false;
        data += L"[Preset" + std::to_wstring(i) + L"]\r\nName=\"" + preset.name + L"\"\r\n";
        WriteEffects(preset.settings, [&](const wchar_t* key, int value) {
            data += key;
            data += L"=" + std::to_wstring(value) + L"\r\n";
        });
    }
    const auto temp = path.wstring() + L".tmp";
    std::ofstream file(std::filesystem::path(temp), std::ios::binary);
    file.write(reinterpret_cast<const char*>(data.data()), data.size() * sizeof(wchar_t));
    file.close();
    if (!file || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return false;
    }
    return true;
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
