# Sound-effect overrides

Optional WAV files supported in this folder:

- `sfx_laser.wav`
- `sfx_explosion.wav`
- `sfx_boost.wav`
- `sfx_scan.wav`
- `sfx_ui_click.wav`

Each file overrides only its matching base effect. Missing files fall through to the next
enabled mod, then `assets/audio/sfx/`, then the procedural synth.
