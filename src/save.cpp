#include "solar_system/save.h"
#include "solar_system/combat.h"
#include "solar_system/navigation.h"
#include <algorithm>
#include <fstream>
#include <string>

namespace solar {
namespace {
std::string SavePath() {
    // SDL creates the per-user application-data directory on each platform.
    // If it is unavailable (restricted portable environment), fall back to CWD.
    char* directory = SDL_GetPrefPath("PortableSolarSystem", "SolarSystem");
    if (directory == nullptr) return "solar_system_save.dat";
    const std::string path = std::string(directory) + "solar_system_save.dat";
    SDL_free(directory);
    return path;
}
}

std::string DisplaySettingsPath() {
    char* directory = SDL_GetPrefPath("PortableSolarSystem", "SolarSystem");
    if (directory == nullptr) return "solar_system_display.dat";
    const std::string path = std::string(directory) + "solar_system_display.dat";
    SDL_free(directory);
    return path;
}

void ResetWorldForFreshSession() {
    // Progress is kept by SaveGame/LoadGame; transient simulation state is rebuilt.
    slowTimeEnabled = false;
    orbitMotionEnabled = true;
    cameraFollowShip = false;
    cameraShipYawOffset = 0.0;
    shipBoostTime = 0.0;
    shipBoostCooldown = 0.0;
    focusedPlanet = -1;
    currentZoom = targetZoom = 0.82;
    cameraYaw = 0.5;
    cameraPitch = 0.4;
    focusOffsetX = focusOffsetY = focusOffsetZ = 0.0;
    sunRotationAngle = 0.0;

    const double planetStartAngles[PLANET_COUNT] = {0.0, 1.0, 2.0, 3.5, 4.5, 0.7, 2.3, 4.0};
    for (int i = 0; i < PLANET_COUNT; ++i) {
        planets[i].angle = planetStartAngles[i];
        planets[i].rotationAngle = 0.0;
    }
    const double moonStartAngles[MOON_COUNT] = {0.5, 1.2, 3.1, 0.4, 2.0, 4.0, 1.7, 3.3, 5.0};
    for (int i = 0; i < MOON_COUNT; ++i) {
        moons[i].angle = moonStartAngles[i];
        moons[i].rotationAngle = 0.0;
    }

    arrivalEffects.clear();
    collisionParticles.clear();
    playerProjectiles.clear();
    enemyProjectiles.clear();
    shipTrail.clear();
    weaponCooldown = 0.0;
    lockedEnemyIndex = -1;
    scanningMoonIndex = -1;
    moonScanElapsed = 0.0;
    moonScanComplete = false;
    InitializeEnemyShips();
    RepairShip();
}

bool SaveDisplaySettings() {
    std::ofstream out(DisplaySettingsPath().c_str(), std::ios::out | std::ios::trunc);
    if (!out) return false;
    out << "SOLAR_DISPLAY_SETTINGS 1\n" << (fullscreenEnabled ? '1' : '0') << '\n';
    return static_cast<bool>(out);
}

bool LoadDisplaySettings() {
    std::ifstream in(DisplaySettingsPath().c_str());
    if (!in) return false;
    std::string magic;
    int version = 0;
    char fullscreen = '0';
    if (!(in >> magic >> version >> fullscreen) ||
        magic != "SOLAR_DISPLAY_SETTINGS" || version != 1) return false;
    fullscreenEnabled = fullscreen == '1';
    return true;
}

bool SaveGame() {
    std::ofstream out(SavePath().c_str(), std::ios::out | std::ios::trunc);
    if (!out) return false;
    out << "SOLAR_SYSTEM_SAVE 2\n" << score << '\n' << coins << '\n';
    out << engineUpgradeLevel << ' ' << weaponUpgradeLevel << ' '
        << laserUpgradeLevel << ' ' << targetLockUpgradeLevel << '\n';
    for (int i = 0; i < DISCOVERY_COUNT; ++i) out << (rewardClaimed[i] ? '1' : '0');
    out << '\n' << journalEntries.size() << '\n';
    for (const std::string& entry : journalEntries) {
        std::string clean = entry;
        for (char& c : clean) if (c == '\n' || c == '\r') c = ' ';
        out << clean << '\n';
    }
    hasSavedGame = static_cast<bool>(out);
    return hasSavedGame;
}

bool LoadGame() {
    std::ifstream in(SavePath().c_str());
    if (!in) return false;
    std::string magic;
    int version = 0;
    int loadedScore = 0;
    int loadedCoins = 0;
    if (!(in >> magic >> version) || magic != "SOLAR_SYSTEM_SAVE" ||
        (version != 1 && version != 2)) return false;
    if (!(in >> loadedScore >> loadedCoins)) return false;
    int loadedEngine = 0, loadedWeapon = 0, loadedLaser = 0, loadedScanner = 0;
    if (version >= 2 &&
        !(in >> loadedEngine >> loadedWeapon >> loadedLaser >> loadedScanner)) return false;
    std::string flags;
    if (!(in >> flags) || flags.size() != DISCOVERY_COUNT) return false;
    std::size_t count = 0;
    if (!(in >> count)) return false;
    in.ignore(10000, '\n');
    std::vector<std::string> loadedJournal;
    for (std::size_t i = 0; i < count && i < static_cast<std::size_t>(DISCOVERY_COUNT + 10); ++i) {
        std::string line;
        if (!std::getline(in, line)) break;
        loadedJournal.push_back(line);
    }
    score = std::max(0, loadedScore);
    coins = std::max(0, loadedCoins);
    engineUpgradeLevel = std::max(0, std::min(5, loadedEngine));
    weaponUpgradeLevel = std::max(0, std::min(5, loadedWeapon));
    laserUpgradeLevel = std::max(0, std::min(5, loadedLaser));
    targetLockUpgradeLevel = std::max(0, std::min(5, loadedScanner));
    engineSpeedMultiplier = 1.0 + 0.12 * engineUpgradeLevel;
    weaponFireRateMultiplier = 1.0 + 0.20 * weaponUpgradeLevel;
    laserProjectileLifetime = LASER_PROJECTILE_LIFETIME * (1.0 + 0.25 * laserUpgradeLevel);
    enemyAutoLockRange = 160.0 * (1.0 + 0.20 * targetLockUpgradeLevel);
    for (int i = 0; i < DISCOVERY_COUNT; ++i) rewardClaimed[i] = flags[static_cast<std::size_t>(i)] == '1';
    journalEntries.swap(loadedJournal);
    hasSavedGame = true;
    hasActiveSession = true;
    ResetWorldForFreshSession(); // Position/camera are intentionally not serialized.
    routeStatus = "Progress loaded. Ship returned to its starting point";
    return true;
}

void StartNewGame() {
    score = 0;
    coins = 0;
    engineUpgradeLevel = weaponUpgradeLevel = laserUpgradeLevel = targetLockUpgradeLevel = 0;
    engineSpeedMultiplier = 1.0;
    weaponFireRateMultiplier = 1.0;
    laserProjectileLifetime = LASER_PROJECTILE_LIFETIME;
    enemyAutoLockRange = 160.0;
    for (int i = 0; i < DISCOVERY_COUNT; ++i) rewardClaimed[i] = false;
    journalEntries.clear();
    hasActiveSession = true;
    isPaused = false;
    showHelp = false;
    showJournal = false;
    ResetWorldForFreshSession();
    routeStatus = "Mission started. Click a planet, moon or enemy to select it";
}

} // namespace solar
