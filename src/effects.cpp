#include "solar_system/effects.h"
#include <cmath>

namespace solar {

std::uint32_t NextParticleRandom() {
    particleRandomState = particleRandomState * 1664525u + 1013904223u;
    return particleRandomState;
}

double ParticleRandom01() {
    return static_cast<double>(NextParticleRandom() & 0x00FFFFFFu) / 16777215.0;
}

void SpawnCollisionBurst(double x, double z) {
    const int count = 34;
    for (int i = 0; i < count; ++i) {
        const double angle = (2.0 * PI * i / count) + (ParticleRandom01() - 0.5) * 0.35;
        const double speed = 35.0 + ParticleRandom01() * 95.0;
        const double life = 0.45 + ParticleRandom01() * 0.65;
        const bool yellow = (i % 3 == 0) || (ParticleRandom01() > 0.58);
        Particle particle;
        particle.x = x;
        particle.z = z;
        particle.vx = std::cos(angle) * speed;
        particle.vz = std::sin(angle) * speed;
        particle.life = life;
        particle.maxLife = life;
        particle.size = 1.3 + ParticleRandom01() * 2.4;
        particle.color = yellow ? SDL_Color{255, 211, 76, 255}
                                : SDL_Color{255, 126, 35, 255};
        collisionParticles.push_back(particle);
    }
}


void SpawnRewardBurst(double x, double z) {
    const int count = 52;
    for (int i = 0; i < count; ++i) {
        const double angle = (2.0 * PI * i / count) + (ParticleRandom01() - 0.5) * 0.55;
        const double speed = 28.0 + ParticleRandom01() * 105.0;
        const double life = 0.75 + ParticleRandom01() * 0.75;
        const int colorKind = i % 4;
        const SDL_Color colors[4] = {
            {255, 220, 105, 255}, {255, 174, 65, 255},
            {105, 218, 255, 255}, {190, 145, 255, 255}
        };
        Particle particle;
        particle.x = x;
        particle.z = z;
        particle.vx = std::cos(angle) * speed;
        particle.vz = std::sin(angle) * speed;
        particle.life = life;
        particle.maxLife = life;
        particle.size = 1.7 + ParticleRandom01() * 2.7;
        particle.color = colors[colorKind];
        collisionParticles.push_back(particle);
    }
}


// -----------------------------------------------------------------------------
// Light arcade combat. Two small intruder ships enter from beyond Neptune.
// The player's nose-mounted cannon fires simple world-space energy bolts.
// -----------------------------------------------------------------------------

} // namespace solar
