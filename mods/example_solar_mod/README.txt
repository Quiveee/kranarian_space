EXAMPLE SOLAR MOD
==================

This is a working sample add-on for Kranarian Space v9.9.
Enable "Example Solar Mod" in Main Menu > Mods or Pause Menu > Mods.
Use Reload Mods to rescan folders and apply model, texture and audio overrides.

FOLDER STRUCTURE
----------------

mods/example_solar_mod/
  mod.ini
  README.txt
  audio/
    music/
      music_space.ogg     (optional; .wav and .mp3 are also accepted)
    sfx/
      sfx_laser.wav
      sfx_explosion.wav
      sfx_boost.wav
      sfx_scan.wav
      sfx_ui_click.wav
  textures/
    earth.png             (example texture name; use a matching asset key)
    enemy.png
  models/
    enemy.obj             (included working replacement model)
    ship.obj
    sphere.obj

HOW OVERRIDES WORK
------------------

Audio:
  Put music files in audio/music/ using the exact music_space filename.
  Put sound effects in audio/sfx/ using the exact sfx_*.wav names above.
  Enabled mods are checked before the default assets/audio/ files. Mods are searched
  in the order shown by the mod manager. Missing files inherit the next available file.

Textures:
  Put PNG, JPG or JPEG files in textures/ using the existing texture asset key, such as
  earth.png, mars.png, enemy.png, or ship.png. The loader checks enabled mods first,
  then mods/custom/, then mods/default/.

Models:
  Put Wavefront OBJ files in models/ using the model key sphere.obj, ship.obj or enemy.obj.
  The included enemy.obj is a working replacement. Ship and enemy noses should point
  along local -Z. Sphere models should be centered at the origin with radius 1 and
  equirectangular UV coordinates.

No base-game files need to be edited. Keep mod.ini at the root of your add-on folder.
Disabled mods are ignored by asset resolution.
