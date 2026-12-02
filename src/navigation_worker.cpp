#include "solar_system/navigation_worker.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace solar {
namespace {

double DistanceBetween(const WorldPoint& a, const WorldPoint& b) {
    const double dx = b.x - a.x;
    const double dz = b.z - a.z;
    return std::sqrt(dx * dx + dz * dz);
}

double NormalizeRouteAngle(double angle) {
    return std::atan2(std::sin(angle), std::cos(angle));
}

bool IsMoonDestination(const NavigationRouteSnapshot& snapshot, int destination) {
    return destination >= PLANET_COUNT &&
           destination < PLANET_COUNT + static_cast<int>(snapshot.moons.size());
}

int MoonIndexFromDestination(int destination) {
    return destination - PLANET_COUNT;
}

int DestinationParentPlanet(const NavigationRouteSnapshot& snapshot, int destination) {
    if (IsMoonDestination(snapshot, destination)) {
        const int moonIndex = MoonIndexFromDestination(destination);
        if (moonIndex >= 0 && moonIndex < static_cast<int>(snapshot.moons.size()))
            return snapshot.moons[static_cast<std::size_t>(moonIndex)].parentPlanet;
    }
    return destination;
}

WorldPoint PlanetWorldPosition(const NavigationRouteSnapshot& snapshot, int index) {
    if (index < 0 || index >= static_cast<int>(snapshot.planets.size()))
        return {0.0, 0.0};
    const RoutePlanetSnapshot& planet = snapshot.planets[static_cast<std::size_t>(index)];
    return {planet.orbitRadius * std::cos(planet.angle),
            planet.orbitRadius * std::sin(planet.angle)};
}

WorldPoint MoonWorldPosition(const NavigationRouteSnapshot& snapshot, int index) {
    if (index < 0 || index >= static_cast<int>(snapshot.moons.size()))
        return {0.0, 0.0};
    const RouteMoonSnapshot& moon = snapshot.moons[static_cast<std::size_t>(index)];
    const WorldPoint parent = PlanetWorldPosition(snapshot, moon.parentPlanet);
    return {parent.x + moon.orbitRadius * std::cos(moon.angle),
            parent.z + moon.orbitRadius * std::sin(moon.angle)};
}

double MaxMoonOrbitForPlanet(const NavigationRouteSnapshot& snapshot, int planetIndex) {
    double largest = 0.0;
    for (const RouteMoonSnapshot& moon : snapshot.moons) {
        if (moon.parentPlanet == planetIndex)
            largest = std::max(largest, moon.orbitRadius);
    }
    return largest;
}

double SafeOrbitRadiusForDestination(const NavigationRouteSnapshot& snapshot) {
    if (snapshot.destinationIndex == -1)
        return std::max(82.0, snapshot.centralClearance + 40.0);
    const int parent = DestinationParentPlanet(snapshot, snapshot.destinationIndex);
    if (parent >= 0 && parent < static_cast<int>(snapshot.planets.size())) {
        return snapshot.planets[static_cast<std::size_t>(parent)].baseSize +
               MaxMoonOrbitForPlanet(snapshot, parent) + 40.0;
    }
    return 55.0;
}

bool RoutePointHasClearance(const NavigationRouteSnapshot& snapshot,
                            double x, double z) {
    double clearance = std::sqrt(x * x + z * z) -
                       (snapshot.centralClearance + 22.0);
    for (const RouteObstacle& obstacle : snapshot.obstacles) {
        const double dx = x - obstacle.position.x;
        const double dz = z - obstacle.position.z;
        clearance = std::min(clearance, std::sqrt(dx * dx + dz * dz) -
                                      obstacle.inflatedRadius);
    }
    return clearance > 0.0;
}

bool RouteSegmentHasClearance(const NavigationRouteSnapshot& snapshot,
                              const WorldPoint& a, const WorldPoint& b) {
    const double dx = b.x - a.x;
    const double dz = b.z - a.z;
    const double length = std::sqrt(dx * dx + dz * dz);
    const int samples = std::max(1, static_cast<int>(std::ceil(length / 3.5)));
    for (int i = 0; i <= samples; ++i) {
        const double t = static_cast<double>(i) / samples;
        if (!RoutePointHasClearance(snapshot, a.x + dx * t, a.z + dz * t))
            return false;
    }
    return true;
}

double CalculateMinimumTurningRadius(const NavigationRouteSnapshot& snapshot) {
    const double turnRate = std::max(0.001, snapshot.maximumTurnRate);
    const double physicalRadius = std::max(1.0, snapshot.cruiseSpeed) / turnRate;
    return std::max(1.0, std::min(38.0, physicalRadius));
}

WorldPoint PredictPlanetPosition(const NavigationRouteSnapshot& snapshot,
                                 int planetIndex, double timeAhead) {
    if (planetIndex < 0 ||
        planetIndex >= static_cast<int>(snapshot.planets.size())) return {0.0, 0.0};
    const RoutePlanetSnapshot& planet =
        snapshot.planets[static_cast<std::size_t>(planetIndex)];
    const double predictedAngle = planet.angle + planet.speed * timeAhead *
                                  60.0 * ORBIT_BASE_TIME_SCALE;
    return {planet.orbitRadius * std::cos(predictedAngle),
            planet.orbitRadius * std::sin(predictedAngle)};
}

void PredictRouteDestination(const NavigationRouteSnapshot& snapshot,
                             double timeAhead, WorldPoint& destination,
                             WorldPoint& orbitCenter) {
    const int destinationIndex = snapshot.destinationIndex;
    if (destinationIndex == -1) {
        destination = {0.0, 0.0};
        orbitCenter = destination;
        return;
    }

    if (IsMoonDestination(snapshot, destinationIndex)) {
        const int moonIndex = MoonIndexFromDestination(destinationIndex);
        const int parent = DestinationParentPlanet(snapshot, destinationIndex);
        orbitCenter = PredictPlanetPosition(snapshot, parent, timeAhead);
        if (moonIndex < 0 || moonIndex >= static_cast<int>(snapshot.moons.size())) {
            destination = orbitCenter;
            return;
        }
        const RouteMoonSnapshot& moon =
            snapshot.moons[static_cast<std::size_t>(moonIndex)];
        const double moonAngle = moon.angle + moon.speed * timeAhead *
                                 60.0 * ORBIT_BASE_TIME_SCALE;
        destination = {orbitCenter.x + moon.orbitRadius * std::cos(moonAngle),
                       orbitCenter.z + moon.orbitRadius * std::sin(moonAngle)};
        return;
    }

    if (destinationIndex >= 0 &&
        destinationIndex < static_cast<int>(snapshot.planets.size())) {
        destination = PredictPlanetPosition(snapshot, destinationIndex, timeAhead);
        orbitCenter = destination;
        return;
    }
    destination = {0.0, 0.0};
    orbitCenter = destination;
}

double OrbitTravelDirection(const NavigationRouteSnapshot& snapshot) {
    const int orbitingPlanet = IsMoonDestination(snapshot, snapshot.destinationIndex)
        ? DestinationParentPlanet(snapshot, snapshot.destinationIndex)
        : snapshot.destinationIndex;
    if (orbitingPlanet >= 0 &&
        orbitingPlanet < static_cast<int>(snapshot.planets.size()))
        return snapshot.planets[static_cast<std::size_t>(orbitingPlanet)].speed < 0.0
            ? -1.0 : 1.0;
    return 1.0;
}

bool BuildInitialHeadingTangent(const NavigationRouteSnapshot& snapshot,
                                const std::vector<WorldPoint>& path,
                                double minimumRadius,
                                std::vector<WorldPoint>& alignedPath) {
    if (path.size() < 2 || minimumRadius <= 1.0) return false;
    const WorldPoint startPoint = path.front();
    const WorldPoint firstGoal = path[1];
    const double heading = snapshot.shipHeading;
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
            bool clear = RoutePointHasClearance(snapshot, startPoint.x, startPoint.z);
            for (int i = 1; clear && i <= samples; ++i) {
                const double angle = startAngle + sweep *
                    (static_cast<double>(i) / samples);
                const WorldPoint point = {
                    center.x + std::cos(angle) * radius,
                    center.z + std::sin(angle) * radius
                };
                clear = RouteSegmentHasClearance(snapshot, previous, point);
                if (clear) candidate.push_back(point);
                previous = point;
            }
            if (!clear ||
                !RouteSegmentHasClearance(snapshot, tangentPoint, firstGoal)) continue;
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

std::vector<WorldPoint> RoundRouteCorners(
    const NavigationRouteSnapshot& snapshot,
    const std::vector<WorldPoint>& path, double minimumRadius) {
    if (path.size() < 3) return path;
    const double maxSegmentTurn = std::max(5.0,
        std::min(120.0, snapshot.cornerAngleDegrees)) * PI / 180.0;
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

            bool clear = RouteSegmentHasClearance(snapshot, rounded.back(), arc.front());
            for (std::size_t j = 1; clear && j < arc.size(); ++j)
                clear = RouteSegmentHasClearance(snapshot, arc[j - 1], arc[j]);
            if (clear) {
                const double endDx = arc.back().x - exit.x;
                const double endDz = arc.back().z - exit.z;
                if (endDx * endDx + endDz * endDz > 0.04)
                    clear = RouteSegmentHasClearance(snapshot, arc.back(), exit);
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

} // namespace

NavigationRouteResult::NavigationRouteResult()
    : found(false), approachDirection{1.0, 0.0}, orbitDirection(1.0),
      orbitCenter{0.0, 0.0}, orbitRadius(0.0), minimumTurningRadius(1.0),
      lookaheadDistance(60.0), initialThrottle(0.35),
      preserveWaypointIndex(false) {}

NavigationRouteResult CalculateNavigationRoute(
    const NavigationRouteSnapshot& snapshot) {
    NavigationRouteResult result;
    if (snapshot.destinationIndex < -1 ||
        snapshot.destinationIndex >= PLANET_COUNT + static_cast<int>(snapshot.moons.size()))
        return result;

    const double turnRate = std::max(0.001, snapshot.maximumTurnRate);
    const double physicalRadius = std::max(1.0, snapshot.cruiseSpeed) / turnRate;
    const double minimumRadius = std::max(1.0, std::min(38.0, physicalRadius));
    result.minimumTurningRadius = minimumRadius;

    WorldPoint liveDestination = {0.0, 0.0};
    WorldPoint ignoredCenter = liveDestination;
    PredictRouteDestination(snapshot, 0.0, liveDestination, ignoredCenter);

    const double cruiseSpeed = std::max(1.0, snapshot.cruiseSpeed);
    double estimate = DistanceBetween(snapshot.shipPosition, liveDestination) /
                      std::max(80.0, cruiseSpeed * 0.78);
    estimate = std::max(0.0, std::min(15.0, estimate));
    WorldPoint destination = liveDestination;
    WorldPoint orbitCenter = ignoredCenter;
    for (int iteration = 0; iteration < 2; ++iteration) {
        PredictRouteDestination(snapshot, estimate, destination, orbitCenter);
        estimate = DistanceBetween(snapshot.shipPosition, destination) /
                   std::max(80.0, cruiseSpeed * 0.78);
        estimate = std::max(0.0, std::min(15.0, estimate));
    }
    PredictRouteDestination(snapshot, estimate, destination, orbitCenter);

    double preferredAngle = 0.0;
    if (IsMoonDestination(snapshot, snapshot.destinationIndex)) {
        preferredAngle = std::atan2(destination.z - orbitCenter.z,
                                    destination.x - orbitCenter.x);
    } else if (snapshot.destinationIndex == -1) {
        preferredAngle = std::atan2(snapshot.shipPosition.z - orbitCenter.z,
                                    snapshot.shipPosition.x - orbitCenter.x);
    } else {
        preferredAngle = std::atan2(orbitCenter.z, orbitCenter.x);
    }

    const double approachDistance = SafeOrbitRadiusForDestination(snapshot);
    const double orbitDirection = OrbitTravelDirection(snapshot);
    const double tangentLead = std::max(75.0, minimumRadius * 0.58);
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
        const WorldPoint tangentStaging = {
            orbitEntry.x - tangent.x * tangentLead,
            orbitEntry.z - tangent.z * tangentLead
        };
        if (!RoutePointHasClearance(snapshot, tangentStaging.x, tangentStaging.z) ||
            !RouteSegmentHasClearance(snapshot, tangentStaging, orbitEntry)) continue;

        std::vector<WorldPoint> rawRoute;
        if (!FindSafeRoute(snapshot.shipPosition, tangentStaging,
                           snapshot.destinationIndex, snapshot.centralClearance,
                           snapshot.obstacles, rawRoute) || rawRoute.size() < 2) continue;
        rawRoute.push_back(orbitEntry);

        std::vector<WorldPoint> headingAligned;
        if (!BuildInitialHeadingTangent(snapshot, rawRoute, minimumRadius,
                                        headingAligned))
            headingAligned.swap(rawRoute);
        std::vector<WorldPoint> candidateRoute =
            RoundRouteCorners(snapshot, headingAligned, minimumRadius);
        if (candidateRoute.size() < 2) continue;

        double routeLength = 0.0;
        for (std::size_t i = 1; i < candidateRoute.size(); ++i)
            routeLength += DistanceBetween(candidateRoute[i - 1], candidateRoute[i]);
        const double entryHeading = std::atan2(tangent.z, tangent.x);
        const double alignmentPenalty =
            std::abs(NormalizeRouteAngle(entryHeading - snapshot.shipHeading)) * 8.0;
        const double candidateCost = routeLength + alignmentPenalty;
        if (candidateCost < bestCost) {
            bestCost = candidateCost;
            bestApproachDirection = radial;
            bestRoute.swap(candidateRoute);
        }
    }

    if (bestRoute.empty()) return result;

    if (snapshot.blendExistingRoute && snapshot.previousWaypoints.size() >= 4) {
        const WorldPoint oldGoal = snapshot.previousWaypoints.back();
        const WorldPoint newGoal = bestRoute.back();
        const double drift = DistanceBetween(oldGoal, newGoal);
        if (drift < std::max(42.0, minimumRadius * 0.24)) {
            bestRoute = snapshot.previousWaypoints;
            const double dx = (newGoal.x - oldGoal.x) * 0.28;
            const double dz = (newGoal.z - oldGoal.z) * 0.28;
            const std::size_t count = bestRoute.size();
            const std::size_t startIndex = count > 4 ? count - 4 : 1;
            for (std::size_t i = startIndex; i < count; ++i) {
                const double blend = static_cast<double>(i - startIndex + 1) /
                                     static_cast<double>(count - startIndex);
                bestRoute[i].x += dx * blend;
                bestRoute[i].z += dz * blend;
            }
            const double blendX = snapshot.previousApproachDirection.x * 0.68 +
                                  bestApproachDirection.x * 0.32;
            const double blendZ = snapshot.previousApproachDirection.z * 0.68 +
                                  bestApproachDirection.z * 0.32;
            const double blendLength = std::sqrt(blendX * blendX + blendZ * blendZ);
            if (blendLength > 1e-5) {
                bestApproachDirection = {blendX / blendLength, blendZ / blendLength};
            }
            orbitCenter.x = snapshot.previousOrbitCenter.x +
                (orbitCenter.x - snapshot.previousOrbitCenter.x) * 0.32;
            orbitCenter.z = snapshot.previousOrbitCenter.z +
                (orbitCenter.z - snapshot.previousOrbitCenter.z) * 0.32;
            result.preserveWaypointIndex = true;
        }
    }

    result.found = true;
    result.waypoints.swap(bestRoute);
    result.approachDirection = bestApproachDirection;
    result.orbitDirection = orbitDirection;
    result.orbitCenter = orbitCenter;
    result.orbitRadius = approachDistance;
    result.lookaheadDistance = std::max(60.0, minimumRadius * 0.52);
    result.initialThrottle = 0.35;
    if (result.preserveWaypointIndex) {
        result.orbitDirection = snapshot.previousOrbitDirection;
        result.orbitRadius = snapshot.previousOrbitRadius +
            (approachDistance - snapshot.previousOrbitRadius) * 0.32;
        result.orbitDirection = orbitDirection;
    }
    return result;
}

} // namespace solar
