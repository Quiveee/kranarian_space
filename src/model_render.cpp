#include "solar_system/render.h"
#include "settings.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace solar {
namespace {
WorldPoint3 TransformPoint(const WorldPoint3& local, const WorldPoint3& center,
                           double scale, double rotationY, double heading,
                           bool shipCoordinates) {
    if (shipCoordinates) {
        const double x = local.x * scale;
        const double y = local.y * scale;
        const double z = local.z * scale;
        return {center.x - x * std::sin(heading) - z * std::cos(heading),
                center.y + y,
                center.z + x * std::cos(heading) - z * std::sin(heading)};
    }
    const double x = local.x * scale;
    const double y = local.y * scale;
    const double z = local.z * scale;
    const double c = std::cos(rotationY);
    const double s = std::sin(rotationY);
    return {center.x + x * c + z * s,
            center.y + y,
            center.z - x * s + z * c};
}

WorldPoint3 TransformNormal(const WorldPoint3& normal, double rotationY,
                            double heading, bool shipCoordinates) {
    if (shipCoordinates) {
        return {-normal.x * std::sin(heading) - normal.z * std::cos(heading),
                normal.y,
                 normal.x * std::cos(heading) - normal.z * std::sin(heading)};
    }
    const double c = std::cos(rotationY);
    const double s = std::sin(rotationY);
    return {normal.x * c + normal.z * s,
            normal.y,
           -normal.x * s + normal.z * c};
}

WorldPoint3 Cross3(const WorldPoint3& a, const WorldPoint3& b) {
    return {a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x};
}
WorldPoint3 Sub3(const WorldPoint3& a, const WorldPoint3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
double Dot3(const WorldPoint3& a, const WorldPoint3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
WorldPoint3 Normalize3(const WorldPoint3& value) {
    const double length = std::sqrt(Dot3(value, value));
    if (length <= 1e-10) return {0.0, 1.0, 0.0};
    return {value.x / length, value.y / length, value.z / length};
}

bool TriangleOnScreen(const SDL_Vertex& a, const SDL_Vertex& b,
                      const SDL_Vertex& c, int width, int height) {
    const float marginX = static_cast<float>(width) * 4.0f + 2048.0f;
    const float marginY = static_cast<float>(height) * 4.0f + 2048.0f;
    const auto sane = [marginX, marginY](const SDL_Vertex& v) {
        return std::isfinite(v.position.x) && std::isfinite(v.position.y) &&
               std::abs(v.position.x) < marginX && std::abs(v.position.y) < marginY;
    };
    if (!sane(a) || !sane(b) || !sane(c)) return false;
    const float minX = std::min(a.position.x, std::min(b.position.x, c.position.x));
    const float maxX = std::max(a.position.x, std::max(b.position.x, c.position.x));
    const float minY = std::min(a.position.y, std::min(b.position.y, c.position.y));
    const float maxY = std::max(a.position.y, std::max(b.position.y, c.position.y));
    return !(maxX < -2.0f || minX > width + 2.0f ||
             maxY < -2.0f || minY > height + 2.0f);
}

} // namespace

void DrawObjModel(SDL_Renderer* renderer, const ObjModel& model, SDL_Texture* texture,
                  const WorldPoint3& center, double uniformScale, double rotationY,
                  double heading, bool shipCoordinateSpace, double lightX,
                  double lightY, double lightZ, bool emissive, int width, int height,
                  Uint8 alpha) {
    if (!model.loaded || model.triangleVertices.size() < 3 || uniformScale <= 0.0) return;

    const WorldPoint3 viewDirection = Normalize3({
        std::sin(cameraYaw) * std::cos(cameraPitch),
        std::sin(cameraPitch),
        std::cos(cameraYaw) * std::cos(cameraPitch)
    });
    const WorldPoint3 lightDirection = Normalize3({lightX, lightY, lightZ});
    struct DepthTriangle { double depth; SDL_Vertex vertices[3]; };
    std::vector<DepthTriangle> depthTriangles;
    depthTriangles.reserve(model.triangleVertices.size() / 3);
    const bool sphereSurface = !shipCoordinateSpace &&
        model.sourcePath.find("sphere") != std::string::npos;

    for (std::size_t i = 0; i + 2 < model.triangleVertices.size(); i += 3) {
        const ModelVertex& m0 = model.triangleVertices[i];
        const ModelVertex& m1 = model.triangleVertices[i + 1];
        const ModelVertex& m2 = model.triangleVertices[i + 2];
        const WorldPoint3 p0 = TransformPoint(m0.position, center, uniformScale,
            rotationY, heading, shipCoordinateSpace);
        const WorldPoint3 p1 = TransformPoint(m1.position, center, uniformScale,
            rotationY, heading, shipCoordinateSpace);
        const WorldPoint3 p2 = TransformPoint(m2.position, center, uniformScale,
            rotationY, heading, shipCoordinateSpace);

        const WorldPoint3 faceNormal = Normalize3(Cross3(Sub3(p1, p0), Sub3(p2, p0)));
        // OBJ faces are expected to use the standard outward-facing winding.
        // This back-face test keeps the hidden side of closed meshes from
        // bleeding through the visible side on SDL renderers without depth buffers.
        if (Dot3(faceNormal, viewDirection) <= 0.0005) continue;

        const WorldPoint3 world[3] = {p0, p1, p2};
        const ModelVertex* src[3] = {&m0, &m1, &m2};
        SDL_Vertex triangle[3];
        for (int vertex = 0; vertex < 3; ++vertex) {
            const ProjectedPoint projected = ProjectWorld3DPrecise(
                world[vertex], cameraYaw, cameraPitch, width / 2, height / 2, currentZoom);
            if (!std::isfinite(projected.x) || !std::isfinite(projected.y)) {
                triangle[0].position.x = std::numeric_limits<float>::quiet_NaN();
                break;
            }
            const WorldPoint3 normal = Normalize3(TransformNormal(src[vertex]->normal,
                rotationY, heading, shipCoordinateSpace));
            double shade = 1.0;
            double rim = 0.0;
            if (!emissive) {
                const double diffuse = std::max(0.0, Dot3(normal, lightDirection));
                shade = 0.14 + 0.92 * diffuse;
                if (sphereSurface) {
                    const double facing = std::max(0.0,
                        std::min(1.0, std::abs(Dot3(normal, viewDirection))));
                    rim = std::pow(1.0 - facing, 3.0);
                }
            }
            const Uint8 baseTint = static_cast<Uint8>(
                std::max(0.0, std::min(255.0, 255.0 * shade)));
            const Uint8 rimTint = static_cast<Uint8>(std::max(0.0,
                std::min(255.0, 115.0 * rim)));
            const double fogDistance = std::max(0.0, -projected.depth);
            const double fogAmount = std::max(0.0, std::min(0.82,
                1.0 - std::exp(-fogDistance * 0.00042 *
                               advancedSettings.perspectiveDepthMultiplier)));
            const double litRed = std::min(255.0,
                static_cast<double>(baseTint) + rimTint / 3.0);
            const double litGreen = std::min(255.0,
                static_cast<double>(baseTint) + rimTint);
            const double litBlue = std::min(255.0,
                static_cast<double>(baseTint) + rimTint);
            const Uint8 fogRed = static_cast<Uint8>(litRed * (1.0 - fogAmount) +
                                                     86.0 * fogAmount);
            const Uint8 fogGreen = static_cast<Uint8>(litGreen * (1.0 - fogAmount) +
                                                       109.0 * fogAmount);
            const Uint8 fogBlue = static_cast<Uint8>(litBlue * (1.0 - fogAmount) +
                                                      145.0 * fogAmount);
            triangle[vertex].position.x = static_cast<float>(projected.x);
            triangle[vertex].position.y = static_cast<float>(projected.y);
            triangle[vertex].color = {fogRed, fogGreen, fogBlue, alpha};
            // Geometry rotates in world space; UVs remain fixed to the surface.
            triangle[vertex].tex_coord.x = src[vertex]->u;
            triangle[vertex].tex_coord.y = src[vertex]->v;
        }
        if (!std::isfinite(triangle[0].position.x) ||
            !TriangleOnScreen(triangle[0], triangle[1], triangle[2], width, height)) continue;
        const ProjectedPoint d0 = ProjectWorld3DPrecise(
            world[0], cameraYaw, cameraPitch, width / 2, height / 2, currentZoom);
        const ProjectedPoint d1 = ProjectWorld3DPrecise(
            world[1], cameraYaw, cameraPitch, width / 2, height / 2, currentZoom);
        const ProjectedPoint d2 = ProjectWorld3DPrecise(
            world[2], cameraYaw, cameraPitch, width / 2, height / 2, currentZoom);
        DepthTriangle item;
        item.depth = (d0.depth + d1.depth + d2.depth) / 3.0;
        item.vertices[0] = triangle[0];
        item.vertices[1] = triangle[1];
        item.vertices[2] = triangle[2];
        depthTriangles.push_back(item);
    }

    if (!depthTriangles.empty()) {
        std::sort(depthTriangles.begin(), depthTriangles.end(),
            [](const DepthTriangle& a, const DepthTriangle& b) {
                return a.depth < b.depth;
            });
        std::vector<SDL_Vertex> visible;
        visible.reserve(depthTriangles.size() * 3);
        for (const DepthTriangle& item : depthTriangles) {
            visible.push_back(item.vertices[0]);
            visible.push_back(item.vertices[1]);
            visible.push_back(item.vertices[2]);
        }
        SDL_RenderGeometry(renderer, texture, visible.data(),
                           static_cast<int>(visible.size()), nullptr, 0);
    }
}

} // namespace solar
