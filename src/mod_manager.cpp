#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif

#include "solar_system/mod_manager.h"
#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <SDL.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace solar {
namespace {
std::vector<ModInfo> gMods;
bool gReloadRequested = false;

std::string Trim(const std::string& value) {
    const std::size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
}

std::vector<std::string> ModRoots() {
    std::vector<std::string> roots;
    char* base = SDL_GetBasePath();
    if (base != nullptr) {
        roots.push_back(std::string(base) + "mods/");
        SDL_free(base);
    }
    roots.push_back("mods/");
    roots.push_back("../mods/");
    std::vector<std::string> unique;
    for (const std::string& path : roots) {
        if (std::find(unique.begin(), unique.end(), path) == unique.end())
            unique.push_back(path);
    }
    return unique;
}

std::vector<std::string> ChildDirectories(const std::string& root) {
    std::vector<std::string> result;
#ifdef _WIN32
    WIN32_FIND_DATAA data;
    const std::string pattern = root + "*";
    HANDLE handle = FindFirstFileA(pattern.c_str(), &data);
    if (handle == INVALID_HANDLE_VALUE) return result;
    do {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
            data.cFileName[0] != '.') result.push_back(data.cFileName);
    } while (FindNextFileA(handle, &data) != 0);
    FindClose(handle);
#else
    DIR* directory = opendir(root.c_str());
    if (directory == nullptr) return result;
    dirent* entry = nullptr;
    while ((entry = readdir(directory)) != nullptr) {
        if (entry->d_name[0] == '.') continue;
        const std::string path = root + entry->d_name;
        struct stat info;
        if (stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode))
            result.push_back(entry->d_name);
    }
    closedir(directory);
#endif
    std::sort(result.begin(), result.end());
    return result;
}

bool DirectoryExists(const std::string& path) {
#ifdef _WIN32
    const DWORD attributes = GetFileAttributesA(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    struct stat info;
    return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
#endif
}

std::string SettingsPath() {
    char* directory = SDL_GetPrefPath("PortableSolarSystem", "SolarSystem");
    if (directory == nullptr) return "mods_enabled.cfg";
    const std::string result = std::string(directory) + "mods_enabled.cfg";
    SDL_free(directory);
    return result;
}

std::map<std::string, bool> ReadEnabledSettings() {
    std::map<std::string, bool> settings;
    std::ifstream input(SettingsPath().c_str());
    std::string id;
    int enabled = 1;
    while (input >> id >> enabled) settings[id] = enabled != 0;
    return settings;
}

void SaveEnabledSettings() {
    std::ofstream output(SettingsPath().c_str(), std::ios::out | std::ios::trunc);
    if (!output) return;
    for (const ModInfo& mod : gMods)
        output << mod.id << ' ' << (mod.enabled ? 1 : 0) << '\n';
}
}

void ReloadModManager() {
    std::map<std::string, bool> enabled = ReadEnabledSettings();
    for (const ModInfo& old : gMods) enabled[old.id] = old.enabled;

    std::vector<ModInfo> discovered;
    std::set<std::string> seen;
    for (const std::string& root : ModRoots()) {
        for (const std::string& folder : ChildDirectories(root)) {
            const std::string path = root + folder;
            if (folder == "custom" || folder == "default") continue;
            std::ifstream manifest((path + "/mod.ini").c_str());

            // A manifest is optional: any non-reserved folder under mods/ is
            // discoverable. Without mod.ini, the folder name is used as its ID/name.
            ModInfo mod;
            mod.id = folder;
            mod.name = folder;
            mod.version = "1.0";
            mod.description = "No description provided.";
            mod.folder = folder;
            mod.path = path;
            mod.enabled = true;
            mod.overridesAudio = DirectoryExists(path + "/audio");
            mod.overridesTextures = DirectoryExists(path + "/textures");
            mod.overridesModels = DirectoryExists(path + "/models");
            std::string line;
            while (std::getline(manifest, line)) {
                const std::size_t split = line.find('=');
                if (split == std::string::npos) continue;
                const std::string key = Trim(line.substr(0, split));
                const std::string value = Trim(line.substr(split + 1));
                if (key == "id" && !value.empty()) mod.id = value;
                else if (key == "name" && !value.empty()) mod.name = value;
                else if (key == "version" && !value.empty()) mod.version = value;
                else if (key == "description" && !value.empty()) mod.description = value;
            }
            if (!seen.insert(mod.id).second) continue;
            const std::map<std::string, bool>::const_iterator setting = enabled.find(mod.id);
            if (setting != enabled.end()) mod.enabled = setting->second;
            discovered.push_back(mod);
        }
    }
    gMods.swap(discovered);
    SaveEnabledSettings();
    gReloadRequested = true;
}

void InitializeModManager() {
    ReloadModManager();
    gReloadRequested = false;
}

const std::vector<ModInfo>& GetDiscoveredMods() { return gMods; }

bool SetModEnabled(std::size_t index, bool enabled) {
    if (index >= gMods.size()) return false;
    if (gMods[index].enabled == enabled) return true;
    gMods[index].enabled = enabled;
    SaveEnabledSettings();
    gReloadRequested = true;
    return true;
}

std::vector<std::string> GetEnabledModPaths() {
    std::vector<std::string> paths;
    for (const ModInfo& mod : gMods)
        if (mod.enabled) paths.push_back(mod.path);
    return paths;
}

bool ConsumeModAssetsReloadRequest() {
    const bool pending = gReloadRequested;
    gReloadRequested = false;
    return pending;
}
} // namespace solar
