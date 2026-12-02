#ifndef SOLAR_SYSTEM_UI_H
#define SOLAR_SYSTEM_UI_H
#include "state.h"
#include "render.h"
#include "navigation.h"
namespace solar {
void DrawTextCached(SDL_Renderer* renderer, TTF_Font* font, TextCache& cache,
                    const std::string& value, SDL_Color color,
                    int x, int y, bool alignRight = false);
void DrawBodyName(SDL_Renderer* renderer, TTF_Font* font, TextCache& cache,
                  const std::string& name, int x, int y);
void DestroyTextCache(TextCache& cache);
void ConvertWindowToRenderCoordinates(SDL_Window* window, SDL_Renderer* renderer,
                                      int windowX, int windowY, int& renderX, int& renderY);
void UpdatePlanetScreenPositions(int width, int height);
void HandleClick(int clickX, int clickY, int renderWidth, int renderHeight);
void RenderScene(SDL_Renderer* renderer, TTF_Font* font,
                 TextCache& focusCache, TextCache& controlsCache,
                 TextCache& pauseCache, TextCache& shipControlsCache,
                 TextCache& statusCache, TextCache& routeCache, TextCache& scanCache,
                 TextCache& healthCache, TextCache& scoreCache,
                 TextCache helpCaches[12], TextCache planetNameCaches[PLANET_COUNT + 1],
                 TextCache moonNameCaches[MOON_COUNT], TextCache journalCaches[JOURNAL_CACHE_COUNT],
                 const RenderAssets& assets, const std::deque<TrailPoint>& trail,
                 int width, int height, double elapsedSeconds);
void DrawGameMenu(SDL_Renderer* renderer, TTF_Font* font, int width, int height);
bool HandleMenuClick(int x, int y, int width, int height);
bool HandleHelpOverlayClick(int x, int y, int width, int height);
bool HandleAdvancedSettingsKeyDown(SDL_Keycode key);
bool HandleAdvancedSettingsTextInput(const char* utf8Text);
void HandleMenuMouseMove(int x, int y, int width);
void EndMenuMouseInteraction();
void CloseMenuScreen();
void DestroyMenuCaches();
// System selector (main-menu field + in-game G overlay)
void ToggleSystemOverlay();
void UpdateGalaxyTransition(double deltaSeconds);
void BeginGalaxyPointer(int x, int y, int width, int height);
void MoveGalaxyPointer(int x, int y);
void EndGalaxyPointer(int x, int y, int width, int height);
void HandleGalaxyWheel(int wheelY);
bool IsSystemOverlayOpen();
bool SystemInputCapturesKeyboard();
bool HandleSystemKeyDown(SDL_Keycode key, Uint16 mod, bool isRepeat); // true = consumed
void HandleSystemTextInput(const char* utf8Text);
void DrawSystemOverlay(SDL_Renderer* renderer, TTF_Font* font, int width, int height);
bool HandleSystemOverlayClick(int x, int y, int width, int height);
bool HandleGalaxyHudClick(int x, int y, int width, int height);
void ToggleUpgradeShop();
bool IsUpgradeShopOpen();
void DrawUpgradeShop(SDL_Renderer* renderer, TTF_Font* font, int width, int height);
void DrawInGameCursor(SDL_Renderer* renderer, int cursorX, int cursorY);
bool HandleUpgradeShopClick(int x, int y, int width, int height);
void HandleUpgradeShopWheel(int wheelY);
bool HandleUpgradeHudClick(int x, int y, int width, int height);
}
#endif
