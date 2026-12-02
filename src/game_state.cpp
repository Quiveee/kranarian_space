#include "solar_system/state.h"

namespace solar {

Planet planets[PLANET_COUNT] = {
    {75.0, 5.0, 0.0350, 0.0, 0.0, 0.0032, {180,180,180,255}, "Mercury", {0,0}, 0, 0.0},
    {130.0, 8.0, 0.0250, 1.0, 0.0, -0.0016, {220,160,60,255}, "Venus", {0,0}, 0, 0.0},
    {195.0, 9.0, 0.0180, 2.0, 0.0, 0.0100, {50,120,255,255}, "Earth", {0,0}, 0, 0.0},
    {260.0, 7.0, 0.0140, 3.5, 0.0, 0.0090, {200,60,40,255}, "Mars", {0,0}, 0, 0.0},
    {340.0, 16.0, 0.0080, 4.5, 0.0, 0.0220, {210,170,110,255}, "Jupiter", {0,0}, 0, 0.0},
    {455.0, 14.0, 0.0045, 0.7, 0.0, 0.0180, {218,184,125,255}, "Saturn", {0,0}, 0, 0.0},
    {570.0, 12.0, 0.0023, 2.3, 0.0, -0.0120, {113,207,211,255}, "Uranus", {0,0}, 0, 0.0},
    {690.0, 12.0, 0.0012, 4.0, 0.0, 0.0110, {61,104,221,255}, "Neptune", {0,0}, 0, 0.0}
};

Moon moons[MOON_COUNT] = {
    {2,13.0,2.7,0.20,0.5,0.0,0.030,"Luna",{0,0},0,0.0},
    {3,9.0,1.8,0.44,1.2,0.0,0.035,"Phobos",{0,0},0,0.0},
    {3,14.0,1.4,0.23,3.1,0.0,0.026,"Deimos",{0,0},0,0.0},
    {4,23.0,3.0,0.31,0.4,0.0,0.022,"Io",{0,0},0,0.0},
    {4,30.0,2.7,0.24,2.0,0.0,0.019,"Europa",{0,0},0,0.0},
    {4,39.0,3.6,0.17,4.0,0.0,0.015,"Ganymede",{0,0},0,0.0},
    {5,27.0,3.1,0.15,1.7,0.0,0.018,"Titan",{0,0},0,0.0},
    {5,18.0,1.6,0.25,3.3,0.0,0.027,"Enceladus",{0,0},0,0.0},
    {7,22.0,2.4,-0.13,5.0,0.0,-0.020,"Triton",{0,0},0,0.0}
};
int activePlanetCount = PLANET_COUNT;
int activeMoonCount = MOON_COUNT;
int planetTextureSlot[PLANET_COUNT] = {0,1,2,3,4,5,6,7};
int moonTextureSlot[MOON_COUNT] = {0,1,2,3,4,5,6,7,8};
std::string planetNameStorage[PLANET_COUNT];
std::string moonNameStorage[MOON_COUNT];

bool isDragging = false;
bool didDrag = false;
Point mouseDownPos = {0,0};
Point lastMousePos = {0,0};
double cameraYaw = 0.5;
double cameraPitch = -0.52;
bool cameraFollowShip = false;
double cameraShipYawOffset = 0.0;
double sunRotationAngle = 0.0;
int focusedPlanet = -1;
double currentZoom = 1.0;
double targetZoom = 1.0;
double focusOffsetX = 0.0;
double focusOffsetY = 0.0;
double focusOffsetZ = 0.0;
bool isPaused = false;
bool orbitMotionEnabled = true;
bool fastForwardOrbits = false;
bool isGuidingShip = false;
WorldPoint shipPosition = {-420.0,150.0};
WorldPoint shipTarget = shipPosition;
WorldPoint shipVelocity = {0.0, 0.0};
double shipCruiseSpeed = SHIP_MOVE_SPEED;
const WorldPoint initialShipPosition = {-420.0,150.0};
double shipHeading = 0.0;
double shipTurnRate = 0.0;
double shipBoostTime = 0.0;
double shipBoostCooldown = 0.0;
int shipHealth = 3;
int shipMaxHealth = 3;
double shipShield = 0.0;
double shipMaxShield = 0.0;
double shieldRegenDelaySeconds = 0.0;
double warpCellTime = 0.0;
bool warpCellPendingActivation = false;
int shipOverlappingBody = -2;
bool autopilotEnabled = false;
int routePlanetIndex = -2;
int selectedDestinationIndex = -2;
std::vector<WorldPoint> routeWaypoints;
std::size_t routeWaypointIndex = 0;
WorldPoint routeApproachDirection = {1.0,0.0};
double routeReplanElapsed = 0.0;
double routeMinimumTurningRadius = 100.0;
double routeLookaheadDistance = 80.0;
double autopilotThrottle = 1.0;
double routeOrbitDirection = 1.0;
WorldPoint routeOrbitCenter = {0.0, 0.0};
double routeEntryOrbitRadius = 82.0;
bool orbitingDestination = false;
double shipOrbitAngle = 0.0;
double shipOrbitRadius = 0.0;
int score = 0;
int coins = 0;
int lockedEnemyIndex = -1;
int scanningMoonIndex = -1;
double moonScanElapsed = 0.0;
bool moonScanComplete = false;
ScreenState screenState = ScreenState::MainMenu;
bool hasSavedGame = false;
bool hasActiveSession = false;
bool fullscreenEnabled = false;
double musicVolume = 0.55;
double sfxVolume = 0.75;
bool showHelp = true;
bool showJournal = false;
bool rewardClaimed[DISCOVERY_COUNT] = {};
std::vector<std::string> journalEntries;
std::string routeStatus = "Click a planet or moon to plot a route";
std::vector<ArrivalEffect> arrivalEffects;
std::deque<TrailPoint> shipTrail;
std::vector<Particle> collisionParticles;
std::vector<EnemyShip> enemyShips;
std::vector<Projectile> playerProjectiles;
std::vector<Projectile> enemyProjectiles;
bool radarUnlocked = false;
bool radarActive = false;
RadarTargetType radarLockedType = RadarTargetType::None;
int radarLockedIndex = -1;
double radarSweepAngle = 0.0;
double radarAcquireElapsed = 0.0;
std::vector<GuidedMissile> guidedMissiles;
std::vector<WorldPoint> radarMissilePreviewPath;
bool routePathfindingActive = false;
double routePathfindingProgress = 0.0;
int kr1EAmmo = 1;
int kr1EMaxAmmo = 1;
int kr1BAmmo = 1;
int kr1BMaxAmmo = 1;
double kr1EReloadTimer = 0.0;
double kr1BReloadTimer = 0.0;
double missileLaunchCooldown = 0.0;
int kr1ERackUpgradeLevel = 0;
int kr1BBombBayUpgradeLevel = 0;
double weaponCooldown = 0.0;
int engineUpgradeLevel = 0;
int weaponUpgradeLevel = 0;
int laserUpgradeLevel = 0;
int targetLockUpgradeLevel = 0;
int vectoredThrusterUpgradeLevel = 0;
int reinforcedHullUpgradeLevel = 0;
int deflectorShieldUpgradeLevel = 0;
int quantumScannerUpgradeLevel = 0;
int bountyDiscoveryMagnetUpgradeLevel = 0;
double shipTurnUpgradeMultiplier = 1.0;
double ionBoostMultiplier = 1.0;
double laserProjectileSpeedMultiplier = 1.0;
double laserDamageMultiplier = 1.0;
double scanSpeedMultiplier = 1.0;
double scanRangeMultiplier = 1.0;
double enemyAutoLockRange = 160.0;
double engineSpeedMultiplier = 1.0;
double weaponFireRateMultiplier = 1.0;
double laserProjectileLifetime = LASER_PROJECTILE_LIFETIME;
std::uint32_t particleRandomState = 0xA53C91E7u;

} // namespace solar
