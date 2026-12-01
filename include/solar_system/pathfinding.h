#ifndef SOLAR_SYSTEM_PATHFINDING_H
#define SOLAR_SYSTEM_PATHFINDING_H
#include "state.h"
namespace solar {
// Weighted A* route search. The result is returned in world-space waypoints.
bool FindSafeRoute(const WorldPoint& start, const WorldPoint& goal,
                   int targetDestinationIndex, std::vector<WorldPoint>& result);
// Chaikin corner-cutting for display only. The collision-safe A* waypoints are
// retained unchanged for navigation; this creates a softer rendered trajectory.
std::vector<WorldPoint> SmoothPathForDisplay(const std::vector<WorldPoint>& path,
                                             int iterations = 2);
}
#endif
