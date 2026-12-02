#include "solar_system/combat.h"
#include "settings.h"
#include "solar_system/effects.h"
#include "solar_system/audio.h"
#include "solar_system/world.h"
#include "solar_system/system_generator.h"
#include "solar_system/upgrades.h"
#include <algorithm>
#include <cmath>

namespace solar {
namespace {
std::uint32_t enemyRandomState = 0xE11ECAFEu;
double Random01() {
    enemyRandomState = enemyRandomState * 1664525u + 1013904223u;
    return static_cast<double>(enemyRandomState & 0x00FFFFFFu) / 16777215.0;
}

void ScheduleEnemyRespawn(EnemyShip& enemy) {
    const int enemyIndex = enemyShips.empty() ? -1 :
        static_cast<int>(&enemy - enemyShips.data());
    enemy.active = false;
    enemy.respawnTimer = 15.0 + Random01() * 15.0;
    if (lockedEnemyIndex == enemyIndex) lockedEnemyIndex = -1;
}

void SpawnEnemy(EnemyShip& enemy) {
    const double angle = Random01() * 2.0 * PI;
    const double baseRadius = currentSystem.patrolRadius > 0.0
        ? currentSystem.patrolRadius
        : 790.0;
    const double radius = baseRadius + Random01() * 90.0;
    enemy.position = {std::cos(angle) * radius, std::sin(angle) * radius};
    enemy.patrolRadius = radius;
    enemy.orbitDirection = Random01() > 0.5 ? 1.0 : -1.0;
    enemy.heading = angle + enemy.orbitDirection * PI * 0.5;
    enemy.speed = 72.0 + Random01() * 22.0;
    enemy.radius = 3.2;
    enemy.active = true;
    enemy.wobble = Random01() * 2.0 * PI;
    enemy.hullIntegrity = 3.0;
    enemy.planetImpactIntegrity = ENEMY_PLANET_IMPACT_HP;
    enemy.respawnTimer = 0.0;
    enemy.planetHitCooldown = 0.0;
    enemy.shipContactCooldown = 0.0;
    enemy.weaponCooldown = 1.0 + Random01() * 1.5;
    enemy.hasDetectedPlayer = false;
    enemy.lastScreenPos = {0, 0};
    enemy.lastScreenRadius = 4;
}
} // namespace

void InitializeEnemyShips() {
    enemyShips.clear();
    enemyShips.resize(ENEMY_COUNT);
    enemyRandomState = static_cast<std::uint32_t>(SDL_GetPerformanceCounter()) ^ 0xE11ECAFEu;
    for (EnemyShip& enemy : enemyShips) SpawnEnemy(enemy);
    lockedEnemyIndex = -1;
}

void SelectEnemyTarget(int enemyIndex) {
    if (enemyIndex < 0 || enemyIndex >= static_cast<int>(enemyShips.size()) ||
        !enemyShips[static_cast<std::size_t>(enemyIndex)].active) {
        lockedEnemyIndex = -1;
        return;
    }
    lockedEnemyIndex = enemyIndex;
    shipTarget = shipPosition; // Stop any previous route while aiming at the target.
    autopilotEnabled = false;
    orbitingDestination = false;
    routePlanetIndex = -2;
    selectedDestinationIndex = -2;
    routeWaypoints.clear();
    scanningMoonIndex = -1;
    routeStatus = "Enemy locked - line up and press F to fire";
}

void UpdateAutomaticEnemyLock() {
    if (shipHealth <= 0 || screenState != ScreenState::Playing || isPaused) {
        lockedEnemyIndex = -1;
        return;
    }

    const double rangeSquared = enemyAutoLockRange * enemyAutoLockRange;
    double nearestSquared = rangeSquared;
    int nearestIndex = -1;
    for (std::size_t i = 0; i < enemyShips.size(); ++i) {
        const EnemyShip& enemy = enemyShips[i];
        if (!enemy.active) continue;
        const double dx = enemy.position.x - shipPosition.x;
        const double dz = enemy.position.z - shipPosition.z;
        const double distanceSquared = dx * dx + dz * dz;
        if (distanceSquared <= nearestSquared) {
            nearestSquared = distanceSquared;
            nearestIndex = static_cast<int>(i);
        }
    }

    if (nearestIndex != lockedEnemyIndex) {
        lockedEnemyIndex = nearestIndex;
        if (nearestIndex >= 0)
            routeStatus = "Auto-lock: " + std::to_string(static_cast<int>(std::sqrt(nearestSquared))) +
                          " units - hold F to fire";
        else if (lockedEnemyIndex < 0)
            routeStatus = "Target lock released";
    }
}

void UpdateEnemyAim(double realDeltaSeconds) {
    if (shipHealth <= 0 || lockedEnemyIndex < 0 || lockedEnemyIndex >= static_cast<int>(enemyShips.size())) return;
    const EnemyShip& target = enemyShips[static_cast<std::size_t>(lockedEnemyIndex)];
    if (!target.active) { lockedEnemyIndex = -1; return; }
    const double dx = target.position.x - shipPosition.x;
    const double dz = target.position.z - shipPosition.z;
    if (dx * dx + dz * dz < 1e-8) return;
    const double desiredHeading = std::atan2(dz, dx);
    double difference = desiredHeading - shipHeading;
    while (difference > PI) difference -= 2.0 * PI;
    while (difference < -PI) difference += 2.0 * PI;
    shipHeading += difference * (1.0 - std::exp(-12.0 * std::max(0.0, realDeltaSeconds)));
}

void FirePlayerWeapon() {
    if (isPaused || screenState != ScreenState::Playing) return;
    if (shipHealth <= 0) {
        routeStatus = "Ship destroyed - press R to repair";
        return;
    }
    if (!slowTimeEnabled) {
        routeStatus = "Enable slow motion with T before firing";
        return;
    }
    if (weaponCooldown > 0.0) return;

    WorldPoint direction = {std::cos(shipHeading), std::sin(shipHeading)};
    // A lock turns the ship toward the selected enemy, but the cannon fires a
    // straight ballistic bolt. It does not home after leaving the barrel.
    if (lockedEnemyIndex >= 0 && lockedEnemyIndex < static_cast<int>(enemyShips.size()) &&
        enemyShips[static_cast<std::size_t>(lockedEnemyIndex)].active) {
        const WorldPoint target = enemyShips[static_cast<std::size_t>(lockedEnemyIndex)].position;
        const double dx = target.x - shipPosition.x;
        const double dz = target.z - shipPosition.z;
        const double length = std::sqrt(dx * dx + dz * dz);
        if (length > 0.001) {
            direction = {dx / length, dz / length};
            shipHeading = std::atan2(direction.z, direction.x);
        }
    }

    Projectile projectile;
    projectile.position = {shipPosition.x + direction.x * (SHIP_HALF_LENGTH + 2.0),
                           shipPosition.z + direction.z * (SHIP_HALF_LENGTH + 2.0)};
    projectile.velocity = {
        direction.x * LASER_PROJECTILE_SPEED * laserProjectileSpeedMultiplier,
        direction.z * LASER_PROJECTILE_SPEED * laserProjectileSpeedMultiplier
    };
    projectile.life = laserProjectileLifetime * advancedSettings.weaponFireRateRangeMultiplier;
    projectile.maxLife = projectile.life;
    projectile.color = {70, 190, 255, 255};
    playerProjectiles.push_back(projectile);
    PlaySound(SoundEffect::Laser);
    weaponCooldown = 0.28 /
        (weaponFireRateMultiplier * advancedSettings.weaponFireRateRangeMultiplier);
}

void UpdateEnemyShips(double realDeltaSeconds, double simulationDelta) {
    if (enemyShips.size() != ENEMY_COUNT) enemyShips.resize(ENEMY_COUNT);
    for (std::size_t index = 0; index < enemyShips.size(); ++index) {
        EnemyShip& enemy = enemyShips[index];
        if (!enemy.active) {
            enemy.respawnTimer -= realDeltaSeconds;
            if (enemy.respawnTimer <= 0.0) SpawnEnemy(enemy);
            continue;
        }

        enemy.planetHitCooldown = std::max(0.0, enemy.planetHitCooldown - simulationDelta);
        enemy.shipContactCooldown = std::max(0.0, enemy.shipContactCooldown - simulationDelta);
        enemy.weaponCooldown = std::max(0.0, enemy.weaponCooldown - realDeltaSeconds);
        enemy.wobble += simulationDelta * 1.45;

        const double playerDx = shipPosition.x - enemy.position.x;
        const double playerDz = shipPosition.z - enemy.position.z;
        const double playerDistance = std::sqrt(playerDx * playerDx + playerDz * playerDz);
        if (!enemy.hasDetectedPlayer && playerDistance <= ENEMY_DETECTION_RANGE) {
            enemy.hasDetectedPlayer = true;
            routeStatus = "An intruder has detected your ship!";
        } else if (enemy.hasDetectedPlayer && playerDistance > ENEMY_DETECTION_RANGE * 1.35) {
            enemy.hasDetectedPlayer = false;
        }

        if (enemy.hasDetectedPlayer && playerDistance > 0.001) {
            // Pursuit mode: the intruder steers toward the player with a
            // bounded turn rate rather than snapping directly onto the ship.
            const double desired = std::atan2(playerDz, playerDx);
            double turn = desired - enemy.heading;
            while (turn > PI) turn -= 2.0 * PI;
            while (turn < -PI) turn += 2.0 * PI;
            const double maxTurn = 2.4 * realDeltaSeconds;
            turn = std::max(-maxTurn, std::min(maxTurn, turn));
            enemy.heading += turn;
            const double chaseSpeed = enemy.speed * 1.35;
            enemy.position.x += std::cos(enemy.heading) * chaseSpeed * simulationDelta;
            enemy.position.z += std::sin(enemy.heading) * chaseSpeed * simulationDelta;
        } else {
            // Search/patrol mode: keep circling the Sun near the meteor field.
            const double currentAngle = std::atan2(enemy.position.z, enemy.position.x);
            const double orbitRate = 0.026 + 0.004 * std::sin(enemy.wobble * 0.6);
            const double nextAngle = currentAngle + enemy.orbitDirection * orbitRate * simulationDelta;
            const double patrolRadius = enemy.patrolRadius + std::sin(enemy.wobble) * 7.0;
            enemy.position.x = std::cos(nextAngle) * patrolRadius;
            enemy.position.z = std::sin(nextAngle) * patrolRadius;
            enemy.heading = nextAngle + enemy.orbitDirection * PI * 0.5;
        }

        // Detected enemies fire straight laser bolts while they have a clear
        // engagement window. Bolts travel at twice the player ship's base
        // speed and expire after one real-world second.
        if (enemy.hasDetectedPlayer && playerDistance <= 520.0 &&
            enemy.weaponCooldown <= 0.0) {
            const double shotDx = shipPosition.x - enemy.position.x;
            const double shotDz = shipPosition.z - enemy.position.z;
            const double shotLength = std::sqrt(shotDx * shotDx + shotDz * shotDz);
            if (shotLength > 0.001) {
                Projectile projectile;
                const double dirX = shotDx / shotLength;
                const double dirZ = shotDz / shotLength;
                projectile.position = {enemy.position.x + dirX * (enemy.radius + 1.0),
                                       enemy.position.z + dirZ * (enemy.radius + 1.0)};
                projectile.velocity = {dirX * LASER_PROJECTILE_SPEED,
                                       dirZ * LASER_PROJECTILE_SPEED};
                projectile.life = laserProjectileLifetime * advancedSettings.weaponFireRateRangeMultiplier;
                projectile.maxLife = projectile.life;
                projectile.color = {255, 92, 82, 255};
                enemyProjectiles.push_back(projectile);
            }
            enemy.weaponCooldown = 1.65 + Random01() * 0.55;
        }

        // Enemy ships can be worn down by colliding with planets five times.
        if (enemy.planetHitCooldown <= 0.0) {
            bool impacted = false;
            for (int p = 0; p < activePlanetCount; ++p) {
                const WorldPoint body = PlanetWorldPosition(p);
                const double hit = enemy.radius + planets[p].baseSize;
                const double px = enemy.position.x - body.x;
                const double pz = enemy.position.z - body.z;
                const double d2 = px * px + pz * pz;
                if (d2 < hit * hit) {
                    const double d = std::max(0.001, std::sqrt(d2));
                    const double nx = px / d, nz = pz / d;
                    enemy.position.x = body.x + nx * (hit + 1.5);
                    enemy.position.z = body.z + nz * (hit + 1.5);
                    enemy.heading = std::atan2(nz, nx);
                    --enemy.planetImpactIntegrity;
                    enemy.planetHitCooldown = 0.8;
                    impacted = true;
                    SpawnCollisionBurst(enemy.position.x, enemy.position.z);
                    break;
                }
            }
            if (impacted && enemy.planetImpactIntegrity <= 0) {
                ScheduleEnemyRespawn(enemy);
                continue;
            }
        }

        // Contact damage to the player. Cooldown prevents one overlap from
        // draining all hull points in consecutive frames.
        if (shipHealth > 0 && enemy.shipContactCooldown <= 0.0) {
            const double dx = shipPosition.x - enemy.position.x;
            const double dz = shipPosition.z - enemy.position.z;
            const double hitRadius = enemy.radius + SHIP_HALF_LENGTH + 2.0;
            if (dx * dx + dz * dz <= hitRadius * hitRadius) {
                const int hullDamage = ApplyShipDamage(1);
                if (advancedSettings.sandboxGodMode)
                    routeStatus = "SANDBOX GOD MODE: ram damage ignored";
                else if (hullDamage == 0)
                    routeStatus = "Deflector shield absorbed enemy ram";
                else
                    routeStatus = shipHealth > 0
                        ? "Enemy rammed your ship! Hull integrity reduced"
                        : "Enemy impact destroyed the ship - press R";
                enemy.shipContactCooldown = 2.0;
                enemy.hasDetectedPlayer = false;
                enemy.heading = std::atan2(-dz, -dx);
                SpawnCollisionBurst(shipPosition.x, shipPosition.z);
                if (shipHealth <= 0) autopilotEnabled = false;
            }
        }
    }
}

void UpdateProjectiles(double realDeltaSeconds, double simulationDelta) {
    // Player bolts damage enemies. Age is based on real time; movement uses
    // simulation time so both player and enemy shots respect slow motion.
    for (Projectile& projectile : playerProjectiles) {
        projectile.position.x += projectile.velocity.x * simulationDelta;
        projectile.position.z += projectile.velocity.z * simulationDelta;
        projectile.life -= realDeltaSeconds;

        for (std::size_t i = 0; i < enemyShips.size(); ++i) {
            EnemyShip& enemy = enemyShips[i];
            if (!enemy.active) continue;
            const double dx = projectile.position.x - enemy.position.x;
            const double dz = projectile.position.z - enemy.position.z;
            const double hitRadius = enemy.radius + 2.0;
            if (dx * dx + dz * dz <= hitRadius * hitRadius) {
                enemy.hullIntegrity -= laserDamageMultiplier;
                projectile.life = 0.0;
                if (enemy.hullIntegrity <= 0) {
                    SpawnRewardBurst(enemy.position.x, enemy.position.z);
                    ArrivalEffect effect;
                    effect.x = enemy.position.x;
                    effect.z = enemy.position.z;
                    effect.baseRadius = enemy.radius * 1.5;
                    effect.life = 1.2;
                    effect.maxLife = 1.2;
                    arrivalEffects.push_back(effect);
                    ++score;
                    const int bountyCoins = 1 + bountyDiscoveryMagnetUpgradeLevel;
                    coins += bountyCoins;
                    routeStatus = "Intruder destroyed! +1 score, +" +
                        std::to_string(bountyCoins) + " coins";
                    ScheduleEnemyRespawn(enemy);
                }
                break;
            }
        }
    }

    // Enemy bolts are straight, non-homing shots. A hit consumes one hull point
    // and the bolt immediately despawns, so a single shot cannot multi-hit.
    for (Projectile& projectile : enemyProjectiles) {
        projectile.position.x += projectile.velocity.x * simulationDelta;
        projectile.position.z += projectile.velocity.z * simulationDelta;
        projectile.life -= realDeltaSeconds;
        if (projectile.life <= 0.0 || shipHealth <= 0) continue;
        const double dx = projectile.position.x - shipPosition.x;
        const double dz = projectile.position.z - shipPosition.z;
        const double hitRadius = SHIP_HALF_LENGTH + 2.4;
        if (dx * dx + dz * dz <= hitRadius * hitRadius) {
            projectile.life = 0.0;
            const int hullDamage = ApplyShipDamage(1);
            if (advancedSettings.sandboxGodMode)
                routeStatus = "SANDBOX GOD MODE: laser damage ignored";
            else if (hullDamage == 0)
                routeStatus = "Deflector shield absorbed enemy laser";
            else
                routeStatus = shipHealth > 0
                    ? "Enemy laser hit! Hull integrity reduced"
                    : "Enemy laser destroyed the ship - press R";
            SpawnCollisionBurst(shipPosition.x, shipPosition.z);
            if (shipHealth <= 0) {
                autopilotEnabled = false;
                orbitingDestination = false;
            }
        }
    }

    const auto expired = [](const Projectile& projectile) {
        return projectile.life <= 0.0 ||
            std::abs(projectile.position.x) > 1400.0 ||
            std::abs(projectile.position.z) > 1400.0;
    };
    playerProjectiles.erase(std::remove_if(playerProjectiles.begin(), playerProjectiles.end(), expired),
                            playerProjectiles.end());
    enemyProjectiles.erase(std::remove_if(enemyProjectiles.begin(), enemyProjectiles.end(), expired),
                           enemyProjectiles.end());

    if (lockedEnemyIndex >= 0 && (lockedEnemyIndex >= static_cast<int>(enemyShips.size()) ||
        !enemyShips[static_cast<std::size_t>(lockedEnemyIndex)].active)) {
        lockedEnemyIndex = -1;
    }
}

} // namespace solar
