#include "solar_system/save.h"
#include "solar_system/combat.h"
#include "solar_system/navigation.h"
#include "settings.h"
#include "solar_system/upgrades.h"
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
    return AdvancedSettingsPath();
}

void ResetWorldForFreshSession() {
    CancelNavigationPathfinding();
    // Progress is kept by SaveGame/LoadGame; transient simulation state is rebuilt.
    fastForwardOrbits = false;
    orbitMotionEnabled = true;
    cameraFollowShip = false;
    cameraShipYawOffset = 0.0;
    shipBoostTime = 0.0;
    shipBoostCooldown = 0.0;
    focusedPlanet = -1;
    currentZoom = targetZoom = 0.82;
    cameraYaw = 0.5;
    cameraPitch = advancedSettings.cameraPitchDefault;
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
    guidedMissiles.clear();
    radarMissilePreviewPath.clear();
    radarActive = false;
    radarLockedType = RadarTargetType::None;
    radarLockedIndex = -1;
    radarSweepAngle = 0.0;
    radarAcquireElapsed = 0.0;
    shipVelocity = {0.0, 0.0};
    missileLaunchCooldown = 0.0;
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
    return SaveAdvancedSettings();
}

bool LoadDisplaySettings() {
    return LoadAdvancedSettings();
}

bool SaveGame() {
    std::ofstream out(SavePath().c_str(), std::ios::out | std::ios::trunc);
    if (!out) return false;
    out << "SOLAR_SYSTEM_SAVE 6\n" << score << '\n' << coins << '\n';
    out << engineUpgradeLevel << ' ' << weaponUpgradeLevel << ' '
        << laserUpgradeLevel << ' ' << targetLockUpgradeLevel << '\n';
    out << vectoredThrusterUpgradeLevel << ' ' << reinforcedHullUpgradeLevel << ' '
        << deflectorShieldUpgradeLevel << ' ' << quantumScannerUpgradeLevel << ' '
        << bountyDiscoveryMagnetUpgradeLevel << '\n';
    out << shipHealth << ' ' << shipShield << ' ' << shieldRegenDelaySeconds << ' '
        << warpCellTime << ' ' << (warpCellPendingActivation ? 1 : 0) << '\n';
    out << kr1ERackUpgradeLevel << ' ' << kr1BBombBayUpgradeLevel << ' '
        << kr1EAmmo << ' ' << kr1BAmmo << ' '
        << kr1EReloadTimer << ' ' << kr1BReloadTimer << '\n';
    out << (radarUnlocked ? 1 : 0) << '\n';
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
        version < 1 || version > 6) return false;
    if (!(in >> loadedScore >> loadedCoins)) return false;
    int loadedEngine = 0, loadedWeapon = 0, loadedLaser = 0, loadedScanner = 0;
    int loadedVectored = 0, loadedHullUpgrade = 0, loadedShieldUpgrade = 0;
    int loadedQuantumScanner = 0, loadedBountyMagnet = 0;
    int loadedHull = 3, loadedPendingWarp = 0;
    int loadedLegacyMissileBay = 0, loadedERack = 0, loadedBBay = 0;
    int loadedEAmmo = 1, loadedBAmmo = 1;
    int loadedRadarUnlocked = 0;
    double loadedShield = 0.0, loadedShieldDelay = 0.0, loadedWarpTime = 0.0;
    double loadedEReload = 0.0, loadedBReload = 0.0;
    if (version >= 2 &&
        !(in >> loadedEngine >> loadedWeapon >> loadedLaser >> loadedScanner)) return false;
    if (version >= 3 &&
        (!(in >> loadedVectored >> loadedHullUpgrade >> loadedShieldUpgrade
               >> loadedQuantumScanner >> loadedBountyMagnet) ||
         !(in >> loadedHull >> loadedShield >> loadedShieldDelay
               >> loadedWarpTime >> loadedPendingWarp))) return false;
    if (version == 4 &&
        !(in >> loadedLegacyMissileBay >> loadedEAmmo >> loadedBAmmo
             >> loadedEReload >> loadedBReload)) return false;
    if (version >= 5 &&
        !(in >> loadedERack >> loadedBBay >> loadedEAmmo >> loadedBAmmo
             >> loadedEReload >> loadedBReload)) return false;
    if (version >= 6 && !(in >> loadedRadarUnlocked)) return false;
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
    vectoredThrusterUpgradeLevel = std::max(0, std::min(5, loadedVectored));
    reinforcedHullUpgradeLevel = std::max(0, std::min(5, loadedHullUpgrade));
    deflectorShieldUpgradeLevel = std::max(0, std::min(5, loadedShieldUpgrade));
    quantumScannerUpgradeLevel = std::max(0, std::min(5, loadedQuantumScanner));
    bountyDiscoveryMagnetUpgradeLevel = std::max(0, std::min(5, loadedBountyMagnet));
    // v4's shared bay started at 3 Kr-1E / 2 Kr-1B slots. Offset the
    // old shared tier when migrating so existing capacity and ammo are kept.
    kr1ERackUpgradeLevel = version >= 5
        ? std::max(0, std::min(3, loadedERack))
        : (version == 4 ? std::max(0, std::min(3, loadedLegacyMissileBay + 2)) : 0);
    kr1BBombBayUpgradeLevel = version >= 5
        ? std::max(0, std::min(3, loadedBBay))
        : (version == 4 ? std::max(0, std::min(3, loadedLegacyMissileBay + 1)) : 0);
    ApplyUpgradeDerivedStats();
    kr1EAmmo = version >= 4 ? std::max(0, std::min(kr1EMaxAmmo, loadedEAmmo)) : kr1EMaxAmmo;
    kr1BAmmo = version >= 4 ? std::max(0, std::min(kr1BMaxAmmo, loadedBAmmo)) : kr1BMaxAmmo;
    kr1EReloadTimer = version >= 4 ? std::max(0.0, std::min(8.0, loadedEReload)) : 0.0;
    kr1BReloadTimer = version >= 4 ? std::max(0.0, std::min(8.0, loadedBReload)) : 0.0;
    radarUnlocked = version >= 6 && loadedRadarUnlocked != 0;
    for (int i = 0; i < DISCOVERY_COUNT; ++i) rewardClaimed[i] = flags[static_cast<std::size_t>(i)] == '1';
    journalEntries.swap(loadedJournal);
    hasSavedGame = true;
    hasActiveSession = true;
    ResetWorldForFreshSession(); // Position/camera are intentionally not serialized.
    shipHealth = version >= 3 ? std::max(0, std::min(shipMaxHealth, loadedHull)) : shipMaxHealth;
    shipShield = version >= 3 ? std::max(0.0, std::min(shipMaxShield, loadedShield)) : shipMaxShield;
    shieldRegenDelaySeconds = version >= 3 ? std::max(0.0, std::min(3.0, loadedShieldDelay)) : 0.0;
    warpCellTime = version >= 3 ? std::max(0.0, std::min(15.0, loadedWarpTime)) : 0.0;
    warpCellPendingActivation = version >= 3 && loadedPendingWarp != 0;
    // Warp Cells now affect thrust only; orbital and flight clocks are decoupled.
    routeStatus = "Progress loaded. Ship returned to its starting point";
    return true;
}

void StartNewGame() {
    CancelNavigationPathfinding();
    radarUnlocked = false;
    score = 0;
    coins = 0;
    engineUpgradeLevel = weaponUpgradeLevel = laserUpgradeLevel = targetLockUpgradeLevel = 0;
    vectoredThrusterUpgradeLevel = reinforcedHullUpgradeLevel =
        deflectorShieldUpgradeLevel = quantumScannerUpgradeLevel =
        bountyDiscoveryMagnetUpgradeLevel = 0;
    kr1ERackUpgradeLevel = 0;
    kr1BBombBayUpgradeLevel = 0;
    shipHealth = 3;
    shipShield = 0.0;
    shieldRegenDelaySeconds = 0.0;
    warpCellTime = 0.0;
    warpCellPendingActivation = false;
    ApplyUpgradeDerivedStats();
    kr1EAmmo = kr1EMaxAmmo;
    kr1BAmmo = kr1BMaxAmmo;
    kr1EReloadTimer = kr1BReloadTimer = 0.0;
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
