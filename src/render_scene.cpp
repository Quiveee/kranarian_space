#include "solar_system/render.h"
#include "solar_system/pathfinding.h"
#include "solar_system/combat.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace solar {

Uint8 MoonRenderAlpha(int moonIndex) {
    if (moonIndex < 0 || moonIndex >= activeMoonCount) return 128;
    const int parent = moons[moonIndex].parentPlanet;
    const bool focused = focusedPlanet == parent;
    const bool inParentOrbit = orbitingDestination && routePlanetIndex == parent;
    return (focused || inParentOrbit) ? static_cast<Uint8>(255)
                                      : static_cast<Uint8>(128);
}

void DrawTextureCentered(SDL_Renderer* renderer, SDL_Texture* texture,
                         int centerX, int centerY, int radius, double angleDegrees) {
    if (texture == nullptr || radius <= 0) return;
    SDL_Rect destination = {centerX - radius, centerY - radius, radius * 2, radius * 2};
    SDL_RenderCopyEx(renderer, texture, nullptr, &destination, angleDegrees,
                     nullptr, SDL_FLIP_NONE);
}

void DrawStarfield(SDL_Renderer* renderer, const std::vector<Star>& stars,
                   int width, int height, double elapsedSeconds) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    for (const Star& star : stars) {
        const double twinkle = 0.68 + 0.32 * std::sin(
            elapsedSeconds * star.twinkleSpeed + star.phase);
        const Uint8 alpha = static_cast<Uint8>(std::max(25.0, std::min(220.0,
            220.0 * star.brightness * twinkle)));
        SDL_SetRenderDrawColor(renderer, 176, 195, 231, alpha);
        const int x = static_cast<int>(star.x * width);
        const int y = static_cast<int>(star.y * height);
        SDL_RenderDrawPoint(renderer, x, y);
        if (star.size > 1) {
            SDL_SetRenderDrawColor(renderer, 135, 164, 218, static_cast<Uint8>(alpha * 0.55));
            SDL_RenderDrawPoint(renderer, x + 1, y);
            SDL_RenderDrawPoint(renderer, x, y + 1);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}


// Rotate a point in the ship's local coordinate system. Its nose points up
// when heading is zero; positive angles turn it clockwise on the screen.
void DrawFilledPolygon(SDL_Renderer* renderer, const Point* points, int count,
                       SDL_Color color) {
    if (points == nullptr || count < 3) return;
    int minY = points[0].y;
    int maxY = points[0].y;
    for (int i = 1; i < count; ++i) {
        minY = std::min(minY, points[i].y);
        maxY = std::max(maxY, points[i].y);
    }
    SetDrawColor(renderer, color);
    double intersections[32];
    for (int y = minY; y <= maxY; ++y) {
        int intersectionCount = 0;
        for (int i = 0; i < count && intersectionCount < 32; ++i) {
            const Point& a = points[i];
            const Point& b = points[(i + 1) % count];
            if ((a.y <= y && b.y > y) || (b.y <= y && a.y > y)) {
                const double t = static_cast<double>(y - a.y) / (b.y - a.y);
                intersections[intersectionCount++] = a.x + (b.x - a.x) * t;
            }
        }
        if (intersectionCount >= 2) {
            std::sort(intersections, intersections + intersectionCount);
            SDL_RenderDrawLine(renderer,
                static_cast<int>(std::ceil(intersections[0])), y,
                static_cast<int>(std::floor(intersections[intersectionCount - 1])), y);
        }
    }
}

void DrawFilledQuad(SDL_Renderer* renderer, const Point corners[4], SDL_Color color) {
    int minY = corners[0].y;
    int maxY = corners[0].y;
    for (int i = 1; i < 4; ++i) {
        minY = std::min(minY, corners[i].y);
        maxY = std::max(maxY, corners[i].y);
    }

    SetDrawColor(renderer, color);
    for (int y = minY; y <= maxY; ++y) {
        double intersections[4];
        int count = 0;
        for (int i = 0; i < 4; ++i) {
            const Point& a = corners[i];
            const Point& b = corners[(i + 1) % 4];
            if ((a.y <= y && b.y > y) || (b.y <= y && a.y > y)) {
                const double t = static_cast<double>(y - a.y) / (b.y - a.y);
                intersections[count++] = a.x + (b.x - a.x) * t;
            }
        }
        if (count >= 2) {
            std::sort(intersections, intersections + count);
            SDL_RenderDrawLine(renderer,
                static_cast<int>(std::ceil(intersections[0])), y,
                static_cast<int>(std::floor(intersections[count - 1])), y);
        }
    }
}

namespace {
bool IsSafeScreenProjection(const ProjectedPoint& projected) {
    const double limit = static_cast<double>(std::numeric_limits<int>::max()) * 0.25;
    return std::isfinite(projected.x) && std::isfinite(projected.y) &&
           std::abs(projected.x) <= limit && std::abs(projected.y) <= limit;
}
} // namespace

Point WorldToScreenPoint(const WorldPoint& world, int width, int height) {
    const ProjectedPoint projected = ProjectWorldPrecise(
        world.x, world.z, cameraYaw, cameraPitch, width / 2, height / 2, currentZoom);
    if (!IsSafeScreenProjection(projected)) return {-10000, -10000};
    return {static_cast<int>(std::lround(projected.x)),
            static_cast<int>(std::lround(projected.y))};
}

Point World3ToScreenPoint(const WorldPoint3& world, int width, int height) {
    const ProjectedPoint projected = ProjectWorld3DPrecise(
        world, cameraYaw, cameraPitch, width / 2, height / 2, currentZoom);
    if (!IsSafeScreenProjection(projected)) return {-10000, -10000};
    return {static_cast<int>(std::lround(projected.x)),
            static_cast<int>(std::lround(projected.y))};
}

void DrawShipTrail(SDL_Renderer* renderer, const std::deque<TrailPoint>& trail,
                   int width, int height) {
    if (trail.size() < 2) return;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    for (size_t i = 1; i < trail.size(); ++i) {
        const TrailPoint& a = trail[i - 1];
        const TrailPoint& b = trail[i];
        const double fade = std::min(a.life / a.maxLife, b.life / b.maxLife);
        if (fade <= 0.0) continue;
        const Uint8 alpha = static_cast<Uint8>(std::max(0.0, std::min(190.0, 190.0 * fade)));
        SDL_SetRenderDrawColor(renderer, 70, 183, 255, alpha);
        const Point pa = WorldToScreenPoint({a.x, a.z}, width, height);
        const Point pb = WorldToScreenPoint({b.x, b.z}, width, height);
        SDL_RenderDrawLine(renderer, pa.x, pa.y, pb.x, pb.y);
        SDL_RenderDrawLine(renderer, pa.x + 1, pa.y, pb.x + 1, pb.y);
        SDL_SetRenderDrawColor(renderer, 125, 220, 255,
            static_cast<Uint8>(std::max(0.0, std::min(110.0, 110.0 * fade))));
        SDL_RenderDrawLine(renderer, pa.x, pa.y + 1, pb.x, pb.y + 1);
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

void DrawWorldRoute(SDL_Renderer* renderer, const std::vector<WorldPoint>& route,
                    int width, int height) {
    if (route.size() < 2) return;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    // routeWaypoints are already sampled from the collision-checked,
    // curvature-bounded flight path. Render the exact path the pilot follows.
    for (std::size_t i = 1; i < route.size(); ++i) {
        const Point a = WorldToScreenPoint(route[i - 1], width, height);
        const Point b = WorldToScreenPoint(route[i], width, height);
        SDL_SetRenderDrawColor(renderer, 32, 132, 228, 48);
        for (int offset = -2; offset <= 2; ++offset) {
            SDL_RenderDrawLine(renderer, a.x + offset, a.y - 2,
                               b.x + offset, b.y - 2);
            SDL_RenderDrawLine(renderer, a.x + offset, a.y + 2,
                               b.x + offset, b.y + 2);
        }
        SDL_SetRenderDrawColor(renderer, 62, 174, 245, 108);
        SDL_RenderDrawLine(renderer, a.x - 1, a.y, b.x - 1, b.y);
        SDL_RenderDrawLine(renderer, a.x + 1, a.y, b.x + 1, b.y);
        SDL_SetRenderDrawColor(renderer, 147, 232, 255, 218);
        SDL_RenderDrawLine(renderer, a.x, a.y, b.x, b.y);
    }

    const std::size_t markerStart = std::min(routeWaypointIndex, route.size() - 1);
    for (std::size_t i = markerStart; i < route.size(); i += 8) {
        const Point point = WorldToScreenPoint(route[i], width, height);
        DrawFilledCircle(renderer, point.x, point.y, 2, {160, 234, 255, 190});
    }

    if (routePlanetIndex >= -1 && routePlanetIndex < DESTINATION_COUNT &&
        routeEntryOrbitRadius > 1.0) {
        const WorldPoint center = routeOrbitCenter;
        const double radius = routeEntryOrbitRadius;
        const double entryAngle = std::atan2(
            routeApproachDirection.z, routeApproachDirection.x);
        const int ringSegments = 120;
        for (int i = 0; i < ringSegments; ++i) {
            const double angle0 = 2.0 * PI * i / ringSegments;
            const double angle1 = 2.0 * PI * (i + 1) / ringSegments;
            const Point p0 = WorldToScreenPoint({
                center.x + std::cos(angle0) * radius,
                center.z + std::sin(angle0) * radius}, width, height);
            const Point p1 = WorldToScreenPoint({
                center.x + std::cos(angle1) * radius,
                center.z + std::sin(angle1) * radius}, width, height);
            SDL_SetRenderDrawColor(renderer, 56, 165, 232, 54);
            SDL_RenderDrawLine(renderer, p0.x, p0.y, p1.x, p1.y);
        }

        const WorldPoint entryPoint = {
            center.x + std::cos(entryAngle) * radius,
            center.z + std::sin(entryAngle) * radius
        };
        const WorldPoint tangent = {
            -std::sin(entryAngle) * routeOrbitDirection,
             std::cos(entryAngle) * routeOrbitDirection
        };
        const Point tangentStart = WorldToScreenPoint({
            entryPoint.x - tangent.x * 44.0,
            entryPoint.z - tangent.z * 44.0}, width, height);
        const Point tangentEnd = WorldToScreenPoint({
            entryPoint.x + tangent.x * 44.0,
            entryPoint.z + tangent.z * 44.0}, width, height);
        SDL_SetRenderDrawColor(renderer, 88, 210, 255, 75);
        SDL_RenderDrawLine(renderer, tangentStart.x - 2, tangentStart.y - 2,
                           tangentEnd.x - 2, tangentEnd.y - 2);
        SDL_RenderDrawLine(renderer, tangentStart.x + 2, tangentStart.y + 2,
                           tangentEnd.x + 2, tangentEnd.y + 2);
        SDL_SetRenderDrawColor(renderer, 158, 238, 255, 210);
        SDL_RenderDrawLine(renderer, tangentStart.x, tangentStart.y,
                           tangentEnd.x, tangentEnd.y);
        const Point entryScreen = WorldToScreenPoint(entryPoint, width, height);
        DrawCircleOutline(renderer, entryScreen.x, entryScreen.y, 7,
                          {158, 238, 255, 220}, 32);
        DrawFilledCircle(renderer, entryScreen.x, entryScreen.y, 3,
                         {198, 247, 255, 235});
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

void DrawShipSolarOrbitGuide(SDL_Renderer* renderer, int width, int height) {
    if (!orbitingDestination || shipOrbitRadius <= 0.0) return;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    // Close moon-like orbit around the selected destination.
    const WorldPoint localCenter = routePlanetIndex >= 0 && routePlanetIndex < DESTINATION_COUNT
        ? DestinationOrbitCenter(routePlanetIndex) : WorldPoint{0.0, 0.0};
    for (int i = 0; i < 120; ++i) {
        const double a0 = 2.0 * PI * i / 120.0;
        const double a1 = 2.0 * PI * (i + 1) / 120.0;
        const Point a = WorldToScreenPoint({
            localCenter.x + shipOrbitRadius * std::cos(a0),
            localCenter.z + shipOrbitRadius * std::sin(a0)}, width, height);
        const Point b = WorldToScreenPoint({
            localCenter.x + shipOrbitRadius * std::cos(a1),
            localCenter.z + shipOrbitRadius * std::sin(a1)}, width, height);
        SDL_SetRenderDrawColor(renderer, 105, 220, 255, 135);
        SDL_RenderDrawLine(renderer, a.x, a.y, b.x, b.y);
    }

    // A docked ship inherits its planet's orbit around the Sun. Highlight that
    // larger path too; the long-lived world-space ship trail traces its motion.
    const int parentPlanet = DestinationParentPlanet(routePlanetIndex);
    if (parentPlanet >= 0 && parentPlanet < PLANET_COUNT) {
        const double solarRadius = planets[parentPlanet].orbitRadius;
        for (int i = 0; i < 144; ++i) {
            const double a0 = 2.0 * PI * i / 144.0;
            const double a1 = 2.0 * PI * (i + 1) / 144.0;
            const Point a = WorldToScreenPoint(
                {solarRadius * std::cos(a0), solarRadius * std::sin(a0)}, width, height);
            const Point b = WorldToScreenPoint(
                {solarRadius * std::cos(a1), solarRadius * std::sin(a1)}, width, height);
            SDL_SetRenderDrawColor(renderer, 75, 205, 255, 70);
            SDL_RenderDrawLine(renderer, a.x, a.y, b.x, b.y);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

WorldPoint3 ShipLocalToWorld3D(double localX, double verticalY, double localLong,
                                   double heading) {
    const WorldPoint point = RotateShipWorldPoint(
        localX, localLong, shipPosition, heading);
    return {point.x, verticalY, point.z};
}

void DrawSpaceship(SDL_Renderer* renderer, SDL_Texture* glowTexture,
                   const ObjModel& model, SDL_Texture* shipTexture,
                   int width, int height, double heading, double elapsedSeconds) {
    const ProjectedPoint shipProjected = ProjectWorldPrecise(
        shipPosition.x, shipPosition.z, cameraYaw, cameraPitch,
        width / 2, height / 2, currentZoom);
    if (!IsSafeScreenProjection(shipProjected)) return;
    const int centerX = static_cast<int>(std::lround(shipProjected.x));
    const int centerY = static_cast<int>(std::lround(shipProjected.y));
    const double perspective = PerspectiveFactor(shipProjected.depth);
    const int glowRadius = std::max(2, static_cast<int>(9.0 * currentZoom * perspective));

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    DrawTextureCentered(renderer, glowTexture, centerX, centerY, glowRadius);

    // The ship hull, wings, cockpit, cannon and rear nozzle are loaded from
    // mods/{custom,default}/models/ship.obj. Local -Z is the ship's nose.
    DrawObjModel(renderer, model, shipTexture,
        {shipPosition.x, 0.40, shipPosition.z}, 1.0, 0.0, heading, true,
        -shipPosition.x, 1.0, -shipPosition.z, false, width, height);

    // Animated exhaust remains a procedural effect, independent of the model.
    const double rear = 2.10;
    const double flicker = 0.5 + 0.5 * std::sin(elapsedSeconds * 23.0) *
                                      std::sin(elapsedSeconds * 8.3 + 0.7);
    const double flameLength = 2.5 + flicker * 1.9;
    const double sidePulse = 0.82 + 0.18 * std::sin(elapsedSeconds * 31.0);
    const Point flameOuter[3] = {
        World3ToScreenPoint(ShipLocalToWorld3D(-0.62, 0.18, rear + 0.05, heading), width, height),
        World3ToScreenPoint(ShipLocalToWorld3D( 0.62, 0.18, rear + 0.05, heading), width, height),
        World3ToScreenPoint(ShipLocalToWorld3D(0.0, 0.12, rear + flameLength, heading), width, height)
    };
    const Point flameInner[3] = {
        World3ToScreenPoint(ShipLocalToWorld3D(-0.30, 0.22, rear + 0.06, heading), width, height),
        World3ToScreenPoint(ShipLocalToWorld3D( 0.30, 0.22, rear + 0.06, heading), width, height),
        World3ToScreenPoint(ShipLocalToWorld3D(0.0, 0.12, rear + flameLength * 0.72, heading), width, height)
    };
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
    DrawTextureCentered(renderer, glowTexture, centerX, centerY,
        std::max(2, static_cast<int>((6.0 + flicker * 4.0) * currentZoom * perspective)));
    DrawFilledPolygon(renderer, flameOuter, 3,
        {255, static_cast<Uint8>(112 + 48 * flicker), 35, 215});
    DrawFilledPolygon(renderer, flameInner, 3,
        {255, static_cast<Uint8>(205 + 35 * sidePulse), 125, 235});
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

WorldPoint3 MeteorWorldPosition(const Meteor& meteor) {
    return {meteor.radius * std::cos(meteor.angle), meteor.height,
            meteor.radius * std::sin(meteor.angle)};
}

void DrawMeteor(SDL_Renderer* renderer, const Meteor& meteor, int width, int height) {
    const WorldPoint3 center = MeteorWorldPosition(meteor);
    Point polygon[6];
    const double shape[6] = {0.92, 0.70, 1.0, 0.76, 0.88, 0.65};
    for (int i = 0; i < 6; ++i) {
        const double angle = meteor.spin + 2.0 * PI * i / 6.0;
        const double size = meteor.size * shape[i];
        const WorldPoint3 vertex = {
            center.x + std::cos(angle) * size,
            center.y + std::sin(angle * 1.7) * size * 0.38,
            center.z + std::sin(angle) * size
        };
        polygon[i] = World3ToScreenPoint(vertex, width, height);
        if (polygon[i].x < -9000 || polygon[i].y < -9000) return;
    }
    DrawFilledPolygon(renderer, polygon, 6, {69, 76, 91, 255});
    SDL_SetRenderDrawColor(renderer, 123, 133, 151, 170);
    for (int i = 0; i < 3; ++i) {
        SDL_RenderDrawLine(renderer, polygon[i].x, polygon[i].y,
                           polygon[(i + 1) % 6].x, polygon[(i + 1) % 6].y);
    }
}


void DrawSaturnRingSegment(SDL_Renderer* renderer, int segment, int band,
                             int width, int height) {
    if (segment < 0 || segment >= 144 || band < 0 || band >= 3) return;
    const WorldPoint center = PlanetWorldPosition(5);
    const double ringBands[3][2] = {{20.0, 25.0}, {27.0, 32.0}, {34.0, 40.0}};
    const double a0 = 2.0 * PI * segment / 144.0;
    const double a1 = 2.0 * PI * (segment + 1) / 144.0;
    const double outer = ringBands[band][1];
    const double inner = ringBands[band][0];
    const WorldPoint3 outerA = {center.x + std::cos(a0) * outer,
        1.2 + std::sin(a0) * outer * 0.045, center.z + std::sin(a0) * outer};
    const WorldPoint3 outerB = {center.x + std::cos(a1) * outer,
        1.2 + std::sin(a1) * outer * 0.045, center.z + std::sin(a1) * outer};
    const WorldPoint3 innerA = {center.x + std::cos(a0) * inner,
        1.2 + std::sin(a0) * inner * 0.045, center.z + std::sin(a0) * inner};
    const WorldPoint3 innerB = {center.x + std::cos(a1) * inner,
        1.2 + std::sin(a1) * inner * 0.045, center.z + std::sin(a1) * inner};
    const Point a = World3ToScreenPoint(outerA, width, height);
    const Point b = World3ToScreenPoint(outerB, width, height);
    const Point c = World3ToScreenPoint(innerA, width, height);
    const Point d = World3ToScreenPoint(innerB, width, height);

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, band == 1 ? 218 : 187,
        band == 1 ? 194 : 158, band == 1 ? 145 : 111,
        static_cast<Uint8>(band == 1 ? 175 : 125));
    SDL_RenderDrawLine(renderer, a.x, a.y, b.x, b.y);
    SDL_SetRenderDrawColor(renderer, 91, 77, 64,
        static_cast<Uint8>((band == 1 ? 175 : 125) * 0.65));
    SDL_RenderDrawLine(renderer, c.x, c.y, d.x, d.y);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

void DrawSaturnRings(SDL_Renderer* renderer, int width, int height) {
    const WorldPoint center = PlanetWorldPosition(5);
    const double ringBands[3][2] = {{20.0, 25.0}, {27.0, 32.0}, {34.0, 40.0}};
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    for (int band = 0; band < 3; ++band) {
        const Uint8 alpha = static_cast<Uint8>(band == 1 ? 175 : 125);
        SDL_SetRenderDrawColor(renderer,
            band == 1 ? 218 : 187, band == 1 ? 194 : 158,
            band == 1 ? 145 : 111, alpha);
        for (int i = 0; i < 144; ++i) {
            const double a0 = 2.0 * PI * i / 144.0;
            const double a1 = 2.0 * PI * (i + 1) / 144.0;
            const WorldPoint3 p0 = {center.x + std::cos(a0) * ringBands[band][1],
                1.2 + std::sin(a0) * ringBands[band][1] * 0.045,
                center.z + std::sin(a0) * ringBands[band][1]};
            const WorldPoint3 p1 = {center.x + std::cos(a1) * ringBands[band][1],
                1.2 + std::sin(a1) * ringBands[band][1] * 0.045,
                center.z + std::sin(a1) * ringBands[band][1]};
            const Point a = World3ToScreenPoint(p0, width, height);
            const Point b = World3ToScreenPoint(p1, width, height);
            SDL_RenderDrawLine(renderer, a.x, a.y, b.x, b.y);
        }
        SDL_SetRenderDrawColor(renderer, 91, 77, 64, static_cast<Uint8>(alpha * 0.65));
        for (int i = 0; i < 144; ++i) {
            const double a0 = 2.0 * PI * i / 144.0;
            const double a1 = 2.0 * PI * (i + 1) / 144.0;
            const Point a = World3ToScreenPoint({center.x + std::cos(a0) * ringBands[band][0],
                1.2 + std::sin(a0) * ringBands[band][0] * 0.045,
                center.z + std::sin(a0) * ringBands[band][0]}, width, height);
            const Point b = World3ToScreenPoint({center.x + std::cos(a1) * ringBands[band][0],
                1.2 + std::sin(a1) * ringBands[band][0] * 0.045,
                center.z + std::sin(a1) * ringBands[band][0]}, width, height);
            SDL_RenderDrawLine(renderer, a.x, a.y, b.x, b.y);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

void DrawEnemyShip(SDL_Renderer* renderer, const EnemyShip& enemy,
                   const ObjModel& model, SDL_Texture* texture,
                   int width, int height) {
    if (!enemy.active) return;
    const double zoomScale = std::max(2.4, 1.8 / std::max(0.3, currentZoom));
    DrawObjModel(renderer, model, texture,
        {enemy.position.x, 0.28, enemy.position.z}, zoomScale, 0.0,
        enemy.heading, true, -enemy.position.x, 0.9, -enemy.position.z,
        false, width, height);
}

void DrawLaserProjectiles(SDL_Renderer* renderer,
                          const std::vector<Projectile>& playerProjectiles,
                          const std::vector<Projectile>& enemyProjectiles,
                          int width, int height) {
    const auto drawOne = [renderer, width, height](const Projectile& projectile) {
        const double speed = std::sqrt(projectile.velocity.x * projectile.velocity.x +
                                       projectile.velocity.z * projectile.velocity.z);
        if (speed < 1e-6) return;
        const double dirX = projectile.velocity.x / speed;
        const double dirZ = projectile.velocity.z / speed;
        const double boltLength = 10.5;
        const WorldPoint tailWorld = {projectile.position.x - dirX * boltLength,
                                      projectile.position.z - dirZ * boltLength};
        const Point head = WorldToScreenPoint(projectile.position, width, height);
        const Point tail = WorldToScreenPoint(tailWorld, width, height);
        const double dx = static_cast<double>(head.x - tail.x);
        const double dy = static_cast<double>(head.y - tail.y);
        const double screenLength = std::max(1.0, std::sqrt(dx * dx + dy * dy));
        const double nx = -dy / screenLength;
        const double ny = dx / screenLength;
        const Uint8 fade = static_cast<Uint8>(255.0 * Clamp01(projectile.life / projectile.maxLife));
        const SDL_Color color = projectile.color;

        // Outer additive halo followed by a narrow hot core. Both quads are
        // aligned to the projected velocity, so they remain laser-like at any
        // camera yaw/zoom instead of appearing as round glowing particles.
        SDL_Vertex vertices[12];
        const auto setVertex = [](SDL_Vertex& v, double x, double y, SDL_Color c) {
            v.position.x = static_cast<float>(x);
            v.position.y = static_cast<float>(y);
            v.color = c;
            v.tex_coord.x = 0.0f;
            v.tex_coord.y = 0.0f;
        };
        const auto quad = [&](int offset, double halfWidth, SDL_Color c0, SDL_Color c1) {
            const double ax = tail.x + nx * halfWidth;
            const double ay = tail.y + ny * halfWidth;
            const double bx = head.x + nx * halfWidth;
            const double by = head.y + ny * halfWidth;
            const double cx = head.x - nx * halfWidth;
            const double cy = head.y - ny * halfWidth;
            const double ex = tail.x - nx * halfWidth;
            const double ey = tail.y - ny * halfWidth;
            setVertex(vertices[offset + 0], ax, ay, c0);
            setVertex(vertices[offset + 1], bx, by, c1);
            setVertex(vertices[offset + 2], cx, cy, c1);
            setVertex(vertices[offset + 3], ax, ay, c0);
            setVertex(vertices[offset + 4], cx, cy, c1);
            setVertex(vertices[offset + 5], ex, ey, c0);
        };
        SDL_Color halo = color;
        halo.a = static_cast<Uint8>(70 * fade / 255);
        SDL_Color core = color;
        core.a = fade;
        SDL_Color hot = {245, 252, 255, fade};
        quad(0, 2.86 * std::max(0.5, currentZoom), halo, core);
        quad(6, 0.78 * std::max(0.5, currentZoom), core, hot);
        SDL_RenderGeometry(renderer, nullptr, vertices, 12, nullptr, 0);
    };

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
    for (const Projectile& projectile : playerProjectiles) drawOne(projectile);
    for (const Projectile& projectile : enemyProjectiles) drawOne(projectile);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}



void DrawGuidedMissiles(SDL_Renderer* renderer,
                        const std::vector<GuidedMissile>& missiles,
                        int width, int height) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
    for (const GuidedMissile& missile : missiles) {
        const SDL_Color exhaust = missile.variant == MissileVariant::Kr1E
            ? SDL_Color{255, 128, 67, 235}
            : SDL_Color{255, 207, 100, 235};
        for (std::size_t i = 1; i < missile.trail.size(); ++i) {
            const Point a = WorldToScreenPoint(missile.trail[i - 1], width, height);
            const Point b = WorldToScreenPoint(missile.trail[i], width, height);
            const double fade = static_cast<double>(i) /
                                static_cast<double>(missile.trail.size());
            SDL_SetRenderDrawColor(renderer, exhaust.r, exhaust.g, exhaust.b,
                static_cast<Uint8>(85.0 + fade * 145.0));
            SDL_RenderDrawLine(renderer, a.x, a.y, b.x, b.y);
            SDL_RenderDrawLine(renderer, a.x + 1, a.y, b.x + 1, b.y);
        }
        const Point head = WorldToScreenPoint(missile.position, width, height);
        const WorldPoint tailWorld = {
            missile.position.x - std::cos(missile.heading) * 8.0,
            missile.position.z - std::sin(missile.heading) * 8.0
        };
        const Point tail = WorldToScreenPoint(tailWorld, width, height);
        SDL_SetRenderDrawColor(renderer, exhaust.r, exhaust.g, exhaust.b, 230);
        SDL_RenderDrawLine(renderer, tail.x, tail.y, head.x, head.y);
        DrawFilledCircle(renderer, head.x, head.y,
            std::max(2, static_cast<int>(2.6 * std::max(0.7, currentZoom))),
            {255, 246, 220, 250});
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

void DrawActiveRadarWorld(SDL_Renderer* renderer, int width, int height) {
    if (!radarActive) return;
    const double range = std::max(1100.0, enemyAutoLockRange * 5.5);
    const double halfCone = PI / 3.0;
    const double startAngle = shipHeading - halfCone;
    const double endAngle = shipHeading + halfCone;
    const Point origin = WorldToScreenPoint(shipPosition, width, height);
    const WorldPoint firstEdge = {
        shipPosition.x + std::cos(startAngle) * range,
        shipPosition.z + std::sin(startAngle) * range
    };
    const WorldPoint lastEdge = {
        shipPosition.x + std::cos(endAngle) * range,
        shipPosition.z + std::sin(endAngle) * range
    };
    const Point first = WorldToScreenPoint(firstEdge, width, height);
    const Point last = WorldToScreenPoint(lastEdge, width, height);

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 44, 211, 158, 54);
    SDL_RenderDrawLine(renderer, origin.x, origin.y, first.x, first.y);
    SDL_RenderDrawLine(renderer, origin.x, origin.y, last.x, last.y);
    Point previous = first;
    for (int i = 1; i <= 54; ++i) {
        const double angle = startAngle + (endAngle - startAngle) *
            static_cast<double>(i) / 54.0;
        const Point next = WorldToScreenPoint({
            shipPosition.x + std::cos(angle) * range,
            shipPosition.z + std::sin(angle) * range
        }, width, height);
        SDL_SetRenderDrawColor(renderer, 44, 211, 158, 40);
        SDL_RenderDrawLine(renderer, previous.x, previous.y, next.x, next.y);
        previous = next;
    }

    const double sweep = shipHeading + radarSweepAngle;
    const Point sweepPoint = WorldToScreenPoint({
        shipPosition.x + std::cos(sweep) * range,
        shipPosition.z + std::sin(sweep) * range
    }, width, height);
    SDL_SetRenderDrawColor(renderer, 81, 255, 190, 190);
    SDL_RenderDrawLine(renderer, origin.x, origin.y, sweepPoint.x, sweepPoint.y);

    if (radarLockedType != RadarTargetType::None) {
        const WorldPoint target = RadarLockedTargetPosition();
        const Point center = WorldToScreenPoint(target, width, height);
        const SDL_Color lockColor = radarLockedType == RadarTargetType::EnemyShip
            ? SDL_Color{88, 255, 157, 245}
            : SDL_Color{255, 190, 76, 245};
        const auto drawDiamond = [&](int radius, Uint8 alpha) {
            const Point diamond[4] = {
                {center.x, center.y - radius}, {center.x + radius, center.y},
                {center.x, center.y + radius}, {center.x - radius, center.y}
            };
            SDL_SetRenderDrawColor(renderer, lockColor.r, lockColor.g,
                                   lockColor.b, alpha);
            for (int i = 0; i < 4; ++i)
                SDL_RenderDrawLine(renderer, diamond[i].x, diamond[i].y,
                                   diamond[(i + 1) % 4].x,
                                   diamond[(i + 1) % 4].y);
        };
        // Additive halo layers make the lock read clearly against bright bodies.
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
        drawDiamond(20, 42);
        drawDiamond(16, 92);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        drawDiamond(13, 245);
        SDL_RenderDrawLine(renderer, center.x - 19, center.y,
                           center.x - 11, center.y);
        SDL_RenderDrawLine(renderer, center.x + 11, center.y,
                           center.x + 19, center.y);
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}



void DrawRadarSectorScope(SDL_Renderer* renderer, int width, int height) {
    if (!radarActive || width < 180 || height < 180) return;
    const int radius = std::max(64, std::min(105, height / 5));
    const int centerX = radius + 26;
    const int apexY = std::min(height - 76,
        std::max(radius + 48, static_cast<int>(height * 0.76)));
    const double maxRange = std::max(1100.0, enemyAutoLockRange * 5.5);
    const int segments = 64;
    const double halfAngle = PI / 3.0;

    const auto scopePoint = [=](double angle, double distance) {
        const double normalized = std::max(0.0, std::min(1.0, distance / maxRange));
        return Point{
            centerX + static_cast<int>(std::lround(std::sin(angle) * radius * normalized)),
            apexY - static_cast<int>(std::lround(std::cos(angle) * radius * normalized))
        };
    };
    const auto worldToScope = [&](const WorldPoint& world, Point& out,
                                  double& distance, double& relativeAngle) {
        const double dx = world.x - shipPosition.x;
        const double dz = world.z - shipPosition.z;
        distance = std::sqrt(dx * dx + dz * dz);
        const double bearing = std::atan2(dz, dx);
        relativeAngle = std::atan2(std::sin(bearing - shipHeading),
                                   std::cos(bearing - shipHeading));
        if (distance > maxRange || std::abs(relativeAngle) > halfAngle) return false;
        out = scopePoint(relativeAngle, distance);
        return true;
    };

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    // A softly filled 120-degree sector, with the ship at the lower apex.
    std::vector<SDL_Vertex> fan;
    fan.reserve(static_cast<std::size_t>(segments * 3));
    const SDL_Color apexColor = {48, 220, 128, 48};
    const SDL_Color arcColor = {34, 206, 118, 22};
    const Point apex = {centerX, apexY};
    for (int i = 0; i < segments; ++i) {
        const double a0 = -halfAngle + (2.0 * halfAngle * i) / segments;
        const double a1 = -halfAngle + (2.0 * halfAngle * (i + 1)) / segments;
        const Point p0 = scopePoint(a0, maxRange);
        const Point p1 = scopePoint(a1, maxRange);
        SDL_Vertex v0{}, v1{}, v2{};
        v0.position = {static_cast<float>(apex.x), static_cast<float>(apex.y)};
        v1.position = {static_cast<float>(p0.x), static_cast<float>(p0.y)};
        v2.position = {static_cast<float>(p1.x), static_cast<float>(p1.y)};
        v0.color = apexColor;
        v1.color = arcColor;
        v2.color = arcColor;
        v0.tex_coord = v1.tex_coord = v2.tex_coord = {0.0f, 0.0f};
        fan.push_back(v0); fan.push_back(v1); fan.push_back(v2);
    }
    SDL_RenderGeometry(renderer, nullptr, fan.data(),
                       static_cast<int>(fan.size()), nullptr, 0);

    // Faint range arcs and strong outer sector boundary.
    for (int ring = 1; ring <= 3; ++ring) {
        const double scale = ring / 3.0;
        const Uint8 alpha = ring == 3 ? 150 : 62;
        SDL_SetRenderDrawColor(renderer, 67, 219, 139, alpha);
        Point previous = scopePoint(-halfAngle, maxRange * scale);
        for (int i = 1; i <= segments; ++i) {
            const double angle = -halfAngle +
                (2.0 * halfAngle * i) / segments;
            const Point next = scopePoint(angle, maxRange * scale);
            SDL_RenderDrawLine(renderer, previous.x, previous.y, next.x, next.y);
            previous = next;
        }
    }
    SDL_SetRenderDrawColor(renderer, 84, 242, 153, 160);
    const Point leftEdge = scopePoint(-halfAngle, maxRange);
    const Point rightEdge = scopePoint(halfAngle, maxRange);
    SDL_RenderDrawLine(renderer, apex.x, apex.y, leftEdge.x, leftEdge.y);
    SDL_RenderDrawLine(renderer, apex.x, apex.y, rightEdge.x, rightEdge.y);
    SDL_SetRenderDrawColor(renderer, 126, 255, 177, 150);
    SDL_RenderDrawLine(renderer, centerX - 5, apexY, centerX + 5, apexY);

    // The predicted missile trajectory is deliberately drawn beneath contact
    // blips and lock brackets so the endpoint remains readable.
    if (radarMissilePreviewPath.size() > 1) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
        for (std::size_t i = 1; i < radarMissilePreviewPath.size(); ++i) {
            Point a{}, b{};
            double da = 0.0, aa = 0.0, db = 0.0, ab = 0.0;
            const bool visibleA = worldToScope(radarMissilePreviewPath[i - 1],
                                                a, da, aa);
            const bool visibleB = worldToScope(radarMissilePreviewPath[i],
                                                b, db, ab);
            if (!visibleA || !visibleB) continue;
            SDL_SetRenderDrawColor(renderer, 86, 255, 157, 210);
            SDL_RenderDrawLine(renderer, a.x, a.y, b.x, b.y);
            SDL_SetRenderDrawColor(renderer, 162, 255, 195, 90);
            SDL_RenderDrawLine(renderer, a.x + 1, a.y, b.x + 1, b.y);
        }
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    }

    // Detected contacts inside the forward scan sector.
    const auto drawContact = [&](const WorldPoint& position, bool locked) {
        Point p{};
        double distance = 0.0, angle = 0.0;
        if (!worldToScope(position, p, distance, angle)) return;
        if (!locked) {
            DrawFilledCircle(renderer, p.x, p.y, 3, {105, 245, 157, 230});
            DrawFilledCircle(renderer, p.x, p.y, 6, {70, 235, 130, 58});
            return;
        }
        const int size = 8;
        const Point diamond[4] = {
            {p.x, p.y - size}, {p.x + size, p.y},
            {p.x, p.y + size}, {p.x - size, p.y}
        };
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
        SDL_SetRenderDrawColor(renderer, 113, 255, 165, 90);
        for (int i = 0; i < 4; ++i)
            SDL_RenderDrawLine(renderer, diamond[i].x, diamond[i].y,
                diamond[(i + 1) % 4].x, diamond[(i + 1) % 4].y);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        const int outer = 11;
        SDL_SetRenderDrawColor(renderer, 116, 255, 165, 230);
        SDL_Rect box = {p.x - outer, p.y - outer, outer * 2, outer * 2};
        SDL_RenderDrawRect(renderer, &box);
        SDL_SetRenderDrawColor(renderer, 179, 255, 203, 255);
        for (int i = 0; i < 4; ++i)
            SDL_RenderDrawLine(renderer, diamond[i].x, diamond[i].y,
                diamond[(i + 1) % 4].x, diamond[(i + 1) % 4].y);
    };

    const bool enemyLockIndexValid = radarLockedType == RadarTargetType::EnemyShip &&
        radarLockedIndex >= 0 &&
        radarLockedIndex < static_cast<int>(enemyShips.size());
    for (const EnemyShip& enemy : enemyShips)
        if (enemy.active)
            drawContact(enemy.position,
                enemyLockIndexValid &&
                &enemy == &enemyShips[static_cast<std::size_t>(radarLockedIndex)]);
    for (int i = 0; i < activeMoonCount; ++i)
        drawContact(MoonWorldPosition(i),
            radarLockedType == RadarTargetType::Moon && radarLockedIndex == i);

    // Sweep beam glows softly while keeping the scope free of textual clutter.
    const double sweepAngle = std::max(-halfAngle,
        std::min(halfAngle, radarSweepAngle));
    const Point sweepEnd = scopePoint(sweepAngle, maxRange);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
    SDL_SetRenderDrawColor(renderer, 73, 255, 148, 48);
    SDL_RenderDrawLine(renderer, centerX - 1, apexY, sweepEnd.x - 1, sweepEnd.y);
    SDL_RenderDrawLine(renderer, centerX + 1, apexY, sweepEnd.x + 1, sweepEnd.y);
    SDL_SetRenderDrawColor(renderer, 143, 255, 186, 210);
    SDL_RenderDrawLine(renderer, centerX, apexY, sweepEnd.x, sweepEnd.y);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

void DrawWorldArrivalEffects(SDL_Renderer* renderer,
                             const std::vector<ArrivalEffect>& effects,
                             int width, int height) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    for (const ArrivalEffect& effect : effects) {
        const double progress = 1.0 - Clamp01(effect.life / effect.maxLife);
        const double expansion = effect.seismic ? 68.0 : 42.0;
        const double radius = effect.baseRadius + progress * expansion;
        const Uint8 alpha = static_cast<Uint8>(220.0 * (1.0 - progress));
        const SDL_Color ringColor = effect.seismic
            ? SDL_Color{255, 190, 94, alpha}
            : (effect.fiery ? SDL_Color{255, 112, 58, alpha}
                            : SDL_Color{112, 222, 255, alpha});
        const int rings = effect.seismic ? 3 : (effect.fiery ? 2 : 1);
        for (int ring = 0; ring < rings; ++ring) {
            const double ringRadius = radius * (1.0 - ring * 0.13);
            const Uint8 ringAlpha = static_cast<Uint8>(
                alpha * (1.0 - ring * 0.22));
            SDL_SetRenderDrawColor(renderer, ringColor.r, ringColor.g,
                                   ringColor.b, ringAlpha);
            for (int i = 0; i < 72; ++i) {
                const double a0 = 2.0 * PI * i / 72.0;
                const double a1 = 2.0 * PI * (i + 1) / 72.0;
                const Point a = WorldToScreenPoint(
                    {effect.x + std::cos(a0) * ringRadius,
                     effect.z + std::sin(a0) * ringRadius}, width, height);
                const Point b = WorldToScreenPoint(
                    {effect.x + std::cos(a1) * ringRadius,
                     effect.z + std::sin(a1) * ringRadius}, width, height);
                SDL_RenderDrawLine(renderer, a.x, a.y, b.x, b.y);
            }
        }
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

void DrawWorldParticles(SDL_Renderer* renderer, const std::vector<Particle>& particles,
                        int width, int height) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    for (const Particle& particle : particles) {
        const double fade = Clamp01(particle.life / particle.maxLife);
        SDL_Color color = particle.color;
        color.a = static_cast<Uint8>(255.0 * fade);
        const Point position = WorldToScreenPoint({particle.x, particle.z}, width, height);
        DrawFilledCircle(renderer, position.x, position.y,
            std::max(1, static_cast<int>(particle.size * (0.55 + fade * 0.45) * currentZoom)),
            color);
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}


} // namespace solar
