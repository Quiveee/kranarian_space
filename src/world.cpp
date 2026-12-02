#include "solar_system/world.h"
#include <algorithm>
#include <cmath>
#include <string>
#include "solar_system/system_generator.h"
#include "settings.h"

namespace solar {

std::string DestinationName(int destinationIndex) {
    if (destinationIndex == -1) {
        if (currentSystem.classic) return "Sun";
        return currentSystem.binary ? currentSystem.name + " A/B" : currentSystem.name;
    }
    if (destinationIndex >= 0 && destinationIndex < activePlanetCount) return planets[destinationIndex].name;
    if (IsMoonDestination(destinationIndex)) {
        const int moonIndex = MoonIndexFromDestination(destinationIndex);
        if (moonIndex < activeMoonCount) return moons[moonIndex].name;
    }
    return "Unknown";
}

double PerspectiveFactor(double depth) {
    // Pinhole camera: zoom changes camera distance, not object shape.
    const double safeZoom = std::max(0.05, std::min(8.0, currentZoom));
    const double perspectiveScale = safeZoom * advancedSettings.perspectiveDepthMultiplier;
    const double denominator = 1.0 - depth * perspectiveScale / 4000.0;
    if (denominator <= 0.08) return 0.0;
    return 1.0 / denominator;
}

ProjectedPoint ProjectWorld3DPrecise(const WorldPoint3& world,
                                    double yaw, double pitch,
                                    int centerX, int centerY, double scale) {
    const double x = world.x - focusOffsetX;
    const double y = world.y - focusOffsetY;
    const double z = world.z - focusOffsetZ;

    // View matrix: translate to the camera focus and rotate into camera space.
    const double cosYaw = std::cos(yaw), sinYaw = std::sin(yaw);
    const double cosPitch = std::cos(pitch), sinPitch = std::sin(pitch);
    const double cameraX = x * cosYaw - z * sinYaw;
    const double yawDepth = x * sinYaw + z * cosYaw;
    const double cameraY = y * cosPitch - yawDepth * sinPitch;
    const double cameraDepth = y * sinPitch + yawDepth * cosPitch;

    ProjectedPoint result;
    result.depth = cameraDepth;
    const double safeScale = std::max(0.05, std::min(8.0, scale));
    const double perspectiveScale = safeScale * advancedSettings.perspectiveDepthMultiplier;
    const double denominator = 1.0 - cameraDepth * perspectiveScale / 4000.0;
    if (denominator <= 0.08) {
        result.x = std::numeric_limits<double>::quiet_NaN();
        result.y = std::numeric_limits<double>::quiet_NaN();
        return result;
    }
    const double perspective = 1.0 / denominator;
    result.x = centerX + cameraX * scale * perspective;
    result.y = centerY + cameraY * scale * perspective;
    return result;
}

ProjectedPoint ProjectWorldPrecise(double worldX, double worldZ,
                                   double yaw, double pitch,
                                   int centerX, int centerY, double scale) {
    return ProjectWorld3DPrecise({worldX, 0.0, worldZ}, yaw, pitch,
                                 centerX, centerY, scale);
}

Point Project3D(double x, double y, double z, double yaw, double pitch,
                int centerX, int centerY, double scale, double& outDepth) {
    // The original scene uses the X/Z orbital plane. Keep this wrapper for
    // orbit and body drawing while the ship uses the same world projection.
    const double savedFocusY = focusOffsetY;
    focusOffsetY = focusOffsetY - y;
    const ProjectedPoint projected = ProjectWorldPrecise(
        x, z, yaw, pitch, centerX, centerY, scale);
    focusOffsetY = savedFocusY;
    outDepth = projected.depth;
    if (!std::isfinite(projected.x) || !std::isfinite(projected.y))
        return {-10000, -10000};
    return {static_cast<int>(projected.x), static_cast<int>(projected.y)};
}

WorldPoint ScreenToWorldPlane(int screenX, int screenY,
                              int width, int height, double scale) {
    if (width <= 0 || height <= 0) return shipPosition;

    const double dx = static_cast<double>(screenX) - width * 0.5;
    const double dy = static_cast<double>(screenY) - height * 0.5;
    const double safeScale = std::max(0.05, std::min(8.0, scale));
    const double depthMultiplier = std::max(0.5,
        std::min(2.5, advancedSettings.perspectiveDepthMultiplier));
    const double perspectiveScale = safeScale * depthMultiplier;
    const double perspectiveK = perspectiveScale / 4000.0;
    const double sinPitch = std::sin(cameraPitch);
    const double cosPitch = std::cos(cameraPitch);
    const double sinYaw = std::sin(cameraYaw);
    const double cosYaw = std::cos(cameraYaw);

    // Invert the exact Y=0 plane projection analytically. The previous Newton
    // iteration could step across the perspective near plane, where
    // PerspectiveFactor() returns zero, and then divide by zero while solving X.
    const double numerator = -safeScale * focusOffsetY * cosPitch -
        dy * (1.0 + perspectiveK * focusOffsetY * sinPitch);
    const double denominator = safeScale * sinPitch -
        dy * perspectiveK * cosPitch;

    const double shipRelX = shipPosition.x - focusOffsetX;
    const double shipRelZ = shipPosition.z - focusOffsetZ;
    const double shipCameraZ = shipRelX * sinYaw + shipRelZ * cosYaw;
    double cameraZ;
    if (std::abs(denominator) > 1e-8) {
        cameraZ = numerator / denominator;
    } else {
        // The view ray is almost parallel to the plane. Choose a bounded point
        // on the same side as the requested screen half instead of amplifying
        // numerical noise into an enormous, sign-flipped world coordinate.
        cameraZ = shipCameraZ + (dy >= 0.0 ? 220.0 : -220.0);
    }
    if (!std::isfinite(cameraZ))
        cameraZ = shipCameraZ + (dy >= 0.0 ? 220.0 : -220.0);

    // Keep the intersection in front of the near-plane cutoff used by
    // ProjectWorld3DPrecise/PerspectiveFactor, with a little numeric headroom.
    const double maximumCameraDepth = (1.0 - 0.10) * 4000.0 / perspectiveScale;
    const double maximumCameraZ = std::min(1800.0,
        (maximumCameraDepth + focusOffsetY * sinPitch) / cosPitch);
    cameraZ = std::max(-1800.0, std::min(maximumCameraZ, cameraZ));

    // In the rear chase view, the lower half of the screen represents ground
    // behind the ship. Preserve that branch even if a very low camera pitch
    // makes the analytic intersection nearly parallel to the plane.
    if (cameraFollowShip && screenY >= height / 2) {
        cameraZ = std::max(cameraZ, shipCameraZ + 4.0);
        cameraZ = std::min(cameraZ, maximumCameraZ);
    }

    const double depth = -focusOffsetY * sinPitch + cameraZ * cosPitch;
    const double perspectiveDenominator = 1.0 - depth * perspectiveK;
    const double perspective = 1.0 / std::max(0.10, perspectiveDenominator);
    const double cameraX = dx / (safeScale * perspective);

    // Inverse yaw rotation: camera=(x*cos-z*sin, x*sin+z*cos).
    const double worldRelativeX = cameraX * cosYaw + cameraZ * sinYaw;
    const double worldRelativeZ = -cameraX * sinYaw + cameraZ * cosYaw;
    return {
        std::max(-1100.0, std::min(1100.0, worldRelativeX + focusOffsetX)),
        std::max(-1100.0, std::min(1100.0, worldRelativeZ + focusOffsetZ))
    };
}
WorldPoint PlanetWorldPosition(int index) {
    return {planets[index].orbitRadius * std::cos(planets[index].angle),
            planets[index].orbitRadius * std::sin(planets[index].angle)};
}

WorldPoint MoonWorldPosition(int index) {
    const Moon& moon = moons[index];
    const WorldPoint parent = PlanetWorldPosition(moon.parentPlanet);
    return {parent.x + moon.orbitRadius * std::cos(moon.angle),
            parent.z + moon.orbitRadius * std::sin(moon.angle)};
}

bool IsMoonDestination(int destinationIndex) {
    return destinationIndex >= PLANET_COUNT &&
           destinationIndex < PLANET_COUNT + MOON_COUNT;
}

int MoonIndexFromDestination(int destinationIndex) {
    return destinationIndex - PLANET_COUNT;
}

int DestinationParentPlanet(int destinationIndex) {
    if (destinationIndex >= 0 && destinationIndex < PLANET_COUNT) return destinationIndex;
    if (IsMoonDestination(destinationIndex)) return moons[MoonIndexFromDestination(destinationIndex)].parentPlanet;
    return -1;
}

WorldPoint DestinationOrbitCenter(int destinationIndex) {
    if (IsMoonDestination(destinationIndex)) {
        const int moonIndex = MoonIndexFromDestination(destinationIndex);
        return PlanetWorldPosition(moons[moonIndex].parentPlanet);
    }
    return DestinationWorldPosition(destinationIndex);
}

WorldPoint RotateShipWorldPoint(double localX, double localY,
                                const WorldPoint& center, double heading) {
    // The ship's nose is local -Y. Map that axis to the actual direction
    // (cos(heading), sin(heading)) in the solar-system X/Z plane.
    WorldPoint result;
    result.x = center.x - localX * std::sin(heading) - localY * std::cos(heading);
    result.z = center.z + localX * std::cos(heading) - localY * std::sin(heading);
    return result;
}


} // namespace solar
