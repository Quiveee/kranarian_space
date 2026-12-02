#ifndef SOLAR_SYSTEM_UPGRADES_H
#define SOLAR_SYSTEM_UPGRADES_H

#include "state.h"

namespace solar {

enum class UpgradeShopCategory {
    FlightThrusters = 1,
    WeaponsDefense = 2,
    SensorsEconomy = 3,
    Consumables = 4
};

struct UpgradeShopItem {
    const char* icon;
    const char* name;
    const char* preview;
    UpgradeShopCategory category;
    int baseCost;
    bool consumable;
};

const std::vector<UpgradeShopItem>& UpgradeShopCatalog();
int UpgradeShopItemLevel(int index);
int UpgradeShopItemCost(int index);
bool PurchaseUpgradeShopItem(int index, std::string& result);
void ApplyUpgradeDerivedStats();
void UpdateUpgradeSystems(double realDeltaSeconds);
void ActivatePendingWarpCell();
int ApplyShipDamage(int damage, bool bypassShield = false);

} // namespace solar

#endif
