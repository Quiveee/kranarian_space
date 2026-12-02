#ifndef SOLAR_SYSTEM_AUDIO_H
#define SOLAR_SYSTEM_AUDIO_H
#include "state.h"
namespace solar {
enum class SoundEffect { Discovery, Scan, Impact, EngineBoost, Laser, UiClick };
bool InitializeAudio();
void ReloadAudioAssets();
void ShutdownAudio();
void SetAudioVolumes(double music, double sfx);
void SaveAudioSettings();
void PlayMusic();
void PlaySound(SoundEffect effect);
}
#endif
