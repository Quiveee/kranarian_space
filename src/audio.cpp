#include "solar_system/audio.h"
#include "miniaudio.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <string>

namespace solar {
namespace {

constexpr std::size_t VOICES_PER_EFFECT = 3;
constexpr std::size_t EFFECT_COUNT = 4;
constexpr std::size_t VOICE_COUNT = VOICES_PER_EFFECT * EFFECT_COUNT;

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

const char* EffectFileName(std::size_t effect) {
    static const char* names[EFFECT_COUNT] = {
        "discovery.wav", "scan.wav", "impact.wav", "boost.wav"
    };
    return effect < EFFECT_COUNT ? names[effect] : "";
}

std::string UserSettingsPath() {
    char* directory = SDL_GetPrefPath("PortableSolarSystem", "SolarSystem");
    if (directory == nullptr) return "solar_system_audio.cfg";
    const std::string result = std::string(directory) + "audio_settings.cfg";
    SDL_free(directory);
    return result;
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

std::string AssetPath(const char* relativePath) {
    char* executableDirectory = SDL_GetBasePath();
    if (executableDirectory == nullptr) return relativePath;
    const std::string result = std::string(executableDirectory) + relativePath;
    SDL_free(executableDirectory);
    return result;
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
        return false; // Audio is optional; the game remains playable silently.
    }
    gAudio.engineInitialized = true;

    const std::string musicPath = AssetPath("assets/audio/music/ambient.wav");
    if (std::ifstream(musicPath.c_str(), std::ios::binary).good() &&
        ma_sound_init_from_file(&gAudio.engine, musicPath.c_str(),
            MA_SOUND_FLAG_STREAM, nullptr, nullptr, &gAudio.music) == MA_SUCCESS) {
        gAudio.musicInitialized = true;
        ma_sound_set_looping(&gAudio.music, MA_TRUE);
    }

    for (std::size_t effect = 0; effect < EFFECT_COUNT; ++effect) {
        const std::string relativePath = std::string("assets/audio/sfx/") + EffectFileName(effect);
        const std::string path = AssetPath(relativePath.c_str());
        if (!std::ifstream(path.c_str(), std::ios::binary).good()) continue;
        for (std::size_t voiceIndex = 0; voiceIndex < VOICES_PER_EFFECT; ++voiceIndex) {
            Voice& voice = gAudio.voices[effect * VOICES_PER_EFFECT + voiceIndex];
            if (ma_sound_init_from_file(&gAudio.engine, path.c_str(),
                    MA_SOUND_FLAG_DECODE, nullptr, nullptr, &voice.sound) == MA_SUCCESS) {
                voice.initialized = true;
            }
        }
    }

    ApplyVolumes();
    return true;
}

void SaveAudioSettings() {
    std::ofstream output(UserSettingsPath().c_str(), std::ios::out | std::ios::trunc);
    if (output) output << musicVolume << '\n' << sfxVolume << '\n';
}

void ShutdownAudio() {
    SaveAudioSettings();
    if (gAudio.engineInitialized) {
        if (gAudio.musicInitialized) {
            ma_sound_stop(&gAudio.music);
            ma_sound_uninit(&gAudio.music);
        }
        for (Voice& voice : gAudio.voices) {
            if (voice.initialized) {
                ma_sound_stop(&voice.sound);
                ma_sound_uninit(&voice.sound);
                voice.initialized = false;
            }
        }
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

    const std::size_t first = static_cast<std::size_t>(effectIndex) * VOICES_PER_EFFECT;
    const std::size_t start = gAudio.nextVoice[static_cast<std::size_t>(effectIndex)] % VOICES_PER_EFFECT;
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
    gAudio.nextVoice[static_cast<std::size_t>(effectIndex)] =
        (start + 1u) % VOICES_PER_EFFECT;
}

} // namespace solar
