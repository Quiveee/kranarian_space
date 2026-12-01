# Optional audio assets (miniaudio)

All audio files are optional and are loaded from `assets/audio/` beside the executable.
Missing or invalid files are silently skipped.

## Music

- `music/ambient.wav` — looping background music.

## Sound effects

- `sfx/discovery.wav` — first visit to a planet or the Sun.
- `sfx/scan.wav` — completed moon scan.
- `sfx/impact.wav` — collision with a celestial body.
- `sfx/boost.wav` — engine boost activation.

Recommended: WAV PCM, 16-bit, 44.1 kHz, stereo. miniaudio performs decoding and playback;
SDL's audio subsystem is not used.
