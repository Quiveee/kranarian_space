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
void ToggleActiveRadar(bool forceOff = false);
void LockRadarTargetAtCursor(int screenX, int screenY);
void UpdateActiveRadar(double realDeltaSeconds);
double MissileReloadDuration(MissileVariant variant);
void LaunchGuidedMissile();
void UpdateGuidedMissiles(double realDeltaSeconds);
WorldPoint RadarLockedTargetPosition();
std::string RadarLockName();
double RadarLockedRange();
double RadarLockedClosureRate();
}
#endif
