#include "solar_system/solar_system.h"
#include "solar_system/diagnostics.h"
#include "solar_system/mod_assets.h"
#include "solar_system/system_generator.h"
#include "solar_system/mod_manager.h"
#include "solar_system/effects.h"
#include "settings.h"
#include "solar_system/upgrades.h"
#include "solar_system/navigation.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

using namespace solar;

int main(int, char**) {
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        std::cerr << "SDL initialization failed: " << SDL_GetError() << '\n';
        return 1;
    }

    LoadDisplaySettings();
    const PlatformKind platform = DetectPlatform();
    Uint32 windowFlags = SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (fullscreenEnabled) windowFlags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    SDL_Window* window = SDL_CreateWindow("3D Solar System",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1000, 800, windowFlags);
    if (window == nullptr) {
        std::cerr << "Window creation failed: " << SDL_GetError() << '\n';
        SDL_Quit();
        return 1;
    }

    SDL_Renderer* renderer = CreatePlatformRenderer(window, platform);
    if (renderer == nullptr) {
        std::cerr << "Could not create a graphics renderer: " << SDL_GetError() << '\n';
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    // PNG/JPEG mod textures are decoded by stb_image.

    InitializeModManager();
    RenderAssets renderAssets;
    InitializeRenderAssets(renderer, renderAssets);
    double meteorImpactCooldown = 0.0;
    InitializeSystemGenerator(renderAssets);
    InitializeEnemyShips();
    InitializeAudio(); // Optional external files; procedural synth cues fill any missing assets.
    SetAudioVolumes(musicVolume, sfxVolume);
    PlayMusic();
    LoadGame(); // Loads progression only; the player ship always starts at its spawn point.
    showHelp = false;
    showJournal = false;
    screenState = ScreenState::MainMenu;
    isPaused = true;

    SDL_RendererInfo rendererInfo;
    SDL_zero(rendererInfo);
    SDL_GetRendererInfo(renderer, &rendererInfo);
    const std::string rendererName = rendererInfo.name != nullptr
        ? rendererInfo.name : "unknown renderer";
    const std::string windowTitle = std::string("3D Solar System - ") +
        PlatformName(platform) + " / " + rendererName;
    SDL_SetWindowTitle(window, windowTitle.c_str());
    std::cout << "Detected platform: " << PlatformName(platform) << '\n'
              << "Graphics renderer: " << rendererName << '\n';

    if (TTF_Init() != 0) {
        std::cerr << "SDL_ttf initialization failed: " << TTF_GetError() << '\n';
        ShutdownAudio();
        DestroyRenderAssets(renderAssets);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    TTF_Font* font = nullptr;
    if (!OpenSystemFont(&font, platform)) {
        std::cerr << "No supported system font was found. Install DejaVu Sans or "
                     "Liberation Sans on Linux, or use a standard Windows font.\n";
        TTF_Quit();
        ShutdownAudio();
        DestroyRenderAssets(renderAssets);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    TextCache focusCache, controlsCache, pauseCache, shipControlsCache;
    TextCache statusCache, routeCache, scanCache, healthCache, scoreCache;
    TextCache helpCaches[12];
    TextCache planetNameCaches[PLANET_COUNT + 1];
    TextCache moonNameCaches[MOON_COUNT];
    TextCache journalCaches[JOURNAL_CACHE_COUNT];

    InitializeNavigationWorker();
    bool running = true;
    Uint64 previousCounter = SDL_GetPerformanceCounter();
    const double frequency = static_cast<double>(SDL_GetPerformanceFrequency());
    double elapsedSeconds = 0.0;
    double diagnosticsElapsed = 0.0;
    bool cameraRelativeMode = false;
    bool steeringWindowGrab = false;
    bool windowHasFocus = true;
    bool windowMouseGrabbed = false;
    int cursorX = 500;
    int cursorY = 400;
    bool appliedFullscreen = fullscreenEnabled;

    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
                case SDL_QUIT:
                    running = false;
                    break;

                case SDL_TEXTINPUT:
                    if (!HandleAdvancedSettingsTextInput(event.text.text))
                        HandleSystemTextInput(event.text.text);
                    break;

                case SDL_KEYDOWN:
                    if (HandleAdvancedSettingsKeyDown(event.key.keysym.sym)) break;
                    // The System-ID field / overlay gets first refusal on every key.
                    if (HandleSystemKeyDown(event.key.keysym.sym, event.key.keysym.mod,
                                            event.key.repeat != 0)) break;
                    if (event.key.repeat != 0) break;
                    if (IsUpgradeShopOpen()) {
                        if (event.key.keysym.sym == SDLK_ESCAPE ||
                            event.key.keysym.sym == SDLK_u) ToggleUpgradeShop();
                        break;
                    }
                    if (event.key.keysym.sym == SDLK_u &&
                        screenState == ScreenState::Playing && !IsSystemOverlayOpen()) {
                        ToggleUpgradeShop();
                        break;
                    }
                    if (event.key.keysym.sym == SDLK_ESCAPE) {
                        if (cameraRelativeMode) {
                            SDL_SetRelativeMouseMode(SDL_FALSE);
                            cameraRelativeMode = false;
                        }
                        if (steeringWindowGrab) steeringWindowGrab = false;
                        SDL_CaptureMouse(SDL_FALSE);
                        if (screenState == ScreenState::Settings || screenState == ScreenState::AdvancedSettings ||
                            screenState == ScreenState::Mods) {
                            CloseMenuScreen();
                        } else if (screenState == ScreenState::MainMenu) {
                            running = false;
                        } else if (screenState == ScreenState::Paused) {
                            screenState = ScreenState::Playing;
                            isPaused = false;
                        } else if (showHelp || showJournal) {
                            showHelp = false;
                            showJournal = false;
                        } else {
                            screenState = ScreenState::Paused;
                            isPaused = true;
                            isDragging = false;
                            isGuidingShip = false;
                            SDL_CaptureMouse(SDL_FALSE);
                        }
                        break;
                    }
                    if (event.key.keysym.sym == SDLK_g &&
                        screenState != ScreenState::Settings &&
                        screenState != ScreenState::AdvancedSettings &&
                        screenState != ScreenState::Mods) {
                        ToggleSystemOverlay();
                        if (cameraRelativeMode) {
                            SDL_SetRelativeMouseMode(SDL_FALSE);
                            cameraRelativeMode = false;
                        }
                        if (steeringWindowGrab) steeringWindowGrab = false;
                        SDL_CaptureMouse(SDL_FALSE);
                        isDragging = false;
                        isGuidingShip = false;
                        break;
                    }
                    if (screenState != ScreenState::Playing) break;

                    if (event.key.keysym.sym == SDLK_SPACE) {
                        LaunchGuidedMissile();
                    } else if (event.key.keysym.sym == SDLK_c) {
                        cameraPitch = advancedSettings.cameraPitchDefault;
                        cameraShipYawOffset = 0.0;
                        cameraYaw = cameraFollowShip ? (-PI * 0.5 - shipHeading) : 0.5;
                        routeStatus = "Camera view recentered";
                    } else if (event.key.keysym.sym == SDLK_b) {
                        ActivateShipBoost();
                    } else if (event.key.keysym.sym == SDLK_f) {
                        FirePlayerWeapon();
                    } else if (event.key.keysym.sym == SDLK_t) {
                        if (routePathfindingActive) {
                            CancelNavigationPathfinding();
                            shipTarget = shipPosition;
                            routeStatus = "Route calculation cancelled by orbital fast-forward";
                        }
                        fastForwardOrbits = !fastForwardOrbits;
                        if (fastForwardOrbits) {
                            shipTurnRate = 0.0;
                            shipVelocity = {0.0, 0.0};
                            routeStatus = "Orbital fast-forward engaged: 5.0x";
                        } else {
                            routeStatus = "Flight mode restored: 1.0x";
                        }
                    } else if (event.key.keysym.sym == SDLK_o) {
                        orbitMotionEnabled = !orbitMotionEnabled;
                    } else if (event.key.keysym.sym == SDLK_p) {
                        RequestAutopilot();
                    } else if (event.key.keysym.sym == SDLK_r) {
                        ToggleActiveRadar((event.key.keysym.mod & KMOD_SHIFT) != 0);
                    } else if (event.key.keysym.sym == SDLK_x) {
                        RepairShip();
                    } else if (event.key.keysym.sym == SDLK_h) {
                        showHelp = !showHelp;
                        if (showHelp) showJournal = false;
                    } else if (event.key.keysym.sym == SDLK_j) {
                        showJournal = !showJournal;
                        if (showJournal) showHelp = false;
                    } else if (event.key.keysym.sym == SDLK_g) {
                        ToggleSystemOverlay();
                    }

                    break;

                case SDL_MOUSEWHEEL: {
                    int wheelY = event.wheel.y;
                    if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) wheelY = -wheelY;
                    if (IsUpgradeShopOpen()) {
                        HandleUpgradeShopWheel(wheelY);
                        break;
                    }
                    if (IsSystemOverlayOpen()) {
                        HandleGalaxyWheel(wheelY);
                        break;
                    }
                    if (screenState != ScreenState::Playing) break;
                    if (wheelY > 0) targetZoom *= std::pow(1.15, wheelY);
                    else if (wheelY < 0) targetZoom /= std::pow(1.15, -wheelY);
                    targetZoom = std::max(0.22, std::min(6.0, targetZoom));
                    break;
                }

                case SDL_MOUSEBUTTONDOWN:
                    if (IsUpgradeShopOpen()) {
                        if (event.button.button == SDL_BUTTON_LEFT) {
                            Point shopMouse;
                            ConvertWindowToRenderCoordinates(window, renderer,
                                event.button.x, event.button.y, shopMouse.x, shopMouse.y);
                            int shopW = 1, shopH = 1;
                            SDL_GetRendererOutputSize(renderer, &shopW, &shopH);
                            HandleUpgradeShopClick(shopMouse.x, shopMouse.y, shopW, shopH);
                        }
                        break;
                    }
                    if (IsSystemOverlayOpen()) {
                        if (event.button.button == SDL_BUTTON_LEFT) {
                            Point overlayMouse;
                            ConvertWindowToRenderCoordinates(window, renderer,
                                event.button.x, event.button.y, overlayMouse.x, overlayMouse.y);
                            int overlayW = 1, overlayH = 1;
                            SDL_GetRendererOutputSize(renderer, &overlayW, &overlayH);
                            BeginGalaxyPointer(overlayMouse.x, overlayMouse.y, overlayW, overlayH);
                            if (advancedSettings.customCursorConfined) SDL_CaptureMouse(SDL_TRUE);
                        }
                        break;
                    }
                    if (event.button.button == SDL_BUTTON_MIDDLE &&
                        screenState == ScreenState::Playing) {
                        Point mouse;
                        ConvertWindowToRenderCoordinates(window, renderer,
                            event.button.x, event.button.y, mouse.x, mouse.y);
                        if (!radarActive) ToggleActiveRadar();
                        LockRadarTargetAtCursor(mouse.x, mouse.y);
                        break;
                    }
                    if (event.button.button == SDL_BUTTON_LEFT) {
                        Point mouse;
                        ConvertWindowToRenderCoordinates(window, renderer,
                            event.button.x, event.button.y, mouse.x, mouse.y);
                        int renderW = 1, renderH = 1;
                        SDL_GetRendererOutputSize(renderer, &renderW, &renderH);
                        if (screenState != ScreenState::Playing) {
                            HandleMenuClick(mouse.x, mouse.y, renderW, renderH);
                        } else {
                            if (showHelp && HandleHelpOverlayClick(mouse.x, mouse.y,
                                                                  renderW, renderH)) break;
                            isDragging = true;
                            didDrag = false;
                            mouseDownPos = mouse;
                            lastMousePos = mouseDownPos;
                            cameraRelativeMode = false;
                            if (advancedSettings.customCursorConfined) SDL_CaptureMouse(SDL_TRUE);
                        }
                    } else if (event.button.button == SDL_BUTTON_RIGHT &&
                               screenState == ScreenState::Playing) {
                        CancelNavigationPathfinding();
                        SelectEnemyTarget(-1); // Manual flight releases any combat lock.
                        focusedPlanet = -2; // Manual flight keeps the camera focused on the ship.
                        targetZoom = std::max(targetZoom, 2.8);
                        focusOffsetX = shipPosition.x;
                        focusOffsetY = 0.0;
                        focusOffsetZ = shipPosition.z;
                        isGuidingShip = true;
                        fastForwardOrbits = false;
                        cameraFollowShip = true;
                        cameraShipYawOffset = 0.0;
                        cameraYaw = -PI * 0.5 - shipHeading;
                        autopilotEnabled = false;
                        orbitingDestination = false;
                        routeWaypoints.clear();
                        selectedDestinationIndex = -2;
                        routePlanetIndex = -2;
                        Point mouseScreen;
                        ConvertWindowToRenderCoordinates(window, renderer,
                            event.button.x, event.button.y, mouseScreen.x, mouseScreen.y);
                        int renderW = 1, renderH = 1;
                        SDL_GetRendererOutputSize(renderer, &renderW, &renderH);
                        lastMousePos = mouseScreen;
                        shipTarget = ScreenToWorldPlane(mouseScreen.x, mouseScreen.y,
                                                        renderW, renderH, currentZoom);
                        routeStatus = "Manual flight engaged: right-drag to steer";
                        if (advancedSettings.customCursorConfined) {
                            SDL_SetWindowMouseGrab(window, SDL_TRUE);
                            SDL_SetWindowGrab(window, SDL_TRUE);
                            steeringWindowGrab = true;
                            SDL_CaptureMouse(SDL_TRUE);
                        }
                    }
                    break;

                case SDL_MOUSEMOTION:
                    {
                        int renderX = event.motion.x;
                        int renderY = event.motion.y;
                        ConvertWindowToRenderCoordinates(window, renderer,
                            event.motion.x, event.motion.y, renderX, renderY);
                        int renderW = 1, renderH = 1;
                        SDL_GetRendererOutputSize(renderer, &renderW, &renderH);
                        HandleMenuMouseMove(renderX, renderY, renderW);
                        if (IsSystemOverlayOpen()) {
                            MoveGalaxyPointer(renderX, renderY);
                            break;
                        }
                    }
                    if (screenState != ScreenState::Playing) break;
                    if ((cameraRelativeMode || isDragging) && !isGuidingShip) {
                        int dx = event.motion.xrel;
                        int dy = event.motion.yrel;
                        if (!cameraRelativeMode) {
                            Point mouse;
                            ConvertWindowToRenderCoordinates(window, renderer,
                                event.motion.x, event.motion.y, mouse.x, mouse.y);
                            dx = mouse.x - lastMousePos.x;
                            dy = mouse.y - lastMousePos.y;
                            if (std::abs(mouse.x - mouseDownPos.x) > 4 ||
                                std::abs(mouse.y - mouseDownPos.y) > 4) didDrag = true;
                            lastMousePos = mouse;
                        } else if (isDragging &&
                                   (std::abs(dx) > 0 || std::abs(dy) > 0)) {
                            didDrag = true;
                        }
                        cameraYaw -= dx * 0.003;
                        cameraPitch -= dy * 0.003;
                        cameraYaw = std::fmod(cameraYaw, 2.0 * PI);
                        cameraPitch = std::max(-1.30, std::min(1.30, cameraPitch));
                    }
                    if (isGuidingShip) {
                        Point mouseScreen;
                        int renderW = 1, renderH = 1;
                        SDL_GetRendererOutputSize(renderer, &renderW, &renderH);
                        if (cameraRelativeMode) {
                            lastMousePos.x = std::max(0, std::min(renderW - 1,
                                lastMousePos.x + event.motion.xrel));
                            lastMousePos.y = std::max(0, std::min(renderH - 1,
                                lastMousePos.y + event.motion.yrel));
                            mouseScreen = lastMousePos;
                        } else {
                            ConvertWindowToRenderCoordinates(window, renderer,
                                event.motion.x, event.motion.y, mouseScreen.x, mouseScreen.y);
                        }
                        shipTarget = ScreenToWorldPlane(mouseScreen.x, mouseScreen.y,
                                                        renderW, renderH, currentZoom);
                    }
                    break;

                case SDL_MOUSEBUTTONUP:
                    if (event.button.button == SDL_BUTTON_LEFT && IsSystemOverlayOpen()) {
                        Point overlayMouse;
                        ConvertWindowToRenderCoordinates(window, renderer,
                            event.button.x, event.button.y, overlayMouse.x, overlayMouse.y);
                        int overlayW = 1, overlayH = 1;
                        SDL_GetRendererOutputSize(renderer, &overlayW, &overlayH);
                        EndGalaxyPointer(overlayMouse.x, overlayMouse.y, overlayW, overlayH);
                        SDL_CaptureMouse(SDL_FALSE);
                        break;
                    }
                    if (event.button.button == SDL_BUTTON_LEFT) {
                        EndMenuMouseInteraction();
                        if (isDragging) {
                            isDragging = false;
                            if (cameraRelativeMode) {
                                SDL_SetRelativeMouseMode(SDL_FALSE);
                                cameraRelativeMode = false;
                            }
                            if (!isGuidingShip) SDL_CaptureMouse(SDL_FALSE);
                            if (!didDrag && screenState == ScreenState::Playing) {
                                // Relative mode recentres the cursor; a click is
                                // resolved at the saved mouse-down coordinates.
                                const int clickX = mouseDownPos.x;
                                const int clickY = mouseDownPos.y;
                                int renderW = 1, renderH = 1;
                                SDL_GetRendererOutputSize(renderer, &renderW, &renderH);
                                if (!HandleUpgradeHudClick(clickX, clickY, renderW, renderH) &&
                                    !HandleGalaxyHudClick(clickX, clickY, renderW, renderH))
                                    HandleClick(clickX, clickY, renderW, renderH);
                            }
                        } else if (cameraRelativeMode) {
                            SDL_SetRelativeMouseMode(SDL_FALSE);
                            cameraRelativeMode = false;
                        }
                    } else if (event.button.button == SDL_BUTTON_RIGHT) {
                        if (isGuidingShip) isGuidingShip = false;
                        if (steeringWindowGrab) steeringWindowGrab = false;
                        if (!isDragging) SDL_CaptureMouse(SDL_FALSE);
                    }
                    break;

                case SDL_WINDOWEVENT:
                    if (event.window.event == SDL_WINDOWEVENT_CLOSE) running = false;
                    if (event.window.event == SDL_WINDOWEVENT_LEAVE) {
                        HandleMenuMouseMove(-1, -1, 1);
                    }
                    if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                        windowHasFocus = false;
                        isDragging = false;
                        isGuidingShip = false;
                        if (cameraRelativeMode) {
                            SDL_SetRelativeMouseMode(SDL_FALSE);
                            cameraRelativeMode = false;
                        }
                        if (steeringWindowGrab) steeringWindowGrab = false;
                        SDL_CaptureMouse(SDL_FALSE);
                        SDL_SetWindowMouseGrab(window, SDL_FALSE);
                        SDL_SetWindowGrab(window, SDL_FALSE);
                        windowMouseGrabbed = false;
                    }
                    if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED)
                        windowHasFocus = true;
                    break;

                default:
                    break;
            }
        }

        if (appliedFullscreen != fullscreenEnabled) {
            const Uint32 mode = fullscreenEnabled ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0;
            if (SDL_SetWindowFullscreen(window, mode) == 0) {
                appliedFullscreen = fullscreenEnabled;
            } else {
                fullscreenEnabled = appliedFullscreen;
                SaveDisplaySettings();
            }
        }

        // Keep normal absolute coordinates and confine the pointer to the
        // window in every gameplay state, including open HUD/modal overlays.
        const bool activeGameplay = windowHasFocus && screenState == ScreenState::Playing &&
                                    advancedSettings.customCursorConfined;
        if (activeGameplay != windowMouseGrabbed) {
            SDL_SetWindowMouseGrab(window, activeGameplay ? SDL_TRUE : SDL_FALSE);
            SDL_SetWindowGrab(window, activeGameplay ? SDL_TRUE : SDL_FALSE);
            windowMouseGrabbed = activeGameplay;
        }
        if (cameraRelativeMode) {
            SDL_SetRelativeMouseMode(SDL_FALSE);
            cameraRelativeMode = false;
        }
        SDL_ShowCursor(activeGameplay ? SDL_DISABLE : SDL_ENABLE);
        if (activeGameplay) {
            int mouseWindowX=0, mouseWindowY=0;
            SDL_GetMouseState(&mouseWindowX,&mouseWindowY);
            ConvertWindowToRenderCoordinates(window,renderer,
                mouseWindowX,mouseWindowY,cursorX,cursorY);
            int cursorWidth=1,cursorHeight=1;
            SDL_GetRendererOutputSize(renderer,&cursorWidth,&cursorHeight);
            cursorX=std::max(0,std::min(cursorWidth-1,cursorX));
            cursorY=std::max(0,std::min(cursorHeight-1,cursorY));
        }

        const Uint64 currentCounter = SDL_GetPerformanceCounter();
        double deltaSeconds = static_cast<double>(currentCounter - previousCounter) / frequency;
        previousCounter = currentCounter;
        deltaSeconds = std::max(0.0, std::min(0.1, deltaSeconds));
        elapsedSeconds += deltaSeconds;
        UpdateGalaxyTransition(deltaSeconds);
        if (ConsumeModAssetsReloadRequest()) {
            DestroyRenderAssets(renderAssets);
            InitializeRenderAssets(renderer, renderAssets);
            ReloadAudioAssets();
        }

        const bool gameRunning = screenState == ScreenState::Playing && !isPaused;
        if (hasActiveSession) {
            diagnosticsElapsed += deltaSeconds;
            if (diagnosticsElapsed >= 30.0) {
                diagnosticsElapsed = 0.0;
                std::string diagnosticReport;
                const bool healthy = RunRuntimeDiagnostics(diagnosticReport);
                const bool saved = SavePersistentProgress();
                routeStatus = diagnosticReport + (saved ? " | autosaved" : " | autosave failed");
                if (!healthy) std::cerr << diagnosticReport << '\n';
            }
        }
        // Orbital mechanics have their own clock. Ship systems always use
        // real deltaSeconds, except that 5x orbit mode intentionally holds
        // the player ship at its current world position.
        const double orbitalDelta = deltaSeconds * ORBIT_BASE_TIME_SCALE *
            (fastForwardOrbits ? 5.0 : 1.0);
        const double flightDelta = fastForwardOrbits ? 0.0 : deltaSeconds;
        if (gameRunning) {
            sunRotationAngle = std::fmod(sunRotationAngle + 0.035 * orbitalDelta, 2.0 * PI);
            meteorImpactCooldown =
                std::max(0.0, meteorImpactCooldown - deltaSeconds);
            for (Meteor& meteor : renderAssets.meteors) {
                meteor.angle += meteor.orbitSpeed * orbitalDelta;
                meteor.spin += (0.05 + meteor.orbitSpeed) * orbitalDelta;
                if (fastForwardOrbits) continue;
                if (shipHealth <= 0 || meteorImpactCooldown > 0.0) continue;

                const double meteorX = meteor.radius * std::cos(meteor.angle);
                const double meteorZ = meteor.radius * std::sin(meteor.angle);
                const double dx = shipPosition.x - meteorX;
                const double dy = 0.4 - meteor.height;
                const double dz = shipPosition.z - meteorZ;
                const double hitRadius = meteor.size + SHIP_HALF_LENGTH;
                if (dx * dx + dy * dy + dz * dz <= hitRadius * hitRadius) {
                    const int hullDamage = ApplyShipDamage(1);
                    if (advancedSettings.sandboxGodMode)
                        routeStatus = "SANDBOX GOD MODE: meteor impact ignored";
                    else if (hullDamage == 0)
                        routeStatus = "Deflector shield absorbed meteor impact";
                    else
                        routeStatus = shipHealth > 0
                            ? "Meteor strike! Hull integrity reduced"
                            : "Meteor strike destroyed the ship - press X";
                    SpawnCollisionBurst(shipPosition.x, shipPosition.z);
                    PlaySound(SoundEffect::Impact);
                    meteorImpactCooldown = 2.0;
                    if (shipHealth <= 0) {
                        autopilotEnabled = false;
                        orbitingDestination = false;
                    }
                }
            }
            for (int i = 0; i < activePlanetCount; ++i) {
                if (orbitMotionEnabled) {
                    planets[i].angle = std::fmod(planets[i].angle + planets[i].speed * orbitalDelta * 60.0, 2.0 * PI);
                }
                planets[i].rotationAngle = std::fmod(planets[i].rotationAngle +
                    planets[i].rotationSpeed * orbitalDelta * 60.0, 2.0 * PI);
            }
            for (int i = 0; i < activeMoonCount; ++i) {
                if (orbitMotionEnabled) moons[i].angle = std::fmod(
                    moons[i].angle + moons[i].speed * orbitalDelta * 60.0, 2.0 * PI);
                moons[i].rotationAngle = std::fmod(moons[i].rotationAngle +
                    moons[i].rotationSpeed * orbitalDelta * 60.0, 2.0 * PI);
            }

            UpdateSystemStars(orbitMotionEnabled ? orbitalDelta : 0.0);
            UpdateEnemyShips(deltaSeconds, deltaSeconds);
            UpdateAutomaticEnemyLock();
            if (!fastForwardOrbits) UpdateEnemyAim(deltaSeconds);
            UpdateProjectiles(deltaSeconds, deltaSeconds);
            weaponCooldown = std::max(0.0, weaponCooldown - deltaSeconds);
            const Uint8* keyboardState = SDL_GetKeyboardState(nullptr);
            if (keyboardState != nullptr && keyboardState[SDL_SCANCODE_F])
                FirePlayerWeapon();
            UpdateShipBoost(deltaSeconds);
            UpdateUpgradeSystems(deltaSeconds);
            UpdateNavigationPathfinding(deltaSeconds);
            shipCruiseSpeed = std::max(1.0, SHIP_MOVE_SPEED * engineSpeedMultiplier *
                advancedSettings.shipThrustSpeedMultiplier);
            UpdateActiveRadar(deltaSeconds);
            UpdateRadarMissilePreview(deltaSeconds);
            UpdateGuidedMissiles(deltaSeconds);
            if (!fastForwardOrbits && shipHealth > 0 && autopilotEnabled)
                UpdateAutopilotTarget(deltaSeconds);

            if (!fastForwardOrbits && shipHealth > 0) {
                if (orbitingDestination) UpdateShipOrbit(flightDelta);
                const double dx = shipTarget.x - shipPosition.x;
                const double dz = shipTarget.z - shipPosition.z;
                const double distance = std::sqrt(dx * dx + dz * dz);
                const double boostMultiplier = shipBoostTime > 0.0
                    ? SHIP_BOOST_MULTIPLIER * ionBoostMultiplier : 1.0;
                const double warpMultiplier = warpCellTime > 0.0 ? 2.5 : 1.0;
                const double autopilotSpeedScale = autopilotEnabled ? autopilotThrottle : 1.0;
                const double maxStep = shipCruiseSpeed * warpMultiplier *
                                       flightDelta * boostMultiplier * autopilotSpeedScale;
                if (!orbitingDestination && distance > 0.001) {
                    const double desiredHeading = std::atan2(dz, dx);
                    double headingError = std::atan2(
                        std::sin(desiredHeading - shipHeading),
                        std::cos(desiredHeading - shipHeading));
                    // Exactly-behind targets have two equally short turn directions.
                    // Keep the choice stable instead of letting floating-point noise
                    // alternate the sign at +PI/-PI.
                    if (std::abs(std::abs(headingError) - PI) < 1e-9)
                        headingError = shipTurnRate < 0.0 ? -PI : PI;

                    const double turnMultiplier = advancedSettings.shipTurnRateMultiplier *
                                                  shipTurnUpgradeMultiplier;
                    const double maxTurnRate = SHIP_MAX_TURN_RATE * turnMultiplier;
                    const double absHeadingError = std::abs(headingError);
                    const double desiredTurnRate = std::copysign(
                        std::min(maxTurnRate, absHeadingError * 12.0 * turnMultiplier),
                        headingError);
                    const double sharpTurnThreshold = PI / 3.0;

                    // Ship handling uses real time, not the orbital clock.
                    // A 5x setting therefore supplies a 32.5 rad/s cap and a
                    // 90-degree turn in under 50 ms without angular acceleration lag.
                    shipTurnRate = desiredTurnRate;
                    double turnStep = shipTurnRate * flightDelta;
                    const bool reachesTargetHeading = std::abs(turnStep) > absHeadingError;
                    if (reachesTargetHeading) turnStep = headingError;
                    shipHeading = std::atan2(
                        std::sin(shipHeading + turnStep),
                        std::cos(shipHeading + turnStep));
                    shipTurnRate = reachesTargetHeading ? 0.0 :
                        (flightDelta > 1e-9 ? turnStep / flightDelta : 0.0);

                    // Keep a quarter-thrust arc while the nose swings through a
                    // wide correction; never let cos(angleError) zero the engine
                    // for targets at 90-180 degrees.
                    const double alignment = absHeadingError > sharpTurnThreshold
                        ? 0.48 : std::max(0.48, std::cos(headingError));
                    const double step = std::min(distance, maxStep * alignment);
                    const double moveX = std::cos(shipHeading) * step;
                    const double moveZ = std::sin(shipHeading) * step;
                    shipVelocity = flightDelta > 1e-9
                        ? WorldPoint{moveX / flightDelta, moveZ / flightDelta}
                        : WorldPoint{0.0, 0.0};
                    const int substeps = std::max(1, static_cast<int>(std::ceil(step / 3.5)));
                    const double subX = moveX / substeps;
                    const double subZ = moveZ / substeps;
                    const int healthBeforeMove = shipHealth;
                    for (int sub = 0; sub < substeps; ++sub) {
                        shipPosition.x += subX;
                        shipPosition.z += subZ;
                        CheckWorldCollisions();
                        if (shipHealth < healthBeforeMove || shipHealth <= 0) break;
                    }
                    if (shipHealth <= 0) shipTurnRate = 0.0;
                    // WorldPoint stores X/Z only: ship flight has no vertical axis.
                } else if (!orbitingDestination) {
                    shipTurnRate *= std::exp(-SHIP_TURN_DAMPING * flightDelta);
                    shipVelocity = {0.0, 0.0};
                }
            } else {
                shipVelocity = {0.0, 0.0};
                shipTurnRate = 0.0;
            }
            if (scanningMoonIndex >= 0) UpdateMoonScan(deltaSeconds);

            if (shipTrail.empty()) shipTrail.push_back({shipPosition.x, shipPosition.z, 0.8, 0.8});
            else {
                const double tx = shipPosition.x - shipTrail.back().x;
                const double tz = shipPosition.z - shipTrail.back().z;
                // Slow-motion orbital steps can be only a few tenths of a
                // world unit per frame. Sample densely enough to keep the
                // curved orbit trail continuous instead of dotted.
                if (tx * tx + tz * tz >= 0.12)
                    shipTrail.push_back({shipPosition.x, shipPosition.z, 60.0, 60.0});
            }
            for (TrailPoint& point : shipTrail) point.life -= deltaSeconds;
            while (!shipTrail.empty() && shipTrail.front().life <= 0.0) shipTrail.pop_front();
            while (shipTrail.size() > 900) shipTrail.pop_front();
            for (Particle& particle : collisionParticles) {
                particle.life -= deltaSeconds;
                particle.x += particle.vx * deltaSeconds;
                particle.z += particle.vz * deltaSeconds;
                particle.vx *= std::exp(-1.35 * deltaSeconds);
                particle.vz *= std::exp(-1.35 * deltaSeconds);
            }
            collisionParticles.erase(std::remove_if(collisionParticles.begin(), collisionParticles.end(),
                [](const Particle& particle) { return particle.life <= 0.0; }), collisionParticles.end());
            for (ArrivalEffect& effect : arrivalEffects) effect.life -= deltaSeconds;
            arrivalEffects.erase(std::remove_if(arrivalEffects.begin(), arrivalEffects.end(),
                [](const ArrivalEffect& effect) { return effect.life <= 0.0; }), arrivalEffects.end());
        }

        const double zoomEase = 1.0 - std::exp(-8.0 * deltaSeconds);
        currentZoom += (targetZoom - currentZoom) * zoomEase;
        if (gameRunning) {
            const double manualDx = shipTarget.x - shipPosition.x;
            const double manualDz = shipTarget.z - shipPosition.z;
            // A manually steered ship keeps travelling toward its last target
            // after the right mouse button is released, so follow is based on
            // residual movement rather than the button state.
            const bool manualTravel = !fastForwardOrbits && !orbitingDestination &&
                (manualDx * manualDx + manualDz * manualDz > 4.0);
            const bool autopilotTravel = !fastForwardOrbits && autopilotEnabled &&
                !orbitingDestination && shipHealth > 0;
            const bool shouldFollowShip = !orbitingDestination && shipHealth > 0 &&
                (manualTravel || autopilotTravel);

            if (shouldFollowShip && !cameraFollowShip) {
                // Enter travel mode from a clean rear chase-camera alignment.
                // Keep the camera aligned behind the ship throughout travel.
                cameraShipYawOffset = 0.0;
            }
            cameraFollowShip = shouldFollowShip;

            // Manual-flight sentinel (-2) keeps the idle camera on the ship.
            // Explicit Sun (-1) and empty-space Solar View still target origin.
            double targetX = shipPosition.x, targetY = 0.0, targetZ = shipPosition.z;
            if (cameraFollowShip) {
                targetX = shipPosition.x;
                targetZ = shipPosition.z;
                const double desiredYaw = -PI * 0.5 - shipHeading;
                cameraYaw = std::fmod(desiredYaw + 2.0 * PI, 2.0 * PI);
                if (!isDragging)
                    cameraPitch += (advancedSettings.cameraPitchDefault - cameraPitch) *
                                   std::min(1.0, deltaSeconds * 1.8);
            } else if (orbitingDestination && routePlanetIndex >= -1) {
                const WorldPoint body = DestinationOrbitCenter(routePlanetIndex);
                targetX = body.x;
                targetZ = body.z;
            } else if (selectedDestinationIndex == -1 ||
                       (focusedPlanet == -1 && selectedDestinationIndex == -2)) {
                targetX = 0.0;
                targetZ = 0.0;
            } else if (selectedDestinationIndex != -2) {
                const WorldPoint body = DestinationOrbitCenter(selectedDestinationIndex);
                targetX = body.x;
                targetZ = body.z;
            } else if (focusedPlanet >= 0 && focusedPlanet < activePlanetCount) {
                const WorldPoint body = PlanetWorldPosition(focusedPlanet);
                targetX = body.x;
                targetZ = body.z;
            }

            // Match the previous 60 Hz feel while keeping camera follow stable
            // across high-refresh and low-refresh displays.
            const double followEase = 1.0 - std::exp(
                -(cameraFollowShip ? 16.2 : 9.75) * deltaSeconds);
            focusOffsetX += (targetX - focusOffsetX) * followEase;
            focusOffsetY += (targetY - focusOffsetY) * followEase;
            focusOffsetZ += (targetZ - focusOffsetZ) * followEase;
        }

        int width = 0, height = 0;
        SDL_GetRendererOutputSize(renderer, &width, &height);
        if (width > 0 && height > 0) {
            UpdatePlanetScreenPositions(width, height);
            if (gameRunning && !fastForwardOrbits) CheckWorldCollisions();
            RenderScene(renderer, font, focusCache, controlsCache, pauseCache,
                shipControlsCache, statusCache, routeCache, scanCache, healthCache, scoreCache,
                helpCaches, planetNameCaches, moonNameCaches, journalCaches,
                renderAssets, shipTrail, width, height, elapsedSeconds);
            DrawGameMenu(renderer, font, width, height);
            DrawSystemOverlay(renderer, font, width, height);
            DrawUpgradeShop(renderer, font, width, height);
            if (screenState == ScreenState::Playing && windowHasFocus &&
                advancedSettings.customCursorConfined)
                DrawInGameCursor(renderer, cursorX, cursorY);
            SDL_RenderPresent(renderer);
        }
    }

    SDL_SetRelativeMouseMode(SDL_FALSE);
    SDL_SetWindowMouseGrab(window, SDL_FALSE);
    SDL_SetWindowGrab(window, SDL_FALSE);
    SDL_ShowCursor(SDL_ENABLE);
    if (steeringWindowGrab) SDL_SetWindowGrab(window, SDL_FALSE);
    SDL_CaptureMouse(SDL_FALSE);
    ShutdownNavigationWorker();
    if (hasActiveSession) SavePersistentProgress();
    DestroyTextCache(focusCache); DestroyTextCache(controlsCache);
    DestroyTextCache(pauseCache); DestroyTextCache(shipControlsCache);
    DestroyTextCache(statusCache); DestroyTextCache(routeCache); DestroyTextCache(scanCache);
    DestroyTextCache(healthCache); DestroyTextCache(scoreCache);
    for (int i = 0; i < 12; ++i) DestroyTextCache(helpCaches[i]);
    for (int i = 0; i < PLANET_COUNT + 1; ++i) DestroyTextCache(planetNameCaches[i]);
    for (int i = 0; i < MOON_COUNT; ++i) DestroyTextCache(moonNameCaches[i]);
    for (int i = 0; i < JOURNAL_CACHE_COUNT; ++i) DestroyTextCache(journalCaches[i]);
    DestroyMenuCaches();
    TTF_CloseFont(font);
    TTF_Quit();
    ShutdownAudio();
    DestroyRenderAssets(renderAssets);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
