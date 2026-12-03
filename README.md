# Portable Solar System — v9.9 Milestone 3

Cross-platform C++11 / SDL2 solar-system exploration game, with a modular source tree.

## v9.5 changes

### Single-header libraries in `third_party/`

- `stb_image.h` decodes PNG/JPG/JPEG mod textures.
- `tiny_obj_loader.h` loads external Wavefront OBJ models.
- `miniaudio.h` plays optional music and exploration/engine sound effects.
- All three `*_IMPLEMENTATION` macros are defined only in `third_party/libs_impl.cpp`.

Download the official upstream files from the project root with these exact commands:

```bash
mkdir -p third_party
wget -O third_party/stb_image.h https://raw.githubusercontent.com/nothings/stb/master/stb_image.h
wget -O third_party/tiny_obj_loader.h https://raw.githubusercontent.com/tinyobjloader/tinyobjloader/release/tiny_obj_loader.h
wget -O third_party/miniaudio.h https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.h
```

Or run `bash third_party/download_deps.sh`.

SDL2 and SDL2_ttf provide the window, renderer, input and font systems. SDL2_image is also
required by the CMake build and Windows release package; texture decoding currently uses
`stb_image` directly. No additional OBJ or audio development package is needed.

### Contextual camera

- During travel, the camera smoothly follows behind and above the ship.
- When the ship arrives in orbit, the camera target switches to the destination planet or
  star; left-drag freely orbits the view around that body.
- When stationary, selecting a planet, moon or Sun focuses the camera on the relevant body
  (moon views are centered on the parent planet).
- `C` recenters the active camera target. The camera has no separate free-flight mode.

## Existing game systems

- Eight planets, nine moons, Saturn rings, a Sun and a meteor/asteroid belt.
- Planet visits award +1 point, Sun visits +3 and first-time moon scans +1.
- A moon is scanned for five continuous seconds while the ship orbits the parent planet's
  outer moon-safe ring.
- The Cosmic Journal logs discoveries and prevents duplicate rewards.
- Three enemy ships patrol near the meteor belt, detect and pursue the player, and respawn
  after a random 15–30 second delay.
- Existing navigation, combat, score, save, diagnostics, menu and mod systems are retained.
- Orbital time is independent from ship flight: `1.0x` keeps celestial motion at the calm former 0.06x pace;
  `T` switches to `5.0x (ORBITS)` while holding the player ship in place.
- Active Tactical Radar is a one-time 10-coin unlock in U → Sensors & Economy. Until purchased,
  radar scanning and missile target locks remain offline. Once unlocked, middle-click selects the
  cursor-nearest enemy or moon, while R activates/cycles radar contacts. Guided `Kr-1E` and `Kr-1B`
  missiles use obstacle-aware guidance, show their tracking telemetry and reload over time.
- Destination A* pathfinding, Dubins initial-heading alignment and safe spline smoothing run on a
  managed worker thread using an immutable snapshot of ship and celestial-body data. A new route
  displays a five-second orbital-trajectory progress bar before autopilot starts.
- Balanced `1.0` flight uses a 128-unit/s cruise speed (the former 0.4x feel), a 2.2-rad/s base turn rate
  and a 2.2-rad/s close-orbit angular rate; Advanced Settings thrust defaults to `1.0`. Enemy-lock
  alignment only rotates the ship while fully stopped; it never overrides active navigation or manual
  steering. Kr-1E flies at 2.5x cruise speed and Kr-1B at 1.3x cruise speed, scaling with upgrades.
- Advanced Settings numeric boxes accept decimal input; click a value, type, press Enter to save,
  or Esc to cancel.
- The left-HUD sector radar draws live contacts, a target lock, and an obstacle-avoiding missile
  trajectory preview. Middle-click locks the contact nearest the cursor, or cycles valid contacts
  when clicking empty space; `R` remains available. Kr-1E and Kr-1B bays each start with one round
  and can grow to four through separate three-tier shop upgrades. Reload starts at 3.5 seconds per
  missile and speeds up with each rack/bomb-bay tier.
- Missile bay tiers, ammo and reload timers persist in save format v5; v4 shared-bay saves migrate
  into both independent rack levels.

## Project layout

```text
.
├── CMakeLists.txt
├── README.md
├── third_party/
│   ├── download_deps.sh
│   ├── README.md
│   └── libs_impl.cpp
├── assets/audio/
│   ├── music/{music_space.ogg|.wav|.mp3}
│   └── sfx/{sfx_laser,sfx_explosion,sfx_boost,sfx_scan,sfx_ui_click}.wav
├── mods/
│   ├── default/models/
│   ├── default/textures/
│   ├── custom/
│   └── example_solar_mod/
│       ├── mod.ini
│       ├── README.txt
│       ├── models/enemy.obj
│       ├── textures/
│       └── audio/{music,sfx}/
├── include/solar_system/
└── src/
```

## Dependencies

- C++11 compiler
- CMake 3.16 or newer (optional for raw `g++` build)
- The three upstream headers in `third_party/`
- SDL2 2.0.18 or newer (`SDL_RenderGeometry` is used)
- SDL2_image
- SDL2_ttf
- DejaVu Sans or another supported system font

SDL2 and SDL2_ttf are still external dependencies from the existing project. The new
single-header libraries replace SDL2_image and the previous SDL-based audio loader.

### Linux Mint / Ubuntu

Install the existing SDL window/font development libraries:

```bash
sudo apt update
sudo apt install build-essential cmake libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev fonts-dejavu-core
```

Download the single-header dependencies:

```bash
mkdir -p third_party
wget -O third_party/stb_image.h https://raw.githubusercontent.com/nothings/stb/master/stb_image.h
wget -O third_party/tiny_obj_loader.h https://raw.githubusercontent.com/tinyobjloader/tinyobjloader/release/tiny_obj_loader.h
wget -O third_party/miniaudio.h https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.h
```

### CMake build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/solar_system
```

### Raw g++ build (Linux)

```bash
mkdir -p build
g++ -std=c++11 -O2 -Wall -Wextra -Wpedantic -DSDL_MAIN_HANDLED \
  -Iinclude -Ithird_party $(sdl2-config --cflags) \
  src/*.cpp third_party/libs_impl.cpp \
  -o build/solar_system \
  $(sdl2-config --libs) -lSDL2_image -lSDL2_ttf -lpthread -ldl -lm
```

`-lpthread -ldl -lm` are the requested miniaudio Linux link libraries. CMake supplies the
same dependencies automatically.

### Windows (MSYS2 UCRT64 / MinGW-w64)

Open the **MSYS2 UCRT64** terminal and install the compiler, build tools and SDL2 packages:

```bash
pacman -Syu
pacman -S --needed wget mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \\
  mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-SDL2 \\
  mingw-w64-ucrt-x86_64-SDL2_image mingw-w64-ucrt-x86_64-SDL2_ttf
bash third_party/download_deps.sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target solar_system --parallel
```

The `solar_system.exe` executable and the `assets/` and `mods/` directories are copied into
the build output. The GitHub Actions workflow also bundles the required UCRT64 runtime DLLs
into a ZIP artifact when changes are pushed to `v10.2-flight-radar-missiles`.

### Mods: models, textures and add-ons

The legacy asset tiers search `mods/custom/` before `mods/default/`. Same-named custom
files override the defaults without recompiling:

- `mods/custom/models/ship.obj`, `enemy.obj`, or `sphere.obj`
- `mods/custom/textures/earth.png` (PNG/JPG/JPEG supported)

OBJ meshes use standard vertices, optional normals and UVs. Sphere models should be centered
at the origin, radius 1, with equirectangular UVs. Ship/enemy noses point along local `-Z`.

Folders directly under `mods/` become entries in the Main Menu and Pause Menu **Mods**
screen as long as they are folders directly under `mods/` (the reserved `custom/` and
`default/` asset tiers are ignored). An optional `mod.ini` can set `id`, `name`, `version`,
and `description`; without it, the folder name is used. Enabled add-ons are searched before the legacy `custom/` and `default/`
asset tiers; enable states persist between launches. **Reload Mods** rescans the folders and
reinitializes the renderer's asset set. See `mods/example_solar_mod/` for a working
enemy-model override and the planned v9.9 audio-pack directory layout.

## Optional audio files and mod overrides

Default audio is loaded from the copied `assets/audio/` tree. Every file is optional:
when a file is absent or cannot be decoded, the built-in procedural PCM synth is used.

| Exact file | Format | Default path |
|---|---|---|
| `music_space.ogg` | OGG Vorbis | `assets/audio/music/` |
| `music_space.wav` | WAV | `assets/audio/music/` |
| `music_space.mp3` | MP3 | `assets/audio/music/` |
| `sfx_laser.wav` | WAV | `assets/audio/sfx/` |
| `sfx_explosion.wav` | WAV | `assets/audio/sfx/` |
| `sfx_boost.wav` | WAV | `assets/audio/sfx/` |
| `sfx_scan.wav` | WAV | `assets/audio/sfx/` |
| `sfx_ui_click.wav` | WAV | `assets/audio/sfx/` |

Enabled mods can provide these same names under `mods/<mod_name>/audio/music/` or
`mods/<mod_name>/audio/sfx/`. Mod files are checked before the default assets, in the
mod manager's displayed discovery order. Each missing effect falls through independently.

The project already copies `assets/` and `mods/` beside the executable during the CMake
build, so the included default music and effects are available without manual copying.

## Controls

| Input | Action |
|---|---|
| Left-drag | Orbit camera around current ship/body target; in Galaxy View orbit the galaxy |
| Mouse wheel | Zoom; in Galaxy View zoom the galaxy |
| Click planet / Sun | Plot a safe route and navigate |
| Zoom in, then click a moon | Navigate to parent planet's outer ring and scan |
| Enemy targeting | Automatically lock the nearest active enemy in range |
| Hold `F` | Fire continuously at the upgraded weapon fire rate |
| Right mouse + move | Manually steer ship |
| `T` | Toggle `1.0x` flight / `5.0x (ORBITS)`; fast-forward advances only the celestial clock |
| `Advanced Settings` | Click the Turn, Corner Angle, Thrust, Fire Rate or Perspective value box to type a decimal; Enter saves, Esc cancels |
| `B` | 8x boost for 1.35 seconds; 10-second cooldown |
| `C` | Recenter the active camera target |
| `P` | Toggle autopilot |
| `J` | Cosmic Journal |
| `G` | 3D Spiral Galaxy View |
| `U` | Coin Upgrade Shop |
| `H` | Flight manual |
| `O` | Toggle planetary/lunar orbital motion |
| Middle-click | After radar unlock, activate radar and lock the nearest cursor contact, or cycle contacts in range |
| `R` | Unlock radar in U → Sensors & Economy (10 coins), then activate/cycle it |
| `H` | Flight & Navigation / Radar & Missiles help tabs |
| `Shift+R` | Switch radar off |
| `Radar scope` | Green contacts and the selected missile's curved safe-route preview appear on the left HUD |
| `Space` | Launch `Kr-1E` at an enemy lock or `Kr-1B` at a moon lock |
| `X` | Repair and respawn ship |
| `U` → Weapons & Defense | Buy the Kr-1E Missile Rack or Kr-1B Bomb Bay (Lv. 0–3) |
| `U` → Consumables | Buy Missile Restock to refill both bays |
| `Esc` | Close overlay, return to pause menu or quit from title screen |

## Save data and diagnostics

Save format v6 adds the persistent Active Tactical Radar unlock; older v1–v5 saves load with the module locked.
Progress saves score, coins, upgrade levels, missile-bay capacity/ammunition/reload timers, discovery flags and Journal entries in SDL's per-user data
folder. Ship/camera position is reset on load. Every 30 seconds diagnostics append a summary
to `diagnostics.log` and autosave progression.

## Verification notes

The source and build configuration use a single implementation TU for the three single-header
libraries. The archive preparation environment has no GitHub network access and no SDL2
headers/libraries, so the upstream header files could not be downloaded or linked here. The
archive includes the exact `wget` commands and helper script, not placeholder library files.
Run the download script before configuring CMake. SDL2, SDL2_image and SDL2_ttf are required.
