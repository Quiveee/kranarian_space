#include "solar_system/combat.h"
#include "settings.h"
#include "solar_system/effects.h"
#include "solar_system/audio.h"
#include "solar_system/world.h"
#include "solar_system/system_generator.h"
#include "solar_system/upgrades.h"
#include "solar_system/navigation.h"
#include "solar_system/pathfinding.h"
#include "solar_system/save.h"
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
    enemy.speed = 42.0 + Random01() * 14.0;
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
    // Target acquisition is observational: it must not alter the pilot's course.
    lockedEnemyIndex = enemyIndex;
    routeStatus = "Enemy locked - stop to align cannons, or keep flying";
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
    if (shipHealth <= 0 || lockedEnemyIndex < 0 ||
        lockedEnemyIndex >= static_cast<int>(enemyShips.size())) return;

    // Alignment assist is only allowed while genuinely stationary. A lock must
    // never turn a ship that is following autopilot or a manual flight command.
    const double targetDx = shipTarget.x - shipPosition.x;
    const double targetDz = shipTarget.z - shipPosition.z;
    const double speedSquared = shipVelocity.x * shipVelocity.x +
                                shipVelocity.z * shipVelocity.z;
    const bool hasAutopilotRoute = autopilotEnabled || !routeWaypoints.empty();
    const bool hasManualTarget = isGuidingShip ||
        targetDx * targetDx + targetDz * targetDz > 1e-6;
    const bool moving = speedSquared > 0.25;
    if (hasAutopilotRoute || orbitingDestination || hasManualTarget || moving) return;

    const EnemyShip& target = enemyShips[static_cast<std::size_t>(lockedEnemyIndex)];
    if (!target.active) { lockedEnemyIndex = -1; return; }
    const double dx = target.position.x - shipPosition.x;
    const double dz = target.position.z - shipPosition.z;
    if (dx * dx + dz * dz < 1e-8) return;
    const double desiredHeading = std::atan2(dz, dx);
    const double difference = std::atan2(
        std::sin(desiredHeading - shipHeading),
        std::cos(desiredHeading - shipHeading));
    const double blend = 1.0 - std::exp(-8.0 * std::max(0.0, realDeltaSeconds));
    shipHeading = std::atan2(std::sin(shipHeading + difference * blend),
                             std::cos(shipHeading + difference * blend));
    // In-place alignment never adds thrust or changes shipVelocity/shipTarget.
}

void FirePlayerWeapon() {
    if (isPaused || screenState != ScreenState::Playing || fastForwardOrbits) return;
    if (shipHealth <= 0) {
        routeStatus = "Ship destroyed - press X to repair";
        return;
    }
    if (weaponCooldown > 0.0) return;

    // Cannon fire follows the ship's current nose; target locks never snap aim.
    const WorldPoint direction = {std::cos(shipHeading), std::sin(shipHeading)};

    Projectile projectile;
    projectile.position = {shipPosition.x + direction.x * (SHIP_HALF_LENGTH + 2.0),
                           shipPosition.z + direction.z * (SHIP_HALF_LENGTH + 2.0)};
    projectile.velocity = {
        direction.x * (LASER_PROJECTILE_SPEED * 0.62) * laserProjectileSpeedMultiplier,
        direction.z * (LASER_PROJECTILE_SPEED * 0.62) * laserProjectileSpeedMultiplier
    };
    projectile.life = laserProjectileLifetime * 1.35 * advancedSettings.weaponFireRateRangeMultiplier;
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
            const double maxTurn = 1.05 * realDeltaSeconds;
            turn = std::max(-maxTurn, std::min(maxTurn, turn));
            enemy.heading += turn;
            const double chaseSpeed = enemy.speed * 1.05;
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
                projectile.velocity = {dirX * (LASER_PROJECTILE_SPEED * 0.62),
                                       dirZ * (LASER_PROJECTILE_SPEED * 0.62)};
                projectile.life = laserProjectileLifetime * 1.35 * advancedSettings.weaponFireRateRangeMultiplier;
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
                        : "Enemy impact destroyed the ship - press X";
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
            const double hitRadius = enemy.radius + 11.5;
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
                    : "Enemy laser destroyed the ship - press X";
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



namespace {

struct RadarCandidate {
    RadarTargetType type;
    int index;
    double distanceSquared;
};

WorldPoint MissileTargetPosition(const GuidedMissile& missile,
                                  double& targetRadius) {
    targetRadius = 0.0;
    if (missile.enemyOwned) {
        targetRadius = SHIP_HALF_LENGTH + 2.0;
        const double distance = std::sqrt(
            (shipPosition.x - missile.position.x) * (shipPosition.x - missile.position.x) +
            (shipPosition.z - missile.position.z) * (shipPosition.z - missile.position.z));
        const double eta = std::min(3.0, distance / std::max(1.0, missile.speed));
        return {shipPosition.x + shipVelocity.x * eta,
                shipPosition.z + shipVelocity.z * eta};
    }
    if (missile.variant == MissileVariant::Kr1B) {
        if (missile.targetIndex < 0 || missile.targetIndex >= activeMoonCount)
            return missile.position;
        const Moon& moon = moons[missile.targetIndex];
        targetRadius = moon.baseSize;
        const Planet& parent = planets[moon.parentPlanet];
        const double dx = moon.orbitRadius * std::cos(moon.angle);
        const double dz = moon.orbitRadius * std::sin(moon.angle);
        const double distance = std::sqrt(
            (parent.orbitRadius * std::cos(parent.angle) + dx - missile.position.x) *
            (parent.orbitRadius * std::cos(parent.angle) + dx - missile.position.x) +
            (parent.orbitRadius * std::sin(parent.angle) + dz - missile.position.z) *
            (parent.orbitRadius * std::sin(parent.angle) + dz - missile.position.z));
        const double eta = std::min(3.0, distance / std::max(1.0, missile.speed));
        const double orbitalScale = ORBIT_BASE_TIME_SCALE *
            (fastForwardOrbits ? 5.0 : 1.0);
        const double parentAngle = parent.angle + parent.speed * eta * 60.0 * orbitalScale;
        const double moonAngle = moon.angle + moon.speed * eta * 60.0 * orbitalScale;
        return {
            parent.orbitRadius * std::cos(parentAngle) +
                moon.orbitRadius * std::cos(moonAngle),
            parent.orbitRadius * std::sin(parentAngle) +
                moon.orbitRadius * std::sin(moonAngle)
        };
    }
    if (missile.targetIndex < 0 ||
        missile.targetIndex >= static_cast<int>(enemyShips.size()))
        return missile.position;
    const EnemyShip& enemy = enemyShips[static_cast<std::size_t>(missile.targetIndex)];
    if (!enemy.active) return missile.position;
    const double dx = enemy.position.x - missile.position.x;
    const double dz = enemy.position.z - missile.position.z;
    const double distance = std::sqrt(dx * dx + dz * dz);
    const double eta = std::min(4.0, distance / std::max(1.0, missile.speed));
    targetRadius = enemy.radius;
    return {enemy.position.x + std::cos(enemy.heading) * enemy.speed * eta,
            enemy.position.z + std::sin(enemy.heading) * enemy.speed * eta};
}

WorldPoint RadarTargetVelocity() {
    if (radarLockedType == RadarTargetType::EnemyShip &&
        radarLockedIndex >= 0 &&
        radarLockedIndex < static_cast<int>(enemyShips.size())) {
        const EnemyShip& enemy = enemyShips[static_cast<std::size_t>(radarLockedIndex)];
        return {std::cos(enemy.heading) * enemy.speed,
                std::sin(enemy.heading) * enemy.speed};
    }
    if (radarLockedType == RadarTargetType::Moon &&
        radarLockedIndex >= 0 && radarLockedIndex < activeMoonCount) {
        const Moon& moon = moons[radarLockedIndex];
        const Planet& parent = planets[moon.parentPlanet];
        const double orbitalScale = ORBIT_BASE_TIME_SCALE *
            (fastForwardOrbits ? 5.0 : 1.0);
        const double parentRate = parent.speed * 60.0 * orbitalScale;
        const double moonRate = moon.speed * 60.0 * orbitalScale;
        return {
            -parent.orbitRadius * std::sin(parent.angle) * parentRate -
                moon.orbitRadius * std::sin(moon.angle) * moonRate,
             parent.orbitRadius * std::cos(parent.angle) * parentRate +
                moon.orbitRadius * std::cos(moon.angle) * moonRate
        };
    }
    return {0.0, 0.0};
}

bool IsRadarTargetValid(RadarTargetType type, int index,
                        double rangeSquared, bool requireCone) {
    WorldPoint position = {0.0, 0.0};
    if (type == RadarTargetType::EnemyShip) {
        if (index < 0 || index >= static_cast<int>(enemyShips.size()) ||
            !enemyShips[static_cast<std::size_t>(index)].active) return false;
        position = enemyShips[static_cast<std::size_t>(index)].position;
    } else if (type == RadarTargetType::Moon) {
        if (index < 0 || index >= activeMoonCount) return false;
        position = MoonWorldPosition(index);
    } else return false;

    const double dx = position.x - shipPosition.x;
    const double dz = position.z - shipPosition.z;
    const double distanceSquared = dx * dx + dz * dz;
    if (distanceSquared > rangeSquared) return false;
    if (!requireCone) return true;
    const double targetAngle = std::atan2(dz, dx);
    const double angleError = std::atan2(
        std::sin(targetAngle - shipHeading),
        std::cos(targetAngle - shipHeading));
    return std::abs(angleError) <= PI / 3.0;
}

std::vector<RadarCandidate> FindRadarCandidates() {
    std::vector<RadarCandidate> candidates;
    const double maxRange = std::max(1100.0, enemyAutoLockRange * 5.5);
    const double rangeSquared = maxRange * maxRange;
    const auto add = [&](RadarTargetType type, int index,
                         const WorldPoint& position) {
        const double dx = position.x - shipPosition.x;
        const double dz = position.z - shipPosition.z;
        const double distanceSquared = dx * dx + dz * dz;
        if (distanceSquared > rangeSquared) return;
        const double angle = std::atan2(dz, dx);
        const double error = std::atan2(std::sin(angle - shipHeading),
                                         std::cos(angle - shipHeading));
        if (std::abs(error) > PI / 3.0) return;
        RadarCandidate candidate = {type, index, distanceSquared};
        candidates.push_back(candidate);
    };
    for (std::size_t i = 0; i < enemyShips.size(); ++i) {
        if (enemyShips[i].active)
            add(RadarTargetType::EnemyShip, static_cast<int>(i),
                enemyShips[i].position);
    }
    for (int i = 0; i < activeMoonCount; ++i)
        add(RadarTargetType::Moon, i, MoonWorldPosition(i));

    std::sort(candidates.begin(), candidates.end(),
        [](const RadarCandidate& a, const RadarCandidate& b) {
            return a.distanceSquared < b.distanceSquared;
        });
    return candidates;
}

bool AcquireRadarTarget(bool cycle) {
    const std::vector<RadarCandidate> candidates = FindRadarCandidates();
    if (candidates.empty()) {
        radarLockedType = RadarTargetType::None;
        radarLockedIndex = -1;
        routeStatus.clear();
        return false;
    }

    std::size_t selected = 0;
    if (cycle && radarLockedType != RadarTargetType::None) {
        for (std::size_t i = 0; i < candidates.size(); ++i) {
            if (candidates[i].type == radarLockedType &&
                candidates[i].index == radarLockedIndex) {
                selected = (i + 1) % candidates.size();
                break;
            }
        }
    }
    radarLockedType = candidates[selected].type;
    radarLockedIndex = candidates[selected].index;
    routeStatus.clear();
    return true;
}

void AddMissileDetonation(const WorldPoint& position, double radius,
                          bool seismic) {
    SpawnCollisionBurst(position.x, position.z);
    SpawnRewardBurst(position.x, position.z);
    ArrivalEffect effect;
    effect.x = position.x;
    effect.z = position.z;
    effect.baseRadius = radius;
    effect.life = seismic ? 2.1 : 1.25;
    effect.maxLife = effect.life;
    effect.fiery = !seismic;
    effect.seismic = seismic;
    arrivalEffects.push_back(effect);
}

bool MissileTouchesCelestial(const WorldPoint& point, int targetMoonIndex,
                             bool& targetMoonHit, WorldPoint& impact,
                             double& impactRadius) {
    targetMoonHit = false;
    const int star = StarOverlapping(point.x, point.z, 1.8);
    if (star >= 0) {
        impact = currentSystem.stars[star].position;
        impactRadius = currentSystem.stars[star].radius;
        return true;
    }
    for (int i = 0; i < activePlanetCount; ++i) {
        const WorldPoint body = PlanetWorldPosition(i);
        const double dx = point.x - body.x;
        const double dz = point.z - body.z;
        const double hit = planets[i].baseSize + 1.8;
        if (dx * dx + dz * dz <= hit * hit) {
            impact = point;
            impactRadius = planets[i].baseSize;
            return true;
        }
    }
    for (int i = 0; i < activeMoonCount; ++i) {
        const WorldPoint body = MoonWorldPosition(i);
        const double dx = point.x - body.x;
        const double dz = point.z - body.z;
        const double hit = moons[i].baseSize + 1.8;
        if (dx * dx + dz * dz <= hit * hit) {
            impact = point;
            impactRadius = moons[i].baseSize;
            targetMoonHit = (i == targetMoonIndex);
            return true;
        }
    }
    return false;
}


bool MissileSegmentClear(const WorldPoint& from, const WorldPoint& to,
                         int exemptMoonIndex) {
    const double dx = to.x - from.x;
    const double dz = to.z - from.z;
    const double length = std::sqrt(dx * dx + dz * dz);
    const int samples = std::max(1, static_cast<int>(std::ceil(length / 5.0)));
    for (int i = 1; i <= samples; ++i) {
        const double t = static_cast<double>(i) / samples;
        if (!MissilePathPointHasClearance(from.x + dx * t,
                                          from.z + dz * t,
                                          exemptMoonIndex)) return false;
    }
    return true;
}

void AwardKr1BSeismicImpact(int moonIndex, const WorldPoint& impact) {
    if (moonIndex < 0 || moonIndex >= activeMoonCount) return;
    const Moon& moon = moons[moonIndex];
    const std::string moonName = moon.name;
    const int rewardIndex = PLANET_COUNT + moonIndex + 1;
    if (rewardIndex >= 0 && rewardIndex < DISCOVERY_COUNT)
        rewardClaimed[rewardIndex] = true;

    // Each successful bombardment earns one score point; the Journal records
    // the moon's orbital data so the impact doubles as a permanent discovery log.
    ++score;
    const int impactCoins = 5 + bountyDiscoveryMagnetUpgradeLevel;
    coins += impactCoins;
    journalEntries.insert(journalEntries.begin(),
        "Kr-1B impact: " + moonName + " | Parent: " +
        std::string(planets[moon.parentPlanet].name) + " | Orbit radius: " +
        std::to_string(moon.orbitRadius) + " | Orbital speed: " +
        std::to_string(moon.speed) + " | +1 Score | +" +
        std::to_string(impactCoins) + " coins");
    while (journalEntries.size() >
           static_cast<std::size_t>(DISCOVERY_COUNT + 10))
        journalEntries.pop_back();
    AddMissileDetonation(impact, moon.baseSize + 18.0, true);
    routeStatus = "Kr-1B impact on " + moonName +
                  ": +1 Score & logged in Journal";
    PlaySound(SoundEffect::Discovery);
    SaveGame();
}

void UpdateMissileReload(double realDeltaSeconds) {
    missileLaunchCooldown = std::max(0.0, missileLaunchCooldown - realDeltaSeconds);
    const double kr1EReloadSeconds = MissileReloadDuration(MissileVariant::Kr1E);
    const double kr1BReloadSeconds = MissileReloadDuration(MissileVariant::Kr1B);
    if (kr1EAmmo < kr1EMaxAmmo) {
        if (kr1EReloadTimer <= 0.0) kr1EReloadTimer = kr1EReloadSeconds;
        else kr1EReloadTimer = std::min(kr1EReloadTimer, kr1EReloadSeconds);
        kr1EReloadTimer = std::max(0.0, kr1EReloadTimer - realDeltaSeconds);
        if (kr1EReloadTimer <= 0.0) {
            ++kr1EAmmo;
            if (kr1EAmmo < kr1EMaxAmmo) kr1EReloadTimer = kr1EReloadSeconds;
        }
    } else kr1EReloadTimer = 0.0;

    if (kr1BAmmo < kr1BMaxAmmo) {
        if (kr1BReloadTimer <= 0.0) kr1BReloadTimer = kr1BReloadSeconds;
        else kr1BReloadTimer = std::min(kr1BReloadTimer, kr1BReloadSeconds);
        kr1BReloadTimer = std::max(0.0, kr1BReloadTimer - realDeltaSeconds);
        if (kr1BReloadTimer <= 0.0) {
            ++kr1BAmmo;
            if (kr1BAmmo < kr1BMaxAmmo) kr1BReloadTimer = kr1BReloadSeconds;
        }
    } else kr1BReloadTimer = 0.0;
}

} // namespace

double MissileReloadDuration(MissileVariant variant) {
    const int rackLevel = variant == MissileVariant::Kr1E
        ? kr1ERackUpgradeLevel : kr1BBombBayUpgradeLevel;
    const int tier = std::max(0, std::min(3, rackLevel));
    return std::max(1.5, 3.5 - 0.5 * tier);
}

void ToggleActiveRadar(bool forceOff) {
    if (screenState != ScreenState::Playing || isPaused) return;
    if (!radarUnlocked) {
        radarActive = false;
        radarLockedType = RadarTargetType::None;
        radarLockedIndex = -1;
        routeStatus = "Radar offline — purchase Active Tactical Radar in Upgrade Shop [U] (10 coins)";
        return;
    }
    if (forceOff) {
        radarActive = false;
        radarLockedType = RadarTargetType::None;
        radarLockedIndex = -1;
        routeStatus.clear();
        return;
    }
    if (!radarActive) {
        radarActive = true;
        radarSweepAngle = -PI / 3.0;
        AcquireRadarTarget(false);
    } else {
        AcquireRadarTarget(true);
    }
}

void LockRadarTargetAtCursor(int screenX, int screenY) {
    if (screenState != ScreenState::Playing || isPaused || shipHealth <= 0) return;
    if (!radarUnlocked) {
        radarActive = false;
        radarLockedType = RadarTargetType::None;
        radarLockedIndex = -1;
        routeStatus = "Radar offline — purchase Active Tactical Radar in Upgrade Shop [U] (10 coins)";
        return;
    }
    if (!radarActive) {
        radarActive = true;
        radarSweepAngle = -PI / 3.0;
    }

    const std::vector<RadarCandidate> candidates = FindRadarCandidates();
    if (candidates.empty()) {
        radarLockedType = RadarTargetType::None;
        radarLockedIndex = -1;
        routeStatus = "RADAR ACTIVE // NO CONTACTS IN RANGE";
        return;
    }

    int cursorCandidate = -1;
    double nearestPixelsSquared = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const RadarCandidate& candidate = candidates[i];
        Point targetPoint = {-10000, -10000};
        int targetRadius = 0;
        if (candidate.type == RadarTargetType::EnemyShip) {
            const EnemyShip& enemy = enemyShips[static_cast<std::size_t>(candidate.index)];
            targetPoint = enemy.lastScreenPos;
            targetRadius = enemy.lastScreenRadius;
        } else if (candidate.type == RadarTargetType::Moon) {
            targetPoint = moons[candidate.index].lastScreenPos;
            targetRadius = moons[candidate.index].lastScreenRadius;
        }
        const double dx = static_cast<double>(screenX - targetPoint.x);
        const double dy = static_cast<double>(screenY - targetPoint.y);
        const double pixelDistanceSquared = dx * dx + dy * dy;
        const double hitRadius = std::max(24.0,
            std::min(88.0, static_cast<double>(targetRadius + 26)));
        if (pixelDistanceSquared <= hitRadius * hitRadius &&
            pixelDistanceSquared < nearestPixelsSquared) {
            nearestPixelsSquared = pixelDistanceSquared;
            cursorCandidate = static_cast<int>(i);
        }
    }

    if (cursorCandidate >= 0) {
        const RadarCandidate& candidate = candidates[static_cast<std::size_t>(cursorCandidate)];
        radarLockedType = candidate.type;
        radarLockedIndex = candidate.index;
    } else {
        // Clicking empty space cycles to the next valid radar contact.
        AcquireRadarTarget(radarLockedType != RadarTargetType::None);
    }
    radarAcquireElapsed = 0.0;
    routeStatus = "RADAR LOCK: " + RadarLockName() + "  " +
        std::to_string(static_cast<int>(std::lround(RadarLockedRange()))) + " units";
}

void UpdateActiveRadar(double realDeltaSeconds) {
    if (!radarUnlocked) {
        radarActive = false;
        radarLockedType = RadarTargetType::None;
        radarLockedIndex = -1;
        return;
    }
    if (!radarActive || screenState != ScreenState::Playing || isPaused) return;
    radarSweepAngle += 2.4 * realDeltaSeconds;
    if (radarSweepAngle > PI / 3.0) radarSweepAngle = -PI / 3.0;
    const double maxRange = std::max(1100.0, enemyAutoLockRange * 5.5);
    if (!IsRadarTargetValid(radarLockedType, radarLockedIndex,
                            maxRange * maxRange, false)) {
        radarLockedType = RadarTargetType::None;
        radarLockedIndex = -1;
        radarAcquireElapsed += realDeltaSeconds;
        if (radarAcquireElapsed >= 0.35) {
            radarAcquireElapsed = 0.0;
            AcquireRadarTarget(false);
        }
    }
}

WorldPoint RadarLockedTargetPosition() {
    if (radarLockedType == RadarTargetType::EnemyShip &&
        radarLockedIndex >= 0 &&
        radarLockedIndex < static_cast<int>(enemyShips.size()))
        return enemyShips[static_cast<std::size_t>(radarLockedIndex)].position;
    if (radarLockedType == RadarTargetType::Moon &&
        radarLockedIndex >= 0 && radarLockedIndex < activeMoonCount)
        return MoonWorldPosition(radarLockedIndex);
    return {0.0, 0.0};
}

std::string RadarLockName() {
    if (radarLockedType == RadarTargetType::EnemyShip &&
        radarLockedIndex >= 0 &&
        radarLockedIndex < static_cast<int>(enemyShips.size()))
        return std::string("ENEMY ") + std::to_string(radarLockedIndex + 1);
    if (radarLockedType == RadarTargetType::Moon &&
        radarLockedIndex >= 0 && radarLockedIndex < activeMoonCount)
        return std::string(moons[radarLockedIndex].name) + " (MOON)";
    return "NO LOCK";
}

double RadarLockedRange() {
    if (radarLockedType == RadarTargetType::None) return 0.0;
    const WorldPoint target = RadarLockedTargetPosition();
    const double dx = target.x - shipPosition.x;
    const double dz = target.z - shipPosition.z;
    return std::sqrt(dx * dx + dz * dz);
}

double RadarLockedClosureRate() {
    if (radarLockedType == RadarTargetType::None) return 0.0;
    const WorldPoint target = RadarLockedTargetPosition();
    const WorldPoint velocity = RadarTargetVelocity();
    const double dx = target.x - shipPosition.x;
    const double dz = target.z - shipPosition.z;
    const double distance = std::max(1e-6, std::sqrt(dx * dx + dz * dz));
    const double relativeX = velocity.x - shipVelocity.x;
    const double relativeZ = velocity.z - shipVelocity.z;
    return -(relativeX * dx + relativeZ * dz) / distance * 1000.0;
}

void LaunchGuidedMissile() {
    if (screenState != ScreenState::Playing || isPaused ||
        shipHealth <= 0 || missileLaunchCooldown > 0.0) return;
    if (!radarActive || radarLockedType == RadarTargetType::None) {
        routeStatus = "Missile launch denied: acquire an active radar lock first";
        return;
    }

    GuidedMissile missile;
    missile.position = {
        shipPosition.x + std::cos(shipHeading) * (SHIP_HALF_LENGTH + 3.5),
        shipPosition.z + std::sin(shipHeading) * (SHIP_HALF_LENGTH + 3.5)
    };
    missile.heading = shipHeading;
    missile.maxLife = missile.life;
    missile.trail.reserve(28);

    if (radarLockedType == RadarTargetType::EnemyShip) {
        if (kr1EAmmo <= 0) {
            routeStatus = "Kr-1E bay empty - reloading";
            return;
        }
        missile.variant = MissileVariant::Kr1E;
        missile.targetIndex = radarLockedIndex;
        --kr1EAmmo;
        if (kr1EReloadTimer <= 0.0)
            kr1EReloadTimer = MissileReloadDuration(MissileVariant::Kr1E);
        routeStatus = "KR-1E launched: radar-guided anti-ship intercept";
    } else if (radarLockedType == RadarTargetType::Moon) {
        if (kr1BAmmo <= 0) {
            routeStatus = "Kr-1B bay empty - reloading";
            return;
        }
        missile.variant = MissileVariant::Kr1B;
        missile.targetIndex = radarLockedIndex;
        --kr1BAmmo;
        if (kr1BReloadTimer <= 0.0)
            kr1BReloadTimer = MissileReloadDuration(MissileVariant::Kr1B);
        routeStatus = std::string("KR-1B launched: orbital seismic strike on ") +
                      moons[radarLockedIndex].name;
    } else return;

    const double speedMultiplier = missile.variant == MissileVariant::Kr1E ? 2.5 : 1.3;
    missile.speed = std::max(1.0, shipCruiseSpeed) * speedMultiplier;
    missile.velocity = {std::cos(shipHeading) * missile.speed,
                        std::sin(shipHeading) * missile.speed};
    guidedMissiles.push_back(missile);
    missileLaunchCooldown = 0.55;
    radarMissilePreviewPath.clear();
    SaveGame();
    PlaySound(SoundEffect::Laser);
}

void UpdateGuidedMissiles(double realDeltaSeconds) {
    if (!std::isfinite(realDeltaSeconds) || realDeltaSeconds <= 0.0) return;
    UpdateMissileReload(realDeltaSeconds);

    for (GuidedMissile& missile : guidedMissiles) {
        if (!missile.active) continue;
        if (!missile.enemyOwned) {
            const double speedMultiplier = missile.variant == MissileVariant::Kr1E ? 2.5 : 1.3;
            missile.speed = std::max(1.0, shipCruiseSpeed) * speedMultiplier;
        }
        missile.life -= realDeltaSeconds;
        missile.replanElapsed += realDeltaSeconds;
        if (missile.life <= 0.0) {
            AddMissileDetonation(missile.position, 7.0, false);
            missile.active = false;
            continue;
        }

        double targetRadius = 0.0;
        WorldPoint target = MissileTargetPosition(missile, targetRadius);
        if (missile.enemyOwned) {
            if (shipHealth <= 0) {
                missile.active = false;
                continue;
            }
        } else if (missile.variant == MissileVariant::Kr1E) {
            if (missile.targetIndex < 0 ||
                missile.targetIndex >= static_cast<int>(enemyShips.size()) ||
                !enemyShips[static_cast<std::size_t>(missile.targetIndex)].active) {
                missile.active = false;
                continue;
            }
        } else if (missile.targetIndex < 0 ||
                   missile.targetIndex >= activeMoonCount) {
            missile.active = false;
            continue;
        }

        const double targetDx = target.x - missile.position.x;
        const double targetDz = target.z - missile.position.z;
        const double targetDistance = std::sqrt(targetDx * targetDx +
                                                targetDz * targetDz);
        if (missile.route.empty() || missile.replanElapsed >= 0.65) {
            WorldPoint routeGoal = target;
            if (missile.variant == MissileVariant::Kr1B && targetDistance > targetRadius + 24.0) {
                const double inverse = 1.0 / std::max(1e-6, targetDistance);
                const double stagingRadius = targetRadius + 34.0;
                routeGoal = {target.x - targetDx * inverse * stagingRadius,
                             target.z - targetDz * inverse * stagingRadius};
            } else if (missile.variant == MissileVariant::Kr1E &&
                       targetDistance > targetRadius + 10.0) {
                const double inverse = 1.0 / std::max(1e-6, targetDistance);
                routeGoal = {target.x - targetDx * inverse * (targetRadius + 4.0),
                             target.z - targetDz * inverse * (targetRadius + 4.0)};
            }
            std::vector<WorldPoint> route;
            if (FindSafeRoute(missile.position, routeGoal, -2, route) &&
                route.size() > 1) {
                missile.route.swap(route);
                missile.routeIndex = 1;
            } else {
                missile.route.clear();
                missile.routeIndex = 0;
            }
            missile.replanElapsed = 0.0;
        }

        WorldPoint aimPoint = target;
        if (missile.variant == MissileVariant::Kr1B &&
            targetDistance > targetRadius + 24.0 &&
            !missile.route.empty() && missile.routeIndex < missile.route.size()) {
            aimPoint = missile.route[missile.routeIndex];
        } else if (missile.variant == MissileVariant::Kr1E &&
                   targetDistance > targetRadius + 10.0 &&
                   !missile.route.empty() && missile.routeIndex < missile.route.size()) {
            aimPoint = missile.route[missile.routeIndex];
        }
        if (missile.routeIndex < missile.route.size()) {
            const WorldPoint waypoint = missile.route[missile.routeIndex];
            const double wx = waypoint.x - missile.position.x;
            const double wz = waypoint.z - missile.position.z;
            if (wx * wx + wz * wz <= 14.0 * 14.0) {
                ++missile.routeIndex;
                if (missile.routeIndex < missile.route.size())
                    aimPoint = missile.route[missile.routeIndex];
                else aimPoint = target;
            }
        }

        // The final homing leg is allowed to enter the selected moon, while
        // every other planet, moon and stellar clearance remains an obstacle.
        if (missile.variant == MissileVariant::Kr1B &&
            targetDistance <= targetRadius + 64.0 &&
            MissileSegmentClear(missile.position, target, missile.targetIndex))
            aimPoint = target;
        else if (missile.variant == MissileVariant::Kr1E &&
                 targetDistance <= targetRadius + 60.0 &&
                 MissileSegmentClear(missile.position, target, -1))
            aimPoint = target;

        const double desiredHeading = std::atan2(
            aimPoint.z - missile.position.z,
            aimPoint.x - missile.position.x);
        const double error = std::atan2(
            std::sin(desiredHeading - missile.heading),
            std::cos(desiredHeading - missile.heading));
        const double maxTurn = missile.maxTurnRate * realDeltaSeconds;
        const double turn = std::max(-maxTurn, std::min(maxTurn, error));
        missile.heading = std::atan2(std::sin(missile.heading + turn),
                                     std::cos(missile.heading + turn));
        missile.velocity = {std::cos(missile.heading) * missile.speed,
                            std::sin(missile.heading) * missile.speed};

        const double travel = missile.speed * realDeltaSeconds;
        const int steps = std::max(1, static_cast<int>(std::ceil(travel / 3.5)));
        const double stepX = missile.velocity.x * realDeltaSeconds / steps;
        const double stepZ = missile.velocity.z * realDeltaSeconds / steps;
        bool impacted = false;
        for (int step = 0; step < steps && !impacted; ++step) {
            missile.position.x += stepX;
            missile.position.z += stepZ;

            bool targetMoonHit = false;
            WorldPoint impact = missile.position;
            double impactRadius = 7.0;
            const int exemptMoon = missile.variant == MissileVariant::Kr1B
                ? missile.targetIndex : -1;
            if (MissileTouchesCelestial(missile.position, exemptMoon,
                                        targetMoonHit, impact, impactRadius)) {
                if (targetMoonHit && missile.variant == MissileVariant::Kr1B)
                    AwardKr1BSeismicImpact(missile.targetIndex, impact);
                else
                    AddMissileDetonation(impact, impactRadius + 9.0, false);
                missile.active = false;
                impacted = true;
                continue;
            }

            if (missile.enemyOwned) {
                const double dx = missile.position.x - shipPosition.x;
                const double dz = missile.position.z - shipPosition.z;
                const double hit = SHIP_HALF_LENGTH + 2.5;
                if (dx * dx + dz * dz <= hit * hit) {
                    AddMissileDetonation(missile.position, 13.0, false);
                    const int hullDamage = ApplyShipDamage(1);
                    routeStatus = advancedSettings.sandboxGodMode
                        ? "SANDBOX GOD MODE: enemy missile impact ignored"
                        : (hullDamage == 0
                            ? "Deflector shield absorbed enemy missile"
                            : "Enemy guided missile hit the ship");
                    if (shipHealth <= 0) autopilotEnabled = false;
                    missile.active = false;
                    impacted = true;
                }
            } else if (missile.variant == MissileVariant::Kr1B) {
                const WorldPoint moon = MoonWorldPosition(missile.targetIndex);
                const double dx = missile.position.x - moon.x;
                const double dz = missile.position.z - moon.z;
                const double hit = moons[missile.targetIndex].baseSize + 1.8;
                if (dx * dx + dz * dz <= hit * hit) {
                    AwardKr1BSeismicImpact(missile.targetIndex, missile.position);
                    missile.active = false;
                    impacted = true;
                }
            } else {
                EnemyShip& enemy = enemyShips[static_cast<std::size_t>(missile.targetIndex)];
                const double dx = missile.position.x - enemy.position.x;
                const double dz = missile.position.z - enemy.position.z;
                const double hit = enemy.radius + 3.0;
                if (dx * dx + dz * dz <= hit * hit) {
                    AddMissileDetonation(missile.position, enemy.radius * 3.2, false);
                    enemy.hullIntegrity -= 3.5;
                    if (enemy.hullIntegrity <= 0.0) {
                        SpawnRewardBurst(enemy.position.x, enemy.position.z);
                        ++score;
                        const int bountyCoins = 1 + bountyDiscoveryMagnetUpgradeLevel;
                        coins += bountyCoins;
                        ScheduleEnemyRespawn(enemy);
                        routeStatus = "Kr-1E warhead destroyed enemy ship! +1 score, +" +
                            std::to_string(bountyCoins) + " coins";
                    } else {
                        routeStatus = "Kr-1E high-explosive warhead hit: enemy hull damaged";
                    }
                    missile.active = false;
                    impacted = true;
                }
            }
        }

        missile.trailSampleElapsed += realDeltaSeconds;
        if (!impacted && missile.trailSampleElapsed >= 0.035) {
            missile.trailSampleElapsed = 0.0;
            missile.trail.push_back(missile.position);
            while (missile.trail.size() > 28) missile.trail.erase(missile.trail.begin());
        }
    }

    guidedMissiles.erase(std::remove_if(guidedMissiles.begin(), guidedMissiles.end(),
        [](const GuidedMissile& missile) { return !missile.active; }),
        guidedMissiles.end());
}

} // namespace solar
