#ifndef SOLAR_SYSTEM_PLATFORM_H
#define SOLAR_SYSTEM_PLATFORM_H
#include "state.h"
namespace solar {
PlatformKind DetectPlatform();
const char* PlatformName(PlatformKind platform);
SDL_Renderer* CreatePlatformRenderer(SDL_Window* window, PlatformKind platform);
bool OpenSystemFont(TTF_Font** outFont, PlatformKind platform);
}
#endif
