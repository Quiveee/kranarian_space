#include "solar_system/audio.h"
#include "solar_system/mod_manager.h"
#include "miniaudio.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace solar {
namespace {
constexpr std::size_t VOICES_PER_EFFECT = 3;
constexpr std::size_t EFFECT_COUNT = 6;
constexpr std::size_t VOICE_COUNT = VOICES_PER_EFFECT * EFFECT_COUNT;
constexpr int SYNTH_SAMPLE_RATE = 44100;

struct Voice {
    ma_sound sound;
    bool initialized;
    Voice() : initialized(false) {}
};

struct AudioEngine {
    ma_engine engine;
    ma_sound music;
    bool engineInitialized;
    bool musicInitialized;
    std::array<Voice, VOICE_COUNT> voices;
    std::array<std::size_t, EFFECT_COUNT> nextVoice;
    double musicGain;
    double sfxGain;
    AudioEngine()
        : engineInitialized(false), musicInitialized(false),
          musicGain(0.55), sfxGain(0.75) {
        nextVoice.fill(0u);
    }
};

AudioEngine gAudio;

// Discovery keeps its own generated synth cue; the five external SFX names
// correspond directly to the v9.8 audio-folder contract.
const char* EffectFileName(std::size_t effect) {
    static const char* names[EFFECT_COUNT] = {
        nullptr, "sfx_scan.wav", "sfx_explosion.wav",
        "sfx_boost.wav", "sfx_laser.wav", "sfx_ui_click.wav"
    };
    return effect < EFFECT_COUNT ? names[effect] : nullptr;
}

std::string UserSettingsDirectory() {
    char* directory = SDL_GetPrefPath("PortableSolarSystem", "SolarSystem");
    if (directory == nullptr) return std::string();
    const std::string result(directory);
    SDL_free(directory);
    return result;
}

std::string UserSettingsPath() {
    const std::string directory = UserSettingsDirectory();
    return directory.empty() ? "solar_system_audio.cfg" : directory + "audio_settings.cfg";
}

void LoadAudioSettings() {
    std::ifstream input(UserSettingsPath().c_str());
    double music = musicVolume;
    double sfx = sfxVolume;
    if (input >> music >> sfx) {
        musicVolume = std::max(0.0, std::min(1.0, music));
        sfxVolume = std::max(0.0, std::min(1.0, sfx));
    }
}

std::string AssetPath(const std::string& relativePath) {
    char* executableDirectory = SDL_GetBasePath();
    if (executableDirectory == nullptr) return relativePath;
    const std::string result = std::string(executableDirectory) + relativePath;
    SDL_free(executableDirectory);
    return result;
}

bool FileExists(const std::string& path) {
    std::ifstream file(path.c_str(), std::ios::binary);
    return file.good();
}

void WriteU16(std::ofstream& out, std::uint16_t value) {
    const char bytes[2] = {static_cast<char>(value & 0xffu),
                           static_cast<char>((value >> 8) & 0xffu)};
    out.write(bytes, 2);
}

void WriteU32(std::ofstream& out, std::uint32_t value) {
    const char bytes[4] = {static_cast<char>(value & 0xffu),
        static_cast<char>((value >> 8) & 0xffu),
        static_cast<char>((value >> 16) & 0xffu),
        static_cast<char>((value >> 24) & 0xffu)};
    out.write(bytes, 4);
}

// Small PCM synth used whenever optional files are absent or cannot be decoded.
// Its output is stored under the per-user config directory, never in the repo.
bool WriteSynthWav(const std::string& path, double duration, double startHz,
                   double endHz, double noiseMix, bool ambience) {
    const std::uint32_t frames = static_cast<std::uint32_t>(duration * SYNTH_SAMPLE_RATE);
    if (frames == 0) return false;
    std::ofstream out(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!out) return false;

    const std::uint32_t dataBytes = frames * 2u;
    out.write("RIFF", 4);
    WriteU32(out, 36u + dataBytes);
    out.write("WAVEfmt ", 8);
    WriteU32(out, 16u);
    WriteU16(out, 1u);
    WriteU16(out, 1u);
    WriteU32(out, SYNTH_SAMPLE_RATE);
    WriteU32(out, SYNTH_SAMPLE_RATE * 2u);
    WriteU16(out, 2u);
    WriteU16(out, 16u);
    out.write("data", 4);
    WriteU32(out, dataBytes);

    std::uint32_t noiseState = 0x91e10da5u;
    double phaseA = 0.0, phaseB = 0.0, phaseC = 0.0;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / SYNTH_SAMPLE_RATE;
        const double p = static_cast<double>(i) / std::max(1u, frames - 1u);
        const double frequency = startHz + (endHz - startHz) * p;
        phaseA += 2.0 * PI * frequency / SYNTH_SAMPLE_RATE;
        phaseB += 2.0 * PI * (frequency * 1.503) / SYNTH_SAMPLE_RATE;
        phaseC += 2.0 * PI * (frequency * 0.501) / SYNTH_SAMPLE_RATE;

        noiseState = noiseState * 1664525u + 1013904223u;
        const double noise =
            (static_cast<double>((noiseState >> 8) & 0xffffu) / 32767.5) - 1.0;

        double envelope = 1.0;
        if (!ambience) {
            const double attack = std::min(1.0, t / 0.012);
            const double decay = std::exp(-t * (2.2 + noiseMix * 5.5));
            envelope = attack * decay;
        }
        const double lfo = ambience
            ? (0.72 + 0.18 * std::sin(t * 0.41) + 0.10 * std::sin(t * 0.17))
            : 1.0;
        double sample = std::sin(phaseA) * (ambience ? 0.22 : 0.55) +
                        std::sin(phaseB) * (ambience ? 0.10 : 0.17) +
                        std::sin(phaseC) * (ambience ? 0.08 : 0.0) +
                        noise * noiseMix * 0.18;
        sample *= ambience ? lfo : envelope;
        sample = std::max(-0.92, std::min(0.92, sample));
        const std::int16_t pcm = static_cast<std::int16_t>(sample * 32767.0);
        WriteU16(out, static_cast<std::uint16_t>(pcm));
    }
    return out.good();
}

std::string ProceduralPath(const std::string& name) {
    const std::string directory = UserSettingsDirectory();
    return directory.empty() ? name : directory + name;
}

std::string EnsureProceduralMusic() {
    const std::string path = ProceduralPath("procedural_space_ambience.wav");
    if (!FileExists(path))
        WriteSynthWav(path, 10.0, 48.0, 53.0, 0.02, true);
    return path;
}

std::string EnsureProceduralEffect(std::size_t effect) {
    const std::string path = ProceduralPath("procedural_sfx_" + std::to_string(effect) + ".wav");
    if (FileExists(path)) return path;
    static const double starts[EFFECT_COUNT] = {720.0, 430.0, 150.0, 85.0, 1350.0, 980.0};
    static const double ends[EFFECT_COUNT] = {460.0, 920.0, 32.0, 520.0, 520.0, 620.0};
    static const double durations[EFFECT_COUNT] = {0.12, 0.72, 0.85, 0.52, 0.16, 0.09};
    static const double noise[EFFECT_COUNT] = {0.01, 0.025, 0.32, 0.08, 0.015, 0.005};
    WriteSynthWav(path, durations[effect], starts[effect], ends[effect], noise[effect], false);
    return path;
}

bool LoadMusicFromPath(const std::string& path) {
    return ma_sound_init_from_file(&gAudio.engine, path.c_str(),
        MA_SOUND_FLAG_STREAM, nullptr, nullptr, &gAudio.music) == MA_SUCCESS;
}

std::vector<std::string> MusicCandidates() {
    const char* names[] = {"music_space.ogg", "music_space.wav", "music_space.mp3"};
    std::vector<std::string> candidates;
    const std::vector<std::string> enabledMods = GetEnabledModPaths();
    for (const std::string& modPath : enabledMods) {
        for (const char* name : names) {
            const std::string path = modPath + "/audio/music/" + name;
            if (FileExists(path)) candidates.push_back(path);
        }
    }
    for (const char* name : names) {
        const std::string path = AssetPath(std::string("assets/audio/music/") + name);
        if (FileExists(path)) candidates.push_back(path);
    }
    // Backward compatibility with early v9.8 flat-root audio drops.
    for (const char* name : names) {
        const std::string path = AssetPath(std::string("assets/audio/") + name);
        if (FileExists(path)) candidates.push_back(path);
    }
    return candidates;
}

std::vector<std::string> EffectCandidates(const char* filename) {
    std::vector<std::string> candidates;
    if (filename == nullptr) return candidates;
    const std::vector<std::string> enabledMods = GetEnabledModPaths();
    for (const std::string& modPath : enabledMods) {
        const std::string path = modPath + "/audio/sfx/" + filename;
        if (FileExists(path)) candidates.push_back(path);
    }
    const std::string defaultPath = AssetPath(std::string("assets/audio/sfx/") + filename);
    if (FileExists(defaultPath)) candidates.push_back(defaultPath);
    const std::string legacyPath = AssetPath(std::string("assets/audio/") + filename);
    if (FileExists(legacyPath)) candidates.push_back(legacyPath);
    return candidates;
}

void ReleaseAudioAssets() {
    if (gAudio.musicInitialized) {
        ma_sound_stop(&gAudio.music);
        ma_sound_uninit(&gAudio.music);
        gAudio.musicInitialized = false;
    }
    for (Voice& voice : gAudio.voices) {
        if (voice.initialized) {
            ma_sound_stop(&voice.sound);
            ma_sound_uninit(&voice.sound);
            voice.initialized = false;
        }
    }
}

void LoadAudioAssets() {
    for (const std::string& path : MusicCandidates()) {
        if (LoadMusicFromPath(path)) {
            gAudio.musicInitialized = true;
            break;
        }
    }
    if (!gAudio.musicInitialized) {
        const std::string fallback = EnsureProceduralMusic();
        if (LoadMusicFromPath(fallback)) gAudio.musicInitialized = true;
    }
    if (gAudio.musicInitialized) ma_sound_set_looping(&gAudio.music, MA_TRUE);

    for (std::size_t effect = 0; effect < EFFECT_COUNT; ++effect) {
        const std::vector<std::string> candidates = EffectCandidates(EffectFileName(effect));
        const std::string fallback = EnsureProceduralEffect(effect);
        for (std::size_t voiceIndex = 0; voiceIndex < VOICES_PER_EFFECT; ++voiceIndex) {
            Voice& voice = gAudio.voices[effect * VOICES_PER_EFFECT + voiceIndex];
            bool loaded = false;
            for (const std::string& path : candidates) {
                if (ma_sound_init_from_file(&gAudio.engine, path.c_str(),
                        MA_SOUND_FLAG_DECODE, nullptr, nullptr, &voice.sound) == MA_SUCCESS) {
                    voice.initialized = true;
                    loaded = true;
                    break;
                }
            }
            if (!loaded && ma_sound_init_from_file(&gAudio.engine, fallback.c_str(),
                    MA_SOUND_FLAG_DECODE, nullptr, nullptr, &voice.sound) == MA_SUCCESS) {
                voice.initialized = true;
            }
        }
    }
}

void ApplyVolumes() {
    if (!gAudio.engineInitialized) return;
    if (gAudio.musicInitialized)
        ma_sound_set_volume(&gAudio.music, static_cast<float>(gAudio.musicGain));
    for (Voice& voice : gAudio.voices) {
        if (voice.initialized)
            ma_sound_set_volume(&voice.sound, static_cast<float>(gAudio.sfxGain));
    }
}
} // namespace

bool InitializeAudio() {
    LoadAudioSettings();
    ma_engine_config config = ma_engine_config_init();
    if (ma_engine_init(&config, &gAudio.engine) != MA_SUCCESS) {
        gAudio.engineInitialized = false;
        return false;
    }
    gAudio.engineInitialized = true;
    LoadAudioAssets();
    ApplyVolumes();
    return true;
}

void ReloadAudioAssets() {
    if (!gAudio.engineInitialized) return;
    ReleaseAudioAssets();
    LoadAudioAssets();
    ApplyVolumes();
    PlayMusic();
}

void SaveAudioSettings() {
    std::ofstream output(UserSettingsPath().c_str(), std::ios::out | std::ios::trunc);
    if (output) output << musicVolume << '\n' << sfxVolume << '\n';
}

void ShutdownAudio() {
    SaveAudioSettings();
    if (gAudio.engineInitialized) {
        ReleaseAudioAssets();
        ma_engine_uninit(&gAudio.engine);
    }
    gAudio.musicInitialized = false;
    gAudio.engineInitialized = false;
}

void SetAudioVolumes(double music, double sfx) {
    gAudio.musicGain = std::max(0.0, std::min(1.0, music));
    gAudio.sfxGain = std::max(0.0, std::min(1.0, sfx));
    ApplyVolumes();
}

void PlayMusic() {
    if (!gAudio.engineInitialized || !gAudio.musicInitialized) return;
    ma_sound_stop(&gAudio.music);
    ma_sound_seek_to_pcm_frame(&gAudio.music, 0);
    ma_sound_start(&gAudio.music);
}

void PlaySound(SoundEffect effect) {
    if (!gAudio.engineInitialized) return;
    const int effectIndex = static_cast<int>(effect);
    if (effectIndex < 0 || effectIndex >= static_cast<int>(EFFECT_COUNT)) return;
    const std::size_t index = static_cast<std::size_t>(effectIndex);
    const std::size_t first = index * VOICES_PER_EFFECT;
    const std::size_t start = gAudio.nextVoice[index] % VOICES_PER_EFFECT;
    Voice* selected = nullptr;

    for (std::size_t offset = 0; offset < VOICES_PER_EFFECT; ++offset) {
        Voice& candidate = gAudio.voices[first + ((start + offset) % VOICES_PER_EFFECT)];
        if (candidate.initialized && !ma_sound_is_playing(&candidate.sound)) {
            selected = &candidate;
            break;
        }
    }
    if (selected == nullptr) {
        for (std::size_t offset = 0; offset < VOICES_PER_EFFECT; ++offset) {
            Voice& candidate = gAudio.voices[first + ((start + offset) % VOICES_PER_EFFECT)];
            if (candidate.initialized) { selected = &candidate; break; }
        }
    }
    if (selected == nullptr) return;

    ma_sound_stop(&selected->sound);
    ma_sound_seek_to_pcm_frame(&selected->sound, 0);
    ma_sound_set_volume(&selected->sound, static_cast<float>(gAudio.sfxGain));
    ma_sound_start(&selected->sound);
    gAudio.nextVoice[index] = (start + 1u) % VOICES_PER_EFFECT;
}
} // namespace solar
