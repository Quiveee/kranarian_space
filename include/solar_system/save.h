#ifndef SOLAR_SYSTEM_SAVE_H
#define SOLAR_SYSTEM_SAVE_H
#include "state.h"
namespace solar {
bool SaveGame();
bool LoadGame();
void StartNewGame();
}
#endif
