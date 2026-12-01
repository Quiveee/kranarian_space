#include "solar_system/diagnostics.h"
#include "solar_system/system_generator.h"
#include "solar_system/state.h"
#include <cmath>
#include <fstream>
#include <string>

namespace solar {
namespace {
bool Finite(double value) { return std::isfinite(value); }
std::string DiagnosticsPath() {
    char* directory = SDL_GetPrefPath("PortableSolarSystem", "SolarSystem");
    if (directory == nullptr) return "solar_system_diagnostics.log";
    const std::string path = std::string(directory) + "diagnostics.log";
    SDL_free(directory);
    return path;
}
}

bool RunRuntimeDiagnostics(std::string& report) {
    int errors = 0;
    const auto check = [&errors](bool valid) { if (!valid) ++errors; };
    check(Finite(shipPosition.x) && Finite(shipPosition.z));
    check(Finite(shipTarget.x) && Finite(shipTarget.z));
    check(Finite(shipHeading) && Finite(cameraYaw) && Finite(cameraPitch));
    check(Finite(currentZoom) && currentZoom >= 0.1 && currentZoom <= 8.0);
    check(Finite(shipBoostTime) && shipBoostTime >= 0.0 && shipBoostTime <= SHIP_BOOST_DURATION);
    check(Finite(shipBoostCooldown) && shipBoostCooldown >= 0.0 && shipBoostCooldown <= SHIP_BOOST_COOLDOWN);
    check(shipHealth >= 0 && shipHealth <= 3);
    check(enemyShips.size() == static_cast<std::size_t>(ENEMY_COUNT));
    check(routeWaypoints.size() <= 8192);
    check(shipTrail.size() <= 3000);
    check(collisionParticles.size() <= 12000);
    check(playerProjectiles.size() <= 512);
    check(enemyProjectiles.size() <= 512);
    for (int i = 0; i < activePlanetCount; ++i)
        check(Finite(planets[i].angle) && Finite(planets[i].rotationAngle));
    for (int i = 0; i < activeMoonCount; ++i)
        check(Finite(moons[i].angle) && Finite(moons[i].rotationAngle));
    for (const EnemyShip& enemy : enemyShips)
        if (enemy.active) check(Finite(enemy.position.x) && Finite(enemy.position.z) && Finite(enemy.heading));
    for (const Projectile& projectile : playerProjectiles)
        check(Finite(projectile.position.x) && Finite(projectile.position.z) &&
              Finite(projectile.velocity.x) && Finite(projectile.velocity.z) &&
              Finite(projectile.life) && projectile.life <= LASER_PROJECTILE_LIFETIME);
    for (const Projectile& projectile : enemyProjectiles)
        check(Finite(projectile.position.x) && Finite(projectile.position.z) &&
              Finite(projectile.velocity.x) && Finite(projectile.velocity.z) &&
              Finite(projectile.life) && projectile.life <= LASER_PROJECTILE_LIFETIME);

    report = errors == 0
        ? "Runtime check passed: core state is valid"
        : "Runtime check found " + std::to_string(errors) + " invariant issue(s)";
    std::ofstream log(DiagnosticsPath().c_str(), std::ios::out | std::ios::app);
    if (log) log << report << '\n';
    return errors == 0;
}
} // namespace solar
