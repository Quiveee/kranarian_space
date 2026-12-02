#include "solar_system/mod_assets.h"
#include "solar_system/mod_manager.h"
#include "stb_image.h"
#include "tiny_obj_loader.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <utility>
#include <vector>

namespace solar {
namespace {

bool FileExists(const std::string& path) {
    std::ifstream file(path.c_str(), std::ios::binary);
    return file.good();
}

std::vector<std::string> ModRoots() {
    std::vector<std::string> roots;
    char* executablePath = SDL_GetBasePath();
    if (executablePath != nullptr) {
        const std::string executableDirectory(executablePath);
        roots.push_back(executableDirectory + "mods/");
        roots.push_back(executableDirectory + "../mods/");
        SDL_free(executablePath);
    }
    roots.push_back("mods/");
    roots.push_back("../mods/");
    return roots;
}

std::vector<std::string> ModAssetCandidates(const std::string& category,
                                            const std::string& assetName,
                                            bool imageExtensions) {
    const std::vector<std::string> extensions = imageExtensions
        ? std::vector<std::string>{".png", ".jpg", ".jpeg"}
        : std::vector<std::string>{".obj"};
    const std::vector<std::string> roots = ModRoots();
    std::vector<std::string> candidates;
    // Enabled add-on mods override the legacy custom/default asset tiers.
    const std::vector<std::string> enabledMods = GetEnabledModPaths();
    for (const std::string& modRoot : enabledMods) {
        for (const std::string& extension : extensions) {
            const std::string candidate = modRoot + "/" + category + "/" +
                                          assetName + extension;
            if (FileExists(candidate)) candidates.push_back(candidate);
        }
    }
    const char* tiers[] = {"custom/", "default/"};
    for (const char* tier : tiers) {
        for (const std::string& root : roots) {
            for (const std::string& extension : extensions) {
                const std::string candidate = root + tier + category + "/" +
                                              assetName + extension;
                if (FileExists(candidate)) candidates.push_back(candidate);
            }
        }
    }
    return candidates;
}

WorldPoint3 Subtract(const WorldPoint3& a, const WorldPoint3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

WorldPoint3 Cross(const WorldPoint3& a, const WorldPoint3& b) {
    return {a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x};
}

WorldPoint3 Normalize(const WorldPoint3& value) {
    const double length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    if (length <= 1e-12) return {0.0, 1.0, 0.0};
    return {value.x / length, value.y / length, value.z / length};
}

bool ValidImageDimensions(int width, int height) {
    return width > 0 && height > 0 && width <= 4096 && height <= 2048 &&
           static_cast<std::size_t>(width) * static_cast<std::size_t>(height) <=
               4096u * 2048u;
}

bool DecodeRgba(const std::string& path, int& width, int& height, stbi_uc*& pixels) {
    int channels = 0;
    width = 0;
    height = 0;
    pixels = stbi_load(path.c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (pixels == nullptr) {
        const char* reason = stbi_failure_reason();
        std::cerr << "[mods] Could not decode '" << path << "': "
                  << (reason != nullptr ? reason : "unknown stb_image error") << '\n';
        return false;
    }
    if (!ValidImageDimensions(width, height)) {
        std::cerr << "[mods] Image dimensions exceed 4096x2048: " << path << '\n';
        stbi_image_free(pixels);
        pixels = nullptr;
        return false;
    }
    return true;
}

} // namespace

std::string ResolveModAssetPath(const std::string& category,
                                const std::string& assetName,
                                bool imageExtensions) {
    const std::vector<std::string> candidates =
        ModAssetCandidates(category, assetName, imageExtensions);
    return candidates.empty() ? std::string() : candidates.front();
}

bool LoadObjModel(const std::string& path, ObjModel& model,
                  std::string* errorMessage) {
    tinyobj::ObjReaderConfig config;
    config.triangulate = true;
    config.vertex_color = false;

    tinyobj::ObjReader reader;
    if (!reader.ParseFromFile(path, config)) {
        if (errorMessage) {
            *errorMessage = reader.Error().empty()
                ? "Could not parse OBJ: " + path : reader.Error();
        }
        return false;
    }
    if (!reader.Warning().empty())
        std::cerr << "[mods] OBJ warning for '" << path << "': " << reader.Warning() << '\n';

    const tinyobj::attrib_t& attrib = reader.GetAttrib();
    const std::vector<tinyobj::shape_t>& shapes = reader.GetShapes();
    if (attrib.vertices.empty()) {
        if (errorMessage) *errorMessage = "OBJ contains no vertices: " + path;
        return false;
    }

    std::vector<ModelVertex> triangleVertices;
    triangleVertices.reserve(4096);
    const std::size_t maxTriangleVertices = 300000; // 100,000 triangles.
    for (const tinyobj::shape_t& shape : shapes) {
        std::size_t indexOffset = 0;
        for (std::size_t face = 0; face < shape.mesh.num_face_vertices.size(); ++face) {
            const unsigned int faceVertexCount = shape.mesh.num_face_vertices[face];
            if (faceVertexCount != 3) {
                indexOffset += faceVertexCount;
                continue;
            }
            if (indexOffset + 3 > shape.mesh.indices.size() ||
                triangleVertices.size() + 3 > maxTriangleVertices) {
                if (errorMessage) *errorMessage = "OBJ exceeds the 100,000-triangle safety limit: " + path;
                return false;
            }

            tinyobj::index_t indices[3] = {
                shape.mesh.indices[indexOffset],
                shape.mesh.indices[indexOffset + 1],
                shape.mesh.indices[indexOffset + 2]
            };
            indexOffset += 3;

            WorldPoint3 positions[3];
            bool validFace = true;
            for (int vertex = 0; vertex < 3; ++vertex) {
                const int index = indices[vertex].vertex_index;
                if (index < 0) { validFace = false; break; }
                const std::size_t base = static_cast<std::size_t>(index) * 3u;
                if (base + 2 >= attrib.vertices.size()) { validFace = false; break; }
                positions[vertex] = {
                    static_cast<double>(attrib.vertices[base]),
                    static_cast<double>(attrib.vertices[base + 1]),
                    static_cast<double>(attrib.vertices[base + 2])
                };
                if (!std::isfinite(positions[vertex].x) ||
                    !std::isfinite(positions[vertex].y) ||
                    !std::isfinite(positions[vertex].z)) {
                    validFace = false;
                    break;
                }
            }
            if (!validFace) continue;

            const WorldPoint3 faceNormal = Normalize(Cross(
                Subtract(positions[1], positions[0]),
                Subtract(positions[2], positions[0])));
            for (int vertex = 0; vertex < 3; ++vertex) {
                ModelVertex output;
                output.position = positions[vertex];
                output.normal = faceNormal;
                output.u = 0.0f;
                output.v = 0.0f;

                const int normalIndex = indices[vertex].normal_index;
                if (normalIndex >= 0) {
                    const std::size_t base = static_cast<std::size_t>(normalIndex) * 3u;
                    if (base + 2 < attrib.normals.size()) {
                        output.normal = Normalize({
                            static_cast<double>(attrib.normals[base]),
                            static_cast<double>(attrib.normals[base + 1]),
                            static_cast<double>(attrib.normals[base + 2])
                        });
                    }
                }

                const int texCoordIndex = indices[vertex].texcoord_index;
                if (texCoordIndex >= 0) {
                    const std::size_t base = static_cast<std::size_t>(texCoordIndex) * 2u;
                    if (base + 1 < attrib.texcoords.size()) {
                        output.u = static_cast<float>(attrib.texcoords[base]);
                        output.v = static_cast<float>(attrib.texcoords[base + 1]);
                    }
                }
                triangleVertices.push_back(output);
            }
        }
    }

    if (triangleVertices.empty()) {
        if (errorMessage) *errorMessage = "OBJ contains no valid triangle faces: " + path;
        return false;
    }
    model.triangleVertices.swap(triangleVertices);
    model.sourcePath = path;
    model.loaded = true;
    return true;
}

bool LoadModObjModel(const std::string& assetName, ObjModel& model,
                     std::string* resolvedPath) {
    const std::vector<std::string> candidates = ModAssetCandidates("models", assetName, false);
    for (const std::string& path : candidates) {
        ObjModel candidate;
        std::string error;
        if (!LoadObjModel(path, candidate, &error)) {
            std::cerr << "[mods] " << error << '\n';
            continue;
        }
        model = std::move(candidate);
        if (resolvedPath) *resolvedPath = path;
        std::cout << "[mods] Loaded model '" << assetName << "' from " << path << '\n';
        return true;
    }
    return false;
}

bool LoadModSurfaceMap(const std::string& assetName, SurfaceMap& map,
                       std::string* resolvedPath) {
    const std::vector<std::string> candidates = ModAssetCandidates("textures", assetName, true);
    for (const std::string& path : candidates) {
        int width = 0, height = 0;
        stbi_uc* pixels = nullptr;
        if (!DecodeRgba(path, width, height, pixels)) continue;
        SurfaceMap converted;
        converted.width = width;
        converted.height = height;
        converted.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
        for (std::size_t i = 0; i < converted.pixels.size(); ++i) {
            const std::size_t offset = i * 4u;
            converted.pixels[i] = {pixels[offset], pixels[offset + 1], pixels[offset + 2], pixels[offset + 3]};
        }
        stbi_image_free(pixels);
        map = std::move(converted);
        if (resolvedPath) *resolvedPath = path;
        std::cout << "[mods] Loaded texture '" << assetName << "' from " << path << '\n';
        return true;
    }
    return false;
}

SDL_Texture* LoadModTexture(SDL_Renderer* renderer, const std::string& assetName,
                            std::string* resolvedPath) {
    if (renderer == nullptr) return nullptr;
    const std::vector<std::string> candidates = ModAssetCandidates("textures", assetName, true);
    for (const std::string& path : candidates) {
        int width = 0, height = 0;
        stbi_uc* pixels = nullptr;
        if (!DecodeRgba(path, width, height, pixels)) continue;
        SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
            SDL_TEXTUREACCESS_STATIC, width, height);
        if (texture == nullptr || SDL_UpdateTexture(texture, nullptr, pixels, width * 4) != 0) {
            std::cerr << "[mods] Could not upload texture '" << path << "': " << SDL_GetError() << '\n';
            if (texture != nullptr) SDL_DestroyTexture(texture);
            stbi_image_free(pixels);
            continue;
        }
        stbi_image_free(pixels);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        if (resolvedPath) *resolvedPath = path;
        std::cout << "[mods] Loaded SDL texture '" << assetName << "' from " << path << '\n';
        return texture;
    }
    return nullptr;
}

} // namespace solar
