#ifndef SOLAR_SYSTEM_COMBAT_H
#define SOLAR_SYSTEM_COMBAT_H
#include "state.h"
namespace solar {
void InitializeEnemyShips();
void FirePlayerWeapon();
void UpdateEnemyShips(double realDeltaSeconds, double simulationDelta);
void UpdateProjectiles(double realDeltaSeconds, double simulationDelta);
void SelectEnemyTarget(int enemyIndex);
void UpdateEnemyAim(double realDeltaSeconds);
void UpdateAutomaticEnemyLock();
}
#endif
