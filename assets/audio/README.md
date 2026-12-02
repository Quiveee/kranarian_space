# Default audio assets and override priority

Default audio files live under this folder and are copied to the build output by CMake.

## Music

The loader checks enabled mods first, then this folder, in the order below:

- `music/music_space.ogg` — OGG Vorbis
- `music/music_space.wav` — WAV
- `music/music_space.mp3` — MP3

## Sound effects

Each effect is resolved independently from enabled mods, then from `sfx/`:

- `sfx/sfx_laser.wav` — player laser
- `sfx/sfx_explosion.wav` — collision / impact
- `sfx/sfx_boost.wav` — engine boost
- `sfx/sfx_scan.wav` — moon scan
- `sfx/sfx_ui_click.wav` — menu and UI clicks

## Mod override folders

An enabled mod can override only the audio it supplies:

- `mods/<mod_name>/audio/music/music_space.ogg` (or WAV / MP3)
- `mods/<mod_name>/audio/sfx/sfx_laser.wav`
- `mods/<mod_name>/audio/sfx/sfx_explosion.wav`
- `mods/<mod_name>/audio/sfx/sfx_boost.wav`
- `mods/<mod_name>/audio/sfx/sfx_scan.wav`
- `mods/<mod_name>/audio/sfx/sfx_ui_click.wav`

A missing or undecodable file falls through to the next enabled mod, then the built-in
default asset. If no usable file exists, a procedural PCM synth fallback is used. Use the
in-game Mods manager to enable/disable add-ons and reload their assets and audio.
