#ifndef SOLAR_SYSTEM_WORLD_H
#define SOLAR_SYSTEM_WORLD_H
#include "state.h"
namespace solar {
double PerspectiveFactor(double depth);
ProjectedPoint ProjectWorld3DPrecise(const WorldPoint3& world, double yaw, double pitch,
                                     int centerX, int centerY, double scale);
ProjectedPoint ProjectWorldPrecise(double worldX, double worldZ, double yaw, double pitch,
                                   int centerX, int centerY, double scale);
Point Project3D(double x, double y, double z, double yaw, double pitch,
                int centerX, int centerY, double scale, double& outDepth);
WorldPoint ScreenToWorldPlane(int screenX, int screenY, int width, int height, double scale);
WorldPoint PlanetWorldPosition(int index);
WorldPoint MoonWorldPosition(int index);
bool IsMoonDestination(int destinationIndex);
int MoonIndexFromDestination(int destinationIndex);
int DestinationParentPlanet(int destinationIndex);
std::string DestinationName(int destinationIndex);
WorldPoint RotateShipWorldPoint(double localX, double localY,
                                const WorldPoint& center, double heading);
WorldPoint DestinationWorldPosition(int destinationIndex);
WorldPoint DestinationOrbitCenter(int destinationIndex);
double DestinationRadius(int destinationIndex);
}
#endif
