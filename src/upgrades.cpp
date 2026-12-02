#include "solar_system/upgrades.h"
#include "solar_system/save.h"
#include "settings.h"

#include <algorithm>
#include <cmath>

namespace solar {
namespace {

const std::vector<UpgradeShopItem> kItems = {
    {"VT", "VECTORED THRUSTERS", "+15% turn rate and cornering agility per tier",
     UpgradeShopCategory::FlightThrusters, 3, false},
    {"IA", "ION AFTERBURNERS", "+15% cruise speed and boost thrust per tier",
     UpgradeShopCategory::FlightThrusters, 3, false},
    {"PL", "PULSE LASER OVERCLOCK", "+18% fire rate and projectile speed per tier",
     UpgradeShopCategory::WeaponsDefense, 3, false},
    {"PC", "HEAVY PLASMA CAPACITORS", "+20% laser damage and projectile range per tier",
     UpgradeShopCategory::WeaponsDefense, 4, false},
    {"TH", "REINFORCED TITANIUM HULL", "+25 maximum hull integrity per tier; restores 25",
     UpgradeShopCategory::WeaponsDefense, 5, false},
    {"DS", "DEFLECTOR SHIELD GENERATOR", "+60 shield capacity with passive regeneration per tier",
     UpgradeShopCategory::WeaponsDefense, 5, false},
    {"QS", "DEEP-SPACE QUANTUM SCANNER", "+25% research speed and scan range per tier",
     UpgradeShopCategory::SensorsEconomy, 4, false},
    {"BM", "BOUNTY & DISCOVERY MAGNET", "+1 bonus coin from each takedown and discovery per tier",
     UpgradeShopCategory::SensorsEconomy, 6, false},
    {"TL", "TARGET LOCK MATRIX", "+20% automatic enemy lock range per tier",
     UpgradeShopCategory::SensorsEconomy, 3, false},
    {"NK", "INSTANT NANITE REPAIR KIT", "Restores 100% hull integrity immediately",
     UpgradeShopCategory::Consumables, 7, true},
    {"WC", "OVERCHARGE WARP CELL", "15s super-speed; boost cooldown is held at zero",
     UpgradeShopCategory::Consumables, 10, true},
    {"E1", "KR-1E MISSILE RACK", "+1 Kr-1E anti-ship missile slot (maximum 4)",
     UpgradeShopCategory::WeaponsDefense, 8, false},
    {"B1", "KR-1B BOMB BAY", "+1 Kr-1B moon-strike bomb slot (maximum 4)",
     UpgradeShopCategory::WeaponsDefense, 8, false},
    {"RS", "MISSILE RESTOCK", "Instantly refills all Kr-1E and Kr-1B ammunition",
     UpgradeShopCategory::Consumables, 5, true},
    {"AR", "ACTIVE TACTICAL RADAR SYSTEM", "Unlocks radar sweep, target lock and missile telemetry",
     UpgradeShopCategory::SensorsEconomy, 10, false}
};

int ClampLevel(int level) {
    return std::max(0, std::min(5, level));
}

} // namespace

const std::vector<UpgradeShopItem>& UpgradeShopCatalog() {
    return kItems;
}

int UpgradeShopItemLevel(int index) {
    switch (index) {
        case 0: return ClampLevel(vectoredThrusterUpgradeLevel);
        case 1: return ClampLevel(engineUpgradeLevel);
        case 2: return ClampLevel(weaponUpgradeLevel);
        case 3: return ClampLevel(laserUpgradeLevel);
        case 4: return ClampLevel(reinforcedHullUpgradeLevel);
        case 5: return ClampLevel(deflectorShieldUpgradeLevel);
        case 6: return ClampLevel(quantumScannerUpgradeLevel);
        case 7: return ClampLevel(bountyDiscoveryMagnetUpgradeLevel);
        case 8: return ClampLevel(targetLockUpgradeLevel);
        case 11: return std::max(0, std::min(3, kr1ERackUpgradeLevel));
        case 12: return std::max(0, std::min(3, kr1BBombBayUpgradeLevel));
        case 14: return radarUnlocked ? 1 : 0;
        default: return -1;
    }
}

int UpgradeShopItemCost(int index) {
    if (index < 0 || index >= static_cast<int>(kItems.size())) return 0;
    const UpgradeShopItem& item = kItems[static_cast<std::size_t>(index)];
    if (item.consumable) return item.baseCost;
    const int level = UpgradeShopItemLevel(index);
    const int maximumLevel = (index == 11 || index == 12) ? 3 : (index == 14 ? 1 : 5);
    if (level < 0 || level >= maximumLevel) return 0;
    const int nextLevel = level + 1;
    return item.baseCost * nextLevel * nextLevel;
}

void ApplyUpgradeDerivedStats() {
    engineUpgradeLevel = ClampLevel(engineUpgradeLevel);
    weaponUpgradeLevel = ClampLevel(weaponUpgradeLevel);
    laserUpgradeLevel = ClampLevel(laserUpgradeLevel);
    targetLockUpgradeLevel = ClampLevel(targetLockUpgradeLevel);
    kr1ERackUpgradeLevel = std::max(0, std::min(3, kr1ERackUpgradeLevel));
    kr1BBombBayUpgradeLevel = std::max(0, std::min(3, kr1BBombBayUpgradeLevel));
    vectoredThrusterUpgradeLevel = ClampLevel(vectoredThrusterUpgradeLevel);
    reinforcedHullUpgradeLevel = ClampLevel(reinforcedHullUpgradeLevel);
    deflectorShieldUpgradeLevel = ClampLevel(deflectorShieldUpgradeLevel);
    quantumScannerUpgradeLevel = ClampLevel(quantumScannerUpgradeLevel);
    bountyDiscoveryMagnetUpgradeLevel = ClampLevel(bountyDiscoveryMagnetUpgradeLevel);

    shipTurnUpgradeMultiplier = 1.0 + 0.15 * vectoredThrusterUpgradeLevel;
    engineSpeedMultiplier = 1.0 + 0.15 * engineUpgradeLevel;
    ionBoostMultiplier = 1.0 + 0.15 * engineUpgradeLevel;
    weaponFireRateMultiplier = 1.0 + 0.18 * weaponUpgradeLevel;
    laserProjectileSpeedMultiplier = 1.0 + 0.18 * weaponUpgradeLevel;
    laserDamageMultiplier = 1.0 + 0.20 * laserUpgradeLevel;
    laserProjectileLifetime =
        LASER_PROJECTILE_LIFETIME * (1.0 + 0.20 * laserUpgradeLevel);
    enemyAutoLockRange = 160.0 * (1.0 + 0.20 * targetLockUpgradeLevel);
    kr1EMaxAmmo = 1 + kr1ERackUpgradeLevel;
    kr1BMaxAmmo = 1 + kr1BBombBayUpgradeLevel;
    kr1EAmmo = std::max(0, std::min(kr1EMaxAmmo, kr1EAmmo));
    kr1BAmmo = std::max(0, std::min(kr1BMaxAmmo, kr1BAmmo));
    scanSpeedMultiplier = 1.0 + 0.25 * quantumScannerUpgradeLevel;
    scanRangeMultiplier = 1.0 + 0.25 * quantumScannerUpgradeLevel;

    shipMaxHealth = 3 + 25 * reinforcedHullUpgradeLevel;
    shipMaxShield = 60.0 * deflectorShieldUpgradeLevel;
    shipHealth = std::max(0, std::min(shipMaxHealth, shipHealth));
    shipShield = std::max(0.0, std::min(shipMaxShield, shipShield));
}

void UpdateUpgradeSystems(double realDeltaSeconds) {
    if (!std::isfinite(realDeltaSeconds) || realDeltaSeconds <= 0.0) return;

    if (warpCellTime > 0.0) {
        warpCellTime = std::max(0.0, warpCellTime - realDeltaSeconds);
        if (warpCellTime > 0.0) shipBoostCooldown = 0.0;
    }

    if (shieldRegenDelaySeconds > 0.0) {
        shieldRegenDelaySeconds =
            std::max(0.0, shieldRegenDelaySeconds - realDeltaSeconds);
    } else if (shipShield < shipMaxShield) {
        const double regenPerSecond = 7.0 + 1.5 * deflectorShieldUpgradeLevel;
        shipShield = std::min(shipMaxShield,
            shipShield + regenPerSecond * realDeltaSeconds);
    }
}

void ActivatePendingWarpCell() {
    if (!warpCellPendingActivation) return;
    warpCellPendingActivation = false;
    warpCellTime = 15.0;
    shipBoostCooldown = 0.0;
    // Warp Cell modifies thrust for 15 seconds, not the orbital clock.
}

int ApplyShipDamage(int damage, bool bypassShield) {
    if (damage <= 0 || shipHealth <= 0) return 0;
    if (advancedSettings.sandboxGodMode) {
        shipHealth = shipMaxHealth;
        return 0;
    }

    int remainingDamage = damage;
    if (!bypassShield && shipShield > 0.0) {
        if (shipShield >= static_cast<double>(remainingDamage)) {
            shipShield -= remainingDamage;
            remainingDamage = 0;
        } else {
            shipShield = 0.0;
        }
        shieldRegenDelaySeconds = 3.0;
    }
    if (remainingDamage <= 0) return 0;

    const int hullBefore = shipHealth;
    shipHealth = std::max(0, shipHealth - remainingDamage);
    return hullBefore - shipHealth;
}

bool PurchaseUpgradeShopItem(int index, std::string& result) {
    result.clear();
    if (index < 0 || index >= static_cast<int>(kItems.size())) {
        result = "Unknown module";
        return false;
    }

    const UpgradeShopItem& item = kItems[static_cast<std::size_t>(index)];
    const int cost = UpgradeShopItemCost(index);
    if (item.consumable) {
        if (index == 9 && shipHealth >= shipMaxHealth) {
            result = "Hull integrity is already full";
            return false;
        }
        if (index == 10 && (warpCellPendingActivation || warpCellTime > 0.0)) {
            result = "Warp Cell is already queued or active";
            return false;
        }
        if (index == 13 && kr1EAmmo >= kr1EMaxAmmo &&
            kr1BAmmo >= kr1BMaxAmmo) {
            result = "Both missile bays are already fully stocked";
            return false;
        }
    } else {
        const int maximumLevel = (index == 11 || index == 12) ? 3
            : (index == 14 ? 1 : 5);
        if (UpgradeShopItemLevel(index) >= maximumLevel) {
            result = "This module is already at maximum tier";
            return false;
        }
    }

    if (!advancedSettings.sandboxInfiniteCoins && coins < cost) {
        result = "Not enough coins";
        return false;
    }
    if (!advancedSettings.sandboxInfiniteCoins) coins -= cost;

    switch (index) {
        case 0:
            ++vectoredThrusterUpgradeLevel;
            ApplyUpgradeDerivedStats();
            result = "Vectored Thrusters upgraded: +15% turn rate and agility";
            break;
        case 1:
            ++engineUpgradeLevel;
            ApplyUpgradeDerivedStats();
            result = "Ion Afterburners upgraded: cruise and boost thrust increased";
            break;
        case 2:
            ++weaponUpgradeLevel;
            ApplyUpgradeDerivedStats();
            result = "Pulse Laser Overclock upgraded: firing rate and bolt speed increased";
            break;
        case 3:
            ++laserUpgradeLevel;
            ApplyUpgradeDerivedStats();
            result = "Heavy Plasma Capacitors upgraded: damage and range increased";
            break;
        case 4: {
            const int oldMaximum = shipMaxHealth;
            ++reinforcedHullUpgradeLevel;
            ApplyUpgradeDerivedStats();
            shipHealth = std::min(shipMaxHealth, shipHealth + shipMaxHealth - oldMaximum);
            result = "Titanium Hull reinforced: +25 maximum and current hull";
            break;
        }
        case 5: {
            const double oldMaximum = shipMaxShield;
            ++deflectorShieldUpgradeLevel;
            ApplyUpgradeDerivedStats();
            shipShield = std::min(shipMaxShield, shipShield + shipMaxShield - oldMaximum);
            result = "Deflector Shield upgraded: +60 capacity; regeneration online";
            break;
        }
        case 6:
            ++quantumScannerUpgradeLevel;
            ApplyUpgradeDerivedStats();
            result = "Quantum Scanner upgraded: research speed and range increased";
            break;
        case 7:
            ++bountyDiscoveryMagnetUpgradeLevel;
            ApplyUpgradeDerivedStats();
            result = "Bounty Magnet upgraded: +1 bonus coin per reward";
            break;
        case 8:
            ++targetLockUpgradeLevel;
            ApplyUpgradeDerivedStats();
            result = "Target Lock Matrix upgraded: lock range increased";
            break;
        case 9:
            shipHealth = shipMaxHealth;
            result = "Nanite repair complete: hull restored to 100%";
            break;
        case 10:
            warpCellPendingActivation = true;
            result = "Warp Cell purchased: close the shop to activate for 15 seconds";
            break;
        case 11:
            ++kr1ERackUpgradeLevel;
            ApplyUpgradeDerivedStats();
            kr1EAmmo = std::min(kr1EMaxAmmo, kr1EAmmo + 1);
            if (kr1EAmmo < kr1EMaxAmmo && kr1EReloadTimer <= 0.0)
                kr1EReloadTimer = 8.0;
            result = "Kr-1E Missile Rack upgraded to Lv. " +
                std::to_string(kr1ERackUpgradeLevel) + " (+" +
                std::to_string(kr1EMaxAmmo) + " total slots)";
            break;
        case 12:
            ++kr1BBombBayUpgradeLevel;
            ApplyUpgradeDerivedStats();
            kr1BAmmo = std::min(kr1BMaxAmmo, kr1BAmmo + 1);
            if (kr1BAmmo < kr1BMaxAmmo && kr1BReloadTimer <= 0.0)
                kr1BReloadTimer = 8.0;
            result = "Kr-1B Bomb Bay upgraded to Lv. " +
                std::to_string(kr1BBombBayUpgradeLevel) + " (+" +
                std::to_string(kr1BMaxAmmo) + " total slots)";
            break;
        case 13:
            kr1EAmmo = kr1EMaxAmmo;
            kr1BAmmo = kr1BMaxAmmo;
            kr1EReloadTimer = 0.0;
            kr1BReloadTimer = 0.0;
            result = "Missile Restock complete: both bays at full capacity";
            break;
        case 14:
            radarUnlocked = true;
            radarActive = false;
            radarLockedType = RadarTargetType::None;
            radarLockedIndex = -1;
            result = "Active Tactical Radar unlocked. Press R or middle-click to scan";
            break;
        default:
            result = "Purchase unavailable";
            return false;
    }
    return true;
}

} // namespace solar
