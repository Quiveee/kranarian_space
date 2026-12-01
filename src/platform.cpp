#include "solar_system/platform.h"
#include <algorithm>
#include <string>
#include <vector>

namespace solar {

PlatformKind DetectPlatform() {
    const char* platform = SDL_GetPlatform();
    if (platform != nullptr) {
        const std::string name(platform);
        if (name.find("Windows") != std::string::npos) return PlatformKind::Windows;
        if (name.find("Linux") != std::string::npos) return PlatformKind::Linux;
    }

#if defined(_WIN32)
    return PlatformKind::Windows;
#elif defined(__linux__)
    return PlatformKind::Linux;
#else
    return PlatformKind::Other;
#endif
}

const char* PlatformName(PlatformKind platform) {
    switch (platform) {
        case PlatformKind::Windows: return "Windows";
        case PlatformKind::Linux:   return "Linux";
        default:                    return "Other OS";
    }
}

bool StartsWith(const std::string& value, const char* prefix) {
    const std::string p(prefix);
    return value.size() >= p.size() && value.compare(0, p.size(), p) == 0;
}

bool TryRenderer(SDL_Window* window, int driverIndex, Uint32 flags,
                 SDL_Renderer** outRenderer) {
    *outRenderer = SDL_CreateRenderer(window, driverIndex, flags);
    return *outRenderer != nullptr;
}

SDL_Renderer* CreatePlatformRenderer(SDL_Window* window, PlatformKind platform) {
    const int driverCount = SDL_GetNumRenderDrivers();
    std::vector<int> order;

    // Prefer the platform's usual accelerated renderer first.
    for (int i = 0; i < driverCount; ++i) {
        SDL_RendererInfo info;
        if (SDL_GetRenderDriverInfo(i, &info) != 0 || info.name == nullptr) continue;
        const std::string name(info.name);
        const bool preferred =
            (platform == PlatformKind::Windows && StartsWith(name, "direct3d")) ||
            (platform == PlatformKind::Linux &&
                (name == "opengl" || name == "opengles2" || name == "opengles"));
        if (preferred) order.push_back(i);
    }

    // Try other accelerated drivers too, in case the preferred one is unavailable.
    for (int i = 0; i < driverCount; ++i) {
        if (std::find(order.begin(), order.end(), i) == order.end()) order.push_back(i);
    }

    SDL_Renderer* renderer = nullptr;
    for (int index : order) {
        if (TryRenderer(window, index,
                        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC,
                        &renderer)) {
            return renderer;
        }
        if (TryRenderer(window, index, SDL_RENDERER_ACCELERATED, &renderer)) {
            return renderer;
        }
    }

    // Older drivers or virtual machines may not provide hardware acceleration.
    if (TryRenderer(window, -1, SDL_RENDERER_SOFTWARE, &renderer)) return renderer;
    return SDL_CreateRenderer(window, -1, 0);
}

bool OpenSystemFont(TTF_Font** outFont, PlatformKind platform) {
    std::vector<const char*> paths;
    if (platform == PlatformKind::Windows) {
        paths = {
            "C:/Windows/Fonts/segoeui.ttf",
            "C:/Windows/Fonts/arial.ttf",
            "C:/Windows/Fonts/tahoma.ttf"
        };
    } else if (platform == PlatformKind::Linux) {
        paths = {
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
            "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
            "/usr/share/fonts/TTF/DejaVuSans.ttf",
            "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
            "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
            "/usr/share/fonts/truetype/freefont/FreeSans.ttf"
        };
    } else {
        paths = {
            "/System/Library/Fonts/Supplemental/Arial.ttf",
            "/System/Library/Fonts/SFNS.ttf"
        };
    }

    for (const char* path : paths) {
        *outFont = TTF_OpenFont(path, 15);
        if (*outFont != nullptr) return true;
    }
    return false;
}


} // namespace solar
