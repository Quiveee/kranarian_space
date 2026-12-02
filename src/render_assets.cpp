#include "solar_system/render.h"
#include "solar_system/mod_assets.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace solar {

void SetDrawColor(SDL_Renderer* renderer, SDL_Color color) {
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
}

void DrawFilledCircle(SDL_Renderer* renderer, int centerX, int centerY,
                      int radius, SDL_Color color) {
    if (radius <= 0) return;
    SetDrawColor(renderer, color);
    for (int y = -radius; y <= radius; ++y) {
        const int x = static_cast<int>(std::sqrt(
            static_cast<double>(radius * radius - y * y)));
        SDL_RenderDrawLine(renderer, centerX - x, centerY + y,
                           centerX + x, centerY + y);
    }
}

void DrawCircleOutline(SDL_Renderer* renderer, int centerX, int centerY,
                       int radius, SDL_Color color, int segments) {
    if (radius <= 0) return;
    SetDrawColor(renderer, color);
    int previousX = centerX + radius;
    int previousY = centerY;
    for (int i = 1; i <= segments; ++i) {
        const double angle = (2.0 * PI * i) / segments;
        const int x = centerX + static_cast<int>(radius * std::cos(angle));
        const int y = centerY + static_cast<int>(radius * std::sin(angle));
        SDL_RenderDrawLine(renderer, previousX, previousY, x, y);
        previousX = x;
        previousY = y;
    }
}


// -----------------------------------------------------------------------------
// Procedural visuals. All textures are generated at startup, so no image assets
// need to be downloaded or kept beside the executable.
// -----------------------------------------------------------------------------
double Clamp01(double value) {
    return std::max(0.0, std::min(1.0, value));
}

double Mix(double a, double b, double t) {
    return a + (b - a) * t;
}

// Small deterministic value-noise implementation. It avoids external texture
// libraries and gives each body a repeatable, slightly different surface.
double LatticeNoise(int x, int y, std::uint32_t seed) {
    std::uint32_t n = static_cast<std::uint32_t>(x) * 0x8da6b343u;
    n ^= static_cast<std::uint32_t>(y) * 0xd8163841u;
    n ^= seed * 0xcb1ab31fu;
    n = (n << 13u) ^ n;
    const std::uint32_t value = n * (n * n * 15731u + 789221u) + 1376312589u;
    return 0.5 + 0.5 * (1.0 - static_cast<double>(value & 0x7fffffffu) / 1073741824.0);
}

double ValueNoise(double x, double y, std::uint32_t seed) {
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const double fx = x - x0;
    const double fy = y - y0;
    const double sx = fx * fx * (3.0 - 2.0 * fx);
    const double sy = fy * fy * (3.0 - 2.0 * fy);
    const double a = Mix(LatticeNoise(x0, y0, seed), LatticeNoise(x0 + 1, y0, seed), sx);
    const double b = Mix(LatticeNoise(x0, y0 + 1, seed), LatticeNoise(x0 + 1, y0 + 1, seed), sx);
    return Mix(a, b, sy);
}

double FractalNoise(double x, double y, std::uint32_t seed, int octaves = 4) {
    double total = 0.0;
    double amplitude = 0.5;
    double normalization = 0.0;
    for (int i = 0; i < octaves; ++i) {
        total += ValueNoise(x, y, seed + static_cast<std::uint32_t>(i * 101)) * amplitude;
        normalization += amplitude;
        x *= 2.03;
        y *= 2.03;
        amplitude *= 0.5;
    }
    return total / std::max(0.0001, normalization);
}

SDL_Color SurfaceColor(int planetIndex, double longitude, double latitude) {
    const double n1 = FractalNoise(longitude * 3.2 + 8.0, latitude * 4.1 - 2.0,
                                   21u + static_cast<std::uint32_t>(planetIndex) * 37u);
    const double n2 = FractalNoise(longitude * 12.0, latitude * 15.0,
                                   91u + static_cast<std::uint32_t>(planetIndex) * 19u, 3);
    double r = 0.0, g = 0.0, b = 0.0;

    switch (planetIndex) {
        case 0: { // Mercury: dusty grey rock and small crater-like markings.
            const double cratered = 0.5 + 0.5 * std::sin(longitude * 24.0 +
                                      std::sin(latitude * 31.0) * 2.0 + n2 * 4.0);
            const double shade = 0.68 + n1 * 0.40 - cratered * 0.10;
            r = 132.0 * shade; g = 130.0 * shade; b = 124.0 * shade;
            break;
        }
        case 1: { // Venus: creamy gold clouds in broad swirling bands.
            const double bands = 0.5 + 0.5 * std::sin(latitude * 25.0 + n1 * 8.0 +
                                                        std::sin(longitude * 4.0) * 1.7);
            const double cloud = Clamp01(0.50 + (bands - 0.5) * 0.52 + (n2 - 0.5) * 0.35);
            r = Mix(174.0, 244.0, cloud);
            g = Mix(105.0, 205.0, cloud);
            b = Mix(48.0, 132.0, cloud);
            break;
        }
        case 2: { // Earth: blue oceans, green continents, and a few white clouds.
            const double landShape = n1 + 0.10 * std::sin(latitude * 8.0 + longitude * 2.0);
            if (landShape > 0.515) {
                const double land = Clamp01((landShape - 0.515) * 4.5 + n2 * 0.25);
                r = Mix(47.0, 135.0, land);
                g = Mix(105.0, 164.0, land);
                b = Mix(48.0, 82.0, land);
            } else {
                const double ocean = Clamp01(0.45 + (n2 - 0.5) * 0.35);
                r = Mix(10.0, 28.0, ocean);
                g = Mix(54.0, 116.0, ocean);
                b = Mix(133.0, 218.0, ocean);
            }
            const double cloudNoise = FractalNoise(longitude * 18.0, latitude * 17.0, 402u, 3);
            if (cloudNoise > 0.64) {
                const double cloudAmount = Clamp01((cloudNoise - 0.64) * 3.6);
                r = Mix(r, 235.0, cloudAmount);
                g = Mix(g, 242.0, cloudAmount);
                b = Mix(b, 250.0, cloudAmount);
            }
            if (std::abs(latitude) > 1.30) {
                r = Mix(r, 226.0, 0.8); g = Mix(g, 240.0, 0.8); b = Mix(b, 248.0, 0.8);
            }
            break;
        }
        case 3: { // Mars: rusty plains, darker regions, and a subtle polar cap.
            const double terrain = 0.5 + 0.5 * std::sin(longitude * 7.0 + n1 * 8.0 + n2 * 3.0);
            const double dust = Clamp01(0.62 + (terrain - 0.5) * 0.55 + (n1 - 0.5) * 0.45);
            r = Mix(126.0, 224.0, dust);
            g = Mix(43.0, 112.0, dust);
            b = Mix(28.0, 68.0, dust);
            if (std::abs(latitude) > 1.31) {
                r = Mix(r, 218.0, 0.78); g = Mix(g, 194.0, 0.78); b = Mix(b, 174.0, 0.78);
            }
            break;
        }
        case 4: { // Jupiter: layered cream/brown gas bands and its Great Red Spot.
            const double turbulence = (n1 - 0.5) * 5.0 + (n2 - 0.5) * 2.0;
            const double bands = 0.5 + 0.5 * std::sin(latitude * 39.0 + turbulence +
                                                       std::sin(latitude * 9.0) * 2.4);
            const bool darkBand = bands > 0.56;
            if (darkBand) {
                r = 164.0 + n2 * 45.0; g = 91.0 + n2 * 48.0; b = 54.0 + n2 * 30.0;
            } else {
                r = 222.0 + n2 * 25.0; g = 177.0 + n2 * 35.0; b = 119.0 + n2 * 30.0;
            }
            const double stormX = (longitude + 0.72) / 0.42;
            const double stormY = (latitude + 0.20) / 0.19;
            const double stormDistance = stormX * stormX + stormY * stormY;
            if (stormDistance < 1.0) {
                const double edge = Clamp01((1.0 - stormDistance) * 2.5);
                r = Mix(r, 174.0, edge); g = Mix(g, 65.0, edge); b = Mix(b, 43.0, edge);
                if (stormDistance < 0.22) { r += 25.0; g += 14.0; }
            }
            break;
        }
        case 5: { // Saturn: pale gold clouds and broad horizontal bands.
            const double bands = 0.5 + 0.5 * std::sin(latitude * 32.0 + n1 * 5.0 +
                                                       std::sin(latitude * 8.0) * 1.3);
            const double cloud = Clamp01(bands + (n2 - 0.5) * 0.25);
            r = Mix(166.0, 239.0, cloud);
            g = Mix(128.0, 211.0, cloud);
            b = Mix(82.0, 153.0, cloud);
            break;
        }
        case 6: { // Uranus: smooth cyan atmosphere with faint atmospheric streaks.
            const double bands = 0.5 + 0.5 * std::sin(latitude * 18.0 + n1 * 2.2 + longitude * 0.8);
            const double tone = Clamp01(0.58 + (bands - 0.5) * 0.25 + (n2 - 0.5) * 0.15);
            r = Mix(54.0, 123.0, tone);
            g = Mix(151.0, 220.0, tone);
            b = Mix(165.0, 226.0, tone);
            break;
        }
        case 7: { // Neptune: deep blue clouds and subtle bright streaks.
            const double bands = 0.5 + 0.5 * std::sin(latitude * 23.0 + n1 * 6.0 + longitude * 1.7);
            const double tone = Clamp01(0.55 + (bands - 0.5) * 0.38 + (n2 - 0.5) * 0.12);
            r = Mix(17.0, 61.0, tone);
            g = Mix(54.0, 116.0, tone);
            b = Mix(137.0, 231.0, tone);
            break;
        }
        default: {
            r = 120.0 + n1 * 30.0; g = 130.0 + n2 * 30.0; b = 150.0 + n1 * 20.0;
            break;
        }
    }

    return {
        static_cast<Uint8>(std::max(0.0, std::min(255.0, r))),
        static_cast<Uint8>(std::max(0.0, std::min(255.0, g))),
        static_cast<Uint8>(std::max(0.0, std::min(255.0, b))),
        255
    };
}

SDL_Color SunSurfaceColor(double longitude, double latitude) {
    const double n = FractalNoise(longitude * 6.0 + 3.0,
                                  latitude * 8.0 - 2.0, 711u, 4);
    const double turbulence = std::sin(longitude * 19.0 + n * 5.0) *
                              std::sin(latitude * 23.0 - n * 7.0);
    const double heat = Clamp01(0.58 + (n - 0.5) * 0.9 + turbulence * 0.12);
    return {
        static_cast<Uint8>(Mix(224.0, 255.0, heat)),
        static_cast<Uint8>(Mix(88.0, 232.0, heat)),
        static_cast<Uint8>(Mix(7.0, 72.0, heat)),
        255
    };
}

void BuildPlanetMap(SurfaceMap& map, int planetIndex) {
    map.width = 512;
    map.height = 256;
    map.pixels.resize(static_cast<size_t>(map.width * map.height));
    for (int y = 0; y < map.height; ++y) {
        const double latitude = PI * (0.5 - (static_cast<double>(y) + 0.5) / map.height);
        for (int x = 0; x < map.width; ++x) {
            const double longitude = 2.0 * PI *
                (static_cast<double>(x) + 0.5) / map.width - PI;
            map.pixels[static_cast<size_t>(y * map.width + x)] =
                SurfaceColor(planetIndex, longitude, latitude);
        }
    }
    for (int y = 0; y < map.height; ++y) {
        map.pixels[static_cast<size_t>(y * map.width + map.width - 1)] =
            map.pixels[static_cast<size_t>(y * map.width)];
    }
}

void BuildMoonMap(SurfaceMap& map, int moonIndex) {
    map.width = 256;
    map.height = 128;
    map.pixels.resize(static_cast<size_t>(map.width * map.height));
    const std::uint32_t seed = 1801u + static_cast<std::uint32_t>(moonIndex) * 47u;
    for (int y = 0; y < map.height; ++y) {
        const double latitude = PI * (0.5 - (static_cast<double>(y) + 0.5) / map.height);
        for (int x = 0; x < map.width; ++x) {
            const double longitude = 2.0 * PI *
                (static_cast<double>(x) + 0.5) / map.width - PI;
            const double terrain = FractalNoise(longitude * 7.0, latitude * 9.0, seed, 4);
            const double crater = 0.5 + 0.5 * std::sin(longitude * 31.0 +
                std::sin(latitude * 25.0 + terrain * 4.0) * 2.0);
            const double shade = Clamp01(0.44 + terrain * 0.48 - crater * 0.10);
            map.pixels[static_cast<size_t>(y * map.width + x)] = {
                static_cast<Uint8>(90.0 + shade * 105.0),
                static_cast<Uint8>(91.0 + shade * 103.0),
                static_cast<Uint8>(96.0 + shade * 100.0), 255};
        }
    }
    for (int y = 0; y < map.height; ++y)
        map.pixels[static_cast<size_t>(y * map.width + map.width - 1)] =
            map.pixels[static_cast<size_t>(y * map.width)];
}

void BuildBlurredMap(const SurfaceMap& source, SurfaceMap& output) {
    output.width = source.width;
    output.height = source.height;
    output.pixels.resize(source.pixels.size());
    for (int y = 0; y < source.height; ++y) {
        for (int x = 0; x < source.width; ++x) {
            int r = 0, g = 0, b = 0, count = 0;
            for (int oy = -1; oy <= 1; ++oy) {
                for (int ox = -1; ox <= 1; ++ox) {
                    const int sx = (x + ox + source.width) % source.width;
                    const int sy = std::max(0, std::min(source.height - 1, y + oy));
                    const SDL_Color c = source.pixels[static_cast<size_t>(sy * source.width + sx)];
                    r += c.r; g += c.g; b += c.b; ++count;
                }
            }
            output.pixels[static_cast<size_t>(y * source.width + x)] = {
                static_cast<Uint8>(r / count), static_cast<Uint8>(g / count),
                static_cast<Uint8>(b / count), 255};
        }
    }
}

void BuildSunMap(SurfaceMap& map) {
    map.width = 512;
    map.height = 256;
    map.pixels.resize(static_cast<size_t>(map.width * map.height));
    for (int y = 0; y < map.height; ++y) {
        const double latitude = PI * (0.5 - (static_cast<double>(y) + 0.5) / map.height);
        for (int x = 0; x < map.width; ++x) {
            const double longitude = 2.0 * PI *
                (static_cast<double>(x) + 0.5) / map.width - PI;
            map.pixels[static_cast<size_t>(y * map.width + x)] =
                SunSurfaceColor(longitude, latitude);
        }
    }
    for (int y = 0; y < map.height; ++y) {
        map.pixels[static_cast<size_t>(y * map.width + map.width - 1)] =
            map.pixels[static_cast<size_t>(y * map.width)];
    }
}

SDL_Texture* CreateMapTexture(SDL_Renderer* renderer, const SurfaceMap& map) {
    if (map.width <= 0 || map.height <= 0 || map.pixels.empty()) return nullptr;
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(
        0, map.width, map.height, 32, SDL_PIXELFORMAT_RGBA32);
    if (surface == nullptr) return nullptr;
    if (SDL_MUSTLOCK(surface) && SDL_LockSurface(surface) != 0) {
        SDL_FreeSurface(surface);
        return nullptr;
    }
    for (int y = 0; y < map.height; ++y) {
        Uint32* row = reinterpret_cast<Uint32*>(
            static_cast<Uint8*>(surface->pixels) + y * surface->pitch);
        for (int x = 0; x < map.width; ++x) {
            const SDL_Color& c = map.pixels[static_cast<size_t>(y * map.width + x)];
            row[x] = SDL_MapRGBA(surface->format, c.r, c.g, c.b, c.a);
        }
    }
    if (SDL_MUSTLOCK(surface)) SDL_UnlockSurface(surface);
    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (texture != nullptr) SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    return texture;
}

struct SphereVertexData {
    SDL_Vertex vertex;
    double cameraFacing;
};

// UVs depend only on the sphere's local longitude/latitude. Camera orientation
// is used for projection and culling elsewhere and cannot change the texture map.
void SetSphereSurfaceUV(SDL_Vertex& vertex, double localLongitude, double latitude) {
    vertex.tex_coord.x = static_cast<float>((localLongitude + PI) / (2.0 * PI));
    vertex.tex_coord.y = static_cast<float>(0.5 - latitude / PI);
}

SphereVertexData MakeSphereVertex(double latitude, double longitude,
                                  double rotationAngle,
                                  const WorldPoint3& center, double radius,
                                  double lightX, double lightY, double lightZ,
                                  bool isSun, int width, int height) {
    const double cosLat = std::cos(latitude);
    const double localX = cosLat * std::sin(longitude);
    const double localY = std::sin(latitude);
    const double localZ = cosLat * std::cos(longitude);
    const double cr = std::cos(rotationAngle);
    const double sr = std::sin(rotationAngle);

    // Rotate the body and its surface map around its own Y axis. The UV stays
    // fixed to the local sphere vertex; camera movement only changes projection.
    const double nx = localX * cr + localZ * sr;
    const double ny = localY;
    const double nz = -localX * sr + localZ * cr;
    const WorldPoint3 world = {
        center.x + nx * radius,
        center.y + ny * radius,
        center.z + nz * radius
    };
    const ProjectedPoint projected = ProjectWorld3DPrecise(
        world, cameraYaw, cameraPitch, width / 2, height / 2, currentZoom);

    const double cameraX = nx * std::sin(cameraYaw) + nz * std::cos(cameraYaw);
    // Match the projector's exact camera-space depth equation:
    // z2 = y * sin(pitch) + z1 * cos(pitch). Positive depth is the visible side.
    // This sign must stay in sync with ProjectWorld3DPrecise in world.cpp.
    const double cameraFacing = ny * std::sin(cameraPitch) +
                                cameraX * std::cos(cameraPitch);
    const double lightLength = std::sqrt(lightX * lightX + lightY * lightY + lightZ * lightZ);
    const double lx = lightLength > 1e-6 ? lightX / lightLength : 0.0;
    const double ly = lightLength > 1e-6 ? lightY / lightLength : 1.0;
    const double lz = lightLength > 1e-6 ? lightZ / lightLength : 0.0;
    const double diffuse = std::max(0.0, nx * lx + ny * ly + nz * lz);
    const double shade = isSun ? 1.0 : (0.18 + 0.92 * diffuse);
    const Uint8 tint = static_cast<Uint8>(std::max(0.0, std::min(255.0, 255.0 * shade)));

    SphereVertexData result;
    result.vertex.position.x = static_cast<float>(projected.x);
    result.vertex.position.y = static_cast<float>(projected.y);
    result.vertex.color = {tint, tint, tint, 255};
    SetSphereSurfaceUV(result.vertex, longitude + rotationAngle, latitude);
    result.cameraFacing = cameraFacing;
    return result;
}

void DrawTexturedSphere(SDL_Renderer* renderer, SDL_Texture* texture,
                        const WorldPoint3& center, double radius,
                        double rotationAngle, double lightX, double lightY,
                        double lightZ, bool isSun, int width, int height,
                        const ObjModel* model, Uint8 alpha) {
    if (radius <= 0.0) return;

    SDL_BlendMode previousBlend = SDL_BLENDMODE_NONE;
    const bool restoreBlend = alpha < 255 && texture != nullptr &&
        SDL_GetTextureBlendMode(texture, &previousBlend) == 0 &&
        previousBlend != SDL_BLENDMODE_BLEND;
    if (restoreBlend) SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);

    if (model != nullptr && model->loaded) {
        DrawObjModel(renderer, *model, texture, center, radius, rotationAngle,
                     0.0, false, lightX, lightY, lightZ, isSun, width, height, alpha);
        if (restoreBlend) SDL_SetTextureBlendMode(texture, previousBlend);
        return;
    }
    if (texture == nullptr) return;
    const int slices = 48;
    const int stacks = 28;
    std::vector<SDL_Vertex> vertices;
    vertices.reserve(static_cast<size_t>(slices * stacks * 6));

    for (int stack = 0; stack < stacks; ++stack) {
        const double latTop = PI * 0.5 - PI * stack / stacks;
        const double latBottom = PI * 0.5 - PI * (stack + 1) / stacks;
        for (int slice = 0; slice < slices; ++slice) {
            const double lonLeft = -PI + 2.0 * PI * slice / slices;
            const double lonRight = -PI + 2.0 * PI * (slice + 1) / slices;
            SphereVertexData a = MakeSphereVertex(latTop, lonLeft,
                rotationAngle, center, radius, lightX, lightY, lightZ, isSun, width, height);
            SphereVertexData b = MakeSphereVertex(latTop, lonRight,
                rotationAngle, center, radius, lightX, lightY, lightZ, isSun, width, height);
            SphereVertexData c = MakeSphereVertex(latBottom, lonRight,
                rotationAngle, center, radius, lightX, lightY, lightZ, isSun, width, height);
            SphereVertexData d = MakeSphereVertex(latBottom, lonLeft,
                rotationAngle, center, radius, lightX, lightY, lightZ, isSun, width, height);
            a.vertex.color.a = alpha;
            b.vertex.color.a = alpha;
            c.vertex.color.a = alpha;
            d.vertex.color.a = alpha;

            const auto triangleVisible = [width, height](const SphereVertexData& v0,
                                                          const SphereVertexData& v1,
                                                          const SphereVertexData& v2) {
                const float marginX = static_cast<float>(width) * 4.0f + 2048.0f;
                const float marginY = static_cast<float>(height) * 4.0f + 2048.0f;
                const auto sane = [marginX, marginY](const SDL_Vertex& v) {
                    return std::isfinite(v.position.x) && std::isfinite(v.position.y) &&
                        std::abs(v.position.x) < marginX && std::abs(v.position.y) < marginY;
                };
                if (!sane(v0.vertex) || !sane(v1.vertex) || !sane(v2.vertex)) return false;
                const float minX = std::min(v0.vertex.position.x,
                    std::min(v1.vertex.position.x, v2.vertex.position.x));
                const float maxX = std::max(v0.vertex.position.x,
                    std::max(v1.vertex.position.x, v2.vertex.position.x));
                const float minY = std::min(v0.vertex.position.y,
                    std::min(v1.vertex.position.y, v2.vertex.position.y));
                const float maxY = std::max(v0.vertex.position.y,
                    std::max(v1.vertex.position.y, v2.vertex.position.y));
                return !(maxX < -2.0f || minX > width + 2.0f ||
                         maxY < -2.0f || minY > height + 2.0f);
            };
            const double facingABC = (a.cameraFacing + b.cameraFacing + c.cameraFacing) / 3.0;
            if (facingABC > 0.015 && triangleVisible(a, b, c)) {
                vertices.push_back(a.vertex);
                vertices.push_back(b.vertex);
                vertices.push_back(c.vertex);
            }
            const double facingACD = (a.cameraFacing + c.cameraFacing + d.cameraFacing) / 3.0;
            if (facingACD > 0.015 && triangleVisible(a, c, d)) {
                vertices.push_back(a.vertex);
                vertices.push_back(c.vertex);
                vertices.push_back(d.vertex);
            }
        }
    }

    if (!vertices.empty()) {
        SDL_RenderGeometry(renderer, texture, vertices.data(),
                           static_cast<int>(vertices.size()), nullptr, 0);
    }
    if (restoreBlend) SDL_SetTextureBlendMode(texture, previousBlend);
}

SDL_Texture* CreateRadialGlow(SDL_Renderer* renderer, SDL_Color color, Uint8 strength) {
    const int size = 256;
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(
        0, size, size, 32, SDL_PIXELFORMAT_RGBA32);
    if (surface == nullptr) return nullptr;

    for (int y = 0; y < size; ++y) {
        Uint32* row = reinterpret_cast<Uint32*>(
            static_cast<Uint8*>(surface->pixels) + y * surface->pitch);
        for (int x = 0; x < size; ++x) {
            const double dx = (2.0 * (x + 0.5) / size) - 1.0;
            const double dy = (2.0 * (y + 0.5) / size) - 1.0;
            const double distance = std::sqrt(dx * dx + dy * dy);
            const double falloff = Clamp01(1.0 - distance);
            const Uint8 alpha = static_cast<Uint8>(strength * falloff * falloff * falloff);
            row[x] = SDL_MapRGBA(surface->format, color.r, color.g, color.b, alpha);
        }
    }

    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (texture != nullptr) SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_ADD);
    return texture;
}

void InitializeRenderAssets(SDL_Renderer* renderer, RenderAssets& assets) {
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

    // The mod loader searches mods/custom first, then mods/default. Missing
    // files fall back to the original procedural appearance, so custom assets
    // are optional and an incomplete mod never prevents the game starting.
    LoadModObjModel("sphere", assets.sphereModel);
    LoadModObjModel("ship", assets.shipModel);
    LoadModObjModel("enemy", assets.enemyModel);

    const char* planetTextureNames[PLANET_COUNT] = {
        "mercury", "venus", "earth", "mars", "jupiter", "saturn", "uranus", "neptune"
    };
    const char* moonTextureNames[MOON_COUNT] = {
        "luna", "phobos", "deimos", "io", "europa", "ganymede", "titan", "enceladus", "triton"
    };
    for (int i = 0; i < PLANET_COUNT; ++i) {
        if (!LoadModSurfaceMap(planetTextureNames[i], assets.planetMaps[i]))
            BuildPlanetMap(assets.planetMaps[i], i);
        assets.planetTextures[i] = CreateMapTexture(renderer, assets.planetMaps[i]);
        SurfaceMap blurred;
        BuildBlurredMap(assets.planetMaps[i], blurred);
        assets.blurredPlanetTextures[i] = CreateMapTexture(renderer, blurred);
    }
    for (int i = 0; i < MOON_COUNT; ++i) {
        if (!LoadModSurfaceMap(moonTextureNames[i], assets.moonMaps[i]))
            BuildMoonMap(assets.moonMaps[i], i);
        assets.moonTextures[i] = CreateMapTexture(renderer, assets.moonMaps[i]);
    }
    if (!LoadModSurfaceMap("sun", assets.sunMap)) BuildSunMap(assets.sunMap);
    assets.sunTexture = CreateMapTexture(renderer, assets.sunMap);
    assets.shipTexture = LoadModTexture(renderer, "ship");
    assets.enemyTexture = LoadModTexture(renderer, "enemy");
    assets.sunGlowTexture = CreateRadialGlow(renderer, {255, 151, 42, 255}, 190);
    assets.selectionGlowTexture = CreateRadialGlow(renderer, {105, 181, 255, 255}, 120);
    assets.shipGlowTexture = CreateRadialGlow(renderer, {78, 195, 255, 255}, 105);
    assets.engineGlowTexture = CreateRadialGlow(renderer, {255, 112, 42, 255}, 190);

    // A fixed seed gives a stable, three-dimensional asteroid belt outside
    // Jupiter's orbit. Meteors drift gently around the Sun.
    std::uint32_t randomState = 0x6D657465u;
    const auto nextRandom = [&randomState]() -> std::uint32_t {
        randomState = randomState * 1664525u + 1013904223u;
        return randomState;
    };
    const auto random01 = [&nextRandom]() -> double {
        return static_cast<double>(nextRandom() & 0x00FFFFFFu) / 16777215.0;
    };
    assets.meteors.reserve(240);
    for (int i = 0; i < 240; ++i) {
        Meteor meteor;
        meteor.radius = 735.0 + random01() * 145.0;
        meteor.angle = random01() * 2.0 * PI;
        meteor.height = (random01() - 0.5) * 52.0;
        meteor.size = 1.2 + random01() * 3.0;
        meteor.spin = random01() * 2.0 * PI;
        meteor.orbitSpeed = 0.006 + random01() * 0.018;
        assets.meteors.push_back(meteor);
    }

    // A fixed seed keeps the star map stable between launches.
    randomState = 0x51A7F00Du;
    assets.stars.reserve(300);
    for (int i = 0; i < 300; ++i) {
        Star star;
        star.x = static_cast<float>(nextRandom() % 100000u) / 100000.0f;
        star.y = static_cast<float>(nextRandom() % 100000u) / 100000.0f;
        star.brightness = 0.35f + static_cast<float>(nextRandom() % 6500u) / 10000.0f;
        star.phase = static_cast<float>(nextRandom() % 10000u) / 1000.0f;
        star.twinkleSpeed = 0.4f + static_cast<float>(nextRandom() % 1800u) / 1000.0f;
        star.size = (nextRandom() % 13u == 0u) ? 2 : 1;
        assets.stars.push_back(star);
    }
}

void DestroyRenderAssets(RenderAssets& assets) {
    for (int i = 0; i < PLANET_COUNT; ++i) {
        if (assets.planetTextures[i] != nullptr) SDL_DestroyTexture(assets.planetTextures[i]);
        if (assets.blurredPlanetTextures[i] != nullptr) SDL_DestroyTexture(assets.blurredPlanetTextures[i]);
        assets.planetTextures[i] = nullptr;
        assets.blurredPlanetTextures[i] = nullptr;
        assets.planetMaps[i].pixels.clear();
    }
    for (int i = 0; i < MOON_COUNT; ++i) {
        if (assets.moonTextures[i] != nullptr) SDL_DestroyTexture(assets.moonTextures[i]);
        assets.moonTextures[i] = nullptr;
        assets.moonMaps[i].pixels.clear();
    }
    if (assets.sunTexture != nullptr) SDL_DestroyTexture(assets.sunTexture);
    if (assets.sunGlowTexture != nullptr) SDL_DestroyTexture(assets.sunGlowTexture);
    if (assets.selectionGlowTexture != nullptr) SDL_DestroyTexture(assets.selectionGlowTexture);
    if (assets.shipGlowTexture != nullptr) SDL_DestroyTexture(assets.shipGlowTexture);
    if (assets.engineGlowTexture != nullptr) SDL_DestroyTexture(assets.engineGlowTexture);
    if (assets.shipTexture != nullptr) SDL_DestroyTexture(assets.shipTexture);
    if (assets.enemyTexture != nullptr) SDL_DestroyTexture(assets.enemyTexture);
    assets.sunTexture = nullptr;
    assets.sunGlowTexture = nullptr;
    assets.selectionGlowTexture = nullptr;
    assets.shipGlowTexture = nullptr;
    assets.engineGlowTexture = nullptr;
    assets.shipTexture = nullptr;
    assets.enemyTexture = nullptr;
    assets.sphereModel.triangleVertices.clear();
    assets.shipModel.triangleVertices.clear();
    assets.enemyModel.triangleVertices.clear();
    assets.sunMap.pixels.clear();
    assets.meteors.clear();
    assets.stars.clear();
}


} // namespace solar
