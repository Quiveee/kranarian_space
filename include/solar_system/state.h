Merge these additions into the selected C++ code without deleting anything:
// Active-system tables (see system_generator.h). Defaults reproduce classic Sol.
extern int activePlanetCount;
extern int activeMoonCount;
extern int planetTextureSlot[PLANET_COUNT];         // index into RenderAssets::planetTextures
extern int moonTextureSlot[MOON_COUNT];             // index into RenderAssets::moonTextures
extern std::string planetNameStorage[PLANET_COUNT]; // owns Planet::name for generated bodies
extern std::string moonNameStorage[MOON_COUNT];

} // namespace solar
#endif
