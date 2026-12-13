#pragma once

#include <string>
#include <vector>

enum class SnowDensity : int {
    Light = 0,
    Medium = 1,
    Blizzard = 2
};

enum class SnowStyle : int {
    Classic = 0,
    Snowstorm = 1,
    MinimalDots = 2
};

enum class SnowShape : int {
    Classic = 0,
    Organic = 1,
    Geometric = 2
};

enum class GarlandPalette : int {
    Classic = 0,
    WarmWhite = 1,
    WinterIce = 2
};

enum class GarlandMode : int {
    Twinkle = 0,
    Wave = 1,
    Chase = 2,
    Steady = 3
};

enum class FpsLimit : int {
    Fps30 = 30,
    Fps60 = 60,
    VSync = 0
};

enum class ClickEffectStyle : int {
    Fireworks = 0,
    Snowflakes = 1,
    Mixed = 2
};

struct EffectSettings {
    bool showSnow = true;
    bool showGarland = true;
    bool showIcicles = true;
    bool showWindowSnow = true;
    bool showUiElementSnow = true;
    bool showCornerFrost = true;
    bool deepCornerFrost = false;
    bool showWindowIcicles = true;
    bool showClickEffects = true;

    SnowDensity snowDensity = SnowDensity::Medium;
    SnowStyle snowStyle = SnowStyle::Classic;
    SnowShape snowShape = SnowShape::Classic;
    bool liveWeather = true;

    ClickEffectStyle clickEffectStyle = ClickEffectStyle::Fireworks;

    GarlandPalette garlandPalette = GarlandPalette::Classic;
    GarlandMode garlandMode = GarlandMode::Twinkle;

    float opacity = 1.0f;
    FpsLimit fpsLimit = FpsLimit::Fps60;

    bool HasSnowCaps() const { return showWindowSnow || showUiElementSnow; }
    int EffectCount() const {
        return showSnow + HasSnowCaps() + showGarland + showIcicles + showCornerFrost + showClickEffects;
    }
    bool operator==(const EffectSettings&) const = default;
};

struct EffectPreset {
    std::wstring name;
    EffectSettings settings;
};

struct AppConfig : EffectSettings {
    bool paused = false;  // Session only. Never serialized or copied from a preset.
    bool pauseInFullscreen = true;
    bool mouseInteraction = true;
    bool soundEffects = false;
    bool showInScreenshots = true;
    bool showAboveTopmost = true;
    bool operator==(const AppConfig&) const = default;
};

class ConfigManager {
public:
    static AppConfig Load();
    static void Save(const AppConfig& cfg);

    static const std::vector<EffectPreset>& BuiltInPresets();
    static std::vector<EffectPreset> LoadPresets();
    static bool SavePresets(const std::vector<EffectPreset>& presets);

    static bool IsAutoStartEnabled();
    static bool SetAutoStartEnabled(bool enable);

private:
    static std::wstring GetConfigFilePath();
};
