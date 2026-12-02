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
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "solar_system/navigation_worker.h"

namespace solar {
namespace {

struct NavigationWorkerJob {
    std::uint64_t requestId;
    bool initialRoute;
    NavigationRouteSnapshot snapshot;
};

struct NavigationWorkerResult {
    std::uint64_t requestId;
    bool initialRoute;
    NavigationRouteResult route;
    int destinationIndex;
};

struct NavigationWorkerState {
    std::mutex mutex;
    std::condition_variable condition;
    std::thread thread;
    bool started;
    bool stopping;
    bool hasJob;
    bool hasResult;
    std::uint64_t nextRequestId;
    std::uint64_t latestRequestId;
    NavigationWorkerJob job;
    NavigationWorkerResult result;

    NavigationWorkerState()
        : started(false), stopping(false), hasJob(false), hasResult(false),
          nextRequestId(0), latestRequestId(0) {}
};

NavigationWorkerState& RouteWorkerState() {
    static NavigationWorkerState state;
    return state;
}

void NavigationWorkerMain() {
    NavigationWorkerState& state = RouteWorkerState();
    for (;;) {
        NavigationWorkerJob job;
        {
            std::unique_lock<std::mutex> lock(state.mutex);
            state.condition.wait(lock, [&state]() {
                return state.stopping || state.hasJob;
            });
            if (state.stopping) return;
            job = std::move(state.job);
            state.hasJob = false;
        }

        // Pure computation: this function only reads the immutable snapshot
        // copied into the job and never accesses live SDL or game state.
        NavigationWorkerResult completed;
        completed.requestId = job.requestId;
        completed.initialRoute = job.initialRoute;
        completed.destinationIndex = job.snapshot.destinationIndex;
        try {
            completed.route = CalculateNavigationRoute(job.snapshot);
        } catch (...) {
            completed.route = NavigationRouteResult();
        }

        {
            std::lock_guard<std::mutex> lock(state.mutex);
            if (!state.stopping && completed.requestId == state.latestRequestId) {
                state.result = std::move(completed);
                state.hasResult = true;
            }
        }
    }
}

std::uint64_t SubmitNavigationWorkerJob(
    NavigationRouteSnapshot&& snapshot, bool initialRoute) {
    NavigationWorkerState& state = RouteWorkerState();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (!state.started || state.stopping) return 0;
    const std::uint64_t requestId = ++state.nextRequestId;
    state.latestRequestId = requestId;
    state.job.requestId = requestId;
    state.job.initialRoute = initialRoute;
    state.job.snapshot = std::move(snapshot);
    state.hasJob = true;
    state.hasResult = false;
    state.condition.notify_one();
    return requestId;
}

void InvalidateNavigationWorkerJobs() {
    NavigationWorkerState& state = RouteWorkerState();
    std::lock_guard<std::mutex> lock(state.mutex);
    ++state.nextRequestId;
    state.latestRequestId = state.nextRequestId;
    state.hasJob = false;
    state.hasResult = false;
}

bool TakeNavigationWorkerResult(NavigationWorkerResult& result) {
    NavigationWorkerState& state = RouteWorkerState();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (!state.hasResult) return false;
    result = std::move(state.result);
    state.hasResult = false;
    return true;
}

std::uint64_t initialRouteRequestId = 0;
std::uint64_t replanRouteRequestId = 0;
int initialRouteDestinationIndex = -2;
double initialRouteElapsed = 0.0;
bool initialRouteResultReady = false;
NavigationRouteResult initialRouteResult;
bool replanRoutePending = false;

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

NavigationRouteSnapshot CaptureNavigationRouteSnapshot(int destinationIndex,
                                                        bool blendExistingRoute) {
    NavigationRouteSnapshot snapshot;
    snapshot.destinationIndex = destinationIndex;
    snapshot.shipPosition = shipPosition;
    snapshot.shipHeading = shipHeading;
    snapshot.cruiseSpeed = CruiseSpeedPerSimulationSecond();
    snapshot.maximumTurnRate = MaximumTurnRatePerSimulationSecond();
    snapshot.cornerAngleDegrees = advancedSettings.maxAutopilotPathCornerAngleDegrees;
    snapshot.centralClearance = currentSystem.centralClearance;
    snapshot.planets.reserve(static_cast<std::size_t>(activePlanetCount));
    snapshot.moons.reserve(static_cast<std::size_t>(activeMoonCount));
    snapshot.obstacles.reserve(static_cast<std::size_t>(activePlanetCount + activeMoonCount));

    for (int i = 0; i < currentSystem.starCount; ++i) {
        const StarBody& star = currentSystem.stars[i];
        snapshot.obstacles.push_back({star.position, star.radius + 22.0});
    }
    for (int i = 0; i < activePlanetCount; ++i) {
        const Planet& planet = planets[i];
        snapshot.planets.push_back({
            planet.orbitRadius, planet.baseSize, planet.speed, planet.angle
        });
        snapshot.obstacles.push_back({
            PlanetWorldPosition(i), planet.baseSize + 22.0
        });
    }
    for (int i = 0; i < activeMoonCount; ++i) {
        const Moon& moon = moons[i];
        snapshot.moons.push_back({
            moon.parentPlanet, moon.orbitRadius, moon.baseSize,
            moon.speed, moon.angle
        });
        snapshot.obstacles.push_back({
            MoonWorldPosition(i), moon.baseSize + 22.0
        });
    }

    snapshot.blendExistingRoute = blendExistingRoute;
    if (blendExistingRoute) {
        snapshot.previousWaypoints = routeWaypoints;
        snapshot.previousApproachDirection = routeApproachDirection;
        snapshot.previousOrbitCenter = routeOrbitCenter;
        snapshot.previousOrbitDirection = routeOrbitDirection;
        snapshot.previousOrbitRadius = routeEntryOrbitRadius;
    } else {
        snapshot.previousApproachDirection = {1.0, 0.0};
        snapshot.previousOrbitCenter = {0.0, 0.0};
        snapshot.previousOrbitDirection = 1.0;
        snapshot.previousOrbitRadius = 0.0;
    }
    return snapshot;
}

void BeginInitialRouteCalculation(int destinationIndex) {
    NavigationRouteSnapshot snapshot =
        CaptureNavigationRouteSnapshot(destinationIndex, false);
    const std::uint64_t requestId =
        SubmitNavigationWorkerJob(std::move(snapshot), true);
    if (requestId == 0) {
        routePathfindingActive = false;
        routePathfindingProgress = 0.0;
        routeStatus = "Route worker unavailable - navigation request cancelled";
        return;
    }
    initialRouteRequestId = requestId;
    initialRouteDestinationIndex = destinationIndex;
    initialRouteElapsed = 0.0;
    initialRouteResultReady = false;
    routePathfindingActive = true;
    routePathfindingProgress = 0.0;
    routeWaypoints.clear();
    routeWaypointIndex = 0;
    autopilotEnabled = false;
    routeReplanElapsed = 0.0;
    shipTarget = shipPosition;
    routeStatus = "Computing orbital trajectory... 0%";
}

void ApplyNavigationRouteResult(NavigationRouteResult result) {
    if (!result.found || result.waypoints.size() < 2) return;
    routeWaypoints = std::move(result.waypoints);
    routeApproachDirection = result.approachDirection;
    routeOrbitDirection = result.orbitDirection;
    routeOrbitCenter = result.orbitCenter;
    routeEntryOrbitRadius = result.orbitRadius;
    routeMinimumTurningRadius = result.minimumTurningRadius;
    if (!result.preserveWaypointIndex) {
        routeWaypointIndex = routeWaypoints.size() > 1 ? 1 : 0;
        routeLookaheadDistance = result.lookaheadDistance;
        autopilotThrottle = result.initialThrottle;
        if (routeWaypointIndex < routeWaypoints.size())
            shipTarget = routeWaypoints[routeWaypointIndex];
    } else {
        routeWaypointIndex = std::min(routeWaypointIndex, routeWaypoints.size() - 1);
    }
}

double NormalizeRouteAngle(double angle) {
    return std::atan2(std::sin(angle), std::cos(angle));
}

double DistanceBetween(const WorldPoint& a, const WorldPoint& b) {
    const double dx = b.x - a.x;
    const double dz = b.z - a.z;
    return std::sqrt(dx * dx + dz * dz);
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
    if (replanRoutePending) return true;

    NavigationRouteSnapshot snapshot =
        CaptureNavigationRouteSnapshot(routePlanetIndex, autopilotEnabled);
    const std::uint64_t requestId =
        SubmitNavigationWorkerJob(std::move(snapshot), false);
    if (requestId == 0) return false;
    replanRouteRequestId = requestId;
    replanRoutePending = true;
    routeReplanElapsed = 0.0;
    return true;
}

void InitializeNavigationWorker() {
    NavigationWorkerState& state = RouteWorkerState();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.started) return;
    state.stopping = false;
    try {
        state.thread = std::thread(NavigationWorkerMain);
        state.started = true;
    } catch (...) {
        state.started = false;
    }
}

void ShutdownNavigationWorker() {
    NavigationWorkerState& state = RouteWorkerState();
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        if (!state.started) return;
        state.stopping = true;
        state.hasJob = false;
        state.hasResult = false;
    }
    state.condition.notify_one();
    if (state.thread.joinable()) state.thread.join();
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.started = false;
        state.stopping = false;
    }
}

void CancelNavigationPathfinding() {
    InvalidateNavigationWorkerJobs();
    initialRouteRequestId = 0;
    replanRouteRequestId = 0;
    initialRouteDestinationIndex = -2;
    initialRouteElapsed = 0.0;
    initialRouteResultReady = false;
    replanRoutePending = false;
    routePathfindingActive = false;
    routePathfindingProgress = 0.0;
}

void UpdateNavigationPathfinding(double realDeltaSeconds) {
    NavigationWorkerResult completed;
    if (TakeNavigationWorkerResult(completed)) {
        if (completed.initialRoute &&
            completed.requestId == initialRouteRequestId &&
            completed.destinationIndex == initialRouteDestinationIndex) {
            initialRouteResult = std::move(completed.route);
            initialRouteResultReady = true;
        } else if (!completed.initialRoute &&
                   completed.requestId == replanRouteRequestId) {
            replanRoutePending = false;
            replanRouteRequestId = 0;
            if (completed.route.found && autopilotEnabled &&
                !routePathfindingActive &&
                routePlanetIndex == completed.destinationIndex) {
                ApplyNavigationRouteResult(std::move(completed.route));
            }
        }
    }

    if (!routePathfindingActive) return;
    initialRouteElapsed += std::max(0.0, realDeltaSeconds);
    routePathfindingProgress = std::max(0.0,
        std::min(1.0, initialRouteElapsed / 5.0));
    const int percent = static_cast<int>(std::lround(
        routePathfindingProgress * 100.0));
    routeStatus = "Computing orbital trajectory... " +
                  std::to_string(percent) + "%";

    if (initialRouteElapsed < 5.0 || !initialRouteResultReady) return;

    NavigationRouteResult result = std::move(initialRouteResult);
    const int destinationIndex = initialRouteDestinationIndex;
    initialRouteResultReady = false;
    initialRouteRequestId = 0;
    initialRouteDestinationIndex = -2;
    routePathfindingActive = false;
    routePathfindingProgress = 0.0;

    if (!result.found || result.waypoints.size() < 2 ||
        routePlanetIndex != destinationIndex) {
        autopilotEnabled = false;
        routeStatus = std::string("No safe route to ") +
                      DestinationName(destinationIndex);
        return;
    }

    ApplyNavigationRouteResult(std::move(result));
    autopilotEnabled = true;
    fastForwardOrbits = false;
    isGuidingShip = false;
    routeStatus = std::string("Safe route to ") + DestinationName(destinationIndex) +
                  " plotted - automatic flight engaged";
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
    CancelNavigationPathfinding();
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

    BeginInitialRouteCalculation(destinationIndex);
}

void RequestAutopilot() {
    if (routePathfindingActive) {
        CancelNavigationPathfinding();
        shipTarget = shipPosition;
        routeStatus = "Route calculation cancelled";
        return;
    }
    if (autopilotEnabled) {
        CancelNavigationPathfinding();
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
    if (routeReplanElapsed >= 0.85 && !replanRoutePending) {
        // Moving-body interception is recalculated by the same managed worker.
        // The current route remains active while the new immutable snapshot is solved.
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
    CancelNavigationPathfinding();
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
