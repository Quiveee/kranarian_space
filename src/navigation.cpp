#include "solar_system/navigation.h"
#include "solar_system/system_generator.h"
#include "solar_system/effects.h"
#include "solar_system/audio.h"
#include "solar_system/pathfinding.h"
#include "solar_system/save.h"
#include "settings.h"
#include "solar_system/upgrades.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace solar {
namespace {
double MaxMoonOrbitForPlanet(int planetIndex) {
    double largest = 0.0;
    for (int i = 0; i < activeMoonCount; ++i) {
        if (moons[i].parentPlanet == planetIndex)
            largest = std::max(largest, moons[i].orbitRadius);
    }
    return largest;
}
double SafeOrbitRadiusForDestination(int destinationIndex) {
    if (destinationIndex == -1)
        return std::max(82.0, currentSystem.centralClearance + 40.0);
    const int parent = DestinationParentPlanet(destinationIndex);
    if (parent >= 0 && parent < activePlanetCount)
        return planets[parent].baseSize + MaxMoonOrbitForPlanet(parent) + 40.0;
    return 55.0;
}

bool RoutePointHasClearance(double x, double z) {
    double clearance = std::sqrt(x * x + z * z) -
        (currentSystem.centralClearance + 22.0);
    for (int i = 0; i < activePlanetCount; ++i) {
        const WorldPoint body = PlanetWorldPosition(i);
        const double dx = x - body.x;
        const double dz = z - body.z;
        clearance = std::min(clearance, std::sqrt(dx * dx + dz * dz) -
            (planets[i].baseSize + 22.0));
    }
    for (int i = 0; i < activeMoonCount; ++i) {
        const WorldPoint body = MoonWorldPosition(i);
        const double dx = x - body.x;
        const double dz = z - body.z;
        clearance = std::min(clearance, std::sqrt(dx * dx + dz * dz) -
            (moons[i].baseSize + 22.0));
    }
    return clearance > 0.0;
}

bool RouteSegmentHasClearance(const WorldPoint& a, const WorldPoint& b) {
    const double dx = b.x - a.x;
    const double dz = b.z - a.z;
    const double length = std::sqrt(dx * dx + dz * dz);
    const int samples = std::max(1, static_cast<int>(std::ceil(length / 3.5)));
    for (int i = 0; i <= samples; ++i) {
        const double t = static_cast<double>(i) / samples;
        if (!RoutePointHasClearance(a.x + dx * t, a.z + dz * t)) return false;
    }
    return true;
}


double CruiseSpeedPerSimulationSecond() {
    shipCruiseSpeed = std::max(1.0, SHIP_MOVE_SPEED * engineSpeedMultiplier *
        advancedSettings.shipThrustSpeedMultiplier);
    return shipCruiseSpeed;
}

double MaximumTurnRatePerSimulationSecond() {
    return std::max(0.001, SHIP_MAX_TURN_RATE *
        advancedSettings.shipTurnRateMultiplier * shipTurnUpgradeMultiplier);
}

double CalculateMinimumTurningRadius() {
    // With real-time flight and the higher base turn rate, compact arcs avoid
    // the oversized Dubins loops that used to overshoot distant orbit entries.
    const double physicalRadius = CruiseSpeedPerSimulationSecond() /
                                  MaximumTurnRatePerSimulationSecond();
    return std::max(1.0, std::min(38.0, physicalRadius));
}

double NormalizeRouteAngle(double angle) {
    return std::atan2(std::sin(angle), std::cos(angle));
}

double DistanceBetween(const WorldPoint& a, const WorldPoint& b) {
    const double dx = b.x - a.x;
    const double dz = b.z - a.z;
    return std::sqrt(dx * dx + dz * dz);
}

WorldPoint PredictPlanetPosition(int planetIndex, double timeAhead) {
    if (planetIndex < 0 || planetIndex >= activePlanetCount) return {0.0, 0.0};
    const Planet& planet = planets[planetIndex];
    const double predictedAngle = planet.angle + planet.speed * timeAhead *
                                 60.0 * ORBIT_BASE_TIME_SCALE;
    return {planet.orbitRadius * std::cos(predictedAngle),
            planet.orbitRadius * std::sin(predictedAngle)};
}

void PredictRouteDestination(int destinationIndex, double timeAhead,
                             WorldPoint& destination, WorldPoint& orbitCenter) {
    if (destinationIndex == -1) {
        // Both visible stars select the same central destination. For binary
        // systems this is the stationary barycentre; the moving components
        // are handled by the system's enlarged central-clearance region.
        destination = {0.0, 0.0};
        orbitCenter = destination;
        return;
    }

    if (IsMoonDestination(destinationIndex)) {
        const int moonIndex = MoonIndexFromDestination(destinationIndex);
        const int parent = DestinationParentPlanet(destinationIndex);
        orbitCenter = PredictPlanetPosition(parent, timeAhead);
        if (moonIndex < 0 || moonIndex >= activeMoonCount) {
            destination = orbitCenter;
            return;
        }
        const Moon& moon = moons[moonIndex];
        const double moonAngle = moon.angle + moon.speed * timeAhead *
                                 60.0 * ORBIT_BASE_TIME_SCALE;
        destination = {
            orbitCenter.x + moon.orbitRadius * std::cos(moonAngle),
            orbitCenter.z + moon.orbitRadius * std::sin(moonAngle)
        };
        return;
    }

    if (destinationIndex >= 0 && destinationIndex < activePlanetCount) {
        destination = PredictPlanetPosition(destinationIndex, timeAhead);
        orbitCenter = destination;
        return;
    }
    destination = {0.0, 0.0};
    orbitCenter = destination;
}

double OrbitTravelDirection(int destinationIndex) {
    // Entry tangent and the ship's local orbit use the selected planet's
    // orbital direction. A moon destination orbits its parent planet.
    const int orbitingPlanet = IsMoonDestination(destinationIndex)
        ? DestinationParentPlanet(destinationIndex) : destinationIndex;
    if (orbitingPlanet >= 0 && orbitingPlanet < activePlanetCount)
        return planets[orbitingPlanet].speed < 0.0 ? -1.0 : 1.0;
    return 1.0;
}

bool BuildInitialHeadingTangent(const std::vector<WorldPoint>& path,
                                double minimumRadius,
                                std::vector<WorldPoint>& alignedPath) {
    if (path.size() < 2 || minimumRadius <= 1.0) return false;
    const WorldPoint startPoint = path.front();
    const WorldPoint firstGoal = path[1];
    const double heading = shipHeading;
    const double radius = minimumRadius;
    double bestLength = std::numeric_limits<double>::infinity();
    std::vector<WorldPoint> bestPath;

    for (int turnSide = -1; turnSide <= 1; turnSide += 2) {
        const WorldPoint center = {
            startPoint.x - std::sin(heading) * radius * turnSide,
            startPoint.z + std::cos(heading) * radius * turnSide
        };
        const double dx = firstGoal.x - center.x;
        const double dz = firstGoal.z - center.z;
        const double centerDistance = std::sqrt(dx * dx + dz * dz);
        if (centerDistance <= radius + 0.01) continue;

        const double centerAngle = std::atan2(dz, dx);
        const double tangentOffset = std::acos(
            std::max(-1.0, std::min(1.0, radius / centerDistance)));
        const double startAngle = std::atan2(
            startPoint.z - center.z, startPoint.x - center.x);

        for (int tangentChoice = -1; tangentChoice <= 1; tangentChoice += 2) {
            const double tangentAngle = centerAngle + tangentChoice * tangentOffset;
            const WorldPoint tangentPoint = {
                center.x + std::cos(tangentAngle) * radius,
                center.z + std::sin(tangentAngle) * radius
            };
            const double lineX = firstGoal.x - tangentPoint.x;
            const double lineZ = firstGoal.z - tangentPoint.z;
            const double tangentX = turnSide > 0
                ? -std::sin(tangentAngle) : std::sin(tangentAngle);
            const double tangentZ = turnSide > 0
                ? std::cos(tangentAngle) : -std::cos(tangentAngle);
            if (lineX * tangentX + lineZ * tangentZ <= 0.0) continue;

            double sweep = tangentAngle - startAngle;
            if (turnSide > 0) {
                while (sweep < 0.0) sweep += 2.0 * PI;
            } else {
                while (sweep > 0.0) sweep -= 2.0 * PI;
            }
            const double sweepMagnitude = std::abs(sweep);
            const double arcLength = radius * sweepMagnitude;
            if (arcLength >= bestLength) continue;

            const int samples = std::max(2, static_cast<int>(
                std::ceil(sweepMagnitude / (PI / 36.0))));
            std::vector<WorldPoint> candidate;
            candidate.reserve(static_cast<std::size_t>(samples) + path.size());
            candidate.push_back(startPoint);
            WorldPoint previous = startPoint;
            bool clear = RoutePointHasClearance(startPoint.x, startPoint.z);
            for (int i = 1; clear && i <= samples; ++i) {
                const double angle = startAngle + sweep *
                    (static_cast<double>(i) / samples);
                const WorldPoint point = {
                    center.x + std::cos(angle) * radius,
                    center.z + std::sin(angle) * radius
                };
                clear = RouteSegmentHasClearance(previous, point);
                if (clear) candidate.push_back(point);
                previous = point;
            }
            if (!clear || !RouteSegmentHasClearance(tangentPoint, firstGoal)) continue;
            for (std::size_t i = 1; i < path.size(); ++i)
                candidate.push_back(path[i]);
            bestLength = arcLength;
            bestPath.swap(candidate);
        }
    }

    if (bestPath.empty()) return false;
    alignedPath.swap(bestPath);
    return true;
}

std::vector<WorldPoint> RoundRouteCorners(const std::vector<WorldPoint>& path,
                                          double minimumRadius) {
    if (path.size() < 3) return path;
    const double maxSegmentTurn = std::max(5.0,
        std::min(120.0, advancedSettings.maxAutopilotPathCornerAngleDegrees)) *
        PI / 180.0;
    std::vector<WorldPoint> rounded;
    rounded.reserve(path.size() * 3);
    rounded.push_back(path.front());

    for (std::size_t i = 1; i + 1 < path.size(); ++i) {
        const WorldPoint& previous = path[i - 1];
        const WorldPoint& corner = path[i];
        const WorldPoint& next = path[i + 1];
        const double inX = corner.x - previous.x;
        const double inZ = corner.z - previous.z;
        const double outX = next.x - corner.x;
        const double outZ = next.z - corner.z;
        const double inLength = std::sqrt(inX * inX + inZ * inZ);
        const double outLength = std::sqrt(outX * outX + outZ * outZ);
        if (inLength < 0.001 || outLength < 0.001) continue;

        const double ux = inX / inLength, uz = inZ / inLength;
        const double vx = outX / outLength, vz = outZ / outLength;
        const double cross = ux * vz - uz * vx;
        const double dot = std::max(-1.0, std::min(1.0, ux * vx + uz * vz));
        const double turn = std::atan2(cross, dot);
        const double absTurn = std::abs(turn);
        if (absTurn < 0.012 || absTurn > PI - 0.015) {
            rounded.push_back(corner);
            continue;
        }

        const double tangent = std::tan(absTurn * 0.5);
        if (tangent < 1e-5) {
            rounded.push_back(corner);
            continue;
        }
        const double requestedTrim = minimumRadius * tangent;
        double trim = std::min(requestedTrim,
            std::min(inLength, outLength) * 0.44);
        bool accepted = false;

        for (int attempt = 0; attempt < 12 && trim > 0.0005; ++attempt) {
            const WorldPoint entry = {corner.x - ux * trim, corner.z - uz * trim};
            const WorldPoint exit = {corner.x + vx * trim, corner.z + vz * trim};
            const double radius = trim / tangent;
            const double side = cross >= 0.0 ? 1.0 : -1.0;
            const WorldPoint center = {
                entry.x - uz * side * radius,
                entry.z + ux * side * radius
            };
            const double startAngle = std::atan2(
                entry.z - center.z, entry.x - center.x);
            const int samples = std::max(2, static_cast<int>(
                std::ceil(absTurn / (maxSegmentTurn * 0.5))));
            std::vector<WorldPoint> arc;
            arc.reserve(static_cast<std::size_t>(samples + 1));
            arc.push_back(entry);
            for (int sample = 1; sample <= samples; ++sample) {
                const double angle = startAngle + turn *
                    (static_cast<double>(sample) / samples);
                arc.push_back({center.x + std::cos(angle) * radius,
                               center.z + std::sin(angle) * radius});
            }

            bool clear = RouteSegmentHasClearance(rounded.back(), arc.front());
            for (std::size_t j = 1; clear && j < arc.size(); ++j)
                clear = RouteSegmentHasClearance(arc[j - 1], arc[j]);
            if (clear) {
                const double endDx = arc.back().x - exit.x;
                const double endDz = arc.back().z - exit.z;
                if (endDx * endDx + endDz * endDz > 0.04)
                    clear = RouteSegmentHasClearance(arc.back(), exit);
            }
            if (clear) {
                for (const WorldPoint& point : arc) {
                    if (DistanceBetween(point, rounded.back()) > 1e-7)
                        rounded.push_back(point);
                }
                accepted = true;
                break;
            }
            trim *= 0.72;
        }
        if (!accepted) rounded.push_back(corner);
    }

    if (rounded.empty() || DistanceBetween(rounded.back(), path.back()) > 1e-5)
        rounded.push_back(path.back());
    return rounded;
}

double RouteCircumradius(const WorldPoint& a, const WorldPoint& b,
                         const WorldPoint& c) {
    const double ab = DistanceBetween(a, b);
    const double bc = DistanceBetween(b, c);
    const double ca = DistanceBetween(c, a);
    const double twiceArea = std::abs(
        (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x));
    if (twiceArea < 1e-5) return std::numeric_limits<double>::infinity();
    return (ab * bc * ca) / (2.0 * twiceArea);
}

}


bool MissilePathPointHasClearance(double x, double z, int targetMoonIndex) {
    // Match the ship route's inflated celestial safety corridors, but allow a
    // Kr-1B to enter the final target moon instead of treating it as a wall.
    double clearance = std::sqrt(x * x + z * z) -
        (currentSystem.centralClearance + 22.0);
    for (int i = 0; i < activePlanetCount; ++i) {
        const WorldPoint body = PlanetWorldPosition(i);
        const double dx = x - body.x;
        const double dz = z - body.z;
        clearance = std::min(clearance, std::sqrt(dx * dx + dz * dz) -
            (planets[i].baseSize + 22.0));
    }
    for (int i = 0; i < activeMoonCount; ++i) {
        if (i == targetMoonIndex) continue;
        const WorldPoint body = MoonWorldPosition(i);
        const double dx = x - body.x;
        const double dz = z - body.z;
        clearance = std::min(clearance, std::sqrt(dx * dx + dz * dz) -
            (moons[i].baseSize + 22.0));
    }
    return clearance > 0.0;
}


void UpdateRadarMissilePreview(double realDeltaSeconds) {
    static double refreshElapsed = 0.0;
    static RadarTargetType previousType = RadarTargetType::None;
    static int previousIndex = -1;
    if (!radarActive || radarLockedType == RadarTargetType::None) {
        radarMissilePreviewPath.clear();
        refreshElapsed = 0.0;
        previousType = RadarTargetType::None;
        previousIndex = -1;
        return;
    }

    const bool targetChanged = radarLockedType != previousType ||
                               radarLockedIndex != previousIndex;
    refreshElapsed += std::max(0.0, realDeltaSeconds);
    if (!targetChanged && refreshElapsed < 0.22) return;
    refreshElapsed = 0.0;
    previousType = radarLockedType;
    previousIndex = radarLockedIndex;
    radarMissilePreviewPath.clear();

    WorldPoint target = {0.0, 0.0};
    WorldPoint staging = target;
    int targetMoonIndex = -1;
    double targetRadius = 0.0;
    if (radarLockedType == RadarTargetType::EnemyShip) {
        if (radarLockedIndex < 0 ||
            radarLockedIndex >= static_cast<int>(enemyShips.size()) ||
            !enemyShips[static_cast<std::size_t>(radarLockedIndex)].active) return;
        const EnemyShip& enemy = enemyShips[static_cast<std::size_t>(radarLockedIndex)];
        target = enemy.position;
        targetRadius = enemy.radius;
        const double dx = target.x - shipPosition.x;
        const double dz = target.z - shipPosition.z;
        const double distance = std::max(1e-6, std::sqrt(dx * dx + dz * dz));
        const double stagingDistance = targetRadius + 4.0;
        staging = {target.x - dx / distance * stagingDistance,
                   target.z - dz / distance * stagingDistance};
    } else if (radarLockedType == RadarTargetType::Moon) {
        if (radarLockedIndex < 0 || radarLockedIndex >= activeMoonCount) return;
        targetMoonIndex = radarLockedIndex;
        const Moon& moon = moons[targetMoonIndex];
        target = MoonWorldPosition(targetMoonIndex);
        targetRadius = moon.baseSize;
        const double dx = target.x - shipPosition.x;
        const double dz = target.z - shipPosition.z;
        const double distance = std::max(1e-6, std::sqrt(dx * dx + dz * dz));
        const double stagingDistance = targetRadius + 34.0;
        staging = {target.x - dx / distance * stagingDistance,
                   target.z - dz / distance * stagingDistance};
    } else {
        return;
    }

    std::vector<WorldPoint> route;
    // Never substitute a direct line when A* cannot find a safe route: the
    // preview should never promise a path that clips an intervening body.
    if (!FindSafeRoute(shipPosition, staging, -2, route) || route.empty())
        return;

    radarMissilePreviewPath = SmoothPathForDisplay(route, 1);
    if (!radarMissilePreviewPath.empty()) {
        // Draw the same staged final approach used by the live missile. The
        // final leg is shown only when every sample clears the other bodies.
        const WorldPoint last = radarMissilePreviewPath.back();
        const double dx = target.x - last.x;
        const double dz = target.z - last.z;
        const double length = std::sqrt(dx * dx + dz * dz);
        const int samples = std::max(1, static_cast<int>(std::ceil(length / 5.0)));
        bool terminalLegClear = true;
        for (int i = 1; i <= samples; ++i) {
            const double t = static_cast<double>(i) / samples;
            if (!MissilePathPointHasClearance(last.x + dx * t,
                                              last.z + dz * t,
                                              targetMoonIndex)) {
                terminalLegClear = false;
                break;
            }
        }
        if (terminalLegClear) radarMissilePreviewPath.push_back(target);
    }
}

bool ShipTouchesCircle(double centerX, double centerZ, double radius) {
    const double dx = shipPosition.x - centerX;
    const double dz = shipPosition.z - centerZ;
    const double sinHeading = std::sin(shipHeading);
    const double cosHeading = std::cos(shipHeading);
    const double localX = -dx * sinHeading + dz * cosHeading;
    const double localY = -dx * cosHeading - dz * sinHeading;
    const double closestX = std::max(-SHIP_HALF_WIDTH, std::min(SHIP_HALF_WIDTH, localX));
    const double closestY = std::max(-SHIP_HALF_LENGTH, std::min(SHIP_HALF_LENGTH, localY));
    const double edgeX = localX - closestX;
    const double edgeY = localY - closestY;
    return edgeX * edgeX + edgeY * edgeY <= radius * radius;
}

void RegisterImpact(int bodyId, double centerX, double centerZ, double radius) {
    if (bodyId == shipOverlappingBody) return;
    double dx = shipPosition.x - centerX;
    double dz = shipPosition.z - centerZ;
    double length = std::sqrt(dx * dx + dz * dz);
    if (length < 0.001) {
        dx = 1.0;
        dz = 0.0;
        length = 1.0;
    }
    const double nx = dx / length;
    const double nz = dz / length;
    SpawnCollisionBurst(centerX + nx * radius, centerZ + nz * radius);
    PlaySound(SoundEffect::Impact);

    if (advancedSettings.sandboxGodMode) {
        shipHealth = shipMaxHealth;
        routeStatus = "SANDBOX GOD MODE: impact ignored";
        return;
    }
    if (bodyId == -1) {
        // The Sun remains lethal and bypasses the deflector shield.
        ApplyShipDamage(shipMaxHealth, true);
        routeStatus = "The ship hit the Sun! Press X to repair";
    } else {
        const int hullDamage = ApplyShipDamage(1);
        routeStatus = hullDamage == 0
            ? "Deflector shield absorbed impact"
            : (shipHealth > 0 ? "Impact! Hull integrity reduced"
                              : "Ship destroyed! Press X to repair");
    }
    if (shipHealth <= 0) {
        autopilotEnabled = false;
        // Keep the right-mouse capture state until the actual button-up event.
    }
}

void CheckWorldCollisions() {
    if (shipHealth <= 0) return;
    int touchingBody = -2;

    // The Sun(s) are checked first and are a lethal hazard.
    const int hitStar = StarOverlapping(shipPosition.x, shipPosition.z, SHIP_HALF_LENGTH);
    if (hitStar >= 0) {
        const StarBody& star = currentSystem.stars[hitStar];
        touchingBody = hitStar == 0 ? -1 : -3;
        RegisterImpact(touchingBody, star.position.x, star.position.z, star.radius);
    } else {
        for (int i = 0; i < activePlanetCount; ++i) {
            const WorldPoint body = PlanetWorldPosition(i);
            if (ShipTouchesCircle(body.x, body.z, planets[i].baseSize)) {
                touchingBody = i;
                RegisterImpact(i, body.x, body.z, planets[i].baseSize);
                break;
            }
        }
        if (touchingBody == -2) {
            for (int i = 0; i < activeMoonCount; ++i) {
                const WorldPoint body = MoonWorldPosition(i);
                if (ShipTouchesCircle(body.x, body.z, moons[i].baseSize)) {
                    touchingBody = 100 + i;
                    RegisterImpact(touchingBody, body.x, body.z, moons[i].baseSize);
                    break;
                }
            }
        }
    }

    if (touchingBody == -2) shipOverlappingBody = -2;
    else shipOverlappingBody = touchingBody;
}

WorldPoint DestinationWorldPosition(int destinationIndex) {
    if (destinationIndex == -1) return {0.0, 0.0};
    if (destinationIndex >= 0 && destinationIndex < activePlanetCount)
        return PlanetWorldPosition(destinationIndex);
    if (IsMoonDestination(destinationIndex))
        return MoonWorldPosition(MoonIndexFromDestination(destinationIndex));
    return {0.0, 0.0};
}

double DestinationRadius(int destinationIndex) {
    if (destinationIndex == -1) return currentSystem.centralClearance;
    if (destinationIndex >= 0 && destinationIndex < activePlanetCount)
        return planets[destinationIndex].baseSize;
    if (IsMoonDestination(destinationIndex))
        return moons[MoonIndexFromDestination(destinationIndex)].baseSize;
    return 1.0;
}


bool RecalculateDestinationRoute() {
    if (routePlanetIndex < -1 || routePlanetIndex >= DESTINATION_COUNT) return false;

    routeMinimumTurningRadius = CalculateMinimumTurningRadius();
    const double cruiseSpeed = CruiseSpeedPerSimulationSecond();
    WorldPoint liveDestination = DestinationWorldPosition(routePlanetIndex);
    WorldPoint ignoredCenter = liveDestination;
    PredictRouteDestination(routePlanetIndex, 0.0, liveDestination, ignoredCenter);

    double estimate = DistanceBetween(shipPosition, liveDestination) /
                      std::max(80.0, cruiseSpeed * 0.78);
    estimate = std::max(0.0, std::min(15.0, estimate));
    WorldPoint destination = liveDestination;
    WorldPoint orbitCenter = ignoredCenter;
    for (int iteration = 0; iteration < 2; ++iteration) {
        PredictRouteDestination(routePlanetIndex, estimate, destination, orbitCenter);
        estimate = DistanceBetween(shipPosition, destination) /
                   std::max(80.0, cruiseSpeed * 0.78);
        estimate = std::max(0.0, std::min(15.0, estimate));
    }
    PredictRouteDestination(routePlanetIndex, estimate, destination, orbitCenter);

    double preferredAngle = 0.0;
    if (IsMoonDestination(routePlanetIndex)) {
        preferredAngle = std::atan2(destination.z - orbitCenter.z,
                                    destination.x - orbitCenter.x);
    } else if (routePlanetIndex == -1) {
        preferredAngle = std::atan2(shipPosition.z - orbitCenter.z,
                                    shipPosition.x - orbitCenter.x);
    } else {
        preferredAngle = std::atan2(orbitCenter.z, orbitCenter.x);
    }

    const double approachDistance = SafeOrbitRadiusForDestination(routePlanetIndex);
    const double orbitDirection = OrbitTravelDirection(routePlanetIndex);
    const double tangentLead = std::max(75.0, routeMinimumTurningRadius * 0.58);
    const double angleStep = 2.0 * PI / 24.0;
    const int offsets[24] = {
        0,1,-1,2,-2,3,-3,4,-4,5,-5,6,-6,7,-7,8,-8,9,-9,10,-10,11,-11,12
    };

    std::vector<WorldPoint> bestRoute;
    WorldPoint bestApproachDirection = {1.0, 0.0};
    double bestCost = std::numeric_limits<double>::infinity();

    for (int candidate = 0; candidate < 24; ++candidate) {
        const double angle = preferredAngle + offsets[candidate] * angleStep;
        const WorldPoint radial = {std::cos(angle), std::sin(angle)};
        const WorldPoint tangent = {
            -std::sin(angle) * orbitDirection,
             std::cos(angle) * orbitDirection
        };
        const WorldPoint orbitEntry = {
            orbitCenter.x + radial.x * approachDistance,
            orbitCenter.z + radial.z * approachDistance
        };
        // The staging point lies on the orbit's tangent, so the final leg
        // glides into the safe orbit without a radial braking manoeuvre.
        const WorldPoint tangentStaging = {
            orbitEntry.x - tangent.x * tangentLead,
            orbitEntry.z - tangent.z * tangentLead
        };
        if (!RoutePointHasClearance(tangentStaging.x, tangentStaging.z) ||
            !RouteSegmentHasClearance(tangentStaging, orbitEntry)) continue;

        std::vector<WorldPoint> rawRoute;
        if (!FindSafeRoute(shipPosition, tangentStaging, routePlanetIndex, rawRoute) ||
            rawRoute.size() < 2) continue;
        rawRoute.push_back(orbitEntry);

        std::vector<WorldPoint> headingAligned;
        if (!BuildInitialHeadingTangent(rawRoute, routeMinimumTurningRadius,
                                        headingAligned)) {
            headingAligned.swap(rawRoute);
        }
        std::vector<WorldPoint> candidateRoute =
            RoundRouteCorners(headingAligned, routeMinimumTurningRadius);
        if (candidateRoute.size() < 2) continue;

        double routeLength = 0.0;
        for (std::size_t i = 1; i < candidateRoute.size(); ++i)
            routeLength += DistanceBetween(candidateRoute[i - 1], candidateRoute[i]);
        const double entryHeading = std::atan2(tangent.z, tangent.x);
        const double alignmentPenalty =
            std::abs(NormalizeRouteAngle(entryHeading - shipHeading)) * 8.0;
        const double candidateCost = routeLength + alignmentPenalty;
        if (candidateCost < bestCost) {
            bestCost = candidateCost;
            bestApproachDirection = radial;
            bestRoute.swap(candidateRoute);
        }
    }

    if (bestRoute.empty()) return false;

    // Small orbital prediction changes are absorbed by easing only the final
    // route samples. The ship keeps its current racing line rather than
    // replacing the whole path on every moving-body update.
    if (autopilotEnabled && routeWaypoints.size() >= 4) {
        const WorldPoint oldGoal = routeWaypoints.back();
        const WorldPoint newGoal = bestRoute.back();
        const double drift = DistanceBetween(oldGoal, newGoal);
        if (drift < std::max(42.0, routeMinimumTurningRadius * 0.24)) {
            const double dx = (newGoal.x - oldGoal.x) * 0.28;
            const double dz = (newGoal.z - oldGoal.z) * 0.28;
            const std::size_t count = routeWaypoints.size();
            const std::size_t startIndex = count > 4 ? count - 4 : 1;
            for (std::size_t i = startIndex; i < count; ++i) {
                const double blend = static_cast<double>(i - startIndex + 1) /
                                     static_cast<double>(count - startIndex);
                routeWaypoints[i].x += dx * blend;
                routeWaypoints[i].z += dz * blend;
            }
            const double blendX = routeApproachDirection.x * 0.68 +
                                  bestApproachDirection.x * 0.32;
            const double blendZ = routeApproachDirection.z * 0.68 +
                                  bestApproachDirection.z * 0.32;
            const double blendLength = std::sqrt(blendX * blendX + blendZ * blendZ);
            if (blendLength > 1e-5)
                routeApproachDirection = {blendX / blendLength, blendZ / blendLength};
            routeOrbitDirection = orbitDirection;
            routeOrbitCenter.x += (orbitCenter.x - routeOrbitCenter.x) * 0.32;
            routeOrbitCenter.z += (orbitCenter.z - routeOrbitCenter.z) * 0.32;
            routeEntryOrbitRadius += (approachDistance - routeEntryOrbitRadius) * 0.32;
            routeReplanElapsed = 0.0;
            return true;
        }
    }

    routeWaypoints.swap(bestRoute);
    routeApproachDirection = bestApproachDirection;
    routeOrbitDirection = orbitDirection;
    routeOrbitCenter = orbitCenter;
    routeEntryOrbitRadius = approachDistance;
    routeWaypointIndex = routeWaypoints.size() > 1 ? 1 : 0;
    routeLookaheadDistance = std::max(60.0, routeMinimumTurningRadius * 0.52);
    routeReplanElapsed = 0.0;
    autopilotThrottle = 0.35;
    if (routeWaypointIndex < routeWaypoints.size())
        shipTarget = routeWaypoints[routeWaypointIndex];
    return true;
}

void AwardDestinationDiscovery(int destinationIndex) {
    const int rewardIndex = destinationIndex + 1; // 0=first star, then planets, then moons.
    if (rewardIndex < 0 || rewardIndex >= DISCOVERY_COUNT || rewardClaimed[rewardIndex]) return;
    rewardClaimed[rewardIndex] = true;
    score += 10;
    const int discoveryCoins = 3 + bountyDiscoveryMagnetUpgradeLevel;
    coins += discoveryCoins;
    const std::string objectName = DestinationName(destinationIndex);
    journalEntries.push_back(objectName + "  |  +10 score  |  +" +
                             std::to_string(discoveryCoins) + " coins");
    SpawnRewardBurst(shipPosition.x, shipPosition.z);
    ArrivalEffect effect;
    const WorldPoint center = DestinationWorldPosition(destinationIndex);
    effect.x = center.x; effect.z = center.z;
    effect.baseRadius = DestinationRadius(destinationIndex) + 4.0;
    effect.life = 1.8; effect.maxLife = 1.8;
    arrivalEffects.push_back(effect);
    PlaySound(SoundEffect::Discovery);
    routeStatus = std::string("Journal complete: ") + objectName +
                  "  |  +10 SCORE  |  +3 COINS";
    SaveGame();
}

void EnterDestinationOrbit() {
    if (routePlanetIndex < -1 || routePlanetIndex >= DESTINATION_COUNT) return;
    const WorldPoint center = DestinationOrbitCenter(routePlanetIndex);
    const double dx = shipPosition.x - center.x;
    const double dz = shipPosition.z - center.z;
    const double distance = std::sqrt(dx * dx + dz * dz);
    shipOrbitAngle = distance > 0.001 ? std::atan2(dz, dx) : 0.0;

    if (routePlanetIndex == -1) {
        shipOrbitRadius = SafeOrbitRadiusForDestination(routePlanetIndex);
    } else if (IsMoonDestination(routePlanetIndex)) {
        // Moon scans happen while circling its parent planet. This keeps the
        // ship outside the moon paths instead of colliding with the moon.
        shipOrbitRadius = SafeOrbitRadiusForDestination(routePlanetIndex);
    } else {
        // Planet orbits with moons are deliberately placed outside the outermost
        // moon, leaving the entire moon system visible and collision-free.
        shipOrbitRadius = SafeOrbitRadiusForDestination(routePlanetIndex);
    }

    orbitingDestination = true;
    autopilotEnabled = false;
    routeWaypointIndex = routeWaypoints.size();

    if (IsMoonDestination(routePlanetIndex)) {
        const int moonIndex = MoonIndexFromDestination(routePlanetIndex);
        const int rewardIndex = routePlanetIndex + 1;
        if (rewardClaimed[rewardIndex]) {
            scanningMoonIndex = -1;
            moonScanElapsed = MOON_SCAN_SECONDS;
            moonScanComplete = true;
            routeStatus = std::string("Orbiting ") + DestinationName(routePlanetIndex) +
                          " - already logged in Journal";
        } else {
            scanningMoonIndex = moonIndex;
            moonScanElapsed = 0.0;
            moonScanComplete = false;
            routeStatus = std::string("Scanning ") + moons[moonIndex].name + "... 0%";
        }
    } else {
        scanningMoonIndex = -1;
        moonScanElapsed = 0.0;
        moonScanComplete = false;
        AwardDestinationDiscovery(routePlanetIndex);
    }
}

void UpdateMoonScan(double realDeltaSeconds) {
    if (scanningMoonIndex < 0 || scanningMoonIndex >= activeMoonCount ||
        moonScanComplete || isPaused) return;
    moonScanElapsed = std::min(MOON_SCAN_SECONDS,
        moonScanElapsed + realDeltaSeconds * scanSpeedMultiplier);
    const int percent = static_cast<int>(100.0 * moonScanElapsed / MOON_SCAN_SECONDS);
    routeStatus = std::string("Scanning ") + moons[scanningMoonIndex].name + "... " +
                  std::to_string(percent) + "%";
    if (moonScanElapsed >= MOON_SCAN_SECONDS) {
        const int destinationIndex = PLANET_COUNT + scanningMoonIndex;
        AwardDestinationDiscovery(destinationIndex);
        moonScanComplete = true;
        routeStatus = std::string("Moon research complete: ") + moons[scanningMoonIndex].name +
                      "  |  +10 SCORE  |  +3 COINS";
        PlaySound(SoundEffect::Scan);
    }
}

void StartNavigationToDestination(int destinationIndex) {
    if (destinationIndex < -1 || destinationIndex >= DESTINATION_COUNT) return;
    fastForwardOrbits = false;
    if (shipHealth <= 0) {
        routeStatus = "Ship destroyed. Press X to repair first";
        return;
    }
    if (orbitingDestination && routePlanetIndex == destinationIndex) {
        routeStatus = "Already orbiting this destination";
        return;
    }

    // Research the moon from the parent-planet orbit (or nearby space) in place.
    if (IsMoonDestination(destinationIndex)) {
        const int moonIndex = MoonIndexFromDestination(destinationIndex);
        const int parentPlanet = moons[moonIndex].parentPlanet;
        const int rewardIndex = destinationIndex + 1;
        const WorldPoint moonPosition = MoonWorldPosition(moonIndex);
        const double moonDx = moonPosition.x - shipPosition.x;
        const double moonDz = moonPosition.z - shipPosition.z;
        const double moonDistance = std::sqrt(moonDx * moonDx + moonDz * moonDz);
        const bool orbitingParent = orbitingDestination && routePlanetIndex == parentPlanet;
        const bool withinScanRange = moonDistance <=
            std::max(48.0, moons[moonIndex].baseSize * 6.0 + 24.0) *
            scanRangeMultiplier;

        if (rewardClaimed[rewardIndex]) {
            selectedDestinationIndex = destinationIndex;
            if (orbitingParent || withinScanRange) {
                routeStatus = std::string(moons[moonIndex].name) +
                              " already researched - parent orbit maintained";
                return;
            }
        } else if (orbitingParent || withinScanRange) {
            if (scanningMoonIndex == moonIndex && !moonScanComplete) {
                routeStatus = std::string("Already scanning ") + moons[moonIndex].name;
                return;
            }
            selectedDestinationIndex = destinationIndex;
            autopilotEnabled = false;
            isGuidingShip = false;
            routeWaypoints.clear();
            routeWaypointIndex = 0;
            routeReplanElapsed = 0.0;
            if (!orbitingParent && !orbitingDestination) {
                routePlanetIndex = -2;
                shipTarget = shipPosition;
            }
            scanningMoonIndex = moonIndex;
            moonScanElapsed = 0.0;
            moonScanComplete = false;
            routeStatus = std::string("Scanning ") + moons[moonIndex].name +
                          " in place... 0%";
            return;
        }
    }

    routePlanetIndex = destinationIndex;
    selectedDestinationIndex = destinationIndex;
    orbitingDestination = false;
    autopilotEnabled = false;
    routeWaypoints.clear();
    routeWaypointIndex = 0;
    routeReplanElapsed = 0.0;
    scanningMoonIndex = -1;
    moonScanElapsed = 0.0;
    moonScanComplete = false;

    if (!RecalculateDestinationRoute()) {
        routeStatus = std::string("No safe route to ") + DestinationName(destinationIndex);
        return;
    }

    autopilotEnabled = true;
    fastForwardOrbits = false;
    isGuidingShip = false;
    routeStatus = std::string("Safe route to ") + DestinationName(destinationIndex) +
                  " plotted - automatic flight engaged";
}

void RequestAutopilot() {
    if (autopilotEnabled) {
        autopilotEnabled = false;
        routeStatus = "Autopilot disengaged";
        return;
    }
    if (orbitingDestination) {
        routeStatus = "Already orbiting your destination";
        return;
    }
    if (selectedDestinationIndex == -2) {
        routeStatus = "Click a planet or the Sun to choose a destination";
        return;
    }
    orbitingDestination = false;
    StartNavigationToDestination(selectedDestinationIndex);
}


void UpdateAutopilotTarget(double realDeltaSeconds) {
    if (!autopilotEnabled || routePlanetIndex < -1 ||
        routePlanetIndex >= DESTINATION_COUNT || routeWaypoints.size() < 2) return;

    routeReplanElapsed += realDeltaSeconds;
    if (routeReplanElapsed >= 0.85) {
        // A moving intercept is refreshed frequently, but RecalculateDestinationRoute
        // blends modest target drift into the endpoint instead of hard-resetting.
        if (!RecalculateDestinationRoute() && routeWaypoints.size() < 2) {
            autopilotEnabled = false;
            routeStatus = "Route blocked - click the destination to try again";
            return;
        }
    }

    const std::size_t lastSegment = routeWaypoints.size() - 2;
    const std::size_t firstSegment = routeWaypointIndex > 0
        ? std::min(routeWaypointIndex - 1, lastSegment) : 0;
    double nearestDistanceSquared = std::numeric_limits<double>::infinity();
    std::size_t nearestSegment = firstSegment;
    WorldPoint nearestPoint = routeWaypoints[firstSegment];

    for (std::size_t i = firstSegment; i <= lastSegment; ++i) {
        const WorldPoint& a = routeWaypoints[i];
        const WorldPoint& b = routeWaypoints[i + 1];
        const double dx = b.x - a.x;
        const double dz = b.z - a.z;
        const double lengthSquared = dx * dx + dz * dz;
        const double t = lengthSquared > 1e-8
            ? std::max(0.0, std::min(1.0,
                ((shipPosition.x - a.x) * dx +
                 (shipPosition.z - a.z) * dz) / lengthSquared))
            : 0.0;
        const WorldPoint projected = {a.x + dx * t, a.z + dz * t};
        const double ex = projected.x - shipPosition.x;
        const double ez = projected.z - shipPosition.z;
        const double distanceSquared = ex * ex + ez * ez;
        if (distanceSquared < nearestDistanceSquared) {
            nearestDistanceSquared = distanceSquared;
            nearestSegment = i;
            nearestPoint = projected;
        }
    }

    routeWaypointIndex = std::max(routeWaypointIndex,
        std::min(routeWaypoints.size() - 1, nearestSegment + 1));

    const double cruiseSpeed = CruiseSpeedPerSimulationSecond();
    const double minimumRadius = std::max(1.0, routeMinimumTurningRadius);
    const double boostMultiplier = shipBoostTime > 0.0
        ? SHIP_BOOST_MULTIPLIER * ionBoostMultiplier : 1.0;
    const double warpMultiplier = warpCellTime > 0.0 ? 2.5 : 1.0;
    const double physicalMinimumRadius = cruiseSpeed * boostMultiplier * warpMultiplier /
        MaximumTurnRatePerSimulationSecond();
    const double effectiveSpeed = cruiseSpeed *
        std::max(0.08, std::min(1.0, autopilotThrottle));
    const double effectiveRadius = minimumRadius;
    routeLookaheadDistance = std::max(55.0, std::min(260.0,
        std::max(effectiveRadius * 0.72, effectiveSpeed * 0.16)));

    double remainingLookahead = routeLookaheadDistance;
    WorldPoint lookaheadPoint = nearestPoint;
    double segmentRemaining = DistanceBetween(
        nearestPoint, routeWaypoints[nearestSegment + 1]);
    if (segmentRemaining > remainingLookahead) {
        const WorldPoint& end = routeWaypoints[nearestSegment + 1];
        const double t = remainingLookahead / segmentRemaining;
        lookaheadPoint = {
            nearestPoint.x + (end.x - nearestPoint.x) * t,
            nearestPoint.z + (end.z - nearestPoint.z) * t
        };
        remainingLookahead = 0.0;
    } else {
        lookaheadPoint = routeWaypoints[nearestSegment + 1];
        remainingLookahead -= segmentRemaining;
        for (std::size_t i = nearestSegment + 1;
             i + 1 < routeWaypoints.size() && remainingLookahead > 0.0; ++i) {
            const WorldPoint& a = routeWaypoints[i];
            const WorldPoint& b = routeWaypoints[i + 1];
            const double length = DistanceBetween(a, b);
            if (length > remainingLookahead && length > 1e-6) {
                const double t = remainingLookahead / length;
                lookaheadPoint = {
                    a.x + (b.x - a.x) * t,
                    a.z + (b.z - a.z) * t
                };
                remainingLookahead = 0.0;
                break;
            }
            lookaheadPoint = b;
            remainingLookahead -= length;
        }
    }
    shipTarget = lookaheadPoint;

    double smallestCurveRadius = std::numeric_limits<double>::infinity();
    const std::size_t curvatureEnd = std::min(
        routeWaypoints.size() - 1, nearestSegment + 10);
    for (std::size_t i = std::max<std::size_t>(1, nearestSegment);
         i < curvatureEnd; ++i) {
        const double radius = RouteCircumradius(
            routeWaypoints[i - 1], routeWaypoints[i], routeWaypoints[i + 1]);
        smallestCurveRadius = std::min(smallestCurveRadius, radius);
    }

    double targetThrottle = 1.0;
    if (std::isfinite(smallestCurveRadius)) {
        // Compare against the real-time v/omega limit before the 38-unit
        // geometry cap. This makes the throttle fall enough to follow compact
        // path arcs at stock tuning, and account for temporary boost/warp speed.
        targetThrottle = std::min(targetThrottle,
            std::max(0.08, smallestCurveRadius /
                std::max(minimumRadius, physicalMinimumRadius)));
    }

    const double steerDx = shipTarget.x - shipPosition.x;
    const double steerDz = shipTarget.z - shipPosition.z;
    const double desiredHeading = std::atan2(steerDz, steerDx);
    const double headingError = std::abs(NormalizeRouteAngle(desiredHeading - shipHeading));
    if (headingError > 1.25)
        targetThrottle = std::min(targetThrottle, 0.42);
    else if (headingError > 0.78)
        targetThrottle = std::min(targetThrottle, 0.68);

    const WorldPoint& routeEnd = routeWaypoints.back();
    const double distanceToEnd = DistanceBetween(shipPosition, routeEnd);
    const double terminalScale = std::max(0.32,
        std::min(1.0, distanceToEnd / std::max(55.0, routeLookaheadDistance)));
    targetThrottle = std::min(targetThrottle, terminalScale);

    // Brake earlier than acceleration: throttle changes are eased so the
    // ship settles into a corner and regains cruise smoothly on the exit.
    const double response = targetThrottle < autopilotThrottle ? 4.6 : 1.25;
    const double blend = 1.0 - std::exp(-response * realDeltaSeconds);
    autopilotThrottle += (targetThrottle - autopilotThrottle) * blend;
    autopilotThrottle = std::max(0.08, std::min(1.0, autopilotThrottle));

    const WorldPoint orbitCenter = DestinationOrbitCenter(routePlanetIndex);
    const double dx = shipPosition.x - orbitCenter.x;
    const double dz = shipPosition.z - orbitCenter.z;
    const double radialDistance = std::sqrt(dx * dx + dz * dz);
    const double orbitRadius = SafeOrbitRadiusForDestination(routePlanetIndex);
    const double entryTolerance = std::max(24.0, minimumRadius * 0.045);
    if (distanceToEnd <= entryTolerance &&
        std::abs(radialDistance - orbitRadius) <= std::max(26.0, entryTolerance)) {
        EnterDestinationOrbit();
        autopilotThrottle = 1.0;
    }
}

void UpdateShipOrbit(double simulationDelta) {
    if (!orbitingDestination || routePlanetIndex < -1 ||
        routePlanetIndex >= DESTINATION_COUNT) return;

    const WorldPoint oldPosition = shipPosition;
    shipOrbitAngle = std::fmod(shipOrbitAngle +
        SHIP_ORBIT_SPEED * routeOrbitDirection * simulationDelta, 2.0 * PI);
    const WorldPoint center = DestinationOrbitCenter(routePlanetIndex);
    shipPosition = {
        center.x + std::cos(shipOrbitAngle) * shipOrbitRadius,
        center.z + std::sin(shipOrbitAngle) * shipOrbitRadius
    };
    // Finite-difference velocity includes the ship's close orbit plus the
    // parent planet's solar motion and, for moons, the moon's own motion.
    const double velocityX = (shipPosition.x - oldPosition.x) / std::max(1e-6, simulationDelta);
    const double velocityZ = (shipPosition.z - oldPosition.z) / std::max(1e-6, simulationDelta);
    shipVelocity = {velocityX, velocityZ};
    if (velocityX * velocityX + velocityZ * velocityZ > 1e-5)
        shipHeading = std::atan2(velocityZ, velocityX);
}


void ActivateShipBoost() {
    if (screenState != ScreenState::Playing || isPaused || shipHealth <= 0) return;
    if (fastForwardOrbits) {
        routeStatus = "Exit 5x orbital fast-forward before boosting";
        return;
    }
    if (shipBoostCooldown > 0.0) {
        routeStatus = "Boost recharging";
        return;
    }
    if (orbitingDestination) {
        routeStatus = "Boost is available while travelling, not while orbiting";
        return;
    }
    const double dx = shipTarget.x - shipPosition.x;
    const double dz = shipTarget.z - shipPosition.z;
    const bool hasFlightCommand = autopilotEnabled || isGuidingShip ||
                                  (dx * dx + dz * dz > 4.0);
    if (!hasFlightCommand) {
        routeStatus = "Choose a destination or steer before boosting";
        return;
    }
    shipBoostTime = SHIP_BOOST_DURATION;
    shipBoostCooldown = SHIP_BOOST_COOLDOWN;
    PlaySound(SoundEffect::EngineBoost);
    routeStatus = "BOOST ENGAGED";
}

void UpdateShipBoost(double realDeltaSeconds) {
    shipBoostTime = std::max(0.0, shipBoostTime - realDeltaSeconds);
    shipBoostCooldown = std::max(0.0, shipBoostCooldown - realDeltaSeconds);
}

void RepairShip() {
    fastForwardOrbits = false;
    shipHealth = shipMaxHealth;
    shipShield = shipMaxShield;
    shieldRegenDelaySeconds = 0.0;
    shipPosition = initialShipPosition;
    shipTarget = initialShipPosition;
    shipVelocity = {0.0, 0.0};
    shipHeading = 0.0;
    shipTurnRate = 0.0;
    shipBoostTime = 0.0;
    shipBoostCooldown = 0.0;
    cameraFollowShip = false;
    cameraPitch = advancedSettings.cameraPitchDefault;
    cameraShipYawOffset = 0.0;
    shipOverlappingBody = -2;
    autopilotEnabled = false;
    orbitingDestination = false;
    selectedDestinationIndex = -2;
    routePlanetIndex = -2;
    routeWaypoints.clear();
    routeWaypointIndex = 0;
    routeReplanElapsed = 0.0;
    routeMinimumTurningRadius = CalculateMinimumTurningRadius();
    routeLookaheadDistance = 80.0;
    autopilotThrottle = 1.0;
    routeOrbitDirection = 1.0;
    routeOrbitCenter = {0.0, 0.0};
    routeEntryOrbitRadius = 82.0;
    isGuidingShip = false;
    lockedEnemyIndex = -1;
    radarLockedType = RadarTargetType::None;
    radarLockedIndex = -1;
    radarActive = false;
    guidedMissiles.clear();
    missileLaunchCooldown = 0.0;
    scanningMoonIndex = -1;
    moonScanElapsed = 0.0;
    moonScanComplete = false;
    shipTrail.clear();
    routeStatus = "Ship repaired. Click a planet to navigate";
}


} // namespace solar
