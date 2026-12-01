#include "solar_system/ui.h"
#include "solar_system/combat.h"
#include "solar_system/save.h"
#include "solar_system/audio.h"
#include "solar_system/system_generator.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace solar {

namespace {
    // HUD caches kept local so RenderScene()'s signature doesn't change.
    TextCache systemIdCache;
    TextCache systemTagCache;
    TextCache starBNameCache;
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
        double depth = 0.0;
        const Point point = Project3D(body.x, 0.0, body.z, cameraYaw, cameraPitch,
                                      centerX, centerY, currentZoom, depth);
        const int baseRadius = static_cast<int>(planets[i].baseSize * currentZoom *
                                                PerspectiveFactor(depth));
        planets[i].lastScreenPos = point;
        planets[i].lastScreenRadius = std::max(baseRadius, 2);
        planets[i].lastDepth = depth;
    }
    for (int i = 0; i < activeMoonCount; ++i) {
        const int parent = moons[i].parentPlanet;
        const bool visible = (focusedPlanet == parent && currentZoom >= 1.7) ||
            (orbitingDestination && routePlanetIndex == parent);
        if (!visible) continue;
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
    cameraFollowShip = false;
    int enemyHit = -1;
    double enemyBestDepth = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < enemyShips.size(); ++i) {
        if (!enemyShips[i].active) continue;
        const int dx = clickX - enemyShips[i].lastScreenPos.x;
        const int dy = clickY - enemyShips[i].lastScreenPos.y;
        const int hitRadius = std::max(12, enemyShips[i].lastScreenRadius + 8);
        if (dx * dx + dy * dy <= hitRadius * hitRadius) {
            const ProjectedPoint projected = ProjectWorldPrecise(
                enemyShips[i].position.x, enemyShips[i].position.z,
                cameraYaw, cameraPitch, renderWidth / 2, renderHeight / 2, currentZoom);
            if (projected.depth > enemyBestDepth) {
                enemyBestDepth = projected.depth;
                enemyHit = static_cast<int>(i);
            }
        }
    }
    if (enemyHit >= 0) {
        SelectEnemyTarget(enemyHit);
        return;
    }
    SelectEnemyTarget(-1);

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
        const int parent = moons[i].parentPlanet;
        const bool visible = (focusedPlanet == parent && currentZoom >= 1.7) ||
            (orbitingDestination && routePlanetIndex == parent);
        if (!visible) continue;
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
    renderList.reserve(PLANET_COUNT + MOON_COUNT + 4 + assets.meteors.size() + enemyShips.size());

    // Stars: one central star, or two orbiting a barycenter at the origin.
    for (int s = 0; s < currentSystem.starCount; ++s) {
        const StarBody& star = currentSystem.stars[s];
        double starDepth = 0.0;
        const Point starScreen = Project3D(star.position.x, 0.0, star.position.z,
                                           cameraYaw, cameraPitch,
                                           centerX, centerY, currentZoom, starDepth);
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
        const int radius = std::max(2, static_cast<int>(planets[i].baseSize *
            currentZoom * PerspectiveFactor(depth)));
        planets[i].lastScreenPos = point;
        planets[i].lastScreenRadius = radius;
        planets[i].lastDepth = depth;
        renderList.push_back({i, depth, point, radius, planets[i].color, {0, 0, 0, 255}});
    }

    for (int i = 0; i < activeMoonCount; ++i) {
        const int parent = moons[i].parentPlanet;
        const bool visible = (focusedPlanet == parent && currentZoom >= 1.7) ||
            (orbitingDestination && routePlanetIndex == parent);
        if (!visible) continue;
        const WorldPoint moon = MoonWorldPosition(i);
        double depth = 0.0;
        const Point point = Project3D(moon.x, 0.0, moon.z, cameraYaw, cameraPitch,
                                      centerX, centerY, currentZoom, depth);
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
        if (projected.x < -50.0 || projected.x > width + 50.0 ||
            projected.y < -50.0 || projected.y > height + 50.0) continue;
        const int radius = std::max(1, static_cast<int>(assets.meteors[i].size *
            currentZoom * PerspectiveFactor(projected.depth)));
        renderList.push_back({-1000 - static_cast<int>(i), projected.depth,
            {static_cast<int>(std::lround(projected.x)),
             static_cast<int>(std::lround(projected.y))}, radius,
            {69, 76, 91, 255}, {123, 133, 151, 255}});
    }

    std::sort(renderList.begin(), renderList.end(),
              [](const RenderItem& a, const RenderItem& b) {
                  return a.depth < b.depth;
              });

    for (const RenderItem& item : renderList) {
        if (item.id <= -2000) {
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
            DrawTextureCentered(renderer, assets.sunGlowTexture,
                item.screenPos.x, item.screenPos.y, std::max(1, item.radius * 3));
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
                    false, width, height, &assets.sphereModel);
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
            if (item.id == 5 && textureSlot == 5) DrawSaturnRings(renderer, width, height);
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

    // Draw the accumulated trail above the world bodies. This makes the ship's
    // orbit path remain visible when the parent planet would otherwise hide it.
    DrawShipTrail(renderer, trail, width, height);
    DrawLaserProjectiles(renderer, playerProjectiles, enemyProjectiles, width, height);
    DrawWorldParticles(renderer, collisionParticles, width, height);
    DrawWorldArrivalEffects(renderer, arrivalEffects, width, height);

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

    DrawTextCached(renderer, font, systemIdCache, SystemHeadline(),
                   {150, 215, 255, 255}, width - 15, 87, true);
    const std::string systemTags = SystemTagString();
    if (!systemTags.empty())
        DrawTextCached(renderer, font, systemTagCache, systemTags,
                       {255, 190, 110, 255}, width - 15, 109, true);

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
        "Left-drag: Camera | Wheel: Zoom | Click planet/moon/Sun: Navigate | Click enemy: lock | Esc: Menu",
        hudColor, 15, std::max(15, height - 70));
    DrawTextCached(renderer, font, shipControlsCache,
        "Right-drag: Manual steer | B: Boost | C: Recenter | T: Slow time | J: Journal | G: Systems | R: Repair",
        {135, 190, 220, 255}, 15, std::max(15, height - 46));

    const std::string boostText = shipBoostTime > 0.0
        ? std::string("BOOST ") + std::to_string(static_cast<int>(std::ceil(shipBoostTime))) + "s"
        : (shipBoostCooldown > 0.0
            ? std::string("BOOST CD ") + std::to_string(static_cast<int>(std::ceil(shipBoostCooldown))) + "s"
            : "BOOST READY");
    const char* cameraMode = cameraFollowShip ? "FOLLOW SHIP" :
        (orbitingDestination || selectedDestinationIndex != -2 ? "ORBIT BODY" :
         (focusedPlanet >= 0 ? "FOCUSED BODY" : "SOLAR VIEW"));
    const std::string statusText =
        std::string("Time: ") + (slowTimeEnabled ? "0.06x" : "1.00x") + "  |  Orbits: " +
        (orbitMotionEnabled ? "ON" : "OFF") + "  |  Autopilot: " +
        (autopilotEnabled ? "ON" : (orbitingDestination ? "ORBIT" : "OFF")) +
        "  |  Camera: " + cameraMode +
        "  |  " + boostText + "  |  HP: " + std::to_string(shipHealth) + "/3";
    DrawTextCached(renderer, font, statusCache, statusText, hudColor, width - 15, 15, true);

    if (isPaused) {
        DrawTextCached(renderer, font, pauseCache, "[ PAUSED ]",
                       {255, 100, 110, 255}, width - 15, 40, true);
    } else if (shipHealth <= 0) {
        DrawTextCached(renderer, font, pauseCache, "[ SHIP DESTROYED - PRESS R ]",
                       {255, 100, 110, 255}, width - 15, 40, true);
    }

    if (showHelp) {
        const int panelWidth = std::min(720, std::max(280, width - 40));
        const int panelHeight = std::min(390, std::max(300, height - 40));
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
        int ty = panel.y + 22;
        DrawTextCached(renderer, font, helpCaches[0], "SOLAR SYSTEM // FLIGHT MANUAL",
                       {130, 216, 255, 255}, tx, ty);
        ty += 42;
        const char* helpLines[11] = {
            "MISSION: explore planets and moons, earn discoveries, intercept intruders.",
            "CLICK a planet, moon or Sun: plot a safe A* route automatically.",
            "The route updates once per second while the target body moves.",
            "T: slow time. The player ship and cannon move only in slow time.",
            "RIGHT-DRAG: steer. Click an enemy to lock; F fires straight cannon bolts.",
            "B: 1.35s boost (10s cooldown, T required). C: recenter the active camera target.",
            "Planet = +1 point; scanned moon = +1; Sun = +3; enemy = +1 score/coin.",
            "Each cosmic object pays once. Planet impact -1 HP; Sun hit destroys ship.",
            "Camera follows the ship during travel, then orbits the selected planet or Sun.",
            "Three enemies patrol the meteor belt, detect you nearby, and respawn after 15-30s.",
            "J: Journal | G: System selector | O: orbits | SPACE/ESC: menu | R: repair | H: close."
        };
        for (int i = 0; i < 11; ++i) {
            DrawTextCached(renderer, font, helpCaches[i + 1], helpLines[i],
                (i == 0) ? SDL_Color{255, 218, 125, 255} : SDL_Color{205, 219, 238, 255},
                tx, ty);
            ty += 25;
        }
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 95, 184, 239, 200);
        SDL_RenderDrawLine(renderer, tx, panel.y + panelHeight - 35,
                           panel.x + panelWidth - 28, panel.y + panelHeight - 35);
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
ScreenState settingsReturnScreen = ScreenState::MainMenu;
int menuMouseX = -1;
int menuMouseY = -1;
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
}
namespace {

std::string seedText = "0";
bool seedFieldFocused = false;
bool seedOverlayOpen = false;
std::string seedStatus;

SDL_Rect SeedFieldRect(int cx, int top) { SDL_Rect r = {cx - 150, top, 150, 30}; return r; }
SDL_Rect SeedRandomRect(int cx, int top) { SDL_Rect r = {cx, top, 150, 30}; return r; }
bool InRect(const SDL_Rect& r, int x, int y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

void SetSeedFieldFocus(bool focus) {
    if (focus == seedFieldFocused) return;
    seedFieldFocused = focus;
    if (focus) SDL_StartTextInput();
    else {
        SDL_StopTextInput();
        if (seedText.empty()) seedText = "0";
    }
}

void DrawMenuTextLeft(SDL_Renderer* renderer, TTF_Font* font, const std::string& text,
                      int x, int y, SDL_Color color) {
    if (text.empty()) return;
    SDL_Surface* surface = TTF_RenderUTF8_Blended(font, text.c_str(), color);
    if (surface == nullptr) return;
    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_Rect destination = {x, y, surface->w, surface->h};
    SDL_FreeSurface(surface);
    if (texture != nullptr) {
        SDL_RenderCopy(renderer, texture, nullptr, &destination);
        SDL_DestroyTexture(texture);
    }
}

std::string FitTail(TTF_Font* font, std::string s, int maxWidth) {
    int w = 0, h = 0;
    while (!s.empty() && TTF_SizeUTF8(font, s.c_str(), &w, &h) == 0 && w > maxWidth) s.erase(0, 1);
    return s;
}

void DrawSeedField(SDL_Renderer* renderer, TTF_Font* font, const SDL_Rect& field) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 8, 22, 40, 250);
    SDL_RenderFillRect(renderer, &field);
    if (seedFieldFocused) SDL_SetRenderDrawColor(renderer, 120, 215, 255, 255);
    else SDL_SetRenderDrawColor(renderer, 75, 143, 188, 255);
    SDL_RenderDrawRect(renderer, &field);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    std::string shown = seedText;
    if (seedFieldFocused && (SDL_GetTicks() / 500u) % 2u == 0u) shown += "|";
    shown = FitTail(font, shown, field.w - 16);
    DrawMenuTextLeft(renderer, font, shown, field.x + 8, field.y + 5, {229, 242, 255, 255});
}

void DrawSmallButton(SDL_Renderer* renderer, TTF_Font* font, const SDL_Rect& rect,
                     const std::string& label) {
    const bool hovered = InRect(rect, menuMouseX, menuMouseY);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    if (hovered) SDL_SetRenderDrawColor(renderer, 42, 119, 166, 242);
    else SDL_SetRenderDrawColor(renderer, 18, 43, 65, 242);
    SDL_RenderFillRect(renderer, &rect);
    if (hovered) SDL_SetRenderDrawColor(renderer, 150, 224, 255, 255);
    else SDL_SetRenderDrawColor(renderer, 75, 143, 188, 255);
    SDL_RenderDrawRect(renderer, &rect);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    DrawMenuText(renderer, font, label, rect.x + rect.w / 2, rect.y + 5, {229, 242, 255, 255});
}

void CloseSeedOverlay() {
    seedOverlayOpen = false;
    SetSeedFieldFocus(false);
}

void WarpFromOverlay(std::uint64_t seed) {
    WarpToSystem(seed);
    CloseSeedOverlay();
}

void SubmitOverlaySeed() {
    std::uint64_t seed = 0;
    if (!ParseSystemId(seedText, seed)) {
        seedStatus = "Enter a numeric System ID (digits only)";
        return;
    }
    seedStatus.clear();
    WarpFromOverlay(seed);
}

} // namespace

void ToggleSystemOverlay() {
    if (seedOverlayOpen) { CloseSeedOverlay(); return; }
    isDragging = false;               // don't leave a drag/steer captured behind the overlay
    isGuidingShip = false;
    SDL_CaptureMouse(SDL_FALSE);
    seedText = std::to_string(currentSystem.seed);
    seedStatus.clear();
    seedOverlayOpen = true;
    SetSeedFieldFocus(true);
}

bool IsSystemOverlayOpen() { return seedOverlayOpen; }
bool SystemInputCapturesKeyboard() { return seedFieldFocused; }

bool HandleSystemKeyDown(SDL_Keycode key, Uint16 mod, bool isRepeat) {
    if (seedFieldFocused) {
        if (key == SDLK_BACKSPACE) {
            if (!seedText.empty()) seedText.pop_back();
            seedStatus.clear();
        } else if (isRepeat) {
            // ignore other repeats
        } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
            if (seedOverlayOpen && screenState == ScreenState::Playing) SubmitOverlaySeed();
            else SetSeedFieldFocus(false);
        } else if (key == SDLK_ESCAPE) {
            if (seedOverlayOpen) CloseSeedOverlay();
            else SetSeedFieldFocus(false);
        } else if (key == SDLK_v && (mod & KMOD_CTRL)) {
            char* clip = SDL_GetClipboardText();
            if (clip != nullptr) {
                HandleSystemTextInput(clip);
                SDL_free(clip);
            }
        }
        return true; // while typing, no game hotkey may fire
    }
    if (seedOverlayOpen && !isRepeat && key == SDLK_ESCAPE) {
        CloseSeedOverlay();
        return true;
    }
    return false;
}

void HandleSystemTextInput(const char* utf8Text) {
    if (!seedFieldFocused || utf8Text == nullptr) return;
    for (const char* c = utf8Text; *c != '\0'; ++c) {
        if (*c < '0' || *c > '9' || seedText.size() >= 19) continue;
        if (seedText == "0") seedText.clear();
        seedText.push_back(*c);
        seedStatus.clear();
    }
}

void DrawSystemOverlay(SDL_Renderer* renderer, TTF_Font* font, int width, int height) {
    if (!seedOverlayOpen || screenState != ScreenState::Playing) return;
    const int cx = width / 2;
    const int cy = height / 2;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 2, 5, 15, 150);
    SDL_Rect shade = {0, 0, width, height};
    SDL_RenderFillRect(renderer, &shade);
    SDL_Rect panel = {cx - 235, cy - 150, 470, 300};
    SDL_SetRenderDrawColor(renderer, 5, 15, 34, 248);
    SDL_RenderFillRect(renderer, &panel);
    SDL_SetRenderDrawColor(renderer, 71, 159, 225, 245);
    SDL_RenderDrawRect(renderer, &panel);
    SDL_Rect accent = {panel.x + 1, panel.y + 1, panel.w - 2, 4};
    SDL_SetRenderDrawColor(renderer, 70, 198, 255, 255);
    SDL_RenderFillRect(renderer, &accent);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

    DrawMenuText(renderer, font, "GALAXY // SYSTEM SELECTOR", cx, cy - 130, {145, 220, 255, 255});
    DrawMenuText(renderer, font, "Current: " + SystemHeadline(), cx, cy - 104, {135, 157, 185, 255});

    std::uint64_t previewSeed = 0;
    std::string label = "SYSTEM ID";
    if (ParseSystemId(seedText, previewSeed)) {
        const std::string tags = SeedTagString(previewSeed);
        label += "   " + (tags.empty() ? std::string("[Single Star]") : tags);
    }
    DrawMenuText(renderer, font, label, cx, cy - 78, {220, 235, 249, 255});
    DrawSeedField(renderer, font, SeedFieldRect(cx, cy - 52));
    DrawSmallButton(renderer, font, SeedRandomRect(cx, cy - 52), "RANDOM SYSTEM");
    if (!seedStatus.empty())
        DrawMenuText(renderer, font, seedStatus, cx, cy - 17, {255, 130, 120, 255});
    DrawMenuButton(renderer, font, cx, cy, 28, "WARP TO SYSTEM", true);

    const SDL_Color hint = {151, 181, 210, 255};
    DrawMenuText(renderer, font, "Perfect squares (4, 9, 16...) = Binary Star", cx, cy + 62, hint);
    DrawMenuText(renderer, font, "Multiples of 4 = Asteroid Belt   |   0 and 1 = Classic Sol", cx, cy + 82, hint);
    DrawMenuText(renderer, font, "Same System ID = same system, every time.", cx, cy + 102, hint);
    DrawMenuText(renderer, font, "ENTER: warp   |   G / ESC: close", cx, cy + 124, {113, 130, 154, 255});
}

bool HandleSystemOverlayClick(int x, int y, int width, int height) {
    menuMouseX = x;
    menuMouseY = y;
    const int cx = width / 2;
    const int cy = height / 2;
    if (InRect(SeedFieldRect(cx, cy - 52), x, y)) { SetSeedFieldFocus(true); seedStatus.clear(); return true; }
    if (InRect(SeedRandomRect(cx, cy - 52), x, y)) { WarpFromOverlay(RandomSeed()); return true; }
    if (InRect(MenuButtonRect(cx, cy, 28), x, y)) { SubmitOverlaySeed(); return true; }
    SetSeedFieldFocus(false);
    return true; // overlay swallows clicks so the camera/navigation underneath is untouched
}
void DrawGameMenu(SDL_Renderer* renderer, TTF_Font* font, int width, int height) {
    if (screenState == ScreenState::Playing) return;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 2, 5, 15, 205);
    SDL_Rect shade = {0, 0, width, height};
    SDL_RenderFillRect(renderer, &shade);

    const int cx = width / 2;
    const int cy = height / 2;
    const int panelHeight = screenState == ScreenState::Paused ? 500
                      : (screenState == ScreenState::MainMenu ? 490 : 430);
    SDL_Rect panel = {cx - 235, cy - panelHeight / 2, 470, panelHeight};
    SDL_SetRenderDrawColor(renderer, 5, 15, 34, 248);
    SDL_RenderFillRect(renderer, &panel);
    SDL_SetRenderDrawColor(renderer, 71, 159, 225, 245);
    SDL_RenderDrawRect(renderer, &panel);
    SDL_Rect accent = {panel.x + 1, panel.y + 1, panel.w - 2, 4};
    SDL_SetRenderDrawColor(renderer, 70, 198, 255, 255);
    SDL_RenderFillRect(renderer, &accent);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

    DrawMenuText(renderer, font, "SOLAR SYSTEM", cx, panel.y + 25,
                 {145, 220, 255, 255});
    DrawMenuText(renderer, font, "EXPLORATION // FLIGHT OPERATIONS", cx, panel.y + 54,
                 {135, 157, 185, 255});

    if (screenState == ScreenState::MainMenu) {
        {
            std::uint64_t previewSeed = 0;
            std::string label = "SYSTEM ID";
            if (ParseSystemId(seedText, previewSeed)) {
                const std::string tags = SeedTagString(previewSeed);
                label += "   " + (tags.empty() ? std::string("[Single Star]") : tags);
            }
            DrawMenuText(renderer, font, label, cx, cy - 162, {220, 235, 249, 255});
            DrawSeedField(renderer, font, SeedFieldRect(cx, cy - 134));
            DrawSmallButton(renderer, font, SeedRandomRect(cx, cy - 134), "RANDOM SYSTEM");
            if (!seedStatus.empty())
                DrawMenuText(renderer, font, seedStatus, cx, cy - 100, {255, 130, 120, 255});
        }
        DrawMenuButton(renderer, font, cx, cy, -45, "START NEW GAME", true);
        DrawMenuButton(renderer, font, cx, cy, 15, "CONTINUE SAVED GAME", false, hasSavedGame);
        DrawMenuButton(renderer, font, cx, cy, 75, "SETTINGS");
        DrawMenuButton(renderer, font, cx, cy, 135, "QUIT");
        DrawMenuText(renderer, font, "Explore eight planets, nine moons and intercept intruders.",
            cx, panel.y + panel.h - 35, {151, 181, 210, 255});
    } else if (screenState == ScreenState::Paused) {
        DrawMenuButton(renderer, font, cx, cy, -125, "RESUME FLIGHT", true);
        DrawMenuButton(renderer, font, cx, cy, -65, "RESTART GAME");
        DrawMenuButton(renderer, font, cx, cy, -5, "SAVE GAME");
        DrawMenuButton(renderer, font, cx, cy, 55, "SETTINGS");
        DrawMenuButton(renderer, font, cx, cy, 115, "MAIN MENU");
        DrawMenuButton(renderer, font, cx, cy, 175, "QUIT");
        DrawMenuText(renderer, font, "Progress saves score, coins and discoveries (not ship position).",
            cx, panel.y + panel.h - 28, {151, 181, 210, 255});
    } else if (screenState == ScreenState::Settings) {
        const int left = cx - 130;
        const int trackWidth = 260;
        DrawMenuText(renderer, font, "MUSIC VOLUME  " + std::to_string(static_cast<int>(musicVolume * 100.0)) + "%",
            cx, cy - 88, {220, 235, 249, 255});
        DrawMenuText(renderer, font, "SFX VOLUME  " + std::to_string(static_cast<int>(sfxVolume * 100.0)) + "%",
            cx, cy - 8, {220, 235, 249, 255});
        SDL_Rect musicTrack = {left, cy - 48, trackWidth, 12};
        SDL_Rect sfxTrack = {left, cy + 32, trackWidth, 12};
        SDL_SetRenderDrawColor(renderer, 36, 51, 72, 255);
        SDL_RenderFillRect(renderer, &musicTrack);
        SDL_RenderFillRect(renderer, &sfxTrack);
        musicTrack.w = static_cast<int>(trackWidth * musicVolume);
        sfxTrack.w = static_cast<int>(trackWidth * sfxVolume);
        SDL_SetRenderDrawColor(renderer, 72, 192, 255, 255);
        SDL_RenderFillRect(renderer, &musicTrack);
        SDL_SetRenderDrawColor(renderer, 255, 166, 89, 255);
        SDL_RenderFillRect(renderer, &sfxTrack);
        DrawMenuButton(renderer, font, cx, cy, 125, "BACK", true);
        DrawMenuText(renderer, font, "Add WAV files to assets/audio/music and assets/audio/sfx.",
            cx, panel.y + panel.h - 31, {151, 181, 210, 255});
    }
}

bool HandleMenuClick(int x, int y, int width, int height) {
    menuMouseX = x;
    menuMouseY = y;
    activeVolumeSlider = -1;
    const int cx = width / 2;
    const int cy = height / 2;
    const auto hit = [cx, cy, x, y](int offset) {
        const SDL_Rect r = MenuButtonRect(cx, cy, offset);
        return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
    };

    // System-ID controls exist on the main menu only.
    if (screenState == ScreenState::MainMenu) {
        if (InRect(SeedFieldRect(cx, cy - 134), x, y)) {
            SetSeedFieldFocus(true);
            seedStatus.clear();
            return true;
        }
        SetSeedFieldFocus(false);
        if (InRect(SeedRandomRect(cx, cy - 134), x, y)) {
            seedText = std::to_string(RandomSeed());   // fills the field; START uses it
            seedStatus.clear();
            return true;
        }
    } else {
        SetSeedFieldFocus(false);
    }

    if (screenState == ScreenState::MainMenu) {
        if (hit(-45)) {
            std::uint64_t seed = 0;
            if (!ParseSystemId(seedText, seed)) {
                seedStatus = "Enter a numeric System ID (digits only)";
                return true;
            }
            seedStatus.clear();
            StartNewGame();
            ResetSystemProgress();   // new game wipes every system's discoveries
            WarpToSystem(seed);
            screenState = ScreenState::Playing;
            return true;
        }
        if (hit(15) && hasSavedGame) {
            WarpToSystem(CLASSIC_SEED);  // saves describe the classic Sol campaign
            LoadGame();
            showHelp = false;
            showJournal = false;
            screenState = ScreenState::Playing;
            isPaused = false;
            return true;
        }
        if (hit(75)) { settingsReturnScreen = screenState; screenState = ScreenState::Settings; activeVolumeSlider = -1; return true; }
        if (hit(135)) { SDL_Event quit; SDL_zero(quit); quit.type = SDL_QUIT; SDL_PushEvent(&quit); return true; }
    } else if (screenState == ScreenState::Paused) {
        if (hit(-125)) { screenState = ScreenState::Playing; isPaused = false; return true; }
        if (hit(-65)) {
            const std::uint64_t seed = currentSystem.seed;   // restart the *current* system
            StartNewGame();
            ResetSystemProgress();
            WarpToSystem(seed);
            screenState = ScreenState::Playing;
            return true;
        }
        if (hit(-5)) { routeStatus = SavePersistentProgress() ? "Game saved successfully" : "Could not write save file"; return true; }
        if (hit(55)) { settingsReturnScreen = screenState; screenState = ScreenState::Settings; activeVolumeSlider = -1; return true; }
        if (hit(115)) { screenState = ScreenState::MainMenu; isPaused = true; return true; }
        if (hit(175)) { SDL_Event quit; SDL_zero(quit); quit.type = SDL_QUIT; SDL_PushEvent(&quit); return true; }
    } else if (screenState == ScreenState::Settings) {
        if (hit(125)) {
            screenState = settingsReturnScreen;
            return true;
        }
        const int sliderYMusic = cy - 48;
        const int sliderYSfx = cy + 32;
        if (std::abs(y - sliderYMusic) <= 16 && x >= cx - 130 && x <= cx + 130) {
            activeVolumeSlider = 0;
            musicVolume = VolumeFromMouse(x, width) / 100.0;
            SetAudioVolumes(musicVolume, sfxVolume);
            return true;
        }
        if (std::abs(y - sliderYSfx) <= 16 && x >= cx - 130 && x <= cx + 130) {
            activeVolumeSlider = 1;
            sfxVolume = VolumeFromMouse(x, width) / 100.0;
            SetAudioVolumes(musicVolume, sfxVolume);
            return true;
        }
    }
    return false;
}

void HandleMenuMouseMove(int x, int y, int width) {
    menuMouseX = x;
    menuMouseY = y;
    if (x < 0 || y < 0) return; // Window-leave clears hover without moving sliders.
    if (screenState != ScreenState::Settings || activeVolumeSlider < 0) return;
    const double value = VolumeFromMouse(x, width) / 100.0;
    if (activeVolumeSlider == 0) musicVolume = value;
    else sfxVolume = value;
    SetAudioVolumes(musicVolume, sfxVolume);
}

void EndMenuMouseInteraction() {
    const bool changedVolume = activeVolumeSlider >= 0;
    activeVolumeSlider = -1;
    if (changedVolume) SaveAudioSettings();
}

void CloseMenuScreen() { screenState = settingsReturnScreen; }

void DestroyMenuCaches() {
    DestroyTextCache(systemIdCache);
    DestroyTextCache(systemTagCache);
    DestroyTextCache(starBNameCache);
}




} // namespace solar
