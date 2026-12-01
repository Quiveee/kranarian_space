#include "solar_system/system_generator.h"
#include "solar_system/solar_system.h"
#include "solar_system/combat.h"
#include "solar_system/save.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iostream>
#include <map>
#include <random>

namespace solar {

SystemInfo currentSystem;

namespace {

typedef std::mt19937_64 Rng;

// Portable draws. NOTE: never put two draws in one expression; C++ does not
// specify operand evaluation order and the seed must mean the same thing on
// every compiler.
double Uniform01(Rng& rng) {
    return static_cast<double>(rng() >> 11) * (1.0 / 9007199254740992.0);
}
double UniformReal(Rng& rng, double lo, double hi) {
    return lo + (hi - lo) * Uniform01(rng);
}
int UniformInt(Rng& rng, int lo, int hi) { // inclusive
    const std::uint64_t span = static_cast<std::uint64_t>(hi - lo) + 1u;
    return lo + static_cast<int>(rng() % span);
}
template <typename T>
void ShuffleVec(Rng& rng, std::vector<T>& v) {
    for (std::size_t i = v.size(); i > 1; --i) {
        const std::size_t j = static_cast<std::size_t>(UniformInt(rng, 0, static_cast<int>(i) - 1));
        std::swap(v[i - 1], v[j]);
    }
}

std::string MakeSyllableName(Rng& rng, int syllables) {
    static const char* const onsets[] = {"kr","th","v","z","n","dr","sh","qu","l","m",
                                         "k","tr","br","gl","f","x","s","r","ph","ch"};
    static const char* const vowels[] = {"a","e","i","o","u","ae","ia","ou","y"};
    static const char* const codas[]  = {"n","r","s","th","x","l","m","k","d",""};
    const int onsetCount = static_cast<int>(sizeof(onsets) / sizeof(onsets[0]));
    const int vowelCount = static_cast<int>(sizeof(vowels) / sizeof(vowels[0]));
    const int codaCount  = static_cast<int>(sizeof(codas) / sizeof(codas[0]));
    std::string name;
    for (int i = 0; i < syllables; ++i) {
        name += onsets[UniformInt(rng, 0, onsetCount - 1)];
        name += vowels[UniformInt(rng, 0, vowelCount - 1)];
        const bool last = (i == syllables - 1);
        if (last || UniformInt(rng, 0, 2) == 0) name += codas[UniformInt(rng, 0, codaCount - 1)];
    }
    name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    return name;
}

std::string BuildTagString(bool binary, bool belt) {
    std::string tags;
    if (binary) tags += "[Binary Star]";
    if (belt) {
        if (!tags.empty()) tags += " ";
        tags += "[Asteroid Belt]";
    }
    return tags;
}

// ---- Classic Sol snapshot ---------------------------------------------------
struct ClassicSnapshot {
    bool captured;
    std::vector<Planet> planets;
    std::vector<Moon> moons;
    std::vector<Meteor> meteors;
    ClassicSnapshot() : captured(false) {}
};
ClassicSnapshot g_classic;
RenderAssets* g_assets = nullptr;

void CaptureClassic() {
    g_classic.planets.assign(planets, planets + PLANET_COUNT);
    g_classic.moons.assign(moons, moons + MOON_COUNT);
    g_classic.meteors.clear();
    if (g_assets != nullptr) g_classic.meteors = g_assets->meteors;
    g_classic.captured = true;
}
void EnsureClassic() { if (!g_classic.captured) CaptureClassic(); }

GeneratedSystem BuildClassicSystem(std::uint64_t seed) {
    EnsureClassic();
    GeneratedSystem sys;
    SystemInfo& info = sys.info;
    info.seed = seed;
    info.classic = true;
    info.binary = false;
    info.starType = StarType::Single;
    info.name = "Sol";
    info.designation = "Sol";
    info.starCount = 1;
    info.stars[0].name = "SUN";
    info.centralClearance = SINGLE_STAR_RADIUS;
    info.patrolRadius = 0.0;
    info.entryPoint = initialShipPosition;
    info.entryHeading = 0.0;

    double outer = 0.0;
    for (std::size_t i = 0; i < g_classic.planets.size(); ++i) {
        GeneratedPlanet gp;
        gp.body = g_classic.planets[i];
        gp.textureSlot = static_cast<int>(i);
        gp.name = gp.body.name != nullptr ? gp.body.name : "Planet";
        outer = std::max(outer, gp.body.orbitRadius + gp.body.baseSize);
        sys.planets.push_back(gp);
    }
    for (std::size_t i = 0; i < g_classic.moons.size(); ++i) {
        GeneratedMoon gm;
        gm.body = g_classic.moons[i];
        gm.textureSlot = static_cast<int>(i);
        gm.name = gm.body.name != nullptr ? gm.body.name : "Moon";
        const double reach = g_classic.planets[static_cast<std::size_t>(gm.body.parentPlanet)].orbitRadius +
                             gm.body.orbitRadius + gm.body.baseSize;
        outer = std::max(outer, reach);
        sys.moons.push_back(gm);
    }
    info.outerRadius = outer;

    sys.meteors = g_classic.meteors;
    info.asteroidBelt = !sys.meteors.empty();
    if (info.asteroidBelt) {
        double lo = sys.meteors[0].radius, hi = sys.meteors[0].radius;
        for (std::size_t i = 1; i < sys.meteors.size(); ++i) {
            lo = std::min(lo, sys.meteors[i].radius);
            hi = std::max(hi, sys.meteors[i].radius);
        }
        info.beltInner = lo;
        info.beltOuter = hi;
    }
    return sys;
}

// ---- Procedural generation --------------------------------------------------
GeneratedSystem BuildProceduralSystem(std::uint64_t seed) {
    EnsureClassic();
    Rng rng(seed);
    GeneratedSystem sys;
    SystemInfo& info = sys.info;
    info.seed = seed;
    info.classic = false;
    info.binary = IsPerfectSquareSeed(seed);
    info.starType = info.binary ? StarType::Binary :
        ((seed % 7u) == 0u ? StarType::BlueGiant :
         ((seed % 5u) == 0u ? StarType::RedDwarf : StarType::Single));
    info.asteroidBelt = (seed % 4u) == 0u;

    // Names -------------------------------------------------------------------
    const std::string baseName = MakeSyllableName(rng, UniformInt(rng, 2, 3));
    info.name = baseName;
    info.designation = baseName + "-" + std::to_string(seed % 100000u);

    // Stars -------------------------------------------------------------------
    // The tint is multiplied onto the (yellow) sun texture, so only warm hues
    // are reachable. Cool/blue stars would need an extra sun texture.
    static const SDL_Color tints[5] = {
        {255, 255, 255, 255}, {255, 205, 135, 255}, {255, 155, 95, 255},
        {235, 100, 75, 255},  {255, 235, 190, 255}
    };
    const int tint0 = UniformInt(rng, 0, 4);
    if (!info.binary) {
        info.starCount = 1;
        info.stars[0].radius = SINGLE_STAR_RADIUS;
        info.stars[0].color = tints[tint0];
        if (info.starType == StarType::RedDwarf) {
            info.stars[0].radius = 24.0;
            info.stars[0].color = SDL_Color{255, 116, 82, 255};
        } else if (info.starType == StarType::BlueGiant) {
            info.stars[0].radius = 38.0;
            info.stars[0].color = SDL_Color{145, 190, 255, 255};
        }
        info.stars[0].name = baseName;
        info.centralClearance = info.stars[0].radius;
    } else {
        info.starCount = 2;
        const double r1 = UniformReal(rng, 27.0, 34.0);
        const double r2 = UniformReal(rng, 14.0, 22.0);      // always clearly smaller
        const double separation = UniformReal(rng, 78.0, 118.0); // > r1 + r2 + 12 always
        const int tint1 = (tint0 + 1 + UniformInt(rng, 0, 3)) % 5; // guaranteed different
        const double m1 = r1 * r1, m2 = r2 * r2;
        const double a1 = separation * m2 / (m1 + m2);
        const double a2 = separation - a1;
        info.stars[0].radius = r1;  info.stars[0].orbitRadius = a1;  info.stars[0].phase = 0.0;
        info.stars[0].color = tints[tint0];  info.stars[0].name = baseName + " A";
        info.stars[1].radius = r2;  info.stars[1].orbitRadius = a2;  info.stars[1].phase = PI;
        info.stars[1].color = tints[tint1];  info.stars[1].name = baseName + " B";
        info.binaryAngle = UniformReal(rng, 0.0, 2.0 * PI);
        info.binarySpeed = UniformReal(rng, 0.008, 0.016);
        info.centralClearance = std::max(a1 + r1, a2 + r2) + 6.0;
    }

    // Planet drafts -------------------------------------------------------------
    struct Draft {
        bool gas;
        int slot;
        double size;
        int moonCount;
        std::vector<double> moonOrbit;
        std::vector<double> moonSize;
        double reach;
    };
    std::vector<Draft> drafts;
    int n = UniformInt(rng, 2, PLANET_COUNT);

    std::vector<int> rockyPool, gasPool;
    for (int s = 0; s < 4; ++s) { rockyPool.push_back(s); gasPool.push_back(4 + s); }
    ShuffleVec(rng, rockyPool);
    ShuffleVec(rng, gasPool);

    int totalMoons = 0;
    for (int i = 0; i < n; ++i) {
        Draft d;
        const double t = n > 1 ? static_cast<double>(i) / (n - 1) : 0.0;
        bool wantGas = Uniform01(rng) < 0.12 + 0.68 * t; // inner = rocky, outer = giants
        if (wantGas && gasPool.empty()) wantGas = false;
        else if (!wantGas && rockyPool.empty()) wantGas = true;
        std::vector<int>& pool = wantGas ? gasPool : rockyPool;
        d.slot = pool.back();
        pool.pop_back();
        d.gas = wantGas;
        d.size = wantGas ? UniformReal(rng, 10.0, 16.5) : UniformReal(rng, 4.5, 9.5);
        const double roll = Uniform01(rng);
        int m = roll < 0.30 ? 0 : (roll < 0.60 ? 1 : (roll < 0.85 ? 2 : MAX_MOONS_PER_PLANET));
        if (d.size < 6.0) m = std::min(m, 1);
        d.moonCount = m;
        d.reach = 0.0;
        totalMoons += m;
        drafts.push_back(d);
    }
    // Global moon budget (array capacity): trim random moon-bearing planets.
    while (totalMoons > MOON_COUNT) {
        std::vector<int> candidates;
        for (int i = 0; i < n; ++i) if (drafts[i].moonCount > 0) candidates.push_back(i);
        const int pick = candidates[static_cast<std::size_t>(
            UniformInt(rng, 0, static_cast<int>(candidates.size()) - 1))];
        --drafts[pick].moonCount;
        --totalMoons;
    }
    // Moon lanes + planet reach (planet body or outermost moon, whichever is larger).
    for (int i = 0; i < n; ++i) {
        Draft& d = drafts[i];
        double edgeR = d.size;
        for (int k = 0; k < d.moonCount; ++k) {
            double msize = UniformReal(rng, 1.3, 3.6);
            msize = std::min(msize, std::max(1.2, 0.42 * d.size));
            const double gap = UniformReal(rng, 2.5, 6.0);
            const double orbit = edgeR + msize + gap;
            d.moonOrbit.push_back(orbit);
            d.moonSize.push_back(msize);
            edgeR = orbit + msize;
        }
        d.reach = edgeR + 2.0;
    }

    // Orbital layout ------------------------------------------------------------
    // Every planet owns the band [r - reach, r + reach]; bands never overlap and
    // the innermost band starts outside centralClearance (covers both suns).
    const double kMinMargin = 16.0;
    const double kBeltPad = 18.0;
    const double beltWidth = info.asteroidBelt ? UniformReal(rng, 36.0, 64.0) : 0.0;
    const double beltSpan = info.asteroidBelt ? beltWidth + 2.0 * kBeltPad : 0.0;

    const auto minimumExtent = [&](int count) -> double {
        double total = info.centralClearance + beltSpan;
        for (int i = 0; i < count; ++i) total += kMinMargin + 2.0 * drafts[i].reach;
        return total;
    };
    while (n > 2 && minimumExtent(n) > MAX_SYSTEM_RADIUS) --n; // drop outermost planets that don't fit
    drafts.resize(static_cast<std::size_t>(n));

    // Belt sits in the gap after planet `beltAfter` (outer half of the system).
    const int beltAfter = info.asteroidBelt
        ? UniformInt(rng, std::max(0, n / 2 - 1), n - 2) : -1;

    std::vector<double> weights(static_cast<std::size_t>(n));
    double weightSum = 0.0;
    for (int i = 0; i < n; ++i) {
        weights[i] = UniformReal(rng, 0.25, 1.0);
        weightSum += weights[i];
    }
    const double totalMin = minimumExtent(n);
    const double targetOuter = UniformReal(rng, 0.55, 1.0) * MAX_SYSTEM_RADIUS;
    const double extraTotal = std::max(0.0, targetOuter - totalMin);

    std::vector<double> radius(static_cast<std::size_t>(n));
    double edge = info.centralClearance;
    double widestGap = -1.0, lanePatrol = 0.0;
    for (int i = 0; i < n; ++i) {
        const bool beltGap = info.asteroidBelt && i == beltAfter + 1;
        const double gap = kMinMargin + extraTotal * weights[i] / weightSum + (beltGap ? beltSpan : 0.0);
        if (beltGap) {
            const double center = edge + gap * 0.5;
            info.beltInner = center - beltWidth * 0.5;
            info.beltOuter = center + beltWidth * 0.5;
            info.patrolRadius = center;
        }
        if (i > 0 && gap > widestGap) { widestGap = gap; lanePatrol = edge + gap * 0.5; }
        radius[i] = edge + gap + drafts[i].reach;
        edge = radius[i] + drafts[i].reach;
    }
    info.outerRadius = edge;
    if (!info.asteroidBelt) info.patrolRadius = lanePatrol;

    // Assemble planets + moons --------------------------------------------------
    for (int i = 0; i < n; ++i) {
        const Draft& d = drafts[i];
        GeneratedPlanet gp;
        gp.body = Planet();
        gp.textureSlot = d.slot;
        gp.name = info.designation + static_cast<char>('b' + i);
        gp.body.orbitRadius = radius[i];
        gp.body.baseSize = d.size;
        const double speedJitter = UniformReal(rng, 0.85, 1.15);
        gp.body.speed = 0.035 * std::pow(75.0 / radius[i], 1.25) * speedJitter;
        gp.body.angle = UniformReal(rng, 0.0, 2.0 * PI);
        gp.body.rotationAngle = 0.0;
        const double spinMag = UniformReal(rng, 0.003, 0.022);
        const double spinSign = Uniform01(rng) < 0.15 ? -1.0 : 1.0;
        gp.body.rotationSpeed = spinMag * spinSign;
        gp.body.color = static_cast<std::size_t>(d.slot) < g_classic.planets.size()
            ? g_classic.planets[static_cast<std::size_t>(d.slot)].color
            : SDL_Color{150, 150, 150, 255};
        sys.planets.push_back(gp);

        for (int k = 0; k < d.moonCount; ++k) {
            GeneratedMoon gm;
            gm.body = Moon();
            gm.textureSlot = UniformInt(rng, 0, MOON_COUNT - 1);
            gm.name = MakeSyllableName(rng, 2);
            gm.body.parentPlanet = i;
            gm.body.orbitRadius = d.moonOrbit[static_cast<std::size_t>(k)];
            gm.body.baseSize = d.moonSize[static_cast<std::size_t>(k)];
            const double mag = UniformReal(rng, 0.14, 0.45);
            const double dir = Uniform01(rng) < 0.12 ? -1.0 : 1.0;
            gm.body.speed = mag * dir;
            gm.body.angle = UniformReal(rng, 0.0, 2.0 * PI);
            gm.body.rotationAngle = 0.0;
            const double rotMag = UniformReal(rng, 0.015, 0.036);
            gm.body.rotationSpeed = rotMag * dir;
            sys.moons.push_back(gm);
        }
    }

    // Asteroid belt -------------------------------------------------------------
    if (info.asteroidBelt) {
        sys.meteors.reserve(BELT_METEOR_COUNT);
        for (int i = 0; i < BELT_METEOR_COUNT; ++i) {
            const double u1 = Uniform01(rng);
            const double u2 = Uniform01(rng);              // averaged: denser mid-belt
            Meteor m = Meteor();
            m.radius = info.beltInner + (info.beltOuter - info.beltInner) * 0.5 * (u1 + u2);
            m.angle = UniformReal(rng, 0.0, 2.0 * PI);
            m.height = UniformReal(rng, -5.0, 5.0);
            m.size = UniformReal(rng, 0.7, 2.3);
            m.spin = UniformReal(rng, 0.0, 2.0 * PI);
            const double jitter = UniformReal(rng, 0.9, 1.1);
            m.orbitSpeed = 60.0 * 0.035 * std::pow(75.0 / m.radius, 1.25) * jitter;
            sys.meteors.push_back(m);
        }
    }

    // Entry point: outside every body, nose pointing at the barycenter ----------
    const double entryAngle = UniformReal(rng, 0.0, 2.0 * PI);
    const double entryRadius = info.outerRadius + 60.0;
    info.entryPoint.x = std::cos(entryAngle) * entryRadius;
    info.entryPoint.z = std::sin(entryAngle) * entryRadius;
    info.entryHeading = std::atan2(-info.entryPoint.z, -info.entryPoint.x);
    return sys;
}

// ---- Apply to the live game state -------------------------------------------
void ApplyGeneratedSystem(const GeneratedSystem& sys) {
    activePlanetCount = std::min(static_cast<int>(sys.planets.size()), PLANET_COUNT);
    activeMoonCount = std::min(static_cast<int>(sys.moons.size()), MOON_COUNT);

    for (int i = 0; i < PLANET_COUNT; ++i) {
        if (i < activePlanetCount) {
            planets[i] = sys.planets[static_cast<std::size_t>(i)].body;
            planetNameStorage[i] = sys.planets[static_cast<std::size_t>(i)].name;
            planetTextureSlot[i] = sys.planets[static_cast<std::size_t>(i)].textureSlot;
        } else { // dormant: zero-size body parked at the barycenter
            Planet dormant = Planet();
            dormant.color = {90, 90, 90, 255};
            planets[i] = dormant;
            planetNameStorage[i] = "(inactive)";
            planetTextureSlot[i] = i;
        }
        planets[i].name = planetNameStorage[i].c_str(); // set AFTER the string is assigned
    }
    for (int i = 0; i < MOON_COUNT; ++i) {
        if (i < activeMoonCount) {
            moons[i] = sys.moons[static_cast<std::size_t>(i)].body;
            moonNameStorage[i] = sys.moons[static_cast<std::size_t>(i)].name;
            moonTextureSlot[i] = sys.moons[static_cast<std::size_t>(i)].textureSlot;
        } else {
            Moon dormant = Moon();
            dormant.parentPlanet = 0;
            moons[i] = dormant;
            moonNameStorage[i] = "(inactive)";
            moonTextureSlot[i] = i;
        }
        moons[i].name = moonNameStorage[i].c_str();
    }
    currentSystem = sys.info;
    UpdateSystemStars(0.0);
}

// ---- Per-system progress ------------------------------------------------------
struct ProgressSlot {
    bool claimed[DISCOVERY_COUNT];
    std::vector<std::string> journal;
};
std::map<std::uint64_t, ProgressSlot> g_progress;

std::uint64_t ProgressKey(const SystemInfo& info) { return info.classic ? CLASSIC_SEED : info.seed; }

void StashProgress(std::uint64_t key) {
    ProgressSlot& slot = g_progress[key]; // value-initialised on first use
    std::copy(rewardClaimed, rewardClaimed + DISCOVERY_COUNT, slot.claimed);
    slot.journal = journalEntries;
}
void RestoreProgress(std::uint64_t key) {
    ProgressSlot& slot = g_progress[key];
    std::copy(slot.claimed, slot.claimed + DISCOVERY_COUNT, rewardClaimed);
    journalEntries = slot.journal;
}

void ResetTransientFlightState() {
    playerProjectiles.clear();
    enemyProjectiles.clear();
    collisionParticles.clear();
    arrivalEffects.clear();
    shipTrail.clear();
    SelectEnemyTarget(-1);
    lockedEnemyIndex = -1;
    weaponCooldown = 0.0;

    autopilotEnabled = false;
    orbitingDestination = false;
    isGuidingShip = false;
    routeWaypoints.clear();
    routeWaypointIndex = 0;
    routeReplanElapsed = 0.0;
    routePlanetIndex = -2;
    selectedDestinationIndex = -2;
    focusedPlanet = -1;
    shipOrbitAngle = 0.0;
    shipOrbitRadius = 0.0;

    scanningMoonIndex = -1;
    moonScanElapsed = 0.0;
    moonScanComplete = false;
    shipOverlappingBody = -2;
    shipBoostTime = 0.0;
    cameraFollowShip = false;
    cameraShipYawOffset = 0.0;
}

} // namespace

// ---- Public: pure helpers -----------------------------------------------------
bool IsClassicSeed(std::uint64_t seed) { return seed <= 1u; }

bool IsPerfectSquareSeed(std::uint64_t seed) {
    std::uint64_t root = static_cast<std::uint64_t>(std::sqrt(static_cast<double>(seed)));
    if (root > 0xFFFFFFFFull) root = 0xFFFFFFFFull;
    while (root * root > seed) --root;
    while (root < 0xFFFFFFFFull && (root + 1) * (root + 1) <= seed) ++root;
    return root * root == seed;
}

bool ParseSystemId(const std::string& text, std::uint64_t& outSeed) {
    if (text.empty() || text.size() > 19) return false; // 19 digits can never overflow uint64
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9') return false;
        value = value * 10u + static_cast<std::uint64_t>(text[i] - '0');
    }
    outSeed = value;
    return true;
}

std::uint64_t RandomSeed() {
    static std::uint64_t counter = 0;
    std::uint64_t z = SDL_GetPerformanceCounter() ^
                      (static_cast<std::uint64_t>(SDL_GetTicks()) << 32) ^
                      (++counter * 0x9E3779B97F4A7C15ull);
    z += 0x9E3779B97F4A7C15ull; // splitmix64 finaliser
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= (z >> 31);
    if (z % 100u < 15u) { // 15%: pick a perfect square so binaries are actually discoverable
        const std::uint64_t k = 2u + (z >> 8) % 998u;
        return k * k;
    }
    return 2u + (z >> 12) % 999998u; // 2..999999
}

std::string SeedTagString(std::uint64_t seed) {
    if (IsClassicSeed(seed)) return BuildTagString(false, true); // Sol has its belt
    return BuildTagString(IsPerfectSquareSeed(seed), (seed % 4u) == 0u);
}

GeneratedSystem GenerateSystem(std::uint64_t seed) {
    return IsClassicSeed(seed) ? BuildClassicSystem(seed) : BuildProceduralSystem(seed);
}

std::uint64_t SystemSignature(const GeneratedSystem& s) {
    std::uint64_t h = 1469598103934665603ull;
    const auto mix = [&h](double v) {
        const std::int64_t q = static_cast<std::int64_t>(std::llround(v * 1.0e6));
        h ^= static_cast<std::uint64_t>(q);
        h *= 1099511628211ull;
    };
    mix(s.info.binary ? 1.0 : 0.0);
    mix(static_cast<double>(static_cast<int>(s.info.starType)));
    mix(s.info.asteroidBelt ? 1.0 : 0.0);
    mix(s.info.centralClearance);
    mix(s.info.outerRadius);
    mix(s.info.beltInner);
    mix(s.info.beltOuter);
    for (std::size_t i = 0; i < s.planets.size(); ++i) {
        mix(s.planets[i].body.orbitRadius); mix(s.planets[i].body.baseSize);
        mix(s.planets[i].body.speed);       mix(s.planets[i].textureSlot);
    }
    for (std::size_t i = 0; i < s.moons.size(); ++i) {
        mix(s.moons[i].body.parentPlanet);  mix(s.moons[i].body.orbitRadius);
        mix(s.moons[i].body.baseSize);      mix(s.moons[i].textureSlot);
    }
    mix(static_cast<double>(s.meteors.size()));
    return h;
}

// ---- Public: runtime ----------------------------------------------------------
void InitializeSystemGenerator(RenderAssets& assets) {
    g_assets = &assets;
    CaptureClassic();
    const GeneratedSystem classic = BuildClassicSystem(CLASSIC_SEED);
    currentSystem = classic.info;
    activePlanetCount = PLANET_COUNT;
    activeMoonCount = MOON_COUNT;
    UpdateSystemStars(0.0);
}

void WarpToSystem(std::uint64_t seed) {
    EnsureClassic();
    StashProgress(ProgressKey(currentSystem));

    const GeneratedSystem next = GenerateSystem(seed);
    ApplyGeneratedSystem(next);
    if (g_assets != nullptr) g_assets->meteors = next.meteors; // empty vector = no belt

    RestoreProgress(ProgressKey(currentSystem));
    ResetTransientFlightState();
    if (shipHealth <= 0) shipHealth = 3; // warping doubles as a respawn

    // Safe entry: outer edge, facing the barycenter.
    shipPosition = currentSystem.entryPoint;
    shipTarget = shipPosition;
    shipHeading = currentSystem.entryHeading;

    // Camera: whole-system view centred on the barycenter.
    focusOffsetX = 0.0;
    focusOffsetY = 0.0;
    focusOffsetZ = 0.0;
    const double zoom = currentSystem.classic
        ? 1.0 : std::max(0.45, std::min(1.0, 520.0 / currentSystem.outerRadius));
    targetZoom = zoom;
    currentZoom = zoom;

    InitializeEnemyShips(); // fresh intruders; see the combat.cpp note about patrolRadius

    const std::string tags = SystemTagString();
    routeStatus = "Warped to " + SystemHeadline() + (tags.empty() ? "" : "  " + tags);
    std::cout << "[system] " << SystemHeadline() << " " << tags
              << " planets=" << activePlanetCount << " moons=" << activeMoonCount
              << " signature=" << SystemSignature(next) << '\n';
}

void UpdateSystemStars(double simulationDelta) {
    SystemInfo& s = currentSystem;
    if (!s.binary) {
        s.stars[0].position = {0.0, 0.0};
        return;
    }
    s.binaryAngle = std::fmod(s.binaryAngle + s.binarySpeed * simulationDelta * 60.0, 2.0 * PI);
    for (int i = 0; i < s.starCount; ++i) {
        const double a = s.binaryAngle + s.stars[i].phase;
        s.stars[i].position = {s.stars[i].orbitRadius * std::cos(a),
                               s.stars[i].orbitRadius * std::sin(a)};
    }
}

int StarOverlapping(double x, double z, double radius) {
    for (int i = 0; i < currentSystem.starCount; ++i) {
        const double dx = x - currentSystem.stars[i].position.x;
        const double dz = z - currentSystem.stars[i].position.z;
        const double rr = currentSystem.stars[i].radius + radius;
        if (dx * dx + dz * dz <= rr * rr) return i;
    }
    return -1;
}

std::string SystemHeadline() {
    return "SYSTEM " + std::to_string(currentSystem.seed) + "  |  " + currentSystem.designation;
}
std::string SystemTagString() { return BuildTagString(currentSystem.binary, currentSystem.asteroidBelt); }

std::string StarTypeName(StarType type) {
    switch (type) {
        case StarType::Binary: return "Binary";
        case StarType::RedDwarf: return "Red Dwarf";
        case StarType::BlueGiant: return "Blue Giant";
        case StarType::Single:
        default: return "Single";
    }
}

int DiscoverableCount() { return activePlanetCount + activeMoonCount + 1; }

bool SavePersistentProgress() {
    if (currentSystem.classic) return SaveGame();
    // Generated system active: temporarily swap Sol's progress in so the save
    // file always describes the classic campaign, then swap back.
    ProgressSlot live = ProgressSlot();
    std::copy(rewardClaimed, rewardClaimed + DISCOVERY_COUNT, live.claimed);
    live.journal = journalEntries;
    ProgressSlot& classic = g_progress[CLASSIC_SEED];
    std::copy(classic.claimed, classic.claimed + DISCOVERY_COUNT, rewardClaimed);
    journalEntries = classic.journal;
    const bool ok = SaveGame();
    std::copy(live.claimed, live.claimed + DISCOVERY_COUNT, rewardClaimed);
    journalEntries = live.journal;
    return ok;
}

void ResetSystemProgress() { g_progress.clear(); }

} // namespace solar