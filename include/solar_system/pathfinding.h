#ifndef SOLAR_SYSTEM_PATHFINDING_H
#define SOLAR_SYSTEM_PATHFINDING_H
#include "state.h"
namespace solar {
struct RouteObstacle {
    WorldPoint position;
    double inflatedRadius;
};

// Weighted A* with a caller-owned, immutable obstacle snapshot. This overload
// is safe to run on a worker thread and never reads live game state.
bool FindSafeRoute(const WorldPoint& start, const WorldPoint& goal,
                   int targetDestinationIndex, double centralClearance,
                   const std::vector<RouteObstacle>& obstacles,
                   std::vector<WorldPoint>& result);

// Main-thread convenience overload that snapshots the active solar system.
bool FindSafeRoute(const WorldPoint& start, const WorldPoint& goal,
                   int targetDestinationIndex, std::vector<WorldPoint>& result);
// Chaikin corner-cutting for display only. The collision-safe A* waypoints are
// retained unchanged for navigation; this creates a softer rendered trajectory.
std::vector<WorldPoint> SmoothPathForDisplay(const std::vector<WorldPoint>& path,
                                             int iterations = 2);
}
#endif
