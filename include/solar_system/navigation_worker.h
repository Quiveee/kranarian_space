#ifndef SOLAR_SYSTEM_NAVIGATION_WORKER_H
#define SOLAR_SYSTEM_NAVIGATION_WORKER_H

#include "solar_system/pathfinding.h"

namespace solar {

struct RoutePlanetSnapshot {
    double orbitRadius;
    double baseSize;
    double speed;
    double angle;
};

struct RouteMoonSnapshot {
    int parentPlanet;
    double orbitRadius;
    double baseSize;
    double speed;
    double angle;
};

// Every field read by the route worker is copied on the main thread.
// The worker owns this value for the complete A* + curved-route calculation.
struct NavigationRouteSnapshot {
    int destinationIndex;
    WorldPoint shipPosition;
    double shipHeading;
    double cruiseSpeed;
    double maximumTurnRate;
    double cornerAngleDegrees;
    double centralClearance;
    std::vector<RoutePlanetSnapshot> planets;
    std::vector<RouteMoonSnapshot> moons;
    std::vector<RouteObstacle> obstacles;

    bool blendExistingRoute;
    std::vector<WorldPoint> previousWaypoints;
    WorldPoint previousApproachDirection;
    WorldPoint previousOrbitCenter;
    double previousOrbitDirection;
    double previousOrbitRadius;
};

struct NavigationRouteResult {
    bool found;
    std::vector<WorldPoint> waypoints;
    WorldPoint approachDirection;
    double orbitDirection;
    WorldPoint orbitCenter;
    double orbitRadius;
    double minimumTurningRadius;
    double lookaheadDistance;
    double initialThrottle;
    bool preserveWaypointIndex;

    NavigationRouteResult();
};

NavigationRouteResult CalculateNavigationRoute(
    const NavigationRouteSnapshot& snapshot);

} // namespace solar

#endif
