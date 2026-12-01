#ifndef SOLAR_SYSTEM_EFFECTS_H
#define SOLAR_SYSTEM_EFFECTS_H
#include "state.h"
namespace solar {
double ParticleRandom01();
void SpawnCollisionBurst(double x, double z);
void SpawnRewardBurst(double x, double z);
}
#endif
