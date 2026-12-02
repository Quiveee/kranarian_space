#include "solar_system/pathfinding.h"
#include "solar_system/system_generator.h"
#include "solar_system/world.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <utility>
#include <vector>

namespace solar {
namespace {
const double GRID_MIN = -1050.0;
const double GRID_STEP = 12.5;
const int GRID_SIZE = 169;
const double SHIP_CLEARANCE = 13.0;
const double SAFETY_MARGIN = 9.0;

int GridIndex(int x, int z) { return z * GRID_SIZE + x; }
double GridWorld(int index) { return GRID_MIN + index * GRID_STEP; }

// Returns the nearest clearance to any obstacle using only immutable input.
double ObstacleClearance(double x, double z, double centralClearance,
                         const std::vector<RouteObstacle>& obstacles) {
    double clearance = std::sqrt(x * x + z * z) -
                       (centralClearance + SHIP_CLEARANCE + SAFETY_MARGIN);
    for (const RouteObstacle& obstacle : obstacles) {
        const double dx = x - obstacle.position.x;
        const double dz = z - obstacle.position.z;
        clearance = std::min(clearance,
            std::sqrt(dx * dx + dz * dz) - obstacle.inflatedRadius);
    }
    return clearance;
}

}

bool FindSafeRoute(const WorldPoint& start, const WorldPoint& goal,
                   int /*targetDestinationIndex*/, double centralClearance,
                   const std::vector<RouteObstacle>& obstacles,
                   std::vector<WorldPoint>& result) {
    result.clear();
    const auto toGrid = [](double value) {
        const int index = static_cast<int>(std::lround((value - GRID_MIN) / GRID_STEP));
        return std::max(0, std::min(GRID_SIZE - 1, index));
    };
    const int startX = toGrid(start.x);
    const int startZ = toGrid(start.z);
    const int goalX = toGrid(goal.x);
    const int goalZ = toGrid(goal.z);
    const int startIndex = GridIndex(startX, startZ);
    const int goalIndex = GridIndex(goalX, goalZ);
    const int cellCount = GRID_SIZE * GRID_SIZE;

    // Planet and moon positions stay fixed during one A* invocation. Cache
    // obstacle clearances once per grid cell instead of recomputing 17 circle
    // distances for every neighbor visit. This keeps one-second replans cheap.
    std::vector<double> clearanceGrid(static_cast<std::size_t>(cellCount), 0.0);
    for (int gz = 0; gz < GRID_SIZE; ++gz) {
        for (int gx = 0; gx < GRID_SIZE; ++gx) {
            clearanceGrid[static_cast<std::size_t>(GridIndex(gx, gz))] =
                ObstacleClearance(GridWorld(gx), GridWorld(gz), centralClearance, obstacles);
        }
    }
    const auto blocked = [&clearanceGrid](int gx, int gz) {
        if (gx < 0 || gz < 0 || gx >= GRID_SIZE || gz >= GRID_SIZE) return true;
        return clearanceGrid[static_cast<std::size_t>(GridIndex(gx, gz))] <= 0.0;
    };
    const auto traversalCost = [&clearanceGrid](int gx, int gz, double stepCost) {
        const double clearance = clearanceGrid[static_cast<std::size_t>(GridIndex(gx, gz))];
        const double nearHazardPenalty = 8.0 * std::exp(-std::max(0.0, clearance) / 25.0);
        return stepCost + nearHazardPenalty;
    };
    if (blocked(goalX, goalZ) || blocked(startX, startZ)) return false;

    const double infinity = std::numeric_limits<double>::infinity();
    std::vector<double> costs(static_cast<std::size_t>(cellCount), infinity);
    std::vector<int> parents(static_cast<std::size_t>(cellCount), -1);
    std::vector<unsigned char> closed(static_cast<std::size_t>(cellCount), 0);
    typedef std::pair<double, int> QueueEntry;
    std::priority_queue<QueueEntry, std::vector<QueueEntry>,
                        std::greater<QueueEntry> > open;

    const auto heuristic = [goalX, goalZ](int x, int z) {
        const double dx = std::abs(goalX - x);
        const double dz = std::abs(goalZ - z);
        return std::max(dx, dz) + (std::sqrt(2.0) - 1.0) * std::min(dx, dz);
    };
    costs[static_cast<std::size_t>(startIndex)] = 0.0;
    open.push(std::make_pair(heuristic(startX, startZ), startIndex));

    const int directions[8][2] = {
        {1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}
    };
    bool found = false;
    while (!open.empty()) {
        const int current = open.top().second;
        open.pop();
        if (closed[static_cast<std::size_t>(current)]) continue;
        closed[static_cast<std::size_t>(current)] = 1;
        if (current == goalIndex) { found = true; break; }

        const int x = current % GRID_SIZE;
        const int z = current / GRID_SIZE;
        for (int d = 0; d < 8; ++d) {
            const int nx = x + directions[d][0];
            const int nz = z + directions[d][1];
            if (blocked(nx, nz)) continue;
            if (directions[d][0] != 0 && directions[d][1] != 0 &&
                (blocked(x + directions[d][0], z) || blocked(x, z + directions[d][1]))) continue;
            const int next = GridIndex(nx, nz);
            if (closed[static_cast<std::size_t>(next)]) continue;
            const double geometric = (directions[d][0] && directions[d][1]) ? std::sqrt(2.0) : 1.0;
            const double candidate = costs[static_cast<std::size_t>(current)] +
                                     traversalCost(nx, nz, geometric);
            if (candidate < costs[static_cast<std::size_t>(next)]) {
                costs[static_cast<std::size_t>(next)] = candidate;
                parents[static_cast<std::size_t>(next)] = current;
                open.push(std::make_pair(candidate + heuristic(nx, nz), next));
            }
        }
    }
    if (!found) return false;

    std::vector<int> reversePath;
    for (int node = goalIndex; node != -1; node = parents[static_cast<std::size_t>(node)]) {
        reversePath.push_back(node);
        if (node == startIndex) break;
    }
    if (reversePath.empty() || reversePath.back() != startIndex) return false;
    std::vector<WorldPoint> rawPath;
    for (std::vector<int>::reverse_iterator it = reversePath.rbegin(); it != reversePath.rend(); ++it) {
        const int node = *it;
        rawPath.push_back({GridWorld(node % GRID_SIZE), GridWorld(node / GRID_SIZE)});
    }
    if (!rawPath.empty()) rawPath.front() = start;
    if (rawPath.size() > 1) rawPath.back() = goal;

    // String-pull the grid path into longer straight legs. Sample every few
    // world units so smoothing cannot cut through the inflated obstacle zones.
    const auto segmentSafe = [&](const WorldPoint& a, const WorldPoint& b) {
        const double dx = b.x - a.x;
        const double dz = b.z - a.z;
        const double length = std::sqrt(dx * dx + dz * dz);
        const int samples = std::max(1, static_cast<int>(std::ceil(length / 4.0)));
        for (int i = 1; i <= samples; ++i) {
            const double t = static_cast<double>(i) / samples;
            if (ObstacleClearance(a.x + dx * t, a.z + dz * t,
                                  centralClearance, obstacles) <= 0.0) return false;
        }
        return true;
    };
    if (rawPath.empty()) return false;
    result.push_back(rawPath.front());
    std::size_t anchor = 0;
    while (anchor + 1 < rawPath.size()) {
        std::size_t furthest = rawPath.size() - 1;
        while (furthest > anchor + 1 && !segmentSafe(rawPath[anchor], rawPath[furthest]))
            --furthest;
        result.push_back(rawPath[furthest]);
        anchor = furthest;
    }
    return true;
}

bool FindSafeRoute(const WorldPoint& start, const WorldPoint& goal,
                   int targetDestinationIndex, std::vector<WorldPoint>& result) {
    std::vector<RouteObstacle> obstacles;
    obstacles.reserve(static_cast<std::size_t>(activePlanetCount + activeMoonCount));
    for (int i = 0; i < activePlanetCount; ++i) {
        obstacles.push_back({PlanetWorldPosition(i),
            planets[i].baseSize + SHIP_CLEARANCE + SAFETY_MARGIN});
    }
    for (int i = 0; i < activeMoonCount; ++i) {
        obstacles.push_back({MoonWorldPosition(i),
            moons[i].baseSize + SHIP_CLEARANCE + SAFETY_MARGIN});
    }
    return FindSafeRoute(start, goal, targetDestinationIndex,
                         currentSystem.centralClearance, obstacles, result);
}

std::vector<WorldPoint> SmoothPathForDisplay(const std::vector<WorldPoint>& path,
                                             int iterations) {
    if (path.size() < 3 || iterations <= 0) return path;
    std::vector<WorldPoint> current = path;
    const int passes = std::max(1, std::min(iterations, 4));
    for (int pass = 0; pass < passes; ++pass) {
        std::vector<WorldPoint> next;
        next.reserve(current.size() * 2);
        next.push_back(current.front());
        for (std::size_t i = 0; i + 1 < current.size(); ++i) {
            const WorldPoint& a = current[i];
            const WorldPoint& b = current[i + 1];
            // Both new points remain inside the segment's convex hull. Unlike
            // unconstrained Catmull-Rom interpolation, this cannot overshoot
            // around the outside of the A* corridor.
            next.push_back({a.x * 0.75 + b.x * 0.25,
                            a.z * 0.75 + b.z * 0.25});
            next.push_back({a.x * 0.25 + b.x * 0.75,
                            a.z * 0.25 + b.z * 0.75});
        }
        next.push_back(current.back());
        current.swap(next);
    }
    return current;
}
} // namespace solar
