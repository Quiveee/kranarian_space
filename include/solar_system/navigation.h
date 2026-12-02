#ifndef SOLAR_SYSTEM_NAVIGATION_H
#define SOLAR_SYSTEM_NAVIGATION_H
#include "state.h"
#include "world.h"
namespace solar {
void CheckWorldCollisions();
// Shares the flight route's celestial-clearance test with guided missiles.
bool MissilePathPointHasClearance(double x, double z, int targetMoonIndex = -1);
void UpdateRadarMissilePreview(double realDeltaSeconds);
bool RecalculateDestinationRoute();
void InitializeNavigationWorker();
void ShutdownNavigationWorker();
void CancelNavigationPathfinding();
void UpdateNavigationPathfinding(double realDeltaSeconds);
void StartNavigationToDestination(int destinationIndex);
void RequestAutopilot();
void UpdateAutopilotTarget(double realDeltaSeconds);
void UpdateShipOrbit(double simulationDelta);
void UpdateMoonScan(double realDeltaSeconds);
void ActivateShipBoost();
void UpdateShipBoost(double realDeltaSeconds);
void RepairShip();
}
#endif
