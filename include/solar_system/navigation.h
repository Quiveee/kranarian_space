#ifndef SOLAR_SYSTEM_NAVIGATION_H
#define SOLAR_SYSTEM_NAVIGATION_H
#include "state.h"
#include "world.h"
namespace solar {
void CheckWorldCollisions();
bool RecalculateDestinationRoute();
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
