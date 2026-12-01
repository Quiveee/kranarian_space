#ifndef SOLAR_SYSTEM_MOD_ASSETS_H
#define SOLAR_SYSTEM_MOD_ASSETS_H
#include "types.h"
namespace solar {
// Searches mods/custom before mods/default. Texture keys are resolved as
// .png, .jpg, then .jpeg; model keys are resolved as .obj.
std::string ResolveModAssetPath(const std::string& category,
                                const std::string& assetName,
                                bool imageExtensions);
bool LoadObjModel(const std::string& path, ObjModel& model,
                  std::string* errorMessage = nullptr);
bool LoadModObjModel(const std::string& assetName, ObjModel& model,
                     std::string* resolvedPath = nullptr);
bool LoadModSurfaceMap(const std::string& assetName, SurfaceMap& map,
                       std::string* resolvedPath = nullptr);
SDL_Texture* LoadModTexture(SDL_Renderer* renderer, const std::string& assetName,
                            std::string* resolvedPath = nullptr);
}
#endif
