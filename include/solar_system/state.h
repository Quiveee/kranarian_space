#ifndef SOLAR_SYSTEM_STATE_H
#define SOLAR_SYSTEM_STATE_H
#include "types.h"
namespace solar {
// Shared game state. Definitions live in game_state.cpp.
extern Planet planets[PLANET_COUNT];
extern Moon moons[MOON_COUNT];
extern bool isDragging;
extern bool didDrag;
extern Point mouseDownPos;
extern Point lastMousePos;
extern double cameraYaw;
extern double cameraPitch;
extern bool cameraFollowShip;
extern double cameraShipYawOffset;
extern double sunRotationAngle;
extern int focusedPlanet;
extern double currentZoom;
extern double targetZoom;
extern double focusOffsetX;
extern double focusOffsetY;
extern double focusOffsetZ;
extern bool isPaused;
extern bool orbitMotionEnabled;
extern bool fastForwardOrbits;
extern bool isGuidingShip;
extern WorldPoint shipPosition;
extern WorldPoint shipTarget;
extern WorldPoint shipVelocity;
extern const WorldPoint initialShipPosition;
extern double shipHeading;
extern double shipTurnRate;
extern double shipBoostTime;
extern double shipBoostCooldown;
extern int shipHealth;
extern int shipMaxHealth;
extern double shipShield;
extern double shipMaxShield;
extern double shieldRegenDelaySeconds;
extern double warpCellTime;
extern bool warpCellPendingActivation;
extern int shipOverlappingBody;
extern bool autopilotEnabled;
extern int routePlanetIndex;
extern int selectedDestinationIndex;
extern std::vector<WorldPoint> routeWaypoints;
extern std::size_t routeWaypointIndex;
extern WorldPoint routeApproachDirection;
extern double routeReplanElapsed;
extern double routeMinimumTurningRadius;
extern double routeLookaheadDistance;
extern double autopilotThrottle;
extern double routeOrbitDirection;
extern WorldPoint routeOrbitCenter;
extern double routeEntryOrbitRadius;
extern bool orbitingDestination;
extern double shipOrbitAngle;
extern double shipOrbitRadius;
extern int score;
extern int coins;
extern int lockedEnemyIndex;
extern int scanningMoonIndex;
extern double moonScanElapsed;
extern bool moonScanComplete;
extern ScreenState screenState;
extern bool hasSavedGame;
extern bool hasActiveSession;
extern bool fullscreenEnabled;
extern double musicVolume;
extern double sfxVolume;
extern bool showHelp;
extern bool showJournal;
extern bool rewardClaimed[DISCOVERY_COUNT];
extern std::vector<std::string> journalEntries;
extern std::string routeStatus;
extern std::vector<ArrivalEffect> arrivalEffects;
extern std::deque<TrailPoint> shipTrail;
extern std::vector<Particle> collisionParticles;
extern std::vector<EnemyShip> enemyShips;
extern std::vector<Projectile> playerProjectiles;
extern std::vector<Projectile> enemyProjectiles;
extern bool radarActive;
extern RadarTargetType radarLockedType;
extern int radarLockedIndex;
extern double radarSweepAngle;
extern double radarAcquireElapsed;
extern std::vector<GuidedMissile> guidedMissiles;
extern std::vector<WorldPoint> radarMissilePreviewPath;
extern int kr1EAmmo;
extern int kr1EMaxAmmo;
extern int kr1BAmmo;
extern int kr1BMaxAmmo;
extern double kr1EReloadTimer;
extern double kr1BReloadTimer;
extern double missileLaunchCooldown;
extern int kr1ERackUpgradeLevel;
extern int kr1BBombBayUpgradeLevel;
extern double weaponCooldown;
extern int engineUpgradeLevel;
extern int weaponUpgradeLevel;
extern int laserUpgradeLevel;
extern int targetLockUpgradeLevel;
extern int vectoredThrusterUpgradeLevel;
extern int reinforcedHullUpgradeLevel;
extern int deflectorShieldUpgradeLevel;
extern int quantumScannerUpgradeLevel;
extern int bountyDiscoveryMagnetUpgradeLevel;
extern double shipTurnUpgradeMultiplier;
extern double ionBoostMultiplier;
extern double laserProjectileSpeedMultiplier;
extern double laserDamageMultiplier;
extern double scanSpeedMultiplier;
extern double scanRangeMultiplier;
extern double enemyAutoLockRange;
extern double engineSpeedMultiplier;
extern double weaponFireRateMultiplier;
extern double laserProjectileLifetime;
extern std::uint32_t particleRandomState;
// Active-system tables (see system_generator.h). Defaults reproduce classic Sol.
extern int activePlanetCount;
extern int activeMoonCount;
extern int planetTextureSlot[PLANET_COUNT];   // index into RenderAssets::planetTextures
extern int moonTextureSlot[MOON_COUNT];       // index into RenderAssets::moonTextures
extern std::string planetNameStorage[PLANET_COUNT]; // owns Planet::name for generated bodies
extern std::string moonNameStorage[MOON_COUNT];

} // namespace solar
#endif
