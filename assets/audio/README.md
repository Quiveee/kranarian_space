# Optional audio assets (miniaudio)

Place optional files directly in `assets/audio/` beside the executable. No audio files are
required. Missing or undecodable files fall back to the built-in procedural PCM synth.

## Music

The loader tries these names in order and uses the first supported file it can decode:

- `music_space.ogg` — OGG Vorbis
- `music_space.wav` — WAV
- `music_space.mp3` — MP3

## Sound effects

All effects are optional WAV files:

- `sfx_laser.wav` — player laser
- `sfx_explosion.wav` — collision / impact
- `sfx_boost.wav` — engine boost
- `sfx_scan.wav` — moon scan
- `sfx_ui_click.wav` — menu and UI clicks

If a file is missing or cannot be decoded, a procedural PCM-WAV cue is generated in the
per-user application-data directory. Music and SFX volume settings persist there as well.

## v9.9 mod-pack layout

The sample add-on reserves `mods/example_solar_mod/audio/music/` and
`mods/example_solar_mod/audio/sfx/` for the future per-mod audio-pack resolver. In v9.8
the active audio loader reads the root-level `assets/audio/` names above.
