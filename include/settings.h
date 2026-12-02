#ifndef SOLAR_SYSTEM_ADVANCED_SETTINGS_H
#define SOLAR_SYSTEM_ADVANCED_SETTINGS_H

#include <string>

namespace solar {

struct AdvancedSettings {
    double shipTurnRateMultiplier;
    double maxAutopilotPathCornerAngleDegrees;
    double shipThrustSpeedMultiplier;
    double weaponFireRateRangeMultiplier;
    bool sandboxGodMode;
    bool sandboxInfiniteCoins;
    double cameraPitchDefault;
    double perspectiveDepthMultiplier;
    bool customCursorConfined;
    bool fullscreenEnabled;
    double musicVolume;
    double sfxVolume;

    AdvancedSettings();
};

extern AdvancedSettings advancedSettings;

std::string AdvancedSettingsPath();
void ClampAdvancedSettings();
bool LoadAdvancedSettings();
bool SaveAdvancedSettings();
void ResetAdvancedSettingsDefaults();

} // namespace solar

#endif
