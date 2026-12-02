#include "solar_system/ui.h"
#include "solar_system/combat.h"
#include "solar_system/save.h"
#include "solar_system/audio.h"
#include "solar_system/system_generator.h"
#include "solar_system/mod_manager.h"
#include "settings.h"
#include "solar_system/upgrades.h"
#include "solar_system/navigation.h"
#include "solar_system/navigation.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

namespace solar {

namespace {
    // HUD caches kept local so RenderScene()'s signature doesn't change.
    TextCache systemSeedCache;
    TextCache systemTagCache;
    TextCache starBNameCache;
    TextCache galaxyHudCache;
    TextCache upgradeHudCache;
    TextCache discoveryBadgeCache;
    TextCache radarHudCache;
    TextCache missileHudCache;
    TextCache combatHintCache;
    SDL_Rect galaxyHudButtonRect = {-10000, -10000, 0, 0};
    SDL_Rect upgradeHudButtonRect = {-10000, -10000, 0, 0};
    bool upgradeShopOpen = false;
    bool advancedSettingsConfirmationOpen = false;
    std::string upgradeShopStatus;
    int upgradeShopCategory = 0;
    double upgradeShopScrollPosition = 0.0;
    double upgradeShopScrollTarget = 0.0;
    int upgradeShopLastWidth = 860;
    int upgradeShopLastHeight = 600;
    int menuMouseX = -1;
    int menuMouseY = -1;
    int helpActiveTab = 0;
    ScreenState modsReturnScreen = ScreenState::MainMenu;
    int modListPage = 0;
}

void DrawTextCached(SDL_Renderer* renderer, TTF_Font* font, TextCache& cache,
                    const std::string& value, SDL_Color color,
                    int x, int y, bool alignRight) {
    if (cache.value != value || cache.texture == nullptr) {
        if (cache.texture != nullptr) {
            SDL_DestroyTexture(cache.texture);
            cache.texture = nullptr;
        }

        SDL_Surface* surface = TTF_RenderUTF8_Blended(font, value.c_str(), color);
        if (surface == nullptr) return;
        cache.texture = SDL_CreateTextureFromSurface(renderer, surface);
        cache.width = surface->w;
        cache.height = surface->h;
        SDL_FreeSurface(surface);
        cache.value = value;
    }

    if (cache.texture == nullptr) return;
    SDL_Rect destination = {
        alignRight ? x - cache.width : x,
        y,
        cache.width,
        cache.height
    };
    SDL_RenderCopy(renderer, cache.texture, nullptr, &destination);
}

void DrawBodyName(SDL_Renderer* renderer, TTF_Font* font, TextCache& cache,
                  const std::string& name, int x, int y) {
    DrawTextCached(renderer, font, cache, name, {205, 222, 245, 235}, x, y);
}

void DestroyTextCache(TextCache& cache) {
    if (cache.texture != nullptr) {
        SDL_DestroyTexture(cache.texture);
        cache.texture = nullptr;
    }
}

void ConvertWindowToRenderCoordinates(SDL_Window* window, SDL_Renderer* renderer,
                                      int windowX, int windowY, int& renderX,
                                      int& renderY) {
    int windowWidth = 1;
    int windowHeight = 1;
    int renderWidth = 1;
    int renderHeight = 1;
    SDL_GetWindowSize(window, &windowWidth, &windowHeight);
    SDL_GetRendererOutputSize(renderer, &renderWidth, &renderHeight);

    renderX = windowX * renderWidth / std::max(1, windowWidth);
    renderY = windowY * renderHeight / std::max(1, windowHeight);
}

void UpdatePlanetScreenPositions(int width, int height) {
    const int centerX = width / 2;
    const int centerY = height / 2;
    for (int i = 0; i < activePlanetCount; ++i) {
        const WorldPoint body = PlanetWorldPosition(i);
        const ProjectedPoint projection = ProjectWorldPrecise(
            body.x, body.z, cameraYaw, cameraPitch, centerX, centerY, currentZoom);
        const double depth = projection.depth;
        if (!std::isfinite(projection.x) || !std::isfinite(projection.y)) {
            planets[i].lastScreenPos = {-10000, -10000};
            planets[i].lastScreenRadius = 0;
            planets[i].lastDepth = depth;
            continue;
        }
        const Point point = {
            static_cast<int>(std::lround(projection.x)),
            static_cast<int>(std::lround(projection.y))
        };
        const int baseRadius = static_cast<int>(planets[i].baseSize * currentZoom *
                                                PerspectiveFactor(depth));
        planets[i].lastScreenPos = point;
        planets[i].lastScreenRadius = std::max(baseRadius, 2);
        planets[i].lastDepth = depth;
    }
    for (int i = 0; i < activeMoonCount; ++i) {
        const WorldPoint body = MoonWorldPosition(i);
        double depth = 0.0;
        const Point point = Project3D(body.x, 0.0, body.z, cameraYaw, cameraPitch,
                                      centerX, centerY, currentZoom, depth);
        moons[i].lastScreenPos = point;
        moons[i].lastScreenRadius = std::max(2, static_cast<int>(moons[i].baseSize *
            currentZoom * PerspectiveFactor(depth)));
        moons[i].lastDepth = depth;
    }
}

void HandleClick(int clickX, int clickY, int renderWidth, int renderHeight) {
    CancelNavigationPathfinding();
    cameraFollowShip = false;
    SelectEnemyTarget(-1); // Clicks never choose enemies; auto-lock owns enemy targeting.

    // Stars: either member of a binary pair selects the central destination (-1).
    bool sunHit = false;
    double sunDepth = -std::numeric_limits<double>::infinity();
    for (int s = 0; s < currentSystem.starCount; ++s) {
        const StarBody& star = currentSystem.stars[s];
        double depth = 0.0;
        const Point starScreen = Project3D(star.position.x, 0.0, star.position.z,
                                           cameraYaw, cameraPitch,
                                           renderWidth / 2, renderHeight / 2,
                                           currentZoom, depth);
        if (starScreen.x < -9000 || starScreen.y < -9000) continue;
        const int starRadius = std::max(12, static_cast<int>(star.radius * currentZoom *
            PerspectiveFactor(depth)) + 8);
        const int dx = clickX - starScreen.x;
        const int dy = clickY - starScreen.y;
        if (dx * dx + dy * dy <= starRadius * starRadius && depth > sunDepth) {
            sunHit = true;
            sunDepth = depth;
        }
    }

    int bestDestination = -2;
    double bestDepth = -std::numeric_limits<double>::infinity();
    for (int i = 0; i < activePlanetCount; ++i) {
        const int dx = clickX - planets[i].lastScreenPos.x;
        const int dy = clickY - planets[i].lastScreenPos.y;
        const int hitRadius = std::max(planets[i].lastScreenRadius + 7, 12);
        if (dx * dx + dy * dy <= hitRadius * hitRadius && planets[i].lastDepth > bestDepth) {
            bestDestination = i;
            bestDepth = planets[i].lastDepth;
        }
    }

    for (int i = 0; i < activeMoonCount; ++i) {
        const int dx = clickX - moons[i].lastScreenPos.x;
        const int dy = clickY - moons[i].lastScreenPos.y;
        const int hitRadius = std::max(moons[i].lastScreenRadius + 7, 9);
        if (dx * dx + dy * dy <= hitRadius * hitRadius && moons[i].lastDepth > bestDepth) {
            bestDestination = PLANET_COUNT + i;
            bestDepth = moons[i].lastDepth;
        }
    }

    if (sunHit && sunDepth > bestDepth) {
        focusedPlanet = -1;
        targetZoom = 3.2;
        StartNavigationToDestination(-1);
    } else if (bestDestination >= PLANET_COUNT) {
        const int moonIndex = bestDestination - PLANET_COUNT;
        focusedPlanet = moons[moonIndex].parentPlanet;
        targetZoom = 3.8;
        StartNavigationToDestination(bestDestination);
    } else if (bestDestination >= 0) {
        focusedPlanet = bestDestination;
        targetZoom = 3.2;
        StartNavigationToDestination(bestDestination);
    } else {
        focusedPlanet = -1;
        targetZoom = 0.75;
        if (autopilotEnabled || orbitingDestination) {
            autopilotEnabled = false;
            orbitingDestination = false;
            routeWaypoints.clear();
            routeStatus = "Navigation cancelled";
        }
        selectedDestinationIndex = -2;
        routePlanetIndex = -2;
    }
}

namespace {
void DrawMenuText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int centerX, int y, SDL_Color color);
}

namespace {
void DrawMenuText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int centerX, int y, SDL_Color color);
}

void RenderScene(SDL_Renderer* renderer, TTF_Font* font,
                 TextCache& focusCache, TextCache& controlsCache,
                 TextCache& pauseCache, TextCache& shipControlsCache,
                 TextCache& statusCache, TextCache& routeCache, TextCache& scanCache,
                 TextCache& healthCache, TextCache& scoreCache,
                 TextCache helpCaches[12], TextCache planetNameCaches[PLANET_COUNT + 1],
                 TextCache moonNameCaches[MOON_COUNT], TextCache journalCaches[JOURNAL_CACHE_COUNT], const RenderAssets& assets,
                 const std::deque<TrailPoint>& trail,
                 int width, int height, double elapsedSeconds) {
    SDL_SetRenderDrawColor(renderer, 5, 7, 18, 255);
    SDL_RenderClear(renderer);
    DrawStarfield(renderer, assets.stars, width, height, elapsedSeconds);

    const int centerX = width / 2;
    const int centerY = height / 2;

    // Orbital paths remain anchored in world space as the camera moves.
    SetDrawColor(renderer, {40, 40, 60, 255});
    for (int i = 0; i < activePlanetCount; ++i) {
        const double radius = planets[i].orbitRadius;
        bool firstPoint = true;
        Point previous = {0, 0};
        for (int j = 0; j <= 96; ++j) {
            const double theta = 2.0 * PI * j / 96.0;
            const WorldPoint orbitPoint = {radius * std::cos(theta), radius * std::sin(theta)};
            const Point point = WorldToScreenPoint(orbitPoint, width, height);
            if (!firstPoint) SDL_RenderDrawLine(renderer, previous.x, previous.y, point.x, point.y);
            previous = point;
            firstPoint = false;
        }
    }

    // Route and exhaust are drawn behind celestial bodies; the impact sparks
    // are drawn after them so the burst remains visible at a planet's surface.
    DrawShipSolarOrbitGuide(renderer, width, height);
    DrawWorldRoute(renderer, routeWaypoints, width, height);

    // Depth-sort the Sun, planets and ship together. The ship can now pass
    // behind a planet instead of behaving like a UI overlay.
    std::vector<RenderItem> renderList;
    renderList.reserve(PLANET_COUNT + MOON_COUNT + 436 + assets.meteors.size() + enemyShips.size());

    // Stars: one central star, or two orbiting a barycenter at the origin.
    for (int s = 0; s < currentSystem.starCount; ++s) {
        const StarBody& star = currentSystem.stars[s];
        const ProjectedPoint starProjection = ProjectWorldPrecise(
            star.position.x, star.position.z, cameraYaw, cameraPitch,
            centerX, centerY, currentZoom);
        if (!std::isfinite(starProjection.x) || !std::isfinite(starProjection.y))
            continue;
        const double starDepth = starProjection.depth;
        const Point starScreen = {
            static_cast<int>(std::lround(starProjection.x)),
            static_cast<int>(std::lround(starProjection.y))
        };
        const int starRadius = static_cast<int>(star.radius * currentZoom *
                                                PerspectiveFactor(starDepth));
        renderList.push_back({s == 0 ? -1 : -3, starDepth, starScreen, starRadius,
                              {255, 200, 0, 255}, {255, 130, 0, 255}});
    }

    for (int i = 0; i < activePlanetCount; ++i) {
        const WorldPoint body = PlanetWorldPosition(i);
        double depth = 0.0;
        const Point point = Project3D(body.x, 0.0, body.z, cameraYaw, cameraPitch,
                                      centerX, centerY, currentZoom, depth);
        if (point.x < -9000 || point.y < -9000) {
            planets[i].lastScreenPos = point;
            planets[i].lastScreenRadius = 0;
            planets[i].lastDepth = depth;
            continue;
        }
        const int radius = std::max(2, static_cast<int>(planets[i].baseSize *
            currentZoom * PerspectiveFactor(depth)));
        planets[i].lastScreenPos = point;
        planets[i].lastScreenRadius = radius;
        planets[i].lastDepth = depth;
        renderList.push_back({i, depth, point, radius, planets[i].color, {0, 0, 0, 255}});
    }

    for (int i = 0; i < activeMoonCount; ++i) {
        const WorldPoint moon = MoonWorldPosition(i);
        const ProjectedPoint projection = ProjectWorldPrecise(
            moon.x, moon.z, cameraYaw, cameraPitch, centerX, centerY, currentZoom);
        if (!std::isfinite(projection.x) || !std::isfinite(projection.y)) {
            moons[i].lastScreenPos = {-10000, -10000};
            moons[i].lastScreenRadius = 0;
            moons[i].lastDepth = projection.depth;
            continue;
        }
        const double depth = projection.depth;
        const Point point = {
            static_cast<int>(std::lround(projection.x)),
            static_cast<int>(std::lround(projection.y))
        };
        const int radius = std::max(2, static_cast<int>(moons[i].baseSize * currentZoom *
            PerspectiveFactor(depth)));
        moons[i].lastScreenPos = point;
        moons[i].lastScreenRadius = radius;
        moons[i].lastDepth = depth;
        renderList.push_back({100 + i, depth, point, radius,
                              {165, 169, 177, 255}, {0, 0, 0, 255}});
    }
    for (size_t i = 0; i < enemyShips.size(); ++i) {
        if (!enemyShips[i].active) continue;
        const ProjectedPoint projected = ProjectWorldPrecise(enemyShips[i].position.x,
            enemyShips[i].position.z, cameraYaw, cameraPitch, centerX, centerY, currentZoom);
        if (!std::isfinite(projected.x) || !std::isfinite(projected.y)) {
            enemyShips[i].lastScreenPos = {-10000, -10000};
            enemyShips[i].lastScreenRadius = 0;
            continue;
        }
        enemyShips[i].lastScreenPos = {static_cast<int>(std::lround(projected.x)),
                                       static_cast<int>(std::lround(projected.y))};
        enemyShips[i].lastScreenRadius = std::max(2, static_cast<int>(enemyShips[i].radius *
            currentZoom * PerspectiveFactor(projected.depth)));
        renderList.push_back({-2000 - static_cast<int>(i), projected.depth,
            enemyShips[i].lastScreenPos, enemyShips[i].lastScreenRadius,
            {190, 70, 80, 255}, {255, 150, 140, 255}});
    }

    const ProjectedPoint shipProjection = ProjectWorldPrecise(
        shipPosition.x, shipPosition.z, cameraYaw, cameraPitch,
        centerX, centerY, currentZoom);
    if (std::isfinite(shipProjection.x) && std::isfinite(shipProjection.y))
        renderList.push_back({-2, shipProjection.depth,
        {static_cast<int>(std::lround(shipProjection.x)),
         static_cast<int>(std::lround(shipProjection.y))},
        std::max(2, static_cast<int>(SHIP_HALF_LENGTH * currentZoom *
                                     PerspectiveFactor(shipProjection.depth))),
        {145, 183, 211, 255}, {49, 119, 169, 255}});

    for (size_t i = 0; i < assets.meteors.size(); ++i) {
        const ProjectedPoint projected = ProjectWorld3DPrecise(
            MeteorWorldPosition(assets.meteors[i]), cameraYaw, cameraPitch,
            centerX, centerY, currentZoom);
        if (!std::isfinite(projected.x) || !std::isfinite(projected.y) ||
            projected.x < -50.0 || projected.x > width + 50.0 ||
            projected.y < -50.0 || projected.y > height + 50.0) continue;
        const int radius = std::max(1, static_cast<int>(assets.meteors[i].size *
            currentZoom * PerspectiveFactor(projected.depth)));
        renderList.push_back({-1000 - static_cast<int>(i), projected.depth,
            {static_cast<int>(std::lround(projected.x)),
             static_cast<int>(std::lround(projected.y))}, radius,
            {69, 76, 91, 255}, {123, 133, 151, 255}});
    }

    // Saturn's rings are split into depth-sorted arc segments. This lets
    // a foreground star/corona correctly cover far-side ring arcs.
    if (activePlanetCount > 5) {
        const WorldPoint saturnCenter = PlanetWorldPosition(5);
        const double ringBands[3][2] = {{20.0, 25.0}, {27.0, 32.0}, {34.0, 40.0}};
        for (int band = 0; band < 3; ++band) {
            const double middleRadius = (ringBands[band][0] + ringBands[band][1]) * 0.5;
            for (int segment = 0; segment < 144; ++segment) {
                const double angle = 2.0 * PI * (segment + 0.5) / 144.0;
                const WorldPoint3 sample = {
                    saturnCenter.x + std::cos(angle) * middleRadius,
                    1.2 + std::sin(angle) * middleRadius * 0.045,
                    saturnCenter.z + std::sin(angle) * middleRadius
                };
                const ProjectedPoint projected = ProjectWorld3DPrecise(
                    sample, cameraYaw, cameraPitch, centerX, centerY, currentZoom);
                renderList.push_back({-3000 - band * 144 - segment, projected.depth,
                    {static_cast<int>(std::lround(projected.x)),
                     static_cast<int>(std::lround(projected.y))},
                    1, {190, 160, 120, 150}, {0, 0, 0, 0}});
            }
        }
    }

    std::sort(renderList.begin(), renderList.end(),
              [](const RenderItem& a, const RenderItem& b) {
                  return a.depth < b.depth;
              });

    for (const RenderItem& item : renderList) {
        if (item.id <= -3000 && item.id > -3432) {
            const int ringIndex = -3000 - item.id;
            DrawSaturnRingSegment(renderer, ringIndex % 144, ringIndex / 144, width, height);
        } else if (item.id <= -2000) {
            const size_t enemyIndex = static_cast<size_t>(-2000 - item.id);
            if (enemyIndex < enemyShips.size()) {
                DrawEnemyShip(renderer, enemyShips[enemyIndex], assets.enemyModel, assets.enemyTexture, width, height);
                DrawCircleOutline(renderer, enemyShips[enemyIndex].lastScreenPos.x,
                    enemyShips[enemyIndex].lastScreenPos.y,
                    std::max(5, enemyShips[enemyIndex].lastScreenRadius + 2),
                    {255, 88, 88, 200}, 24);
                if (static_cast<int>(enemyIndex) == lockedEnemyIndex) {
                    DrawCircleOutline(renderer, enemyShips[enemyIndex].lastScreenPos.x,
                        enemyShips[enemyIndex].lastScreenPos.y,
                        enemyShips[enemyIndex].lastScreenRadius + 8,
                        {255, 106, 106, 245}, 48);
                    DrawCircleOutline(renderer, enemyShips[enemyIndex].lastScreenPos.x,
                        enemyShips[enemyIndex].lastScreenPos.y,
                        enemyShips[enemyIndex].lastScreenRadius + 12,
                        {255, 180, 118, 135}, 48);
                }
            }
        } else if (item.id <= -1000) {
            const size_t meteorIndex = static_cast<size_t>(-1000 - item.id);
            if (meteorIndex < assets.meteors.size())
                DrawMeteor(renderer, assets.meteors[meteorIndex], width, height);
        } else if (item.id == -2) {
            if (shipHealth > 0) {
                DrawSpaceship(renderer, assets.shipGlowTexture, assets.shipModel,
                              assets.shipTexture, width, height, shipHeading, elapsedSeconds);
            }
        } else if (item.id == -1 || item.id == -3) {
            const StarBody& star = currentSystem.stars[item.id == -1 ? 0 : 1];
            const bool tinted = !currentSystem.classic; // classic Sol stays untouched
            if (tinted) {
                SDL_SetTextureColorMod(assets.sunGlowTexture, star.color.r, star.color.g, star.color.b);
                SDL_SetTextureColorMod(assets.sunTexture, star.color.r, star.color.g, star.color.b);
            }
            // Procedural solar-plasma corona: the radial texture supplies a
            // soft bloom while phase-shifted filaments add animated turbulence.
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
            DrawTextureCentered(renderer, assets.sunGlowTexture,
                item.screenPos.x, item.screenPos.y, std::max(1, item.radius * 4));
            for (int filament = 0; filament < 36; ++filament) {
                const double angle = 2.0 * PI * filament / 36.0;
                const double turbulence =
                    0.5 + 0.5 * std::sin(elapsedSeconds * 2.8 +
                                         filament * 1.71 +
                                         std::sin(elapsedSeconds * 1.3 + filament) * 1.4);
                const double innerRadius = item.radius * (0.92 + turbulence * 0.10);
                const double outerRadius = item.radius * (1.18 + turbulence * 0.42);
                const int x0 = item.screenPos.x +
                    static_cast<int>(std::lround(std::cos(angle) * innerRadius));
                const int y0 = item.screenPos.y +
                    static_cast<int>(std::lround(std::sin(angle) * innerRadius));
                const int x1 = item.screenPos.x +
                    static_cast<int>(std::lround(std::cos(angle) * outerRadius));
                const int y1 = item.screenPos.y +
                    static_cast<int>(std::lround(std::sin(angle) * outerRadius));
                SDL_SetRenderDrawColor(renderer, 255,
                    static_cast<Uint8>(150 + turbulence * 85.0),
                    static_cast<Uint8>(75 + turbulence * 105.0),
                    static_cast<Uint8>(28 + turbulence * 68.0));
                SDL_RenderDrawLine(renderer, x0, y0, x1, y1);
            }
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
            DrawTexturedSphere(renderer, assets.sunTexture,
                               {star.position.x, 0.0, star.position.z},
                               star.radius, sunRotationAngle,
                               0.0, 1.0, 0.0, true, width, height, &assets.sphereModel);
            if (tinted) {
                SDL_SetTextureColorMod(assets.sunGlowTexture, 255, 255, 255);
                SDL_SetTextureColorMod(assets.sunTexture, 255, 255, 255);
            }
            DrawCircleOutline(renderer, item.screenPos.x, item.screenPos.y, item.radius,
                              tinted ? star.color : SDL_Color{255, 202, 103, 255}, 64);
            DrawBodyName(renderer, font, item.id == -1 ? planetNameCaches[0] : starBNameCache,
                         star.name, item.screenPos.x + item.radius + 8, item.screenPos.y - 8);
        } else if (item.id >= 100) {
            const int moonIndex = item.id - 100;
            if (moonIndex >= 0 && moonIndex < activeMoonCount) {
                const int destinationId = PLANET_COUNT + moonIndex;
                if (routePlanetIndex == destinationId) {
                    DrawTextureCentered(renderer, assets.selectionGlowTexture,
                        item.screenPos.x, item.screenPos.y, std::max(1, item.radius * 3));
                }
                const WorldPoint moon = MoonWorldPosition(moonIndex);
                DrawTexturedSphere(renderer, assets.moonTextures[moonTextureSlot[moonIndex]],   // was [moonIndex]
                    {moon.x, 0.0, moon.z}, moons[moonIndex].baseSize,
                    moons[moonIndex].rotationAngle, -moon.x, 0.0, -moon.z,
                    false, width, height, &assets.sphereModel,
                    MoonRenderAlpha(moonIndex));
                DrawBodyName(renderer, font, moonNameCaches[moonIndex], moons[moonIndex].name,
                    item.screenPos.x + item.radius + 5, item.screenPos.y - 7);
            }
        } else {
            if (item.id == focusedPlanet) {
                const double pulse = 0.5 + 0.5 * std::sin(elapsedSeconds * 2.4);
                DrawTextureCentered(renderer, assets.selectionGlowTexture,
                    item.screenPos.x, item.screenPos.y,
                    std::max(1, static_cast<int>(item.radius * 2.7)));
                DrawCircleOutline(renderer, item.screenPos.x, item.screenPos.y,
                    item.radius + 4 + static_cast<int>(pulse * 2.0),
                    {125, 190, 255, static_cast<Uint8>(170 + pulse * 70)}, 64);
            }
            const WorldPoint body = PlanetWorldPosition(item.id);
            const bool focusedOrbit = currentZoom >= 1.7 && focusedPlanet >= 0;
            const bool blurOther = focusedOrbit && item.id != focusedPlanet;
            const int textureSlot = planetTextureSlot[item.id];
            SDL_Texture* bodyTexture = blurOther
                ? assets.blurredPlanetTextures[textureSlot] : assets.planetTextures[textureSlot];
            DrawTexturedSphere(renderer, bodyTexture,
                {body.x, 0.0, body.z}, planets[item.id].baseSize,
                planets[item.id].rotationAngle,
                -body.x, 0.0, -body.z, false, width, height, &assets.sphereModel);
            DrawCircleOutline(renderer, item.screenPos.x, item.screenPos.y,
                              item.radius, {10, 13, 25, 210}, 48);
            DrawBodyName(renderer, font, planetNameCaches[item.id + 1],
                         planets[item.id].name,
                         item.screenPos.x + item.radius + 7, item.screenPos.y - 8);
        }
    }

    // Screen-space enemy markers remain visible when enemy models become sub-pixel.
    for (const EnemyShip& enemy : enemyShips) {
        if (!enemy.active) continue;
        const Point center = enemy.lastScreenPos;
        const WorldPoint noseWorld = {
            enemy.position.x + std::cos(enemy.heading) * 12.0,
            enemy.position.z + std::sin(enemy.heading) * 12.0
        };
        const Point nose = WorldToScreenPoint(noseWorld, width, height);
        double dx = static_cast<double>(nose.x - center.x);
        double dy = static_cast<double>(nose.y - center.y);
        double length = std::sqrt(dx * dx + dy * dy);
        if (length < 1.0) {
            dx = std::cos(enemy.heading - cameraYaw);
            dy = -std::sin(enemy.heading - cameraYaw) * std::max(0.25, std::cos(cameraPitch));
            length = std::max(1.0, std::sqrt(dx * dx + dy * dy));
        }
        dx /= length;
        dy /= length;
        const double nx = -dy;
        const double ny = dx;
        const Point marker[3] = {
            {static_cast<int>(std::lround(center.x + dx * 11.0)),
             static_cast<int>(std::lround(center.y + dy * 11.0))},
            {static_cast<int>(std::lround(center.x - dx * 4.0 + nx * 7.0)),
             static_cast<int>(std::lround(center.y - dy * 4.0 + ny * 7.0))},
            {static_cast<int>(std::lround(center.x - dx * 4.0 - nx * 7.0)),
             static_cast<int>(std::lround(center.y - dy * 4.0 - ny * 7.0))}
        };
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        DrawCircleOutline(renderer, center.x, center.y,
            std::max(11, std::min(20, enemy.lastScreenRadius + 7)),
            {255, 96, 112, 205}, 40);
        DrawCircleOutline(renderer, center.x, center.y,
            std::max(15, std::min(25, enemy.lastScreenRadius + 12)),
            {255, 155, 128, 95}, 40);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
        DrawFilledPolygon(renderer, marker, 3, {255, 122, 126, 245});
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    }

    // Draw the accumulated trail above the world bodies. This makes the ship's
    // orbit path remain visible when the parent planet would otherwise hide it.
    DrawShipTrail(renderer, trail, width, height);
    DrawLaserProjectiles(renderer, playerProjectiles, enemyProjectiles, width, height);
    DrawGuidedMissiles(renderer, guidedMissiles, width, height);
    DrawWorldParticles(renderer, collisionParticles, width, height);
    DrawWorldArrivalEffects(renderer, arrivalEffects, width, height);

    const auto drawDiscoveryBadge = [&](int x, int y) {
        DrawFilledCircle(renderer, x, y, 9, {255, 145, 55, 245});
        DrawCircleOutline(renderer, x, y, 9, {255, 224, 170, 255}, 32);
        DrawTextCached(renderer, font, discoveryBadgeCache, "!",
                       {25, 25, 35, 255}, x - 2, y - 8);
    };
    if (!rewardClaimed[0]) {
        for (int s = 0; s < currentSystem.starCount; ++s) {
            const StarBody& star = currentSystem.stars[s];
            const ProjectedPoint p = ProjectWorldPrecise(
                star.position.x, star.position.z, cameraYaw, cameraPitch,
                centerX, centerY, currentZoom);
            if (!std::isfinite(p.x) || !std::isfinite(p.y)) continue;
            const int radius = static_cast<int>(star.radius * currentZoom *
                                                PerspectiveFactor(p.depth));
            drawDiscoveryBadge(static_cast<int>(std::lround(p.x)),
                               static_cast<int>(std::lround(p.y)) - radius - 12);
        }
    }
    for (int i = 0; i < activePlanetCount; ++i) {
        if (rewardClaimed[i + 1]) continue;
        const WorldPoint body = PlanetWorldPosition(i);
        const ProjectedPoint p = ProjectWorldPrecise(
            body.x, body.z, cameraYaw, cameraPitch, centerX, centerY, currentZoom);
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) continue;
        const int radius = std::max(2, static_cast<int>(planets[i].baseSize *
            currentZoom * PerspectiveFactor(p.depth)));
        drawDiscoveryBadge(static_cast<int>(std::lround(p.x)),
                           static_cast<int>(std::lround(p.y)) - radius - 12);
    }
    if (orbitingDestination && routePlanetIndex >= 0 &&
        routePlanetIndex < activePlanetCount) {
        for (int i = 0; i < activeMoonCount; ++i) {
            if (moons[i].parentPlanet != routePlanetIndex ||
                rewardClaimed[PLANET_COUNT + i + 1]) continue;
            const WorldPoint body = MoonWorldPosition(i);
            const ProjectedPoint p = ProjectWorldPrecise(
                body.x, body.z, cameraYaw, cameraPitch, centerX, centerY, currentZoom);
            if (!std::isfinite(p.x) || !std::isfinite(p.y)) continue;
            const int radius = std::max(2, static_cast<int>(moons[i].baseSize *
                currentZoom * PerspectiveFactor(p.depth)));
            drawDiscoveryBadge(static_cast<int>(std::lround(p.x)),
                               static_cast<int>(std::lround(p.y)) - radius - 10);
        }
    }

    const SDL_Color hudColor = {200, 200, 220, 255};
    std::string focusText = "Destination: none - click a planet or the Sun";
    if (routePlanetIndex >= -1 && routePlanetIndex < DESTINATION_COUNT) {
        focusText = std::string("Destination: ") + DestinationName(routePlanetIndex);
    }
    DrawTextCached(renderer, font, focusCache, focusText, hudColor, 15, 12);
    DrawTextCached(renderer, font, routeCache, routeStatus,
                   {135, 190, 220, 255}, 15, 36);
    DrawTextCached(renderer, font, healthCache, "HULL", hudColor, 15, 61);
    DrawTextCached(renderer, font, scoreCache,
        std::string("SCORE: ") + std::to_string(score) + "   COINS: " + std::to_string(coins),
        {255, 218, 125, 255}, width - 15, 63, true);

    DrawTextCached(renderer, font, systemSeedCache, SystemHeadline(),
                   {150, 215, 255, 255}, width - 15, 87, true);
    const std::string systemTags = SystemTagString();
    if (!systemTags.empty())
        DrawTextCached(renderer, font, systemTagCache, systemTags,
                       {255, 190, 110, 255}, width - 15, 109, true);

    // Compact clickable Galaxy shortcut in the top HUD.
    galaxyHudButtonRect = {width - 126, 135, 112, 29};
    const bool galaxyHovered = menuMouseX >= galaxyHudButtonRect.x &&
        menuMouseX <= galaxyHudButtonRect.x + galaxyHudButtonRect.w &&
        menuMouseY >= galaxyHudButtonRect.y &&
        menuMouseY <= galaxyHudButtonRect.y + galaxyHudButtonRect.h;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    if (galaxyHovered) {
        SDL_Rect glow = {galaxyHudButtonRect.x - 3, galaxyHudButtonRect.y - 3,
                         galaxyHudButtonRect.w + 6, galaxyHudButtonRect.h + 6};
        SDL_SetRenderDrawColor(renderer, 45, 165, 230, 65);
        SDL_RenderFillRect(renderer, &glow);
    }
    SDL_SetRenderDrawColor(renderer, galaxyHovered ? 34 : 13,
                           galaxyHovered ? 94 : 36, galaxyHovered ? 132 : 62, 238);
    SDL_RenderFillRect(renderer, &galaxyHudButtonRect);
    SDL_SetRenderDrawColor(renderer, galaxyHovered ? 155 : 78,
                           galaxyHovered ? 226 : 152, galaxyHovered ? 255 : 202, 255);
    SDL_RenderDrawRect(renderer, &galaxyHudButtonRect);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    DrawMenuText(renderer, font, "[G] GALAXY",
        galaxyHudButtonRect.x + galaxyHudButtonRect.w / 2,
        galaxyHudButtonRect.y + 6,
        {static_cast<Uint8>(galaxyHovered ? 240 : 200), 225, 255, 255});

    upgradeHudButtonRect = {width - 286, 135, 150, 29};
    const bool upgradeHovered = menuMouseX >= upgradeHudButtonRect.x &&
        menuMouseX <= upgradeHudButtonRect.x + upgradeHudButtonRect.w &&
        menuMouseY >= upgradeHudButtonRect.y &&
        menuMouseY <= upgradeHudButtonRect.y + upgradeHudButtonRect.h;
    if (upgradeHovered) {
        SDL_Rect glow = {upgradeHudButtonRect.x - 3, upgradeHudButtonRect.y - 3,
                         upgradeHudButtonRect.w + 6, upgradeHudButtonRect.h + 6};
        SDL_SetRenderDrawColor(renderer, 205, 151, 48, 65);
        SDL_RenderFillRect(renderer, &glow);
    }
    SDL_SetRenderDrawColor(renderer, upgradeHovered ? 94 : 43,
                           upgradeHovered ? 72 : 39, upgradeHovered ? 27 : 26, 238);
    SDL_RenderFillRect(renderer, &upgradeHudButtonRect);
    SDL_SetRenderDrawColor(renderer, upgradeHovered ? 255 : 175,
                           upgradeHovered ? 211 : 143, upgradeHovered ? 111 : 69, 255);
    SDL_RenderDrawRect(renderer, &upgradeHudButtonRect);
    DrawMenuText(renderer, font, "[U] UPGRADES",
        upgradeHudButtonRect.x + upgradeHudButtonRect.w / 2,
        upgradeHudButtonRect.y + 6,
        {static_cast<Uint8>(upgradeHovered ? 255 : 225), 220, 170, 255});

    // Three simple blocks make the 3-HP hull state visible at a glance.
    for (int i = 0; i < 3; ++i) {
        SDL_Rect block = {68 + i * 25, 62, 19, 15};
        if (i < shipHealth) {
            const SDL_Color hpColor = shipHealth == 1
                ? SDL_Color{255, 155, 65, 255}
                : SDL_Color{78, 220, 166, 255};
            SetDrawColor(renderer, hpColor);
        } else {
            SetDrawColor(renderer, {75, 48, 58, 255});
        }
        SDL_RenderFillRect(renderer, &block);
        SetDrawColor(renderer, {180, 190, 210, 180});
        SDL_RenderDrawRect(renderer, &block);
    }

    if (scanningMoonIndex >= 0 && scanningMoonIndex < MOON_COUNT && !moonScanComplete) {
        const int percent = static_cast<int>(100.0 * Clamp01(moonScanElapsed / MOON_SCAN_SECONDS));
        const int barX = 15;
        const int barY = 105;
        const int barW = 250;
        const int barH = 11;
        DrawTextCached(renderer, font, scanCache,
            std::string("SCANNING ") + moons[scanningMoonIndex].name + "  " +
                std::to_string(percent) + "%",
            {130, 220, 255, 255}, barX, 83);
        SDL_Rect glow = {barX - 2, barY - 2, barW + 4, barH + 4};
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 35, 160, 230, 55);
        SDL_RenderFillRect(renderer, &glow);
        SDL_Rect background = {barX, barY, barW, barH};
        SDL_SetRenderDrawColor(renderer, 20, 35, 52, 245);
        SDL_RenderFillRect(renderer, &background);
        SDL_Rect fill = {barX, barY, static_cast<int>(barW *
            Clamp01(moonScanElapsed / MOON_SCAN_SECONDS)), barH};
        SDL_SetRenderDrawColor(renderer, 64, 207, 255, 255);
        SDL_RenderFillRect(renderer, &fill);
        SDL_SetRenderDrawColor(renderer, 168, 224, 247, 235);
        SDL_RenderDrawRect(renderer, &background);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    } else {
        scanCache.value.clear();
    }

    DrawTextCached(renderer, font, controlsCache,
        "Left-drag: Camera | Wheel: Zoom | Click planet/moon/Sun: Navigate | F: Cannon | Esc: Pause",
        hudColor, 15, std::max(15, height - 70));
    DrawTextCached(renderer, font, shipControlsCache,
        "Right-drag: Manual steer | B: Boost | C: Recenter | J: Journal | G: Galaxy | U: Upgrades",
        {135, 190, 220, 255}, 15, std::max(15, height - 46));
    DrawTextCached(renderer, font, combatHintCache,
        "Middle-Click / R: Radar Lock | Space: Launch Kr-1E / Kr-1B | X: Repair | T: 5x Orbits",
        {159, 219, 191, 255}, 15, std::max(15, height - 24));

    int missilesInFlight = 0;
    std::string missileTracking;
    for (const GuidedMissile& missile : guidedMissiles) {
        if (!missile.active) continue;
        ++missilesInFlight;
        if (missileTracking.empty()) {
            if (missile.variant == MissileVariant::Kr1E)
                missileTracking = "TRACKING ENEMY " +
                    std::to_string(missile.targetIndex + 1);
            else if (missile.targetIndex >= 0 &&
                     missile.targetIndex < activeMoonCount)
                missileTracking = std::string("TRACKING ") +
                    moons[missile.targetIndex].name;
        }
    }
    const std::string eReload = kr1EAmmo < kr1EMaxAmmo
        ? "  (+" + std::to_string(static_cast<int>(std::ceil(kr1EReloadTimer))) + "s)"
        : "";
    const std::string bReload = kr1BAmmo < kr1BMaxAmmo
        ? "  (+" + std::to_string(static_cast<int>(std::ceil(kr1BReloadTimer))) + "s)"
        : "";
    DrawTextCached(renderer, font, missileHudCache,
        "KR-1E " + std::to_string(kr1EAmmo) + "/" + std::to_string(kr1EMaxAmmo) + eReload +
        "   |   KR-1B " + std::to_string(kr1BAmmo) + "/" +
        std::to_string(kr1BMaxAmmo) + bReload +
        "   |   IN FLIGHT " + std::to_string(missilesInFlight) +
        (missileTracking.empty() ? "" : "   |   " + missileTracking),
        {255, 204, 145, 255}, 15, 157);

    const auto drawReloadBar = [&](int x, int y, int barWidth,
                                   int ammo, int capacity, double timer,
                                   double reloadDuration) {
        SDL_Rect background = {x, y, barWidth, 5};
        SDL_SetRenderDrawColor(renderer, 20, 43, 38, 235);
        SDL_RenderFillRect(renderer, &background);
        const double progress = ammo >= capacity
            ? 1.0 : Clamp01(1.0 - timer / std::max(0.001, reloadDuration));
        SDL_Rect fill = {x, y, static_cast<int>(barWidth * progress), 5};
        SDL_SetRenderDrawColor(renderer, 81, 227, 143, 245);
        SDL_RenderFillRect(renderer, &fill);
        SDL_SetRenderDrawColor(renderer, 94, 160, 119, 210);
        SDL_RenderDrawRect(renderer, &background);
    };
    drawReloadBar(15, 181, 108, kr1EAmmo, kr1EMaxAmmo, kr1EReloadTimer,
                  MissileReloadDuration(MissileVariant::Kr1E));
    drawReloadBar(139, 181, 108, kr1BAmmo, kr1BMaxAmmo, kr1BReloadTimer,
                  MissileReloadDuration(MissileVariant::Kr1B));

    if (radarActive) {
        if (radarLockedType != RadarTargetType::None) {
            const double closure = RadarLockedClosureRate();
            const std::string closureText = std::string("CLOSURE ") +
                (closure >= 0.0 ? "+" : "") +
                std::to_string(static_cast<int>(std::lround(closure))) + " u/s";
            DrawTextCached(renderer, font, radarHudCache,
                "RADAR LOCK // " + RadarLockName() + "  RANGE " +
                std::to_string(static_cast<int>(std::lround(RadarLockedRange()))) +
                " u  " + closureText,
                {108, 238, 163, 255}, 15, 198);
        } else {
            DrawTextCached(renderer, font, radarHudCache,
                "RADAR ACTIVE // SCANNING CONTACTS",
                {108, 238, 163, 255}, 15, 198);
        }
    } else {
        radarHudCache.value.clear();
    }

    const std::string boostText = shipBoostTime > 0.0
        ? std::string("BOOST ") + std::to_string(static_cast<int>(std::ceil(shipBoostTime))) + "s"
        : (shipBoostCooldown > 0.0
            ? std::string("BOOST CD ") + std::to_string(static_cast<int>(std::ceil(shipBoostCooldown))) + "s"
            : "BOOST READY");
    const char* cameraMode = cameraFollowShip ? "FOLLOW SHIP" :
        (orbitingDestination || selectedDestinationIndex != -2 ? "ORBIT BODY" :
         (focusedPlanet >= 0 ? "FOCUSED BODY" : "SOLAR VIEW"));
    const std::string statusText =
        std::string("Time: ") + (fastForwardOrbits ? "5.0x (ORBITS)" : "1.0x") + "  |  Orbits: " +
        (orbitMotionEnabled ? "ON" : "OFF") + "  |  Autopilot: " +
        (autopilotEnabled ? "ON" : (orbitingDestination ? "ORBIT" : "OFF")) +
        "  |  Camera: " + cameraMode +
        "  |  " + boostText + "  |  HP: " + std::to_string(shipHealth) + "/" +
        std::to_string(shipMaxHealth) + "  |  SH: " +
        std::to_string(static_cast<int>(std::ceil(shipShield))) + "/" +
        std::to_string(static_cast<int>(shipMaxShield));
    DrawTextCached(renderer, font, statusCache, statusText, hudColor, width - 15, 15, true);
    if (screenState == ScreenState::Playing && !showHelp && !showJournal)
        DrawRadarSectorScope(renderer, width, height);

    if (isPaused) {
        DrawTextCached(renderer, font, pauseCache, "[ PAUSED ]",
                       {255, 100, 110, 255}, width - 15, 40, true);
    } else if (shipHealth <= 0) {
        DrawTextCached(renderer, font, pauseCache, "[ SHIP DESTROYED - PRESS X ]",
                       {255, 100, 110, 255}, width - 15, 40, true);
    }

    if (showHelp) {
        const int panelWidth = std::min(760, std::max(300, width - 40));
        const int panelHeight = std::min(440, std::max(360, height - 40));
        SDL_Rect panel = {(width - panelWidth) / 2, (height - panelHeight) / 2,
                          panelWidth, panelHeight};
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 4, 10, 25, 238);
        SDL_RenderFillRect(renderer, &panel);
        SDL_SetRenderDrawColor(renderer, 76, 161, 222, 235);
        SDL_RenderDrawRect(renderer, &panel);
        SDL_Rect accent = {panel.x + 2, panel.y + 2, panel.w - 4, 3};
        SDL_SetRenderDrawColor(renderer, 65, 190, 255, 255);
        SDL_RenderFillRect(renderer, &accent);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

        const int tx = panel.x + 28;
        int ty = panel.y + 20;
        DrawTextCached(renderer, font, helpCaches[0], "SOLAR SYSTEM // FLIGHT MANUAL",
                       {130, 216, 255, 255}, tx, ty);
        ty += 36;

        const SDL_Rect flightTab = {tx, ty, 205, 30};
        const SDL_Rect radarTab = {tx + 213, ty, 205, 30};
        const SDL_Rect tabs[2] = {flightTab, radarTab};
        const char* tabLabels[2] = {"FLIGHT & NAVIGATION", "RADAR & MISSILES"};
        for (int tab = 0; tab < 2; ++tab) {
            const bool selected = helpActiveTab == tab;
            SDL_SetRenderDrawColor(renderer, selected ? 31 : 11,
                selected ? 82 : 34, selected ? 124 : 58, 245);
            SDL_RenderFillRect(renderer, &tabs[tab]);
            SDL_SetRenderDrawColor(renderer, selected ? 119 : 67,
                selected ? 208 : 139, selected ? 255 : 190, 245);
            SDL_RenderDrawRect(renderer, &tabs[tab]);
            DrawMenuText(renderer, font, tabLabels[tab],
                tabs[tab].x + tabs[tab].w / 2, tabs[tab].y + 7,
                selected ? SDL_Color{234, 247, 255, 255}
                         : SDL_Color{154, 186, 213, 255});
        }
        ty += 43;

        if (helpActiveTab == 0) {
            const char* helpLines[11] = {
                "MISSION: explore planets and moons, earn discoveries, intercept intruders.",
                "CLICK a planet, moon or Sun: request an obstacle-avoiding orbital route.",
                "New routes are calculated in the background before autopilot engages.",
                "T: switch to 5.0x orbital fast-forward; ship flight remains controlled separately.",
                "RIGHT-DRAG: steer the ship manually. P: toggle autopilot to the selected destination.",
                "X: repair. B: boost (10s cooldown). F: fire the forward cannon.",
                "First research rewards +10 score and +3 coins for each cosmic destination.",
                "Each cosmic object pays once. Planet impact damages hull; a Sun impact is lethal.",
                "Camera follows the ship during travel, then orbits the selected body on arrival.",
                "Three enemies patrol the meteor belt, detect you nearby, and respawn after 15-30s.",
                "J: Journal | G: System selector | O: orbital motion | Esc: pause | H: close."
            };
            for (int i = 0; i < 11; ++i) {
                DrawTextCached(renderer, font, helpCaches[i + 1], helpLines[i],
                    (i == 0) ? SDL_Color{255, 218, 125, 255}
                             : SDL_Color{205, 219, 238, 255}, tx, ty);
                ty += 25;
            }
        } else {
            const char* radarLines[8] = {
                "1. UNLOCK: press U and open SENSORS & ECONOMY.",
                "Buy ACTIVE TACTICAL RADAR SYSTEM for 10 coins (one-time unlock).",
                "2. SCAN: press R to activate the forward radar sweep.",
                "3. LOCK / SWITCH: middle-click a contact, or press R to cycle contacts.",
                "4. SCOPE: the green left-HUD sector shows enemy ships and moons in range.",
                "The curved green path previews the obstacle-avoiding missile route.",
                "SPACE: Kr-1E targets locked enemy ships; Kr-1B targets locked moons.",
                "Range and closure readouts identify the current target and relative motion."
            };
            for (int i = 0; i < 8; ++i) {
                DrawTextCached(renderer, font, helpCaches[i + 1], radarLines[i],
                    i == 0 ? SDL_Color{255, 218, 125, 255}
                           : SDL_Color{205, 219, 238, 255}, tx, ty);
                ty += 33;
            }
        }
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 95, 184, 239, 200);
        SDL_RenderDrawLine(renderer, tx, panel.y + panelHeight - 35,
                           panel.x + panelWidth - 28, panel.y + panelHeight - 35);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    }

    if (routePathfindingActive) {
        const int barWidth = std::min(460, std::max(240, width - 80));
        const int barHeight = 12;
        const int barX = (width - barWidth) / 2;
        const int barY = height - 112;
        const int percent = static_cast<int>(std::lround(
            std::max(0.0, std::min(1.0, routePathfindingProgress)) * 100.0));
        DrawMenuText(renderer, font,
            "Computing orbital trajectory... " + std::to_string(percent) + "%",
            width / 2, barY - 24, {170, 222, 255, 255});
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_Rect glow = {barX - 4, barY - 4, barWidth + 8, barHeight + 8};
        SDL_SetRenderDrawColor(renderer, 38, 157, 233, 56);
        SDL_RenderFillRect(renderer, &glow);
        SDL_Rect track = {barX, barY, barWidth, barHeight};
        SDL_SetRenderDrawColor(renderer, 12, 31, 51, 245);
        SDL_RenderFillRect(renderer, &track);
        SDL_Rect fill = {barX, barY, static_cast<int>(barWidth *
            std::max(0.0, std::min(1.0, routePathfindingProgress))), barHeight};
        SDL_SetRenderDrawColor(renderer, 74, 196, 255, 245);
        SDL_RenderFillRect(renderer, &fill);
        SDL_SetRenderDrawColor(renderer, 149, 220, 255, 235);
        SDL_RenderDrawRect(renderer, &track);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    }

    if (showJournal) {
        const int panelWidth = std::min(620, std::max(300, width - 40));
        const int panelHeight = std::min(620, std::max(340, height - 40));
        SDL_Rect panel = {(width - panelWidth) / 2, (height - panelHeight) / 2,
                          panelWidth, panelHeight};
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 5, 12, 29, 244);
        SDL_RenderFillRect(renderer, &panel);
        SDL_SetRenderDrawColor(renderer, 93, 183, 230, 235);
        SDL_RenderDrawRect(renderer, &panel);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        const int tx = panel.x + 25;
        int ty = panel.y + 22;
        DrawTextCached(renderer, font, journalCaches[0], "COSMIC JOURNAL",
                       {135, 219, 255, 255}, tx, ty);
        ty += 34;
        const int visitedCount = static_cast<int>(journalEntries.size());
        const int discoverable = DiscoverableCount();
        DrawTextCached(renderer, font, journalCaches[1],
            "Score: " + std::to_string(score) + "   |   Coins: " + std::to_string(coins) +
            "   |   Discoveries: " +
            std::to_string(visitedCount) + "/" + std::to_string(discoverable),
            {255, 221, 145, 255}, tx, ty);
        ty += 34;
        for (int i = 0; i < discoverable; ++i) {

            if (ty > panel.y + panelHeight - 64) break;
            const std::string line = i < visitedCount
                ? (std::to_string(i + 1) + ".  " + journalEntries[static_cast<size_t>(i)])
                : "-  Undiscovered";
            const SDL_Color color = i < visitedCount
                ? SDL_Color{195, 236, 213, 255}
                : SDL_Color{113, 130, 154, 170};
            DrawTextCached(renderer, font, journalCaches[i + 2], line, color, tx, ty);
            ty += 24;
        }
        ty = panel.y + panelHeight - 38;
        DrawTextCached(renderer, font, journalCaches[JOURNAL_CACHE_COUNT - 1],
            "Each planet, moon and the Sun rewards once. Press J to close.",
            {142, 190, 220, 255}, tx, ty);
    }

}

namespace {
int activeVolumeSlider = -1;
int activeAdvancedSlider = -1;
int advancedSettingsPage = 0;
int activeAdvancedNumericField = -1;
std::string advancedNumericBuffer;
bool advancedNumericInvalid = false;
ScreenState settingsReturnScreen = ScreenState::MainMenu;

double AdvancedSliderValue(int index);
void SetAdvancedSliderValue(int index, double value);

void CancelAdvancedNumericEdit() {
    if (activeAdvancedNumericField < 0) return;
    activeAdvancedNumericField = -1;
    advancedNumericBuffer.clear();
    advancedNumericInvalid = false;
    SDL_StopTextInput();
}

bool CommitAdvancedNumericEdit() {
    if (activeAdvancedNumericField < 0) return false;
    const int field = activeAdvancedNumericField;
    char* end = nullptr;
    const double value = std::strtod(advancedNumericBuffer.c_str(), &end);
    if (!advancedNumericInvalid && !advancedNumericBuffer.empty() && end != nullptr &&
        end == advancedNumericBuffer.c_str() + advancedNumericBuffer.size() &&
        std::isfinite(value) && value >= 0.0) {
        SetAdvancedSliderValue(field, value);
        SaveAdvancedSettings();
    }
    CancelAdvancedNumericEdit();
    return true;
}

void BeginAdvancedNumericEdit(int field) {
    CommitAdvancedNumericEdit();
    activeAdvancedNumericField = field;
    advancedNumericBuffer.clear();
    advancedNumericInvalid = false;
    SDL_StartTextInput();
}

SDL_Rect AdvancedNumericBoxRect(int cx, int cy, int rowOffset) {
    return {cx + 104, cy + rowOffset - 25, 96, 28};
}

bool IsNumericAdvancedField(int index) {
    return index == 0 || index == 1 || index == 2 || index == 3 || index == 5;
}
SDL_Rect MenuButtonRect(int cx, int cy, int yOffset) {
    SDL_Rect r = {cx - 150, cy + yOffset - 22, 300, 44};
    return r;
}

void DrawMenuText(SDL_Renderer* renderer, TTF_Font* font,
                  const std::string& text, int centerX, int y, SDL_Color color) {
    SDL_Surface* surface = TTF_RenderUTF8_Blended(font, text.c_str(), color);
    if (surface == nullptr) return;
    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_Rect destination = {centerX - surface->w / 2, y, surface->w, surface->h};
    SDL_FreeSurface(surface);
    if (texture != nullptr) {
        SDL_RenderCopy(renderer, texture, nullptr, &destination);
        SDL_DestroyTexture(texture);
    }
}

void DrawMenuButton(SDL_Renderer* renderer, TTF_Font* font, int cx, int cy,
                    int yOffset, const std::string& label, bool primary = false,
                    bool enabled = true) {
    SDL_Rect rect = MenuButtonRect(cx, cy, yOffset);
    const bool hovered = enabled && menuMouseX >= rect.x && menuMouseX <= rect.x + rect.w &&
                         menuMouseY >= rect.y && menuMouseY <= rect.y + rect.h;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    if (hovered) {
        SDL_Rect outer = {rect.x - 7, rect.y - 5, rect.w + 14, rect.h + 10};
        SDL_SetRenderDrawColor(renderer, 65, 181, 255, 28);
        SDL_RenderFillRect(renderer, &outer);
        SDL_Rect innerGlow = {rect.x - 3, rect.y - 2, rect.w + 6, rect.h + 4};
        SDL_SetRenderDrawColor(renderer, 65, 181, 255, 65);
        SDL_RenderFillRect(renderer, &innerGlow);
    }
    SDL_SetRenderDrawColor(renderer,
        hovered ? 42 : (primary ? 26 : 18),
        hovered ? 119 : (primary ? 82 : 43),
        hovered ? 166 : (primary ? 119 : 65), enabled ? 242 : 110);
    SDL_RenderFillRect(renderer, &rect);
    if (hovered) {
        SDL_SetRenderDrawColor(renderer, 123, 216, 255, 190);
        SDL_RenderDrawLine(renderer, rect.x + 13, rect.y + 2,
                           rect.x + rect.w - 13, rect.y + 2);
        SDL_RenderDrawLine(renderer, rect.x + 3, rect.y + 9,
                           rect.x + 3, rect.y + rect.h - 9);
    }
    SDL_SetRenderDrawColor(renderer,
        hovered ? 150 : (primary ? 95 : 75),
        hovered ? 224 : (primary ? 198 : 143),
        hovered ? 255 : (primary ? 255 : 188), enabled ? 255 : 100);
    SDL_RenderDrawRect(renderer, &rect);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    DrawMenuText(renderer, font, label, cx, rect.y + 12,
                 enabled ? SDL_Color{229, 242, 255, 255} : SDL_Color{115, 128, 145, 255});
}

int VolumeFromMouse(int x, int width) {
    const int trackLeft = width / 2 - 130;
    const int trackWidth = 260;
    return std::max(0, std::min(100, (x - trackLeft) * 100 / trackWidth));
}

double AdvancedSliderMinimum(int index) {
    switch (index) {
        case 0: case 1: case 2: case 3: case 5: return 0.01;
        case 4: return -1.20;
        default: return 0.0;
    }
}

double AdvancedSliderMaximum(int index) {
    switch (index) {
        case 0: case 1: case 2: case 3: case 5: return 100.0;
        case 4: return 1.20;
        default: return 1.0;
    }
}

double AdvancedSliderValue(int index) {
    switch (index) {
        case 0: return advancedSettings.shipTurnRateMultiplier;
        case 1: return advancedSettings.maxAutopilotPathCornerAngleDegrees;
        case 2: return advancedSettings.shipThrustSpeedMultiplier;
        case 3: return advancedSettings.weaponFireRateRangeMultiplier;
        case 4: return advancedSettings.cameraPitchDefault;
        case 5: return advancedSettings.perspectiveDepthMultiplier;
        default: return 0.0;
    }
}

void SetAdvancedSliderValue(int index, double value) {
    switch (index) {
        case 0: advancedSettings.shipTurnRateMultiplier = value; break;
        case 1: advancedSettings.maxAutopilotPathCornerAngleDegrees = value; break;
        case 2: advancedSettings.shipThrustSpeedMultiplier = value; break;
        case 3: advancedSettings.weaponFireRateRangeMultiplier = value; break;
        case 4: advancedSettings.cameraPitchDefault = value; break;
        case 5: advancedSettings.perspectiveDepthMultiplier = value; break;
        default: return;
    }
    ClampAdvancedSettings();
}

void UpdateAdvancedSliderFromMouse(int index, int mouseX, int width) {
    const double minimum = AdvancedSliderMinimum(index);
    const double maximum = AdvancedSliderMaximum(index);
    const double t = std::max(0.0, std::min(1.0,
        static_cast<double>(mouseX - (width / 2 - 150)) / 300.0));
    SetAdvancedSliderValue(index, minimum + (maximum - minimum) * t);
}

std::string SettingNumber(double value, int decimals, const char* suffix) {
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%.*f%s", decimals, value, suffix);
    return std::string(buffer);
}

void DrawAdvancedSlider(SDL_Renderer* renderer, TTF_Font* font, int cx, int cy,
                        int rowOffset, int index, const std::string& label,
                        int decimals, const char* suffix) {
    const double minimum = AdvancedSliderMinimum(index);
    const double maximum = AdvancedSliderMaximum(index);
    const double value = AdvancedSliderValue(index);
    const double t = (value - minimum) / (maximum - minimum);
    if (IsNumericAdvancedField(index)) {
        DrawMenuText(renderer, font, label, cx - 56,
                     cy + rowOffset - 18, {220,235,249,255});
        const SDL_Rect valueBox = AdvancedNumericBoxRect(cx, cy, rowOffset);
        const bool editing = activeAdvancedNumericField == index;
        SDL_SetRenderDrawColor(renderer, editing ? 23 : 12,
                               editing ? 54 : 34, editing ? 68 : 54, 255);
        SDL_RenderFillRect(renderer, &valueBox);
        SDL_SetRenderDrawColor(renderer, editing ? 121 : 71,
                               editing ? 238 : 160, editing ? 166 : 209, 255);
        SDL_RenderDrawRect(renderer, &valueBox);
        const std::string boxText = editing
            ? advancedNumericBuffer + "_"
            : SettingNumber(value, 2, "");
        DrawMenuText(renderer, font, boxText,
                     valueBox.x + valueBox.w / 2, valueBox.y + 5,
                     editing ? SDL_Color{170,255,199,255}
                             : SDL_Color{220,235,249,255});
    } else {
        DrawMenuText(renderer, font, label + "  " + SettingNumber(value,decimals,suffix),
                     cx, cy + rowOffset - 18, {220,235,249,255});
    }
    SDL_Rect track = {cx-150,cy+rowOffset+8,300,10};
    SDL_SetRenderDrawColor(renderer,35,53,76,255);
    SDL_RenderFillRect(renderer,&track);
    SDL_Rect fill = track;
    fill.w = static_cast<int>(track.w * std::max(0.0,std::min(1.0,t)));
    SDL_SetRenderDrawColor(renderer,74,191,255,255);
    SDL_RenderFillRect(renderer,&fill);
    SDL_Rect knob = {track.x+fill.w-7,track.y-5,14,20};
    SDL_SetRenderDrawColor(renderer,220,245,255,255);
    SDL_RenderFillRect(renderer,&knob);
}
}
namespace {

std::string seedText = "0";
bool seedFieldFocused = false;
bool seedOverlayOpen = false;
std::string seedStatus;

bool InRect(const SDL_Rect& r, int x, int y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}
struct GalaxyNodePreview {
    std::uint64_t seed;
    std::string name, starType;
    int planetCount;
    double x, y, z;
    int radius;
    SDL_Color color;
};
struct GalaxyDustParticle {
    double x, y, z;
    float size;
    SDL_Color color;
    bool dustLane;
};
struct GalaxyBackdrop {
    double x, y, z;
    double radius;
    double flatten;
    double rotation;
    SDL_Color color;
};
struct GalaxyDrawParticle {
    double depth;
    int x, y, size;
    SDL_Color color;
    bool dustLane;
};
std::vector<GalaxyNodePreview> galaxySectorNodes;
std::vector<GalaxyDustParticle> galaxyDustParticles;
std::vector<GalaxyDrawParticle> galaxyDustRenderBuffer;
std::vector<std::pair<int,ProjectedPoint> > galaxyNodeRenderBuffer;
std::vector<GalaxyBackdrop> galaxyBackdropObjects;
std::uint64_t galaxySectorSalt = 0;
bool galaxySectorReady = false;
bool galaxyEnvironmentReady = false;
enum class GalaxyTransitionState { None, Entering, Leaving };
GalaxyTransitionState galaxyTransition = GalaxyTransitionState::None;
double galaxyTransitionElapsed = 0.0;
std::uint64_t pendingGalaxySeed = 0;
int selectedGalaxyNode = 0;
int pendingGalaxyNode = -1;
ScreenState galaxyReturnScreen = ScreenState::MainMenu;
bool galaxyReturnPaused = true;
bool galaxyCancelTransition = false;
double galaxyCameraYaw = -0.38;
double galaxyCameraPitch = 0.62;
double galaxyCameraZoom = 1.0;
double galaxyCameraZoomTarget = 1.0;
double galaxyYawVelocity = 0.0;
double galaxyPitchVelocity = 0.0;
bool galaxyPointerDown = false;
bool galaxyPointerRotate = false;
bool galaxyPointerMoved = false;
int galaxyPointerLastX = 0;
int galaxyPointerLastY = 0;

SDL_Rect GalaxyRerollRect(int width) { return {width - 166, 24, 138, 30}; }
SDL_Rect GalaxySolRect() { return {28, 24, 142, 30}; }
SDL_Rect GalaxySeedFieldRect(int cx, int height) { return {cx - 190, height - 72, 250, 32}; }
SDL_Rect GalaxyJumpRect(int cx, int height) { return {cx + 70, height - 72, 120, 32}; }

std::uint64_t MixGalaxySeed(std::uint64_t& state) {
    state += 0x9E3779B97F4A7C15ull;
    std::uint64_t mixed=state;
    mixed=(mixed^(mixed>>30))*0xBF58476D1CE4E5B9ull;
    mixed=(mixed^(mixed>>27))*0x94D049BB133111EBull;
    return mixed^(mixed>>31);
}
SDL_Color GalaxyStarColor(StarType type) {
    switch(type) {
        case StarType::Binary: return {160,205,255,255};
        case StarType::RedDwarf: return {255,139,91,255};
        case StarType::BlueGiant: return {130,190,255,255};
        default: return {255,222,160,255};
    }
}
void RebuildGalaxySector() {
    if(galaxySectorSalt==0) galaxySectorSalt=RandomSeed();
    galaxySectorNodes.clear();
    std::uint64_t state=galaxySectorSalt;
    for(int i=0;i<72;++i) {
        const std::uint64_t mixed=MixGalaxySeed(state);
        const std::uint64_t seed=(i==0)?CLASSIC_SEED:2u+mixed%999998u;
        const GeneratedSystem generated=GenerateSystem(seed);
        GalaxyNodePreview node;
        node.seed=seed;
        node.name=generated.info.designation;
        node.starType=StarTypeName(generated.info.starType);
        node.planetCount=static_cast<int>(generated.planets.size());
        node.color=GalaxyStarColor(generated.info.starType);
        node.radius=3+static_cast<int>((mixed>>17)%3u);
        if(i==0) {
            node.x=-0.52; node.y=0.012; node.z=0.18;
            node.radius=6; node.color={255,239,194,255}; // Sol on an outer arm.
        } else {
            const int arm=(i-1)%4, lane=(i-1)/4;
            const double radial=0.10+0.88*(static_cast<double>(lane)/17.0);
            const double jitter=(static_cast<double>((mixed>>32)&0xffffu)/65535.0-0.5)*0.18;
            const double angle=arm*(PI*0.5)+std::log(radial/0.10)*0.72+jitter;
            const double radius=radial+(static_cast<double>((mixed>>48)&0xffu)/255.0-0.5)*0.035;
            node.x=std::cos(angle)*radius;
            node.z=std::sin(angle)*radius;
            node.y=(static_cast<double>((mixed>>12)&0xffu)/255.0-0.5)*0.035;
        }
        galaxySectorNodes.push_back(node);
    }
    galaxySectorReady=true;
}
void EnsureCurrentSystemNode() {
    for(std::size_t i=0;i<galaxySectorNodes.size();++i) {
        if(galaxySectorNodes[i].seed==currentSystem.seed) {
            selectedGalaxyNode=static_cast<int>(i);
            return;
        }
    }
    if(galaxySectorNodes.size()>=80) return;
    const GeneratedSystem generated=GenerateSystem(currentSystem.seed);
    GalaxyNodePreview node;
    node.seed=currentSystem.seed;
    node.name=generated.info.designation;
    node.starType=StarTypeName(generated.info.starType);
    node.planetCount=static_cast<int>(generated.planets.size());
    node.color=GalaxyStarColor(generated.info.starType);
    node.radius=7;
    const double angle=std::fmod(static_cast<double>(currentSystem.seed%1000000u)*2.399963229728653,2.0*PI);
    node.x=std::cos(angle)*0.82;
    node.y=0.018;
    node.z=std::sin(angle)*0.82;
    galaxySectorNodes.push_back(node);
    selectedGalaxyNode=static_cast<int>(galaxySectorNodes.size()-1);
}
double GalaxyMapRadius(int width,int height) {
    return std::max(80.0,std::min(width*0.40,(height-170)*0.42));
}
ProjectedPoint GalaxyProjectPoint(double x,double y,double z,int width,int height,
                                  double transitionScale,double progress,bool leaving) {
    if(leaving&&pendingGalaxyNode>=0&&pendingGalaxyNode<static_cast<int>(galaxySectorNodes.size())) {
        const GalaxyNodePreview& target=galaxySectorNodes[static_cast<std::size_t>(pendingGalaxyNode)];
        x-=target.x*progress;
        y-=target.y*progress;
        z-=target.z*progress;
    }
    const double cyaw=std::cos(galaxyCameraYaw),syaw=std::sin(galaxyCameraYaw);
    const double x1=x*cyaw-z*syaw;
    const double z1=x*syaw+z*cyaw;
    const double cp=std::cos(galaxyCameraPitch),sp=std::sin(galaxyCameraPitch);
    const double y2=y*cp-z1*sp;
    const double z2=y*sp+z1*cp;
    const double cameraDistance=4.2/std::max(0.45,galaxyCameraZoom);
    const double denominator=std::max(1.2,cameraDistance-z2);
    const double perspective=cameraDistance/denominator;
    const double scale=GalaxyMapRadius(width,height)*1.12*transitionScale*perspective;
    ProjectedPoint p;
    p.x=width*0.5+x1*scale;
    p.y=height*0.5-26.0-y2*scale;
    p.depth=z2;
    return p;
}
Point GalaxyNodeScreenPoint(const GalaxyNodePreview& node,int width,int height,
                            double scale,double progress,bool leaving) {
    const ProjectedPoint p=GalaxyProjectPoint(node.x,node.y,node.z,width,height,scale,progress,leaving);
    return {static_cast<int>(std::lround(p.x)),static_cast<int>(std::lround(p.y))};
}
void DrawGalaxyFilledCircle(SDL_Renderer* renderer,int cx,int cy,int radius,SDL_Color color) {
    if(radius<=0) return;
    SDL_SetRenderDrawColor(renderer,color.r,color.g,color.b,color.a);
    for(int y=-radius;y<=radius;++y) {
        const int x=static_cast<int>(std::sqrt(static_cast<double>(radius*radius-y*y)));
        SDL_RenderDrawLine(renderer,cx-x,cy+y,cx+x,cy+y);
    }
}
void EnsureGalaxyEnvironment() {
    if(galaxyEnvironmentReady) return;
    galaxyDustParticles.clear();
    galaxyBackdropObjects.clear();
    galaxyDustParticles.reserve(7600);
    std::uint32_t state=0xB71A5EEDu;
    const auto next=[&state]() -> std::uint32_t {
        state=state*1664525u+1013904223u;
        return state;
    };
    const auto random01=[&next]() -> double {
        return static_cast<double>(next() & 0x00FFFFFFu)/16777215.0;
    };
    const SDL_Color armPalette[4]={{115,160,219,150},{165,128,210,145},
                                    {95,190,205,150},{219,157,126,145}};
    // Dense logarithmic-arm dust and nebula flecks: generated once, projected
    // and depth-sorted each frame using a reusable render buffer.
    for(int arm=0;arm<4;++arm) {
        for(int i=0;i<900;++i) {
            const double t=(i+random01())/900.0;
            const double radial=0.055+0.96*t;
            const double angle=arm*(PI*0.5)+std::log(radial/0.055)*0.72+
                               (random01()-0.5)*(0.13+radial*0.08);
            const double spread=(random01()-0.5)*(0.018+radial*0.045);
            const double r=radial+spread;
            GalaxyDustParticle p;
            p.x=std::cos(angle)*r;
            p.z=std::sin(angle)*r;
            p.y=(random01()-0.5)*(random01()<0.15?0.15:0.065);
            p.size=static_cast<float>(random01()<0.045?2.0:1.0);
            SDL_Color c=armPalette[arm];
            const int variation=static_cast<int>(random01()*55.0);
            c.r=static_cast<Uint8>(std::min(255,static_cast<int>(c.r)+variation));
            c.g=static_cast<Uint8>(std::min(255,static_cast<int>(c.g)+variation/2));
            c.b=static_cast<Uint8>(std::min(255,static_cast<int>(c.b)+variation));
            c.a=static_cast<Uint8>(65+random01()*125.0);
            p.color=c;
            p.dustLane=false;
            galaxyDustParticles.push_back(p);
        }
    }
    // Dark brown-ochre dust lanes sit just behind the logarithmic arms.
    for(int arm=0;arm<4;++arm) {
        for(int i=0;i<360;++i) {
            const double t=(i+random01())/360.0;
            const double radial=0.12+0.82*t;
            const double angle=arm*(PI*0.5)+std::log(radial/0.055)*0.72-0.055+
                               (random01()-0.5)*(0.035+radial*0.018);
            const double radius=radial+(random01()-0.5)*(0.018+radial*0.012);
            GalaxyDustParticle p;
            p.x=std::cos(angle)*radius;
            p.z=std::sin(angle)*radius;
            p.y=(random01()-0.5)*0.035;
            p.size=static_cast<float>(random01()<0.10?2.0:1.0);
            p.color={static_cast<Uint8>(58+random01()*43.0),
                     static_cast<Uint8>(42+random01()*34.0),
                     static_cast<Uint8>(34+random01()*26.0),
                     static_cast<Uint8>(55+random01()*70.0)};
            p.dustLane=true;
            galaxyDustParticles.push_back(p);
        }
    }
    // Flattened golden-white galactic bulge and dense central star cluster.
    for(int i=0;i<1100;++i) {
        const double angle=random01()*2.0*PI;
        const double radius=std::sqrt(random01())*0.20;
        GalaxyDustParticle p;
        p.x=std::cos(angle)*radius;
        p.z=std::sin(angle)*radius;
        p.y=(random01()-0.5)*0.055;
        p.size=static_cast<float>(random01()<0.18?2.0:1.0);
        p.color={static_cast<Uint8>(205+random01()*50.0),
                 static_cast<Uint8>(174+random01()*64.0),
                 static_cast<Uint8>(125+random01()*85.0),
                 static_cast<Uint8>(65+random01()*140.0)};
        p.dustLane=false;
        galaxyDustParticles.push_back(p);
    }
    // A sparse, tilted halo makes the spiral sit inside a larger star field.
    for(int i=0;i<520;++i) {
        const double azimuth=random01()*2.0*PI;
        const double vertical=(random01()*2.0-1.0);
        const double radial=1.10+random01()*0.75;
        const double planar=std::sqrt(std::max(0.0,1.0-vertical*vertical));
        GalaxyDustParticle p;
        p.x=std::cos(azimuth)*planar*radial;
        p.y=vertical*radial*0.62;
        p.z=std::sin(azimuth)*planar*radial;
        p.size=static_cast<float>(random01()<0.08?2.0:1.0);
        p.color={static_cast<Uint8>(105+random01()*55.0),
                 static_cast<Uint8>(125+random01()*55.0),
                 static_cast<Uint8>(170+random01()*65.0),
                 static_cast<Uint8>(35+random01()*80.0)};
        p.dustLane=false;
        galaxyDustParticles.push_back(p);
    }
    // Remote galaxies are fixed on a faint celestial shell and are never clickable.
    for(int i=0;i<7;++i) {
        const double azimuth=random01()*2.0*PI;
        const double vertical=random01()*1.4-0.7;
        const double planar=std::sqrt(std::max(0.0,1.0-vertical*vertical));
        const double radius=2.15+random01()*0.45;
        GalaxyBackdrop g;
        g.x=std::cos(azimuth)*planar*radius;
        g.y=vertical*radius;
        g.z=std::sin(azimuth)*planar*radius;
        g.radius=0.045+random01()*0.07;
        g.flatten=0.20+random01()*0.55;
        g.rotation=random01()*2.0*PI;
        g.color={static_cast<Uint8>(130+random01()*65.0),
                 static_cast<Uint8>(145+random01()*65.0),
                 static_cast<Uint8>(190+random01()*60.0),
                 static_cast<Uint8>(32+random01()*42.0)};
        galaxyBackdropObjects.push_back(g);
    }
    galaxyDustRenderBuffer.reserve(galaxyDustParticles.size());
    galaxyNodeRenderBuffer.reserve(80);
    galaxyEnvironmentReady=true;
}
int FindHoveredGalaxyNode(int x,int y,int width,int height) {
    if(!galaxySectorReady||galaxyTransition!=GalaxyTransitionState::None) return -1;
    int best=-1;
    double bestDistance=std::numeric_limits<double>::infinity();
    for(std::size_t i=0;i<galaxySectorNodes.size();++i) {
        const GalaxyNodePreview& node=galaxySectorNodes[i];
        const ProjectedPoint p=GalaxyProjectPoint(node.x,node.y,node.z,width,height,1.0,1.0,false);
        const double dx=x-p.x,dy=y-p.y;
        const double size=9.0;
        const double distance=dx*dx+dy*dy;
        if(distance<=size*size&&distance<bestDistance) {
            bestDistance=distance;
            best=static_cast<int>(i);
        }
    }
    return best;
}
void DrawMenuTextLeft(SDL_Renderer* renderer, TTF_Font* font, const std::string& text,
                      int x, int y, SDL_Color color) {
    if(text.empty()) return;
    SDL_Surface* surface=TTF_RenderUTF8_Blended(font,text.c_str(),color);
    if(!surface) return;
    SDL_Texture* texture=SDL_CreateTextureFromSurface(renderer,surface);
    SDL_Rect dst={x,y,surface->w,surface->h};
    SDL_FreeSurface(surface);
    if(texture){ SDL_RenderCopy(renderer,texture,nullptr,&dst); SDL_DestroyTexture(texture); }
}
std::string FitTail(TTF_Font* font,std::string value,int maxWidth) {
    int w=0,h=0;
    while(!value.empty()&&TTF_SizeUTF8(font,value.c_str(),&w,&h)==0&&w>maxWidth)
        value.erase(0,1);
    return value;
}
void DrawSeedField(SDL_Renderer* renderer,TTF_Font* font,const SDL_Rect& field) {
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer,8,22,40,250); SDL_RenderFillRect(renderer,&field);
    SDL_SetRenderDrawColor(renderer,seedFieldFocused?120:75,seedFieldFocused?215:143,
                           seedFieldFocused?255:188,255); SDL_RenderDrawRect(renderer,&field);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
    std::string shown=seedText;
    if(seedFieldFocused&&(SDL_GetTicks()/500u)%2u==0u) shown+="|";
    shown=FitTail(font,shown,field.w-16);
    DrawMenuTextLeft(renderer,font,shown,field.x+8,field.y+5,{229,242,255,255});
}
void DrawSmallButton(SDL_Renderer* renderer,TTF_Font* font,const SDL_Rect& rect,
                     const std::string& label) {
    const bool hovered=InRect(rect,menuMouseX,menuMouseY);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer,hovered?42:18,hovered?119:43,hovered?166:65,242);
    SDL_RenderFillRect(renderer,&rect);
    SDL_SetRenderDrawColor(renderer,hovered?150:75,hovered?224:143,hovered?255:188,255);
    SDL_RenderDrawRect(renderer,&rect);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
    DrawMenuText(renderer,font,label,rect.x+rect.w/2,rect.y+5,{229,242,255,255});
}
void SetSeedFieldFocus(bool focus) {
    if(focus==seedFieldFocused) return;
    seedFieldFocused=focus;
    if(focus) SDL_StartTextInput();
    else { SDL_StopTextInput(); if(seedText.empty()) seedText="0"; }
}
void CloseSeedOverlay() {
    seedOverlayOpen=false;
    galaxyTransition=GalaxyTransitionState::None;
    galaxyTransitionElapsed=0.0;
    galaxyCancelTransition=false;
    galaxyPointerDown=false;
    galaxyPointerRotate=false;
    galaxyPointerMoved=false;
    SDL_CaptureMouse(SDL_FALSE);
    SetSeedFieldFocus(false);
}
void WarpFromOverlay(std::uint64_t seed) {
    const bool startingFromMenu=screenState==ScreenState::MainMenu;
    const bool leavingPause=screenState==ScreenState::Paused;
    if(startingFromMenu){ StartNewGame(); ResetSystemProgress(); }
    WarpToSystem(seed);
    if(startingFromMenu||leavingPause||galaxyReturnScreen==ScreenState::Playing){
        screenState=ScreenState::Playing;
        isPaused=false;
    }
    CloseSeedOverlay();
}
void BeginGalaxyWarp(std::uint64_t seed,int nodeIndex) {
    if(!seedOverlayOpen||galaxyTransition==GalaxyTransitionState::Leaving) return;
    CancelNavigationPathfinding();
    pendingGalaxySeed=seed;
    pendingGalaxyNode=nodeIndex;
    galaxyCancelTransition=false;
    galaxyTransition=GalaxyTransitionState::Leaving;
    galaxyTransitionElapsed=0.0;
    galaxyCameraZoomTarget=2.35;
    SetSeedFieldFocus(false);
}
void BeginGalaxyCloseTransition() {
    if(!seedOverlayOpen||galaxyTransition==GalaxyTransitionState::Leaving) return;
    pendingGalaxySeed=currentSystem.seed;
    pendingGalaxyNode=selectedGalaxyNode;
    galaxyCancelTransition=true;
    galaxyTransition=GalaxyTransitionState::Leaving;
    galaxyTransitionElapsed=0.0;
    galaxyCameraZoomTarget=2.35;
    SetSeedFieldFocus(false);
}
void SubmitOverlaySeed() {
    std::uint64_t seed=0;
    if(!ParseSystemId(seedText,seed)){ seedStatus="Enter a numeric Seed (digits only)"; return; }
    seedStatus.clear();
    int nodeIndex=-1;
    for(std::size_t i=0;i<galaxySectorNodes.size();++i) {
        if(galaxySectorNodes[i].seed==seed) {
            nodeIndex=static_cast<int>(i);
            selectedGalaxyNode=nodeIndex;
            break;
        }
    }
    BeginGalaxyWarp(seed,nodeIndex);
}
double GalaxyEase() {
    const double t=std::max(0.0,std::min(1.0,galaxyTransitionElapsed/0.7));
    return t*t*(3.0-2.0*t);
}

} // namespace

void ToggleSystemOverlay() {
    if(seedOverlayOpen) {
        BeginGalaxyCloseTransition();
        return;
    }
    isDragging=false;
    isGuidingShip=false;
    SDL_CaptureMouse(SDL_FALSE);
    galaxyReturnScreen=screenState;
    galaxyReturnPaused=isPaused;
    if(screenState==ScreenState::Playing) isPaused=true;
    if(!galaxySectorReady) RebuildGalaxySector();
    EnsureCurrentSystemNode();
    EnsureGalaxyEnvironment();
    seedText=std::to_string(currentSystem.seed);
    seedStatus.clear();
    galaxyCameraZoom=0.72;
    galaxyCameraZoomTarget=1.0;
    galaxyYawVelocity=galaxyPitchVelocity=0.0;
    seedOverlayOpen=true;
    galaxyTransition=GalaxyTransitionState::Entering;
    galaxyTransitionElapsed=0.0;
    SetSeedFieldFocus(false);
}
void UpdateGalaxyTransition(double deltaSeconds) {
    const double dt=std::max(0.0,std::min(0.1,deltaSeconds));
    if(seedOverlayOpen) {
        const double zoomEase=1.0-std::exp(-8.0*dt);
        galaxyCameraZoom+=(galaxyCameraZoomTarget-galaxyCameraZoom)*zoomEase;
        if(!galaxyPointerDown) {
            galaxyCameraYaw+=galaxyYawVelocity*dt;
            galaxyCameraPitch+=galaxyPitchVelocity*dt;
            const double friction=std::exp(-4.2*dt);
            galaxyYawVelocity*=friction;
            galaxyPitchVelocity*=friction;
            if(std::abs(galaxyYawVelocity)<0.0002) galaxyYawVelocity=0.0;
            if(std::abs(galaxyPitchVelocity)<0.0002) galaxyPitchVelocity=0.0;
        }
        galaxyCameraYaw=std::fmod(galaxyCameraYaw,2.0*PI);
        galaxyCameraPitch=std::max(-1.30,std::min(1.30,galaxyCameraPitch));
    }
    if(!seedOverlayOpen||galaxyTransition==GalaxyTransitionState::None) return;
    galaxyTransitionElapsed+=dt;
    if(galaxyTransitionElapsed<0.7) return;
    if(galaxyTransition==GalaxyTransitionState::Entering) {
        galaxyTransition=GalaxyTransitionState::None;
        galaxyTransitionElapsed=0.0;
    } else if(galaxyCancelTransition) {
        CloseSeedOverlay();
        screenState=galaxyReturnScreen;
        isPaused=galaxyReturnPaused;
    } else {
        const std::uint64_t destination=pendingGalaxySeed;
        galaxyTransition=GalaxyTransitionState::None;
        galaxyTransitionElapsed=0.0;
        WarpFromOverlay(destination);
    }
}
bool IsSystemOverlayOpen(){ return seedOverlayOpen; }
bool SystemInputCapturesKeyboard(){ return seedFieldFocused; }
bool HandleSystemKeyDown(SDL_Keycode key,Uint16 mod,bool isRepeat) {
    if(seedFieldFocused) {
        if(key==SDLK_BACKSPACE){ if(!seedText.empty()) seedText.pop_back(); seedStatus.clear(); }
        else if(isRepeat) {}
        else if(key==SDLK_RETURN||key==SDLK_KP_ENTER){ if(seedOverlayOpen) SubmitOverlaySeed(); else SetSeedFieldFocus(false); }
        else if(key==SDLK_ESCAPE){ if(seedOverlayOpen) BeginGalaxyCloseTransition(); else SetSeedFieldFocus(false); }
        else if(key==SDLK_v&&(mod&KMOD_CTRL)){
            char* clip=SDL_GetClipboardText();
            if(clip){ HandleSystemTextInput(clip); SDL_free(clip); }
        }
        return true;
    }
    if(seedOverlayOpen&&!isRepeat&&key==SDLK_ESCAPE){ BeginGalaxyCloseTransition(); return true; }
    return false;
}
void HandleSystemTextInput(const char* utf8Text) {
    if(!seedFieldFocused||utf8Text==nullptr) return;
    for(const char* c=utf8Text;*c!='\0';++c) {
        if(*c<'0'||*c>'9'||seedText.size()>=19) continue;
        if(seedText=="0") seedText.clear();
        seedText.push_back(*c); seedStatus.clear();
    }
}
void BeginGalaxyPointer(int x,int y,int width,int height) {
    if(!seedOverlayOpen||galaxyTransition!=GalaxyTransitionState::None) return;
    menuMouseX=x;
    menuMouseY=y;
    galaxyPointerDown=true;
    galaxyPointerMoved=false;
    galaxyPointerLastX=x;
    galaxyPointerLastY=y;
    const int cx=width/2;
    const bool overUi=InRect(GalaxySolRect(),x,y)||
        InRect(GalaxyRerollRect(width),x,y)||
        InRect(GalaxySeedFieldRect(cx,height),x,y)||
        InRect(GalaxyJumpRect(cx,height),x,y);
    galaxyPointerRotate=!overUi;
}
void MoveGalaxyPointer(int x,int y) {
    menuMouseX=x;
    menuMouseY=y;
    if(!galaxyPointerDown||!galaxyPointerRotate) return;
    const int dx=x-galaxyPointerLastX;
    const int dy=y-galaxyPointerLastY;
    galaxyPointerLastX=x;
    galaxyPointerLastY=y;
    if(std::abs(dx)+std::abs(dy)>1) galaxyPointerMoved=true;
    if(!galaxyPointerMoved) return;
    const double yawDelta=dx*0.0065;
    const double pitchDelta=dy*0.0055;
    galaxyCameraYaw+=yawDelta;
    galaxyCameraPitch=std::max(-1.30,std::min(1.30,galaxyCameraPitch+pitchDelta));
    galaxyYawVelocity=yawDelta*11.0;
    galaxyPitchVelocity=pitchDelta*11.0;
}
void EndGalaxyPointer(int x,int y,int width,int height) {
    if(!galaxyPointerDown) return;
    const bool didRotate=galaxyPointerMoved;
    galaxyPointerDown=false;
    galaxyPointerRotate=false;
    galaxyPointerMoved=false;
    menuMouseX=x;
    menuMouseY=y;
    if(!didRotate) HandleSystemOverlayClick(x,y,width,height);
}
void HandleGalaxyWheel(int wheelY) {
    if(!seedOverlayOpen||wheelY==0) return;
    galaxyCameraZoomTarget*=std::pow(1.18,static_cast<double>(wheelY));
    galaxyCameraZoomTarget=std::max(0.48,std::min(3.4,galaxyCameraZoomTarget));
}

void DrawGalaxyBackdrop(SDL_Renderer* renderer,const GalaxyBackdrop& galaxy,
                        int width,int height,double scale,double progress,bool leaving) {
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_ADD);
    const ProjectedPoint center=GalaxyProjectPoint(galaxy.x,galaxy.y,galaxy.z,
        width,height,scale,progress,leaving);
    const double projectedScale=GalaxyMapRadius(width,height)*scale*
        galaxyCameraZoom*0.42;
    const int halo=std::max(2,static_cast<int>(galaxy.radius*projectedScale*2.4));
    SDL_Color haze=galaxy.color;
    haze.a=static_cast<Uint8>(galaxy.color.a*0.22);
    DrawGalaxyFilledCircle(renderer,static_cast<int>(center.x),static_cast<int>(center.y),
        std::max(2,halo*2),haze);
    haze.a=static_cast<Uint8>(galaxy.color.a*0.14);
    DrawGalaxyFilledCircle(renderer,static_cast<int>(center.x),static_cast<int>(center.y),
        std::max(1,halo),haze);
    for(int i=0;i<18;++i) {
        const double angle=galaxy.rotation+i*2.399963229728653;
        const double radius=galaxy.radius*(0.22+0.72*((i*7)%17)/16.0);
        const ProjectedPoint puff=GalaxyProjectPoint(
            galaxy.x+std::cos(angle)*radius,
            galaxy.y+std::sin(angle)*radius*galaxy.flatten,
            galaxy.z,width,height,scale,progress,leaving);
        SDL_Color cloud=galaxy.color;
        cloud.a=static_cast<Uint8>(galaxy.color.a*(0.10+0.16*((i*11)%13)/12.0));
        DrawGalaxyFilledCircle(renderer,static_cast<int>(puff.x),static_cast<int>(puff.y),
            std::max(1,halo/5),cloud);
    }
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
}
void DrawGalaxyCore(SDL_Renderer* renderer,int width,int height,double scale,
                    double progress,bool leaving,Uint8 alpha) {
    const ProjectedPoint core=GalaxyProjectPoint(0,0,0,width,height,scale,progress,leaving);
    const int coreRadius=std::max(3,static_cast<int>(9.0*galaxyCameraZoom*scale));
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_ADD);
    DrawGalaxyFilledCircle(renderer,static_cast<int>(core.x),static_cast<int>(core.y),
        coreRadius*10,{184,112,69,static_cast<Uint8>(alpha*0.055)});
    DrawGalaxyFilledCircle(renderer,static_cast<int>(core.x),static_cast<int>(core.y),
        coreRadius*7,{220,151,91,static_cast<Uint8>(alpha*0.09)});
    DrawGalaxyFilledCircle(renderer,static_cast<int>(core.x),static_cast<int>(core.y),
        coreRadius*4,{255,190,119,static_cast<Uint8>(alpha*0.16)});
    DrawGalaxyFilledCircle(renderer,static_cast<int>(core.x),static_cast<int>(core.y),
        coreRadius*2,{255,222,174,static_cast<Uint8>(alpha*0.48)});
    DrawGalaxyFilledCircle(renderer,static_cast<int>(core.x),static_cast<int>(core.y),
        coreRadius,{255,249,230,alpha});
    DrawGalaxyFilledCircle(renderer,static_cast<int>(core.x),static_cast<int>(core.y),
        std::max(2,coreRadius/3),{255,255,249,alpha});
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
}

void DrawSystemOverlay(SDL_Renderer* renderer,TTF_Font* font,int width,int height) {
    if(!seedOverlayOpen) return;
    if(!galaxySectorReady) RebuildGalaxySector();
    EnsureGalaxyEnvironment();
    const bool entering=galaxyTransition==GalaxyTransitionState::Entering;
    const bool leaving=galaxyTransition==GalaxyTransitionState::Leaving;
    const double progress=GalaxyEase();
    const double transitionScale=entering?0.22+0.78*progress:
        (leaving?1.0+2.6*progress:1.0);
    const Uint8 alpha=static_cast<Uint8>(entering?55+200*progress:
        (leaving?255*(1.0-progress):245));

    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer,2,5,15,static_cast<Uint8>(alpha*0.94));
    SDL_Rect backdrop={0,0,width,height};
    SDL_RenderFillRect(renderer,&backdrop);
    SDL_SetRenderDrawColor(renderer,8,17,38,alpha);
    SDL_Rect frame={12,12,width-24,height-24};
    SDL_RenderFillRect(renderer,&frame);
    SDL_SetRenderDrawColor(renderer,67,151,207,alpha);
    SDL_RenderDrawRect(renderer,&frame);

    // Remote galaxies are projected on the celestial shell, never selectable.
    for(const GalaxyBackdrop& galaxy:galaxyBackdropObjects)
        DrawGalaxyBackdrop(renderer,galaxy,width,height,transitionScale,progress,leaving);

    // Generate the static environment only once. Each frame only transforms,
    // culls, sorts and draws the cached particles.
    galaxyDustRenderBuffer.clear();
    const double fade=alpha/255.0;
    for(const GalaxyDustParticle& particle:galaxyDustParticles) {
        const ProjectedPoint p=GalaxyProjectPoint(particle.x,particle.y,particle.z,
            width,height,transitionScale,progress,leaving);
        if(p.x < -4.0 || p.x > width+4.0 || p.y < -4.0 || p.y > height+4.0) continue;
        GalaxyDrawParticle item;
        item.depth=p.depth;
        item.x=static_cast<int>(std::lround(p.x));
        item.y=static_cast<int>(std::lround(p.y));
        item.size=std::max(1,std::min(2,static_cast<int>(
            std::lround(particle.size*(0.9+0.1*galaxyCameraZoom)))));
        item.color=particle.color;
        item.color.a=static_cast<Uint8>(item.color.a*fade);
        item.dustLane=particle.dustLane;
        galaxyDustRenderBuffer.push_back(item);
    }
    std::sort(galaxyDustRenderBuffer.begin(),galaxyDustRenderBuffer.end(),
        [](const GalaxyDrawParticle& a,const GalaxyDrawParticle& b) {
            return a.depth < b.depth;
        });
    for(const GalaxyDrawParticle& particle:galaxyDustRenderBuffer) {
        SDL_SetRenderDrawBlendMode(renderer,
            particle.dustLane ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_ADD);
        SDL_SetRenderDrawColor(renderer,particle.color.r,particle.color.g,
                               particle.color.b,particle.color.a);
        if(particle.size<=1) {
            SDL_RenderDrawPoint(renderer,particle.x,particle.y);
        } else {
            DrawGalaxyFilledCircle(renderer,particle.x,particle.y,particle.size,particle.color);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);

    // Cached 3D particles form the spiral arms, nebula clouds and dust lanes;
    // no thin wireframe guides are drawn.
    DrawGalaxyCore(renderer,width,height,transitionScale,progress,leaving,alpha);

    // Render selectable star systems in depth order, above the ambient dust.
    galaxyNodeRenderBuffer.clear();
    for(std::size_t i=0;i<galaxySectorNodes.size();++i) {
        const GalaxyNodePreview& node=galaxySectorNodes[i];
        galaxyNodeRenderBuffer.push_back(std::make_pair(static_cast<int>(i),
            GalaxyProjectPoint(node.x,node.y,node.z,width,height,transitionScale,progress,leaving)));
    }
    std::sort(galaxyNodeRenderBuffer.begin(),galaxyNodeRenderBuffer.end(),
        [](const std::pair<int,ProjectedPoint>& a,const std::pair<int,ProjectedPoint>& b) {
            return a.second.depth < b.second.depth;
        });
    const int hovered=leaving?-1:FindHoveredGalaxyNode(menuMouseX,menuMouseY,width,height);
    for(const std::pair<int,ProjectedPoint>& entry:galaxyNodeRenderBuffer) {
        const int index=entry.first;
        const GalaxyNodePreview& node=galaxySectorNodes[static_cast<std::size_t>(index)];
        const ProjectedPoint& projection=entry.second;
        const int px=static_cast<int>(std::lround(projection.x));
        const int py=static_cast<int>(std::lround(projection.y));
        const bool highlighted=(index==hovered||index==selectedGalaxyNode)&&!leaving;
        const int coreSize=highlighted?4:2;
        SDL_Color glow=node.color;
        glow.a=static_cast<Uint8>(alpha*(highlighted?0.22:0.10));
        DrawGalaxyFilledCircle(renderer,px,py,coreSize+8,glow);
        glow.a=static_cast<Uint8>(alpha*(highlighted?0.46:0.24));
        DrawGalaxyFilledCircle(renderer,px,py,coreSize+4,glow);
        glow.a=alpha;
        DrawGalaxyFilledCircle(renderer,px,py,coreSize,glow);
        if(highlighted)
            DrawCircleOutline(renderer,px,py,coreSize+7,{220,241,255,alpha},36);
    }

    if(!leaving) {
        const int cx=width/2;
        DrawMenuText(renderer,font,
            "SPIRAL GALAXY  //  "+std::to_string(galaxySectorNodes.size())+" STAR SYSTEMS",
            cx,28,{165,222,255,255});
        DrawSmallButton(renderer,font,GalaxySolRect(),"RETURN TO SOL");
        DrawSmallButton(renderer,font,GalaxyRerollRect(width),"REROLL GALAXY");

        const int tooltipNode=hovered>=0?hovered:selectedGalaxyNode;
        if(tooltipNode>=0&&tooltipNode<static_cast<int>(galaxySectorNodes.size())) {
            const GalaxyNodePreview& node=galaxySectorNodes[static_cast<std::size_t>(tooltipNode)];
            DrawMenuText(renderer,font,node.name+"  |  "+node.starType+"  |  "+
                std::to_string(node.planetCount)+" planets  |  Seed "+std::to_string(node.seed),
                cx,height-126,{224,236,249,255});
        }
        DrawMenuText(renderer,font,"ENTER SEED",cx-253,height-103,{190,213,238,255});
        DrawSeedField(renderer,font,GalaxySeedFieldRect(cx,height));
        DrawSmallButton(renderer,font,GalaxyJumpRect(cx,height),"JUMP");
        if(!seedStatus.empty())
            DrawMenuText(renderer,font,seedStatus,cx,height-34,{255,130,120,255});
        else
            DrawMenuText(renderer,font,"Drag to orbit  |  Wheel to zoom  |  Click a star to jump",
                         cx,height-34,{132,166,196,255});
    }
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
}

bool HandleSystemOverlayClick(int x,int y,int width,int height) {
    menuMouseX=x; menuMouseY=y;
    if(galaxyTransition!=GalaxyTransitionState::None) return true;
    const int cx=width/2;
    const int hovered=FindHoveredGalaxyNode(x,y,width,height);
    if(hovered>=0) {
        selectedGalaxyNode=hovered; PlaySound(SoundEffect::UiClick);
        BeginGalaxyWarp(galaxySectorNodes[static_cast<std::size_t>(hovered)].seed,hovered);
        return true;
    }
    if(InRect(GalaxyRerollRect(width),x,y)) {
        galaxySectorSalt=RandomSeed(); RebuildGalaxySector(); EnsureCurrentSystemNode();
        SetSeedFieldFocus(false); seedStatus.clear(); PlaySound(SoundEffect::UiClick); return true;
    }
    if(InRect(GalaxySolRect(),x,y)) {
        PlaySound(SoundEffect::UiClick); BeginGalaxyWarp(CLASSIC_SEED,0); return true;
    }
    if(InRect(GalaxySeedFieldRect(cx,height),x,y)) {
        SetSeedFieldFocus(true); seedStatus.clear(); return true;
    }
    if(InRect(GalaxyJumpRect(cx,height),x,y)) {
        PlaySound(SoundEffect::UiClick); SubmitOverlaySeed(); return true;
    }
    SetSeedFieldFocus(false);
    return true;
}
bool HandleGalaxyHudClick(int x,int y,int width,int height) {
    (void)width;(void)height;
    if(screenState!=ScreenState::Playing||seedOverlayOpen) return false;
    if(InRect(galaxyHudButtonRect,x,y)){ ToggleSystemOverlay(); return true; }
    return false;
}


namespace {
SDL_Rect UpgradeShopPanelRect(int width, int height) {
    const int panelWidth = std::min(860, std::max(420, width - 20));
    const int panelHeight = std::min(600, std::max(360, height - 20));
    return {(width - panelWidth) / 2, (height - panelHeight) / 2,
            panelWidth, panelHeight};
}

SDL_Rect UpgradeShopCloseRect(const SDL_Rect& panel) {
    return {panel.x + panel.w - 43, panel.y + 13, 28, 28};
}

SDL_Rect UpgradeShopTabRect(const SDL_Rect& panel, int tab) {
    const int gap = 6;
    const int tabWidth = (panel.w - 36 - gap * 4) / 5;
    return {panel.x + 18 + tab * (tabWidth + gap), panel.y + 91, tabWidth, 30};
}

SDL_Rect UpgradeShopViewport(const SDL_Rect& panel) {
    return {panel.x + 16, panel.y + 132, panel.w - 32, panel.h - 184};
}

SDL_Rect UpgradeShopScrollUpRect(const SDL_Rect& panel) {
    return {panel.x + panel.w - 104, panel.y + panel.h - 40, 38, 27};
}

SDL_Rect UpgradeShopScrollDownRect(const SDL_Rect& panel) {
    return {panel.x + panel.w - 58, panel.y + panel.h - 40, 38, 27};
}

SDL_Rect UpgradeShopBuyRect(const SDL_Rect& card) {
    return {card.x + card.w - 101, card.y + 18, 87, 32};
}

std::vector<int> VisibleUpgradeShopItems() {
    std::vector<int> visible;
    const std::vector<UpgradeShopItem>& items = UpgradeShopCatalog();
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (upgradeShopCategory == 0 ||
            static_cast<int>(items[i].category) == upgradeShopCategory) {
            visible.push_back(static_cast<int>(i));
        }
    }
    return visible;
}

int UpgradeShopMaxScroll(const SDL_Rect& viewport, std::size_t itemCount) {
    const int visibleRows = std::max(1, (viewport.h + 8) / 76);
    return std::max(0, static_cast<int>(itemCount) - visibleRows);
}

void ClampUpgradeShopScroll(const SDL_Rect& viewport,
                            const std::vector<int>& visibleItems) {
    const double maximum =
        static_cast<double>(UpgradeShopMaxScroll(viewport, visibleItems.size()));
    upgradeShopScrollTarget = std::max(0.0,
        std::min(maximum, upgradeShopScrollTarget));
    upgradeShopScrollPosition = std::max(0.0,
        std::min(maximum, upgradeShopScrollPosition));
}

const char* UpgradeCategoryLabel(int category, bool compact) {
    static const char* fullLabels[5] = {
        "ALL", "FLIGHT & THRUSTERS", "WEAPONS & DEFENSE",
        "SENSORS & ECONOMY", "CONSUMABLES"
    };
    static const char* compactLabels[5] = {
        "ALL", "FLIGHT", "WEAPONS", "SENSORS", "ITEMS"
    };
    if (category < 0 || category >= 5) return "ALL";
    return compact ? compactLabels[category] : fullLabels[category];
}

std::string UpgradeShopTierLabel(int index) {
    if (index == 14) return radarUnlocked ? "UNLOCKED" : "LOCKED";
    const int level = UpgradeShopItemLevel(index);
    if (level < 0) return "SINGLE-USE";
    const int maximum = (index == 11 || index == 12) ? 3 : 5;
    return "Lv. " + std::to_string(level) + " / " + std::to_string(maximum);
}

std::string UpgradeShopButtonLabel(int index) {
    if (index == 14) return radarUnlocked ? "UNLOCKED" : "UNLOCK";
    if (index == 9) return shipHealth < shipMaxHealth ? "USE" : "HULL FULL";
    if (index == 10) {
        if (warpCellPendingActivation) return "QUEUED";
        if (warpCellTime > 0.0) return "ACTIVE";
        return "USE";
    }
    if (index == 13)
        return (kr1EAmmo < kr1EMaxAmmo || kr1BAmmo < kr1BMaxAmmo)
            ? "RESTOCK" : "BAYS FULL";
    const int maxLevel = (index == 11 || index == 12) ? 3
        : (index == 14 ? 1 : 5);
    return UpgradeShopItemLevel(index) >= maxLevel ? "MAXED" : "BUY";
}

bool UpgradeShopButtonEnabled(int index) {
    if (index == 14) return !radarUnlocked;
    if (index == 9) return shipHealth < shipMaxHealth;
    if (index == 10) return !warpCellPendingActivation && warpCellTime <= 0.0;
    if (index == 13) return kr1EAmmo < kr1EMaxAmmo || kr1BAmmo < kr1BMaxAmmo;
    const int maxLevel = (index == 11 || index == 12) ? 3
        : (index == 14 ? 1 : 5);
    return UpgradeShopItemLevel(index) >= 0 &&
           UpgradeShopItemLevel(index) < maxLevel;
}

void DrawUpgradeShopCard(SDL_Renderer* renderer, TTF_Font* font,
                         const SDL_Rect& card, int itemIndex) {
    const std::vector<UpgradeShopItem>& items = UpgradeShopCatalog();
    if (itemIndex < 0 || itemIndex >= static_cast<int>(items.size())) return;
    const UpgradeShopItem& item = items[static_cast<std::size_t>(itemIndex)];
    const bool hovered = InRect(card, menuMouseX, menuMouseY);

    SDL_SetRenderDrawColor(renderer, hovered ? 24 : 11, hovered ? 49 : 29,
                           hovered ? 72 : 47, 250);
    SDL_RenderFillRect(renderer, &card);
    SDL_SetRenderDrawColor(renderer, hovered ? 135 : 63, hovered ? 196 : 118,
                           hovered ? 235 : 165, 255);
    SDL_RenderDrawRect(renderer, &card);

    const SDL_Rect badge = {card.x + 10, card.y + 10, 45, 45};
    SDL_SetRenderDrawColor(renderer, 28, 57, 83, 255);
    SDL_RenderFillRect(renderer, &badge);
    SDL_SetRenderDrawColor(renderer, 83, 183, 240, 255);
    SDL_RenderDrawRect(renderer, &badge);
    DrawMenuText(renderer, font, item.icon, badge.x + badge.w / 2,
                 badge.y + 13, {145, 222, 255, 255});

    const int detailWidth = std::max(90, card.w - 300);
    DrawMenuTextLeft(renderer, font, FitTail(font, item.name, detailWidth),
                     card.x + 66, card.y + 7, {226, 239, 251, 255});
    DrawMenuTextLeft(renderer, font, FitTail(font, item.preview, detailWidth),
                     card.x + 66, card.y + 35, {143, 190, 218, 255});

    DrawMenuText(renderer, font, UpgradeShopTierLabel(itemIndex),
                 card.x + card.w - 205, card.y + 7, {255, 222, 160, 255});
    const bool tierMaxed = itemIndex == 14
        ? radarUnlocked
        : ((itemIndex == 11 || itemIndex == 12)
            ? UpgradeShopItemLevel(itemIndex) >= 3
            : UpgradeShopItemLevel(itemIndex) >= 5);
    const std::string cost = tierMaxed
        ? "MAX TIER"
        : "COST  " + std::to_string(UpgradeShopItemCost(itemIndex)) + " COINS";
    DrawMenuText(renderer, font, cost, card.x + card.w - 205,
                 card.y + 36, {255, 194, 119, 255});

    const SDL_Rect button = UpgradeShopBuyRect(card);
    const bool enabled = UpgradeShopButtonEnabled(itemIndex);
    SDL_SetRenderDrawColor(renderer, enabled ? 37 : 30, enabled ? 104 : 52,
                           enabled ? 137 : 64, enabled ? 255 : 170);
    SDL_RenderFillRect(renderer, &button);
    SDL_SetRenderDrawColor(renderer, enabled ? 130 : 88, enabled ? 214 : 111,
                           enabled ? 250 : 132, 255);
    SDL_RenderDrawRect(renderer, &button);
    DrawMenuText(renderer, font, UpgradeShopButtonLabel(itemIndex),
                 button.x + button.w / 2, button.y + 9,
                 enabled ? SDL_Color{235, 247, 255, 255}
                         : SDL_Color{153, 169, 184, 255});
}
} // namespace

void ToggleUpgradeShop() {
    if (IsSystemOverlayOpen()) return;
    if (upgradeShopOpen) {
        upgradeShopOpen = false;
        if (warpCellPendingActivation) {
            ActivatePendingWarpCell();
            routeStatus = "WARP CELL ACTIVE: super-speed for 15 seconds";
            SaveGame();
        }
        return;
    }
    if (screenState != ScreenState::Playing) return;
    isDragging = false;
    isGuidingShip = false;
    SDL_CaptureMouse(SDL_FALSE);
    upgradeShopStatus.clear();
    upgradeShopCategory = 0;
    upgradeShopScrollPosition = upgradeShopScrollTarget = 0.0;
    upgradeShopOpen = true;
}

bool IsUpgradeShopOpen() {
    return upgradeShopOpen;
}

void HandleUpgradeShopWheel(int wheelY) {
    if (!upgradeShopOpen || wheelY == 0) return;
    const SDL_Rect panel = UpgradeShopPanelRect(upgradeShopLastWidth,
                                                upgradeShopLastHeight);
    const SDL_Rect viewport = UpgradeShopViewport(panel);
    const std::vector<int> visible = VisibleUpgradeShopItems();
    ClampUpgradeShopScroll(viewport, visible);
    upgradeShopScrollTarget -= static_cast<double>(wheelY) * 1.35;
    ClampUpgradeShopScroll(viewport, visible);
}

void DrawUpgradeShop(SDL_Renderer* renderer, TTF_Font* font, int width, int height) {
    if (!upgradeShopOpen) return;
    upgradeShopLastWidth = width;
    upgradeShopLastHeight = height;

    const SDL_Rect panel = UpgradeShopPanelRect(width, height);
    const SDL_Rect viewport = UpgradeShopViewport(panel);
    const std::vector<int> visible = VisibleUpgradeShopItems();
    ClampUpgradeShopScroll(viewport, visible);
    upgradeShopScrollPosition +=
        (upgradeShopScrollTarget - upgradeShopScrollPosition) * 0.28;
    if (std::abs(upgradeShopScrollTarget - upgradeShopScrollPosition) < 0.01) {
        upgradeShopScrollPosition = upgradeShopScrollTarget;
    }

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 2, 5, 15, 220);
    const SDL_Rect shade = {0, 0, width, height};
    SDL_RenderFillRect(renderer, &shade);
    SDL_SetRenderDrawColor(renderer, 6, 15, 32, 252);
    SDL_RenderFillRect(renderer, &panel);
    SDL_SetRenderDrawColor(renderer, 91, 164, 220, 255);
    SDL_RenderDrawRect(renderer, &panel);
    const SDL_Rect accent = {panel.x + 1, panel.y + 1, panel.w - 2, 4};
    SDL_SetRenderDrawColor(renderer, 80, 193, 255, 255);
    SDL_RenderFillRect(renderer, &accent);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

    DrawMenuTextLeft(renderer, font, "STARSHIP SYSTEMS // MODULE MARKET",
                     panel.x + 20, panel.y + 14, {151, 222, 255, 255});
    DrawMenuTextLeft(renderer, font,
        "COINS  " + (advancedSettings.sandboxInfiniteCoins
            ? std::string("INFINITE") : std::to_string(coins)) +
        "     HULL  " + std::to_string(shipHealth) + "/" +
            std::to_string(shipMaxHealth),
        panel.x + 20, panel.y + 47, {255, 219, 153, 255});

    const std::string boostStatus = warpCellTime > 0.0
        ? "WARP " + std::to_string(static_cast<int>(std::ceil(warpCellTime))) + "s"
        : (shipBoostTime > 0.0 ? "BOOST ACTIVE"
            : (shipBoostCooldown > 0.0 ? "BOOST CD" : "BOOST READY"));
    const std::string shieldStatus = shipMaxShield > 0.0
        ? "SHIELD " + std::to_string(static_cast<int>(std::ceil(shipShield))) + "/" +
            std::to_string(static_cast<int>(shipMaxShield))
        : "SHIELD OFF";
    DrawMenuTextLeft(renderer, font, boostStatus + "  |  " + shieldStatus,
                     panel.w < 700 ? panel.x + 20 : panel.x + panel.w - 258,
                     panel.w < 700 ? panel.y + 70 : panel.y + 47,
                     {150, 222, 196, 255});
    DrawSmallButton(renderer, font, UpgradeShopCloseRect(panel), "X");

    const bool compactTabs = panel.w < 700;
    for (int tab = 0; tab < 5; ++tab) {
        const SDL_Rect rect = UpgradeShopTabRect(panel, tab);
        const bool selected = upgradeShopCategory == tab;
        const bool hovered = InRect(rect, menuMouseX, menuMouseY);
        SDL_SetRenderDrawColor(renderer, selected ? 37 : (hovered ? 27 : 12),
                               selected ? 91 : (hovered ? 58 : 35),
                               selected ? 131 : (hovered ? 87 : 58), 255);
        SDL_RenderFillRect(renderer, &rect);
        SDL_SetRenderDrawColor(renderer, selected ? 128 : 70,
                               selected ? 208 : 132, selected ? 255 : 182, 255);
        SDL_RenderDrawRect(renderer, &rect);
        DrawMenuText(renderer, font,
                     FitTail(font, UpgradeCategoryLabel(tab, compactTabs), rect.w - 8),
                     rect.x + rect.w / 2, rect.y + 8,
                     selected ? SDL_Color{240, 249, 255, 255}
                              : SDL_Color{174, 199, 220, 255});
    }

    SDL_SetRenderDrawColor(renderer, 10, 22, 38, 255);
    SDL_RenderFillRect(renderer, &viewport);
    SDL_Rect previousClip;
    SDL_RenderGetClipRect(renderer, &previousClip);
    const SDL_bool clipWasEnabled = SDL_RenderIsClipEnabled(renderer);
    SDL_RenderSetClipRect(renderer, &viewport);

    const int rowStep = 76;
    for (std::size_t i = 0; i < visible.size(); ++i) {
        const int y = viewport.y + static_cast<int>(std::lround(
            (static_cast<double>(i) - upgradeShopScrollPosition) * rowStep));
        const SDL_Rect card = {viewport.x, y, viewport.w, 66};
        if (card.y + card.h < viewport.y || card.y > viewport.y + viewport.h) continue;
        DrawUpgradeShopCard(renderer, font, card, visible[i]);
    }

    if (clipWasEnabled) SDL_RenderSetClipRect(renderer, &previousClip);
    else SDL_RenderSetClipRect(renderer, nullptr);

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 39, 70, 94, 255);
    SDL_RenderDrawLine(renderer, panel.x + 16, panel.y + panel.h - 48,
                       panel.x + panel.w - 16, panel.y + panel.h - 48);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

    DrawMenuTextLeft(renderer, font,
        upgradeShopStatus.empty()
            ? "U / ESC: close  |  Wheel or arrows: browse modules"
            : upgradeShopStatus,
        panel.x + 20, panel.y + panel.h - 33,
        upgradeShopStatus.empty() ? SDL_Color{137, 174, 205, 255}
                                  : SDL_Color{255, 167, 132, 255});
    DrawSmallButton(renderer, font, UpgradeShopScrollUpRect(panel), "UP");
    DrawSmallButton(renderer, font, UpgradeShopScrollDownRect(panel), "DOWN");

    const int firstItem = visible.empty() ? 0 :
        static_cast<int>(std::floor(upgradeShopScrollPosition)) + 1;
    const int lastItem = std::min(static_cast<int>(visible.size()),
        static_cast<int>(std::floor(upgradeShopScrollPosition)) +
        std::max(1, (viewport.h + 8) / rowStep));
    DrawMenuText(renderer, font,
        visible.empty() ? "NO MODULES"
            : ("ITEMS " + std::to_string(firstItem) + "-" +
               std::to_string(lastItem) + " / " + std::to_string(visible.size())),
        panel.x + panel.w / 2, panel.y + panel.h - 32,
        {157, 191, 216, 255});
    if (UpgradeShopMaxScroll(viewport, visible.size()) == 0) {
        upgradeShopScrollPosition = upgradeShopScrollTarget = 0.0;
    }
}

bool HandleUpgradeShopClick(int x, int y, int width, int height) {
    if (!upgradeShopOpen) return false;
    menuMouseX = x;
    menuMouseY = y;
    const SDL_Rect panel = UpgradeShopPanelRect(width, height);
    const SDL_Rect viewport = UpgradeShopViewport(panel);

    if (InRect(UpgradeShopCloseRect(panel), x, y)) {
        PlaySound(SoundEffect::UiClick);
        ToggleUpgradeShop();
        return true;
    }
    for (int tab = 0; tab < 5; ++tab) {
        if (InRect(UpgradeShopTabRect(panel, tab), x, y)) {
            upgradeShopCategory = tab;
            upgradeShopScrollPosition = upgradeShopScrollTarget = 0.0;
            PlaySound(SoundEffect::UiClick);
            return true;
        }
    }

    const std::vector<int> visible = VisibleUpgradeShopItems();
    ClampUpgradeShopScroll(viewport, visible);
    if (InRect(UpgradeShopScrollUpRect(panel), x, y)) {
        upgradeShopScrollTarget = std::max(0.0, upgradeShopScrollTarget - 1.0);
        PlaySound(SoundEffect::UiClick);
        return true;
    }
    if (InRect(UpgradeShopScrollDownRect(panel), x, y)) {
        upgradeShopScrollTarget = std::min(
            static_cast<double>(UpgradeShopMaxScroll(viewport, visible.size())),
            upgradeShopScrollTarget + 1.0);
        PlaySound(SoundEffect::UiClick);
        return true;
    }

    const int rowStep = 76;
    for (std::size_t row = 0; row < visible.size(); ++row) {
        const int cardY = viewport.y + static_cast<int>(std::lround(
            (static_cast<double>(row) - upgradeShopScrollPosition) * rowStep));
        const SDL_Rect card = {viewport.x, cardY, viewport.w, 66};
        if (card.y + card.h < viewport.y || card.y > viewport.y + viewport.h ||
            !InRect(UpgradeShopBuyRect(card), x, y)) continue;

        const int itemIndex = visible[row];
        if (!UpgradeShopButtonEnabled(itemIndex)) {
            upgradeShopStatus = itemIndex == 9 ? "Hull integrity is already full"
                : (itemIndex == 10 ? "Warp Cell is already queued or active"
                   : (itemIndex == 13 ? "Both missile bays are already fully stocked"
                      : (itemIndex == 14 ? "Active Tactical Radar is already unlocked"
                                         : "This module is already at maximum tier")));
            return true;
        }

        std::string result;
        if (PurchaseUpgradeShopItem(itemIndex, result)) {
            PlaySound(SoundEffect::UiClick);
            upgradeShopStatus = result;
            SaveGame();
        } else {
            upgradeShopStatus = result.empty() ? "Purchase unavailable" : result;
        }
        return true;
    }
    return true;
}

bool HandleHelpOverlayClick(int x, int y, int width, int height) {
    if (!showHelp || screenState != ScreenState::Playing) return false;
    const int panelWidth = std::min(760, std::max(300, width - 40));
    const int panelHeight = std::min(440, std::max(360, height - 40));
    const SDL_Rect panel = {(width - panelWidth) / 2, (height - panelHeight) / 2,
                            panelWidth, panelHeight};
    if (!InRect(panel, x, y)) return false;
    const int tx = panel.x + 28;
    const int tabY = panel.y + 20 + 36;
    if (y >= tabY && y <= tabY + 30) {
        if (x >= tx && x <= tx + 205) helpActiveTab = 0;
        else if (x >= tx + 213 && x <= tx + 418) helpActiveTab = 1;
    }
    return true;
}

bool HandleUpgradeHudClick(int x, int y, int width, int height) {
    (void)height;
    if (screenState != ScreenState::Playing || upgradeShopOpen) return false;
    if (InRect(upgradeHudButtonRect, x, y)) {
        ToggleUpgradeShop();
        return true;
    }
    return false;
}

SDL_Rect SeedFieldRect(int cx, int y) { return {cx - 210, y, 270, 32}; }
SDL_Rect SeedRandomRect(int cx, int y) { return {cx + 70, y, 140, 32}; }

void DrawGameMenu(SDL_Renderer* renderer, TTF_Font* font, int width, int height) {
    if(screenState==ScreenState::Playing) return;
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer,2,5,15,205);
    SDL_Rect shade={0,0,width,height}; SDL_RenderFillRect(renderer,&shade);
    const int cx=width/2,cy=height/2;
    const int panelWidth = screenState == ScreenState::MainMenu ? 660 : 470;
    const int panelHeight=screenState==ScreenState::MainMenu?650:
        (screenState==ScreenState::Paused?620:
         (screenState==ScreenState::Mods?700:
          (screenState==ScreenState::AdvancedSettings?700:520)));
    SDL_Rect panel={cx-panelWidth/2,cy-panelHeight/2,panelWidth,panelHeight};
    SDL_SetRenderDrawColor(renderer,5,15,34,
        screenState == ScreenState::MainMenu ? 226 : 248);
    SDL_RenderFillRect(renderer,&panel);
    SDL_SetRenderDrawColor(renderer,71,159,225,245); SDL_RenderDrawRect(renderer,&panel);
    SDL_Rect accent={panel.x+1,panel.y+1,panel.w-2,4};
    SDL_SetRenderDrawColor(renderer,70,198,255,255); SDL_RenderFillRect(renderer,&accent);
    if (screenState == ScreenState::MainMenu) {
        SDL_Rect commandFrame = {cx - 292, panel.y + 14, 584, 118};
        SDL_SetRenderDrawColor(renderer, 10, 36, 62, 145);
        SDL_RenderFillRect(renderer, &commandFrame);
        SDL_SetRenderDrawColor(renderer, 86, 185, 246, 190);
        SDL_RenderDrawRect(renderer, &commandFrame);
        SDL_SetRenderDrawColor(renderer, 83, 215, 255, 210);
        SDL_RenderDrawLine(renderer, commandFrame.x + 12, commandFrame.y + 3,
                           commandFrame.x + 95, commandFrame.y + 3);
        SDL_RenderDrawLine(renderer, commandFrame.x + commandFrame.w - 95,
                           commandFrame.y + 3, commandFrame.x + commandFrame.w - 12,
                           commandFrame.y + 3);
    }
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
    DrawMenuText(renderer,font,"SOLAR SYSTEM",cx,panel.y+25,{145,220,255,255});
    DrawMenuText(renderer,font,"EXPLORATION // FLIGHT OPERATIONS",cx,panel.y+54,{135,157,185,255});
    if (screenState == ScreenState::MainMenu) {
        const std::string previewStats = "SYSTEM PREVIEW  //  " +
            std::to_string(currentSystem.starCount) + " STAR(S)   |   " +
            std::to_string(activePlanetCount) + " PLANETS   |   " +
            std::to_string(activeMoonCount) + " MOONS";
        DrawMenuText(renderer, font, previewStats, cx, panel.y + 91,
                     {116, 211, 255, 255});
    }
    if(screenState==ScreenState::MainMenu) {
        std::uint64_t previewSeed=0; std::string label="SEED";
        if(ParseSystemId(seedText,previewSeed)) {
            const std::string tags=SeedTagString(previewSeed);
            label+="   "+(tags.empty()?std::string("[Single Star]"):tags);
        }
        DrawMenuText(renderer,font,label,cx,cy-162,{220,235,249,255});
        DrawSeedField(renderer,font,SeedFieldRect(cx,cy-134));
        DrawSmallButton(renderer,font,SeedRandomRect(cx,cy-134),"RANDOM SEED");
        if(!seedStatus.empty()) DrawMenuText(renderer,font,seedStatus,cx,cy-100,{255,130,120,255});
        DrawMenuButton(renderer,font,cx,cy,-45,"START NEW GAME",true);
        DrawMenuButton(renderer,font,cx,cy,15,"CONTINUE SAVED GAME",false,hasSavedGame);
        DrawMenuButton(renderer,font,cx,cy,75,"SETTINGS");
        DrawMenuButton(renderer,font,cx,cy,135,"MODS");
        DrawMenuButton(renderer,font,cx,cy,195,"QUIT");
        DrawMenuButton(renderer,font,cx,cy,255,"GALAXY SECTOR MAP");
        DrawMenuText(renderer,font,
            "Middle-Click / R: Radar Lock | Space: Fire Missile | U: Shop | G: Galaxy",
            cx,panel.y+panel.h-29,{151,203,229,255});
    } else if(screenState==ScreenState::Paused) {
        DrawMenuButton(renderer,font,cx,cy,-125,"RESUME FLIGHT",true);
        DrawMenuButton(renderer,font,cx,cy,-65,"RESTART GAME");
        DrawMenuButton(renderer,font,cx,cy,-5,"SAVE GAME");
        DrawMenuButton(renderer,font,cx,cy,55,"SETTINGS");
        DrawMenuButton(renderer,font,cx,cy,115,"MODS");
        DrawMenuButton(renderer,font,cx,cy,175,"MAIN MENU");
        DrawMenuButton(renderer,font,cx,cy,235,"QUIT");
        DrawMenuText(renderer,font,"Progress saves score, coins and discoveries (not ship position).",
                     cx,panel.y+panel.h-22,{151,181,210,255});
    } else if(screenState==ScreenState::Settings) {
        const int left=cx-130,trackWidth=260;
        DrawMenuText(renderer,font,"MUSIC VOLUME  "+std::to_string(static_cast<int>(musicVolume*100.0))+"%",
                     cx,cy-88,{220,235,249,255});
        DrawMenuText(renderer,font,"SFX VOLUME  "+std::to_string(static_cast<int>(sfxVolume*100.0))+"%",
                     cx,cy-8,{220,235,249,255});
        SDL_Rect musicTrack={left,cy-48,trackWidth,12},sfxTrack={left,cy+32,trackWidth,12};
        SDL_SetRenderDrawColor(renderer,36,51,72,255); SDL_RenderFillRect(renderer,&musicTrack); SDL_RenderFillRect(renderer,&sfxTrack);
        musicTrack.w=static_cast<int>(trackWidth*musicVolume); sfxTrack.w=static_cast<int>(trackWidth*sfxVolume);
        SDL_SetRenderDrawColor(renderer,72,192,255,255); SDL_RenderFillRect(renderer,&musicTrack);
        SDL_SetRenderDrawColor(renderer,255,166,89,255); SDL_RenderFillRect(renderer,&sfxTrack);
        DrawMenuButton(renderer,font,cx,cy,85,
            fullscreenEnabled ? "FULLSCREEN: ON" : "FULLSCREEN: OFF");
        DrawMenuButton(renderer,font,cx,cy,145,"ADVANCED SETTINGS");
        DrawMenuButton(renderer,font,cx,cy,205,"BACK",true);
        DrawMenuText(renderer,font,"Standard display and audio options",cx,panel.y+panel.h-31,{151,181,210,255});
    } else if (screenState == ScreenState::AdvancedSettings) {
        DrawMenuText(renderer,font,"ADVANCED FLIGHT & SANDBOX CONTROLS",
                     cx,cy-240,{151,222,255,255});
        if (advancedSettingsPage == 0) {
            DrawAdvancedSlider(renderer,font,cx,cy,-160,0,
                "SHIP TURN RATE / MANEUVERABILITY",1,"x");
            DrawAdvancedSlider(renderer,font,cx,cy,-70,1,
                "MAX AUTOPILOT PATH CORNER ANGLE",0," deg");
            DrawAdvancedSlider(renderer,font,cx,cy,20,2,
                "SHIP THRUST & TOP SPEED",1,"x");
            DrawAdvancedSlider(renderer,font,cx,cy,110,3,
                "WEAPON FIRE RATE & LASER RANGE",1,"x");
            DrawMenuText(renderer,font,
                "Higher maneuverability and thrust make flight more responsive.",
                cx,cy+155,{137,174,205,255});
        } else {
            const int row0=-175,row1=-105,row2=-35,row3=35,row4=105;
            const SDL_Rect godRect={cx-118,cy+row0-2,236,34};
            const SDL_Rect coinsRect={cx-118,cy+row1-2,236,34};
            const SDL_Rect cursorRect={cx-150,cy+row4-2,300,34};
            DrawMenuText(renderer,font,"[SANDBOX] GOD MODE / INFINITE HULL",
                         cx,cy+row0-24,{220,235,249,255});
            DrawSmallButton(renderer,font,godRect,
                advancedSettings.sandboxGodMode?"GOD MODE: ON":"GOD MODE: OFF");
            DrawMenuText(renderer,font,"[SANDBOX] INFINITE COINS",
                         cx,cy+row1-24,{220,235,249,255});
            DrawSmallButton(renderer,font,coinsRect,
                advancedSettings.sandboxInfiniteCoins?"INFINITE COINS: ON":"INFINITE COINS: OFF");
            DrawAdvancedSlider(renderer,font,cx,cy,row2,4,
                "CAMERA PITCH DEFAULT",2," rad");
            DrawAdvancedSlider(renderer,font,cx,cy,row3,5,
                "PERSPECTIVE DEPTH & FAR FOG",1,"x");
            DrawMenuText(renderer,font,"CURSOR MODE",
                         cx,cy+row4-24,{220,235,249,255});
            DrawSmallButton(renderer,font,cursorRect,
                advancedSettings.customCursorConfined
                    ?"CONFINED CUSTOM CURSOR":"STANDARD UNLOCKED OS CURSOR");
        }
        DrawSmallButton(renderer,font,{cx-150,cy+177,120,34},"PREVIOUS");
        DrawSmallButton(renderer,font,{cx+30,cy+177,120,34},"NEXT");
        DrawMenuText(renderer,font,"PAGE "+std::to_string(advancedSettingsPage+1)+" / 2",
                     cx,cy+216,{145,177,204,255});
        DrawMenuButton(renderer,font,cx,cy,250,"RESET DEFAULTS");
        DrawMenuButton(renderer,font,cx,cy,305,"BACK",true);
    } else if(screenState==ScreenState::Mods) {
        DrawMenuText(renderer,font,"MOD MANAGER",cx,cy-178,{151,222,255,255});
        DrawMenuText(renderer,font,"Enable add-ons, then reload to apply their assets.",cx,cy-151,{135,157,185,255});
        const std::vector<ModInfo>& mods=GetDiscoveredMods();
        const int pageSize=7;
        const int pageCount=std::max(1,(static_cast<int>(mods.size())+pageSize-1)/pageSize);
        modListPage=std::max(0,std::min(modListPage,pageCount-1));
        const int first=modListPage*pageSize;
        const int rows=std::min(pageSize,std::max(0,static_cast<int>(mods.size())-first));
        if(mods.empty()) DrawMenuText(renderer,font,"No mods found. Add a folder containing mod.ini under mods/.",
                                      cx,cy-35,{184,202,222,255});
        for(int i=0;i<rows;++i) {
            const ModInfo& mod=mods[static_cast<std::size_t>(first+i)];
            SDL_Rect row={cx-205,cy-145+i*42,410,38};
            SDL_SetRenderDrawColor(renderer,11,29,49,250); SDL_RenderFillRect(renderer,&row);
            SDL_SetRenderDrawColor(renderer,mod.enabled?67:63,mod.enabled?154:89,mod.enabled?128:110,255);
            SDL_RenderDrawRect(renderer,&row);
            DrawMenuTextLeft(renderer,font,mod.name+"  v"+mod.version,row.x+12,row.y+4,{220,237,252,255});
            std::string overrideTags;
            if(mod.overridesAudio) overrideTags += "[Audio] ";
            if(mod.overridesTextures) overrideTags += "[Textures] ";
            if(mod.overridesModels) overrideTags += "[Models] ";
            if(overrideTags.empty()) overrideTags = "[No overrides] ";
            DrawMenuTextLeft(renderer,font,FitTail(font,mod.description+" "+overrideTags,286),
                row.x+12,row.y+22,{139,170,198,255});
            DrawSmallButton(renderer,font,{row.x+row.w-100,row.y+4,88,30},mod.enabled?"ENABLED":"DISABLED");
        }
        DrawSmallButton(renderer,font,{cx-205,cy+160,110,30},"PREVIOUS");
        DrawSmallButton(renderer,font,{cx+95,cy+160,110,30},"NEXT");
        DrawMenuText(renderer,font,"Page "+std::to_string(modListPage+1)+" / "+std::to_string(pageCount)+
                     "   |   "+std::to_string(mods.size())+" add-ons",cx,cy+196,{145,177,204,255});
        DrawMenuButton(renderer,font,cx,cy,220,"RELOAD MODS",true);
        DrawMenuButton(renderer,font,cx,cy,275,"BACK");
    }
    if (screenState == ScreenState::MainMenu || screenState == ScreenState::Paused)
        DrawMenuText(renderer, font, "v10.2 Hotfix 3", 118, height - 28,
                     {139, 188, 225, 255});

    if (advancedSettingsConfirmationOpen) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 1, 6, 16, 192);
        SDL_Rect shade = {0, 0, width, height};
        SDL_RenderFillRect(renderer, &shade);
        SDL_Rect modal = {cx - 320, cy - 105, 640, 210};
        SDL_SetRenderDrawColor(renderer, 7, 22, 42, 250);
        SDL_RenderFillRect(renderer, &modal);
        SDL_SetRenderDrawColor(renderer, 91, 190, 248, 255);
        SDL_RenderDrawRect(renderer, &modal);
        SDL_SetRenderDrawColor(renderer, 67, 212, 255, 255);
        SDL_Rect modalAccent = {modal.x + 1, modal.y + 1, modal.w - 2, 3};
        SDL_RenderFillRect(renderer, &modalAccent);
        DrawMenuText(renderer, font,
            "Are you sure you wanna change values in the advanced settings?",
            cx, cy - 48, {225, 239, 252, 255});
        DrawMenuText(renderer, font,
            "Gameplay will be affected.",
            cx, cy - 20, {153, 197, 226, 255});
        DrawSmallButton(renderer, font, {cx - 155, cy + 43, 130, 38}, "Continue");
        DrawSmallButton(renderer, font, {cx + 25, cy + 43, 130, 38}, "Cancel");
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    }
}


bool HandleAdvancedSettingsTextInput(const char* utf8Text) {
    if (activeAdvancedNumericField < 0 || utf8Text == nullptr) return false;
    for (const unsigned char* p =
             reinterpret_cast<const unsigned char*>(utf8Text); *p != 0; ++p) {
        const char c = static_cast<char>(*p);
        if (c == '-') {
            advancedNumericInvalid = true;
            continue;
        }
        if (c >= '0' && c <= '9' && advancedNumericBuffer.size() < 16) {
            advancedNumericBuffer.push_back(c);
        } else if (c == '.' &&
                   advancedNumericBuffer.find('.') == std::string::npos &&
                   advancedNumericBuffer.size() < 16) {
            advancedNumericBuffer.push_back(c);
        }
        // Minus signs, exponents and all non-decimal characters are ignored.
    }
    return true;
}

bool HandleAdvancedSettingsKeyDown(SDL_Keycode key) {
    if (activeAdvancedNumericField < 0) return false;
    if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
        CommitAdvancedNumericEdit();
        return true;
    }
    if (key == SDLK_ESCAPE) {
        CancelAdvancedNumericEdit();
        return true;
    }
    if (key == SDLK_BACKSPACE) {
        if (!advancedNumericBuffer.empty()) advancedNumericBuffer.pop_back();
        else advancedNumericInvalid = false;
        return true;
    }
    // SDL_TEXTINPUT supplies printable decimal characters; consume other keys
    // so they cannot trigger gameplay or navigate away from the edited field.
    return true;
}

bool HandleMenuClick(int x,int y,int width,int height) {
    CommitAdvancedNumericEdit();
    PlaySound(SoundEffect::UiClick);
    menuMouseX=x; menuMouseY=y; activeVolumeSlider=-1; activeAdvancedSlider=-1;
    const int cx=width/2,cy=height/2;
    const auto hit=[cx,cy,x,y](int offset) {
        const SDL_Rect r=MenuButtonRect(cx,cy,offset);
        return x>=r.x&&x<=r.x+r.w&&y>=r.y&&y<=r.y+r.h;
    };
    if (advancedSettingsConfirmationOpen) {
        const SDL_Rect continueRect = {cx - 155, cy + 43, 130, 38};
        const SDL_Rect cancelRect = {cx + 25, cy + 43, 130, 38};
        if (InRect(continueRect, x, y)) {
            advancedSettingsConfirmationOpen = false;
            advancedSettingsPage = 0;
            activeAdvancedSlider = -1;
            screenState = ScreenState::AdvancedSettings;
        } else if (InRect(cancelRect, x, y)) {
            advancedSettingsConfirmationOpen = false;
        }
        return true;
    }
    if(screenState==ScreenState::MainMenu) {
        if(InRect(SeedFieldRect(cx,cy-134),x,y)){ SetSeedFieldFocus(true); seedStatus.clear(); return true; }
        SetSeedFieldFocus(false);
        if(InRect(SeedRandomRect(cx,cy-134),x,y)){ seedText=std::to_string(RandomSeed()); seedStatus.clear(); return true; }
    } else SetSeedFieldFocus(false);
    if(screenState==ScreenState::MainMenu) {
        if(hit(-45)) {
            std::uint64_t seed=0;
            if(!ParseSystemId(seedText,seed)){ seedStatus="Enter a numeric Seed (digits only)"; return true; }
            seedStatus.clear(); StartNewGame(); ResetSystemProgress(); WarpToSystem(seed); screenState=ScreenState::Playing; return true;
        }
        if(hit(15)&&hasSavedGame){ WarpToSystem(CLASSIC_SEED); LoadGame(); showHelp=false; showJournal=false;
            screenState=ScreenState::Playing; isPaused=false; return true; }
        if(hit(75)){ settingsReturnScreen=screenState; screenState=ScreenState::Settings; activeVolumeSlider=-1; return true; }
        if(hit(135)){ modsReturnScreen=screenState; modListPage=0; ReloadModManager(); screenState=ScreenState::Mods; return true; }
        if(hit(195)){ SDL_Event quit; SDL_zero(quit); quit.type=SDL_QUIT; SDL_PushEvent(&quit); return true; }
        if(hit(255)){ ToggleSystemOverlay(); return true; }
    } else if(screenState==ScreenState::Paused) {
        if(hit(-125)){ screenState=ScreenState::Playing; isPaused=false; return true; }
        if(hit(-65)){ const std::uint64_t seed=currentSystem.seed; StartNewGame(); ResetSystemProgress(); WarpToSystem(seed);
            screenState=ScreenState::Playing; return true; }
        if(hit(-5)){ routeStatus=SavePersistentProgress()?"Game saved successfully":"Could not write save file"; return true; }
        if(hit(55)){ settingsReturnScreen=screenState; screenState=ScreenState::Settings; activeVolumeSlider=-1; return true; }
        if(hit(115)){ modsReturnScreen=screenState; ReloadModManager(); screenState=ScreenState::Mods; return true; }
        if(hit(175)){ screenState=ScreenState::MainMenu; isPaused=true; return true; }
        if(hit(235)){ SDL_Event quit; SDL_zero(quit); quit.type=SDL_QUIT; SDL_PushEvent(&quit); return true; }
    } else if(screenState==ScreenState::Settings) {
        if(hit(85)) {
            fullscreenEnabled = !fullscreenEnabled;
            SaveDisplaySettings();
            return true;
        }
        if(hit(145)){
            advancedSettingsConfirmationOpen = true;
            return true;
        }
        if(hit(205)){ SaveAdvancedSettings(); screenState=settingsReturnScreen; return true; }
        const int musicY=cy-48,sfxY=cy+32;
        if(std::abs(y-musicY)<=16&&x>=cx-130&&x<=cx+130){ activeVolumeSlider=0; musicVolume=VolumeFromMouse(x,width)/100.0;
            SetAudioVolumes(musicVolume,sfxVolume); return true; }
        if(std::abs(y-sfxY)<=16&&x>=cx-130&&x<=cx+130){ activeVolumeSlider=1; sfxVolume=VolumeFromMouse(x,width)/100.0;
            SetAudioVolumes(musicVolume,sfxVolume); return true; }
    } else if (screenState == ScreenState::AdvancedSettings) {
        const int rowOffsets[4] = {-160,-70,20,110};
        if (hit(250)) {
            ResetAdvancedSettingsDefaults();
            SetAudioVolumes(musicVolume,sfxVolume);
            activeAdvancedSlider=-1;
            return true;
        }
        if (hit(305)) {
            SaveAdvancedSettings();
            activeAdvancedSlider=-1;
            screenState=ScreenState::Settings;
            return true;
        }
        if (InRect({cx-150,cy+177,120,34},x,y)) {
            advancedSettingsPage=0;
            return true;
        }
        if (InRect({cx+30,cy+177,120,34},x,y)) {
            advancedSettingsPage=1;
            return true;
        }
        if (advancedSettingsPage==0) {
            for (int i = 0; i < 4; ++i) {
                if (InRect(AdvancedNumericBoxRect(cx, cy, rowOffsets[i]), x, y)) {
                    BeginAdvancedNumericEdit(i);
                    return true;
                }
            }
            for (int i=0;i<4;++i) {
                const SDL_Rect track={cx-150,cy+rowOffsets[i]+3,300,20};
                if (InRect(track,x,y)) {
                    activeAdvancedSlider=i;
                    UpdateAdvancedSliderFromMouse(i,x,width);
                    return true;
                }
            }
        } else {
            const SDL_Rect godRect={cx-118,cy-177,236,34};
            const SDL_Rect coinsRect={cx-118,cy-107,236,34};
            const SDL_Rect cursorRect={cx-150,cy+103,300,34};
            if (InRect(godRect,x,y)) {
                advancedSettings.sandboxGodMode=!advancedSettings.sandboxGodMode;
                if (advancedSettings.sandboxGodMode) shipHealth=shipMaxHealth;
                SaveAdvancedSettings();
                return true;
            }
            if (InRect(coinsRect,x,y)) {
                advancedSettings.sandboxInfiniteCoins=!advancedSettings.sandboxInfiniteCoins;
                SaveAdvancedSettings();
                return true;
            }
            if (InRect(cursorRect,x,y)) {
                advancedSettings.customCursorConfined=!advancedSettings.customCursorConfined;
                SaveAdvancedSettings();
                return true;
            }
            if (InRect(AdvancedNumericBoxRect(cx, cy, 35), x, y)) {
                BeginAdvancedNumericEdit(5);
                return true;
            }
            const SDL_Rect pitchTrack={cx-150,cy-32,300,20};
            const SDL_Rect depthTrack={cx-150,cy+38,300,20};
            if (InRect(pitchTrack,x,y)) {
                activeAdvancedSlider=4;
                UpdateAdvancedSliderFromMouse(4,x,width);
                return true;
            }
            if (InRect(depthTrack,x,y)) {
                activeAdvancedSlider=5;
                UpdateAdvancedSliderFromMouse(5,x,width);
                return true;
            }
        }
    } else if(screenState==ScreenState::Mods) {
        const std::vector<ModInfo>& mods=GetDiscoveredMods();
        const int pageSize=7;
        const int pageCount=std::max(1,(static_cast<int>(mods.size())+pageSize-1)/pageSize);
        modListPage=std::max(0,std::min(modListPage,pageCount-1));
        const int first=modListPage*pageSize;
        for(int i=0;i<std::min(pageSize,static_cast<int>(mods.size())-first);++i) {
            const SDL_Rect toggle={cx+105,cy-141+i*42,88,30};
            if(InRect(toggle,x,y)){
                SetModEnabled(static_cast<std::size_t>(first+i),!mods[static_cast<std::size_t>(first+i)].enabled);
                return true;
            }
        }
        if(InRect({cx-205,cy+160,110,30},x,y)){ modListPage=std::max(0,modListPage-1); return true; }
        if(InRect({cx+95,cy+160,110,30},x,y)){ modListPage=std::min(pageCount-1,modListPage+1); return true; }
        if(hit(220)){ ReloadModManager(); return true; }
        if(hit(275)){ screenState=modsReturnScreen; return true; }
    }
    return false;
}

void HandleMenuMouseMove(int x, int y, int width) {
    menuMouseX = x;
    menuMouseY = y;
    if (x < 0 || y < 0) return; // Window-leave clears hover without moving sliders.
    if (screenState == ScreenState::AdvancedSettings && activeAdvancedSlider >= 0) {
        UpdateAdvancedSliderFromMouse(activeAdvancedSlider,x,width);
        return;
    }
    if (screenState != ScreenState::Settings || activeVolumeSlider < 0) return;
    const double value = VolumeFromMouse(x, width) / 100.0;
    if (activeVolumeSlider == 0) musicVolume = value;
    else sfxVolume = value;
    SetAudioVolumes(musicVolume, sfxVolume);
}

void EndMenuMouseInteraction() {
    const bool changedVolume = activeVolumeSlider >= 0;
    const bool changedAdvanced = activeAdvancedSlider >= 0;
    activeVolumeSlider = -1;
    activeAdvancedSlider = -1;
    if (changedVolume) SaveAudioSettings();
    if (changedAdvanced) SaveAdvancedSettings();
}

void CloseMenuScreen() {
    if (advancedSettingsConfirmationOpen) {
        advancedSettingsConfirmationOpen = false;
        return;
    }
    CommitAdvancedNumericEdit();
    if (screenState == ScreenState::AdvancedSettings) screenState = ScreenState::Settings;
    else if(screenState==ScreenState::Mods) screenState=modsReturnScreen;
    else screenState=settingsReturnScreen;
}

void DestroyMenuCaches() {
    DestroyTextCache(systemSeedCache);
    DestroyTextCache(systemTagCache);
    DestroyTextCache(starBNameCache);
    DestroyTextCache(galaxyHudCache);
    DestroyTextCache(upgradeHudCache);
    DestroyTextCache(discoveryBadgeCache);
    DestroyTextCache(radarHudCache);
    DestroyTextCache(missileHudCache);
    DestroyTextCache(combatHintCache);
}

void DrawInGameCursor(SDL_Renderer* renderer, int cursorX, int cursorY) {
    if (renderer == nullptr || screenState != ScreenState::Playing) return;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    DrawCircleOutline(renderer,cursorX,cursorY,11,{55,192,255,90},32);
    SDL_SetRenderDrawColor(renderer,104,221,255,235);
    SDL_RenderDrawLine(renderer,cursorX-10,cursorY-3,cursorX-5,cursorY-3);
    SDL_RenderDrawLine(renderer,cursorX-10,cursorY-3,cursorX-10,cursorY-8);
    SDL_RenderDrawLine(renderer,cursorX+10,cursorY-3,cursorX+5,cursorY-3);
    SDL_RenderDrawLine(renderer,cursorX+10,cursorY-3,cursorX+10,cursorY-8);
    SDL_RenderDrawLine(renderer,cursorX-10,cursorY+3,cursorX-5,cursorY+3);
    SDL_RenderDrawLine(renderer,cursorX-10,cursorY+3,cursorX-10,cursorY+8);
    SDL_RenderDrawLine(renderer,cursorX+10,cursorY+3,cursorX+5,cursorY+3);
    SDL_RenderDrawLine(renderer,cursorX+10,cursorY+3,cursorX+10,cursorY+8);
    SDL_SetRenderDrawColor(renderer,235,250,255,245);
    SDL_RenderDrawLine(renderer,cursorX-2,cursorY,cursorX+2,cursorY);
    SDL_RenderDrawLine(renderer,cursorX,cursorY-2,cursorX,cursorY+2);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
}


} // namespace solar
