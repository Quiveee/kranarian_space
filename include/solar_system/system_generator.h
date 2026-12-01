#ifndef SOLAR_SYSTEM_SYSTEM_GENERATOR_H
#define SOLAR_SYSTEM_SYSTEM_GENERATOR_H

#include "state.h"

#include <cstdint>
#include <string>
#include <vector>

namespace solar {

constexpr std::uint64_t CLASSIC_SEED = 0;      // Seeds 0 and 1 are both classic Sol.
constexpr int MAX_STARS = 2;
constexpr int MAX_MOONS_PER_PLANET = 3;
constexpr double MAX_SYSTEM_RADIUS = 860.0;    // Keeps everything inside the 1100-unit world clamp.
constexpr double SINGLE_STAR_RADIUS = 32.0;    // Matches the Sun radius hard-coded elsewhere.
constexpr int BELT_METEOR_COUNT = 360;

struct StarBody {
    WorldPoint position = {0.0, 0.0};   // Recomputed by UpdateSystemStars().
    double radius = SINGLE_STAR_RADIUS;
    double orbitRadius = 0.0;           // Distance from the barycenter (binary only).
    double phase = 0.0;                 // 0 for the primary, PI for the secondary.
    SDL_Color color = {255, 255, 255, 255}; // Multiplicative texture tint (white = untouched).
    std::string name = "SUN";
};

enum class StarType { Single, Binary, RedDwarf, BlueGiant };

struct SystemInfo {
    std::uint64_t seed = 0;
    StarType starType = StarType::Single;
    bool classic = true;
    bool binary = false;
    bool asteroidBelt = false;
    std::string name = "Sol";           // Star / system base name.
    std::string designation = "Sol";    // e.g. "Kranar-16"; planets append b, c, d...
    int starCount = 1;
    StarBody stars[MAX_STARS];
    double binaryAngle = 0.0;
    double binarySpeed = 0.0;
    double centralClearance = SINGLE_STAR_RADIUS; // Disc around origin covering every star.
    double beltInner = 0.0;
    double beltOuter = 0.0;
    double patrolRadius = 0.0;          // 0 = use legacy enemy patrol behaviour (classic).
    double outerRadius = 700.0;         // Outer edge of the outermost body.
    WorldPoint entryPoint = {-420.0, 150.0};
    double entryHeading = 0.0;
};

struct GeneratedPlanet {
    Planet body;
    int textureSlot;      // Index into RenderAssets::planetTextures (0..PLANET_COUNT-1)
    std::string name;
};

struct GeneratedMoon {
    Moon body;
    int textureSlot;      // Index into RenderAssets::moonTextures (0..MOON_COUNT-1)
    std::string name;
};

struct GeneratedSystem {
    SystemInfo info;
    std::vector<GeneratedPlanet> planets;
    std::vector<GeneratedMoon> moons;
    std::vector<Meteor> meteors;        // Empty for generated systems without a belt.
};

extern SystemInfo currentSystem;

// --- Pure helpers (no global state touched) ---------------------------------
bool IsClassicSeed(std::uint64_t seed);
bool IsPerfectSquareSeed(std::uint64_t seed);
bool ParseSystemId(const std::string& text, std::uint64_t& outSeed); // digits only, <= 19 digits
std::uint64_t RandomSeed();                    // NON-deterministic; for the Random button only
std::string SeedTagString(std::uint64_t seed); // "[Binary Star] [Asteroid Belt]" preview
std::string StarTypeName(StarType type);
GeneratedSystem GenerateSystem(std::uint64_t seed); // Deterministic.
std::uint64_t SystemSignature(const GeneratedSystem& system); // Hash for determinism tests.

// --- Runtime ----------------------------------------------------------------
// Call once, right after InitializeRenderAssets() and before anything mutates
// planets[] / moons[]. Snapshots classic Sol and remembers the assets pointer.
void InitializeSystemGenerator(RenderAssets& assets);

// Generates, applies and enters a system: clears projectiles/locks/routes,
// swaps per-system progress, rebuilds the belt, re-seeds enemies and places the
// ship at the outer entry point facing inward.
void WarpToSystem(std::uint64_t seed);

void UpdateSystemStars(double simulationDelta);         // Advances the binary orbit.
int StarOverlapping(double x, double z, double radius); // Star index hit by a circle, or -1.

std::string SystemHeadline();   // "SYSTEM 16  |  Kranar-16"
std::string SystemTagString();  // "[Binary Star] [Asteroid Belt]" (may be empty)
int DiscoverableCount();        // planets + moons + central star

// Save wrappers: progress persisted to disk is always classic-Sol progress.
bool SavePersistentProgress();
void ResetSystemProgress();     // Call right after StartNewGame().

} // namespace solar

#endif