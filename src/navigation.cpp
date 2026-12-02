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
    if (destinationIndex == -1) return 82.0;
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

std::vector<WorldPoint> RoundRouteCorners(const std::vector<WorldPoint>& path) {
    if (path.size() < 3) return path;
    const double maxSegmentTurn = advancedSettings.maxAutopilotPathCornerAngleDegrees * PI / 180.0;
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

        const double ux = inX / inLength;
        const double uz = inZ / inLength;
        const double vx = outX / outLength;
        const double vz = outZ / outLength;
        const double cross = ux * vz - uz * vx;
        const double dot = std::max(-1.0, std::min(1.0, ux * vx + uz * vz));
        const double turn = std::atan2(cross, dot);
        const double absTurn = std::abs(turn);
        if (absTurn < 0.015 || absTurn > PI - 0.015) {
            rounded.push_back(corner);
            continue;
        }

        const double tangent = std::tan(absTurn * 0.5);
        double trim = std::min(18.0 * tangent,
            std::min(inLength, outLength) * 0.42);
        bool accepted = false;
        for (int attempt = 0; attempt < 14 && trim > 0.0005; ++attempt) {
            const WorldPoint entry = {corner.x - ux * trim, corner.z - uz * trim};
            const WorldPoint exit = {corner.x + vx * trim, corner.z + vz * trim};
            const double radius = trim / tangent;
            const double side = cross >= 0.0 ? 1.0 : -1.0;
            const WorldPoint center = {
                entry.x - uz * side * radius,
                entry.z + ux * side * radius
            };
            const double startAngle = std::atan2(entry.z - center.z, entry.x - center.x);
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
            // Use the analytical tangent endpoint to avoid accumulated arc error.
            if (clear) {
                const double endDx = arc.back().x - exit.x;
                const double endDz = arc.back().z - exit.z;
                if (endDx * endDx + endDz * endDz > 0.04)
                    clear = RouteSegmentHasClearance(arc.back(), exit);
            }
            if (clear) {
                for (const WorldPoint& point : arc) {
                    const double dx = point.x - rounded.back().x;
                    const double dz = point.z - rounded.back().z;
                    if (dx * dx + dz * dz > 1e-8) rounded.push_back(point);
                }
                accepted = true;
                break;
            }
            trim *= 0.55;
        }
        if (!accepted) rounded.push_back(corner);
    }

    if (rounded.empty() ||
        (rounded.back().x != path.back().x || rounded.back().z != path.back().z))
        rounded.push_back(path.back());
    return rounded;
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
        routeStatus = "The ship hit the Sun! Press R to repair";
    } else {
        const int hullDamage = ApplyShipDamage(1);
        routeStatus = hullDamage == 0
            ? "Deflector shield absorbed impact"
            : (shipHealth > 0 ? "Impact! Hull integrity reduced"
                              : "Ship destroyed! Press R to repair");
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
    const WorldPoint destination = DestinationWorldPosition(routePlanetIndex);

    // Prefer approaching a planet from its Sun-facing-outward side. A direct
    // line from the ship can put Mercury's approach point inside the Sun's
    // safety zone, so try alternate points around the destination if needed.
    double preferredAngle = 0.0;
    WorldPoint orbitCenter = destination;
    int parentPlanet = -1;
    if (IsMoonDestination(routePlanetIndex)) {
        parentPlanet = DestinationParentPlanet(routePlanetIndex);
        orbitCenter = PlanetWorldPosition(parentPlanet);
        const WorldPoint moonOffset = {destination.x - orbitCenter.x,
                                       destination.z - orbitCenter.z};
        preferredAngle = std::atan2(moonOffset.z, moonOffset.x);
    } else if (routePlanetIndex == -1) {
        preferredAngle = std::atan2(shipPosition.z, shipPosition.x);
    } else {
        preferredAngle = std::atan2(destination.z, destination.x);
        parentPlanet = routePlanetIndex;
    }

    const double approachDistance = SafeOrbitRadiusForDestination(routePlanetIndex);
    const double angleStep = 2.0 * PI / 16.0;
    const int offsets[16] = {0, 1, -1, 2, -2, 3, -3, 4,
                             -4, 5, -5, 6, -6, 7, -7, 8};

    std::vector<WorldPoint> updatedRoute;
    bool foundRoute = false;
    for (int candidate = 0; candidate < 16; ++candidate) {
        const double angle = preferredAngle + offsets[candidate] * angleStep;
        const WorldPoint candidateDirection = {std::cos(angle), std::sin(angle)};
        const WorldPoint goal = {
            orbitCenter.x + candidateDirection.x * approachDistance,
            orbitCenter.z + candidateDirection.z * approachDistance
        };
        if (FindSafeRoute(shipPosition, goal, routePlanetIndex, updatedRoute)) {
            routeApproachDirection = candidateDirection;
            foundRoute = true;
            break;
        }
    }
    if (!foundRoute) return false;

    updatedRoute = RoundRouteCorners(updatedRoute);
    routeWaypoints.swap(updatedRoute);
    routeWaypointIndex = routeWaypoints.size() > 1 ? 1 : 0;
    routeReplanElapsed = 0.0;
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
    if (shipHealth <= 0) {
        routeStatus = "Ship destroyed. Press R to repair first";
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
    slowTimeEnabled = true;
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
        routePlanetIndex >= DESTINATION_COUNT) return;

    // Planet positions change while the ship is en route. Re-run A* at most
    // once per real second, using the ship's latest position and body locations.
    routeReplanElapsed += realDeltaSeconds;
    if (routeReplanElapsed >= 1.0) {
        if (!RecalculateDestinationRoute()) {
            autopilotEnabled = false;
            routeStatus = "Route blocked - click the destination to try again";
            return;
        }
    }

    while (routeWaypointIndex < routeWaypoints.size()) {
        const WorldPoint& waypoint = routeWaypoints[routeWaypointIndex];
        const double dx = waypoint.x - shipPosition.x;
        const double dz = waypoint.z - shipPosition.z;
        if (dx * dx + dz * dz > 16.0) break;
        ++routeWaypointIndex;
    }

    if (routeWaypointIndex >= routeWaypoints.size()) {
        const WorldPoint orbitCenter = DestinationOrbitCenter(routePlanetIndex);
        const double dx = shipPosition.x - orbitCenter.x;
        const double dz = shipPosition.z - orbitCenter.z;
        const double distance = std::sqrt(dx * dx + dz * dz);
        const double orbitRadius = SafeOrbitRadiusForDestination(routePlanetIndex);
        if (std::abs(distance - orbitRadius) <= 14.0) {
            EnterDestinationOrbit();
            return;
        }
        // The moving target may have shifted just as the ship reached the old
        // route end; replan immediately rather than stopping short.
        routeReplanElapsed = 1.0;
        return;
    }
    shipTarget = routeWaypoints[routeWaypointIndex];
}

void UpdateShipOrbit(double simulationDelta) {
    if (!orbitingDestination || routePlanetIndex < -1 ||
        routePlanetIndex >= DESTINATION_COUNT) return;

    const WorldPoint oldPosition = shipPosition;
    shipOrbitAngle = std::fmod(shipOrbitAngle + SHIP_ORBIT_SPEED * simulationDelta, 2.0 * PI);
    const WorldPoint center = DestinationOrbitCenter(routePlanetIndex);
    shipPosition = {
        center.x + std::cos(shipOrbitAngle) * shipOrbitRadius,
        center.z + std::sin(shipOrbitAngle) * shipOrbitRadius
    };
    // Finite-difference velocity includes the ship's close orbit plus the
    // parent planet's solar motion and, for moons, the moon's own motion.
    const double velocityX = (shipPosition.x - oldPosition.x) / std::max(1e-6, simulationDelta);
    const double velocityZ = (shipPosition.z - oldPosition.z) / std::max(1e-6, simulationDelta);
    if (velocityX * velocityX + velocityZ * velocityZ > 1e-5)
        shipHeading = std::atan2(velocityZ, velocityX);
}


void ActivateShipBoost() {
    if (screenState != ScreenState::Playing || isPaused || shipHealth <= 0) return;
    if (!slowTimeEnabled) {
        routeStatus = "Enable slow motion with T before boosting";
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
    shipHealth = shipMaxHealth;
    shipShield = shipMaxShield;
    shieldRegenDelaySeconds = 0.0;
    shipPosition = initialShipPosition;
    shipTarget = initialShipPosition;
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
    isGuidingShip = false;
    lockedEnemyIndex = -1;
    scanningMoonIndex = -1;
    moonScanElapsed = 0.0;
    moonScanComplete = false;
    shipTrail.clear();
    routeStatus = "Ship repaired. Click a planet to navigate";
}


} // namespace solar
