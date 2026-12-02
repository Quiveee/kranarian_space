#ifndef SOLAR_SYSTEM_RENDER_H
#define SOLAR_SYSTEM_RENDER_H
#include "state.h"
#include "world.h"
namespace solar {
void SetDrawColor(SDL_Renderer* renderer, SDL_Color color);
void DrawFilledCircle(SDL_Renderer* renderer, int centerX, int centerY, int radius, SDL_Color color);
void DrawCircleOutline(SDL_Renderer* renderer, int centerX, int centerY,
                       int radius, SDL_Color color, int segments = 72);
double Clamp01(double value);
void DrawTexturedSphere(SDL_Renderer* renderer, SDL_Texture* texture,
                        const WorldPoint3& center, double radius, double rotationAngle,
                        double lightX, double lightY, double lightZ,
                        bool isSun, int width, int height, const ObjModel* model = nullptr,
                        Uint8 alpha = 255);
void InitializeRenderAssets(SDL_Renderer* renderer, RenderAssets& assets);
void DestroyRenderAssets(RenderAssets& assets);
void DrawTextureCentered(SDL_Renderer* renderer, SDL_Texture* texture,
                         int centerX, int centerY, int radius, double angleDegrees = 0.0);
void DrawStarfield(SDL_Renderer* renderer, const std::vector<Star>& stars,
                   int width, int height, double elapsedSeconds);
void DrawFilledPolygon(SDL_Renderer* renderer, const Point* points, int count, SDL_Color color);
void DrawFilledQuad(SDL_Renderer* renderer, const Point corners[4], SDL_Color color);
Point WorldToScreenPoint(const WorldPoint& world, int width, int height);
Point World3ToScreenPoint(const WorldPoint3& world, int width, int height);
void DrawShipTrail(SDL_Renderer* renderer, const std::deque<TrailPoint>& trail, int width, int height);
void DrawWorldRoute(SDL_Renderer* renderer, const std::vector<WorldPoint>& route, int width, int height);
void DrawShipSolarOrbitGuide(SDL_Renderer* renderer, int width, int height);
WorldPoint3 ShipLocalToWorld3D(double localX, double verticalY, double localLong, double heading);
void DrawObjModel(SDL_Renderer* renderer, const ObjModel& model, SDL_Texture* texture,
                  const WorldPoint3& center, double uniformScale, double rotationY,
                  double heading, bool shipCoordinateSpace, double lightX,
                  double lightY, double lightZ, bool emissive, int width, int height,
                  Uint8 alpha = 255);
Uint8 MoonRenderAlpha(int moonIndex);
void DrawSpaceship(SDL_Renderer* renderer, SDL_Texture* glowTexture,
                   const ObjModel& model, SDL_Texture* shipTexture,
                   int width, int height, double heading, double elapsedSeconds);
WorldPoint3 MeteorWorldPosition(const Meteor& meteor);
void DrawMeteor(SDL_Renderer* renderer, const Meteor& meteor, int width, int height);
void DrawSaturnRings(SDL_Renderer* renderer, int width, int height);
void DrawSaturnRingSegment(SDL_Renderer* renderer, int segment, int band, int width, int height);
void DrawEnemyShip(SDL_Renderer* renderer, const EnemyShip& enemy,
                   const ObjModel& model, SDL_Texture* texture, int width, int height);
void DrawLaserProjectiles(SDL_Renderer* renderer,
                          const std::vector<Projectile>& playerProjectiles,
                          const std::vector<Projectile>& enemyProjectiles,
                          int width, int height);
void DrawGuidedMissiles(SDL_Renderer* renderer,
                        const std::vector<GuidedMissile>& missiles,
                        int width, int height);
void DrawActiveRadarWorld(SDL_Renderer* renderer, int width, int height);
void DrawRadarSectorScope(SDL_Renderer* renderer, int width, int height);
void DrawWorldArrivalEffects(SDL_Renderer* renderer,
                             const std::vector<ArrivalEffect>& effects, int width, int height);
void DrawWorldParticles(SDL_Renderer* renderer, const std::vector<Particle>& particles,
                        int width, int height);
}
#endif
