#ifndef SOLAR_SYSTEM_MOD_MANAGER_H
#define SOLAR_SYSTEM_MOD_MANAGER_H

#include <cstddef>
#include <string>
#include <vector>

namespace solar {
struct ModInfo {
    std::string id;
    std::string name;
    std::string version;
    std::string description;
    std::string folder;
    std::string path;
    bool enabled;
    bool overridesAudio;
    bool overridesTextures;
    bool overridesModels;
};

void InitializeModManager();
void ReloadModManager();
const std::vector<ModInfo>& GetDiscoveredMods();
bool SetModEnabled(std::size_t index, bool enabled);
std::vector<std::string> GetEnabledModPaths();
bool ConsumeModAssetsReloadRequest();
}

#endif
