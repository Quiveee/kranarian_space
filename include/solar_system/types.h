#ifndef SOLAR_SYSTEM_TYPES_H
#define SOLAR_SYSTEM_TYPES_H

#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif
#include <SDL.h>
#include <SDL_ttf.h>

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <limits>
#include <queue>
#include <utility>
#include <deque>
#include <string>
#include <vector>

namespace solar {

constexpr double PI = 3.14159265358979323846;
constexpr double ORBIT_BASE_TIME_SCALE = 0.06;
constexpr int PLANET_COUNT = 8;
constexpr int MOON_COUNT = 9;
constexpr int DESTINATION_COUNT = PLANET_COUNT + MOON_COUNT;
constexpr int DISCOVERY_COUNT = DESTINATION_COUNT + 1;
constexpr int JOURNAL_CACHE_COUNT = DISCOVERY_COUNT + 3;
constexpr double SHIP_HALF_WIDTH = 0.76;
constexpr double SHIP_HALF_LENGTH = 1.55;
constexpr double SHIP_ORBIT_SPEED = 2.2; // 56% slower orbital motion for smoother close orbits.
constexpr double SHIP_MOVE_SPEED = 128.0; // 0.4x the former 1.0 cruise speed, retaining weighty handling.
constexpr double LASER_PROJECTILE_SPEED = 2500.0; // Independent of ship cruise-speed tuning.
constexpr double LASER_PROJECTILE_LIFETIME = 1.0;
constexpr double SHIP_BOOST_DURATION = 1.35;
constexpr double SHIP_BOOST_COOLDOWN = 10.0;
constexpr double SHIP_BOOST_MULTIPLIER = 8.0;
constexpr double ENEMY_DETECTION_RANGE = 280.0;
constexpr int ENEMY_COUNT = 3;
constexpr int ENEMY_PLANET_IMPACT_HP = 5;
constexpr double MOON_SCAN_SECONDS = 5.0;
constexpr double SHIP_MAX_TURN_RATE = 2.2; // radians per real-time second at balanced 1x handling
constexpr double SHIP_TURN_ACCELERATION = 8.0;
constexpr double SHIP_TURN_DAMPING = 3.2;

struct Point { int x; int y; };
struct WorldPoint { double x; double z; };
struct WorldPoint3 { double x; double y; double z; };
struct ProjectedPoint { double x; double y; double depth; };

struct Planet {
    double orbitRadius;
    double baseSize;
    double speed;
    double angle;
    double rotationAngle;
    double rotationSpeed;
    SDL_Color color;
    const char* name;
    Point lastScreenPos;
    int lastScreenRadius;
    double lastDepth;
};

struct Moon {
    int parentPlanet;
    double orbitRadius;
    double baseSize;
    double speed;
    double angle;
    double rotationAngle;
    double rotationSpeed;
    const char* name;
    Point lastScreenPos;
    int lastScreenRadius;
    double lastDepth;
};

struct RenderItem {
    int id;
    double depth;
    Point screenPos;
    int radius;
    SDL_Color color;
    SDL_Color borderColor;
};

struct ArrivalEffect {
    double x;
    double z;
    double baseRadius;
    double life;
    double maxLife;
    bool fiery = false;
    bool seismic = false;
};
struct TrailPoint {
    double x;
    double z;
    double life;
    double maxLife;
};
struct Particle {
    double x;
    double z;
    double vx;
    double vz;
    double life;
    double maxLife;
    double size;
    SDL_Color color;
};
struct EnemyShip {
    WorldPoint position;
    double heading;
    double speed;
    double radius;
    bool active;
    double wobble;
    double hullIntegrity;          // Supports fractional Heavy Plasma laser damage.
    int planetImpactIntegrity;
    double respawnTimer;
    double planetHitCooldown;
    double patrolRadius;
    double orbitDirection;
    double shipContactCooldown;
    double weaponCooldown;
    bool hasDetectedPlayer;
    Point lastScreenPos;
    int lastScreenRadius;
};
enum class RadarTargetType { None = -1, EnemyShip = 0, Moon = 1 };
enum class MissileVariant { Kr1E = 0, Kr1B = 1 };

struct GuidedMissile {
    WorldPoint position = {0.0, 0.0};
    WorldPoint velocity = {0.0, 0.0};
    double heading = 0.0;
    double speed = 600.0;
    double maxTurnRate = 16.0;
    double life = 14.0;
    double maxLife = 14.0;
    double replanElapsed = 0.0;
    double trailSampleElapsed = 0.0;
    int targetIndex = -1;
    MissileVariant variant = MissileVariant::Kr1E;
    std::size_t routeIndex = 0;
    bool active = true;
    bool enemyOwned = false;
    std::vector<WorldPoint> route;
    std::vector<WorldPoint> trail;
};

struct Projectile {
    WorldPoint position;
    WorldPoint velocity;
    double life;       // Remaining real-world seconds, independent of orbital time.
    double maxLife;
    SDL_Color color;
};

// OBJ data is expanded to a triangle list at load time. Each vertex retains
// its own UV/normal, so custom meshes need no runtime scripting or GPU API.
struct ModelVertex {
    WorldPoint3 position;
    WorldPoint3 normal;
    float u;
    float v;
};
struct ObjModel {
    std::vector<ModelVertex> triangleVertices;
    std::string sourcePath;
    bool loaded = false;
};

struct TextCache {
    std::string value;
    SDL_Texture* texture = nullptr;
    int width = 0;
    int height = 0;
};

enum class PlatformKind { Windows, Linux, Other };
enum class ScreenState { MainMenu, Settings, AdvancedSettings, Playing, Paused, Mods };

struct Star {
    float x;
    float y;
    float brightness;
    float phase;
    float twinkleSpeed;
    int size;
};
struct SurfaceMap {
    int width = 0;
    int height = 0;
    std::vector<SDL_Color> pixels;
};
struct Meteor {
    double radius;
    double angle;
    double height;
    double size;
    double spin;
    double orbitSpeed;
};
struct RenderAssets {
    SDL_Texture* planetTextures[PLANET_COUNT] = {};
    SDL_Texture* blurredPlanetTextures[PLANET_COUNT] = {};
    SurfaceMap planetMaps[PLANET_COUNT];
    SDL_Texture* moonTextures[MOON_COUNT] = {};
    SurfaceMap moonMaps[MOON_COUNT];
    SDL_Texture* sunTexture = nullptr;
    SurfaceMap sunMap;
    SDL_Texture* sunGlowTexture = nullptr;
    SDL_Texture* selectionGlowTexture = nullptr;
    SDL_Texture* shipGlowTexture = nullptr;
    SDL_Texture* engineGlowTexture = nullptr;
    SDL_Texture* shipTexture = nullptr;
    SDL_Texture* enemyTexture = nullptr;
    ObjModel sphereModel;
    ObjModel shipModel;
    ObjModel enemyModel;
    std::string modsRoot;
    std::vector<Star> stars;
    std::vector<Meteor> meteors;
};


} // namespace solar

#endif
