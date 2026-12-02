#include "settings.h"
#include "solar_system/state.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <string>

namespace solar {

AdvancedSettings::AdvancedSettings()
    // The default 1.0 thrust multiplier now uses the former 0.4x cruise-speed feel.
    : shipTurnRateMultiplier(1.0),
      maxAutopilotPathCornerAngleDegrees(90.0),
      shipThrustSpeedMultiplier(1.0),
      weaponFireRateRangeMultiplier(1.0),
      sandboxGodMode(false),
      sandboxInfiniteCoins(false),
      cameraPitchDefault(-0.52),
      perspectiveDepthMultiplier(1.0),
      customCursorConfined(true),
      fullscreenEnabled(false),
      musicVolume(0.55),
      sfxVolume(0.75) {}

AdvancedSettings advancedSettings;

namespace {
std::string SettingsDirectory() {
    char* directory = SDL_GetPrefPath("PortableSolarSystem", "SolarSystem");
    if (directory == nullptr) return std::string();
    const std::string result(directory);
    SDL_free(directory);
    return result;
}

void ApplyStandardSettings() {
    fullscreenEnabled = advancedSettings.fullscreenEnabled;
    musicVolume = advancedSettings.musicVolume;
    sfxVolume = advancedSettings.sfxVolume;
}

bool LoadLegacySettings() {
    const std::string directory = SettingsDirectory();
    bool migrated = false;
    const std::string displayPath = directory.empty()
        ? "solar_system_display.dat" : directory + "solar_system_display.dat";
    std::ifstream display(displayPath.c_str());
    if (display) {
        std::string magic;
        int version = 0;
        int fullscreen = 0;
        if ((display >> magic >> version >> fullscreen) &&
            magic == "SOLAR_DISPLAY_SETTINGS" && version == 1) {
            advancedSettings.fullscreenEnabled = fullscreen != 0;
            migrated = true;
        }
    }

    const std::string audioPath = directory.empty()
        ? "solar_system_audio.cfg" : directory + "audio_settings.cfg";
    std::ifstream audio(audioPath.c_str());
    double music = advancedSettings.musicVolume;
    double sfx = advancedSettings.sfxVolume;
    if (audio >> music >> sfx) {
        advancedSettings.musicVolume = music;
        advancedSettings.sfxVolume = sfx;
        migrated = true;
    }
    return migrated;
}
} // namespace

std::string AdvancedSettingsPath() {
    const std::string directory = SettingsDirectory();
    return directory.empty() ? "advanced_settings.cfg" : directory + "advanced_settings.cfg";
}

void ClampAdvancedSettings() {
    advancedSettings.shipTurnRateMultiplier =
        std::max(0.01, std::min(100.0, advancedSettings.shipTurnRateMultiplier));
    advancedSettings.maxAutopilotPathCornerAngleDegrees =
        std::max(0.01, std::min(100.0, advancedSettings.maxAutopilotPathCornerAngleDegrees));
    advancedSettings.shipThrustSpeedMultiplier =
        std::max(0.01, std::min(100.0, advancedSettings.shipThrustSpeedMultiplier));
    advancedSettings.weaponFireRateRangeMultiplier =
        std::max(0.01, std::min(100.0, advancedSettings.weaponFireRateRangeMultiplier));
    advancedSettings.cameraPitchDefault =
        std::max(-1.20, std::min(1.20, advancedSettings.cameraPitchDefault));
    advancedSettings.perspectiveDepthMultiplier =
        std::max(0.01, std::min(100.0, advancedSettings.perspectiveDepthMultiplier));
    advancedSettings.musicVolume =
        std::max(0.0, std::min(1.0, advancedSettings.musicVolume));
    advancedSettings.sfxVolume =
        std::max(0.0, std::min(1.0, advancedSettings.sfxVolume));
}

bool LoadAdvancedSettings() {
    advancedSettings = AdvancedSettings();
    std::ifstream input(AdvancedSettingsPath().c_str());
    if (!input) {
        const bool migrated = LoadLegacySettings();
        ClampAdvancedSettings();
        ApplyStandardSettings();
        if (migrated) SaveAdvancedSettings();
        return migrated;
    }

    std::string magic;
    int version = 0;
    int fullscreen = 0, godMode = 0, infiniteCoins = 0, customCursor = 1;
    if (!(input >> magic >> version) ||
        magic != "SOLAR_ADVANCED_SETTINGS" || version < 1 || version > 2 ||
        !(input >> fullscreen
               >> advancedSettings.musicVolume
               >> advancedSettings.sfxVolume
               >> advancedSettings.shipTurnRateMultiplier
               >> advancedSettings.maxAutopilotPathCornerAngleDegrees
               >> advancedSettings.shipThrustSpeedMultiplier
               >> advancedSettings.weaponFireRateRangeMultiplier
               >> godMode
               >> infiniteCoins
               >> advancedSettings.cameraPitchDefault
               >> advancedSettings.perspectiveDepthMultiplier
               >> customCursor)) {
        advancedSettings = AdvancedSettings();
        ApplyStandardSettings();
        return false;
    }

    // Migrate untouched v1 defaults only; preserve any values the player
    // had deliberately customized in the previous settings format.
    if (version == 1) {
        if (advancedSettings.shipTurnRateMultiplier == 2.2)
            advancedSettings.shipTurnRateMultiplier = 1.0;
        if (advancedSettings.maxAutopilotPathCornerAngleDegrees == 110.0)
            advancedSettings.maxAutopilotPathCornerAngleDegrees = 90.0;
        if (advancedSettings.shipThrustSpeedMultiplier == 1.2)
            advancedSettings.shipThrustSpeedMultiplier = 1.0;
        if (advancedSettings.perspectiveDepthMultiplier == 1.3)
            advancedSettings.perspectiveDepthMultiplier = 1.0;
    }
    advancedSettings.fullscreenEnabled = fullscreen != 0;
    advancedSettings.sandboxGodMode = godMode != 0;
    advancedSettings.sandboxInfiniteCoins = infiniteCoins != 0;
    advancedSettings.customCursorConfined = customCursor != 0;
    ClampAdvancedSettings();
    ApplyStandardSettings();
    if (version == 1) SaveAdvancedSettings();
    return true;
}

bool SaveAdvancedSettings() {
    advancedSettings.fullscreenEnabled = fullscreenEnabled;
    advancedSettings.musicVolume = musicVolume;
    advancedSettings.sfxVolume = sfxVolume;
    ClampAdvancedSettings();
    ApplyStandardSettings();

    std::ofstream output(AdvancedSettingsPath().c_str(),
                         std::ios::out | std::ios::trunc);
    if (!output) return false;
    output << "SOLAR_ADVANCED_SETTINGS 2\n"
           << (advancedSettings.fullscreenEnabled ? 1 : 0) << '\n'
           << std::setprecision(9)
           << advancedSettings.musicVolume << '\n'
           << advancedSettings.sfxVolume << '\n'
           << advancedSettings.shipTurnRateMultiplier << '\n'
           << advancedSettings.maxAutopilotPathCornerAngleDegrees << '\n'
           << advancedSettings.shipThrustSpeedMultiplier << '\n'
           << advancedSettings.weaponFireRateRangeMultiplier << '\n'
           << (advancedSettings.sandboxGodMode ? 1 : 0) << '\n'
           << (advancedSettings.sandboxInfiniteCoins ? 1 : 0) << '\n'
           << advancedSettings.cameraPitchDefault << '\n'
           << advancedSettings.perspectiveDepthMultiplier << '\n'
           << (advancedSettings.customCursorConfined ? 1 : 0) << '\n';
    return static_cast<bool>(output);
}

void ResetAdvancedSettingsDefaults() {
    advancedSettings = AdvancedSettings();
    ApplyStandardSettings();
    SaveAdvancedSettings();
}

} // namespace solar
