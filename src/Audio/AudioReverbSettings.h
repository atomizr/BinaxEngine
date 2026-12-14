#pragma once
#include <algorithm>
#include <cmath>
#include <string>

namespace Binax {

struct AudioReverbSettings
{
    std::string Name = "Default";

    float Room             = -1000.0f;
    float RoomHF           = -100.0f;
    float DecayTime        = 1.49f;
    float DecayHFRatio     = 0.83f;
    float Reflections      = -2602.0f;
    float ReflectionsDelay = 0.007f;
    float Reverb           = 200.0f;
    float ReverbDelay      = 0.011f;
    float Diffusion        = 100.0f;
    float Density          = 100.0f;
    float HFReference      = 5000.0f;
    float WetMix           = 0.35f;

    void Clamp()
    {
        if (Name.empty())
            Name = "Default";

        Room             = std::clamp(Room,             -10000.0f, 0.0f);
        RoomHF           = std::clamp(RoomHF,           -10000.0f, 0.0f);
        DecayTime        = std::clamp(DecayTime,        0.1f,      20.0f);
        DecayHFRatio     = std::clamp(DecayHFRatio,     0.1f,      2.0f);
        Reflections      = std::clamp(Reflections,      -10000.0f, 1000.0f);
        ReflectionsDelay = std::clamp(ReflectionsDelay, 0.0f,      0.3f);
        Reverb           = std::clamp(Reverb,           -10000.0f, 2000.0f);
        ReverbDelay      = std::clamp(ReverbDelay,      0.0f,      0.1f);
        Diffusion        = std::clamp(Diffusion,        0.0f,      100.0f);
        Density          = std::clamp(Density,          0.0f,      100.0f);
        HFReference      = std::clamp(HFReference,      20.0f,     20000.0f);
        WetMix           = std::clamp(WetMix,           0.0f,      1.0f);
    }
};

enum class AudioReverbPreset : int
{
    Off = 0,
    Room,
    Corridor,
    Hall,
    Cave,
    SewerPipe,
    Bunker,
    Underwater
};

inline constexpr int kAudioReverbPresetCount = 8;

inline const char* AudioReverbPresetName(AudioReverbPreset preset)
{
    switch (preset)
    {
    case AudioReverbPreset::Off:        return "Off";
    case AudioReverbPreset::Room:       return "Room";
    case AudioReverbPreset::Corridor:   return "Corridor";
    case AudioReverbPreset::Hall:       return "Hall";
    case AudioReverbPreset::Cave:       return "Cave";
    case AudioReverbPreset::SewerPipe:  return "SewerPipe";
    case AudioReverbPreset::Bunker:     return "Bunker";
    case AudioReverbPreset::Underwater: return "Underwater";
    }
    return "Off";
}

inline AudioReverbSettings MakeAudioReverbPreset(AudioReverbPreset preset)
{
    AudioReverbSettings s;
    s.Name = AudioReverbPresetName(preset);

    switch (preset)
    {
    case AudioReverbPreset::Off:
        s.Room             = -10000.0f;
        s.RoomHF           = -10000.0f;
        s.DecayTime        = 0.1f;
        s.DecayHFRatio     = 0.1f;
        s.Reflections      = -10000.0f;
        s.ReflectionsDelay = 0.0f;
        s.Reverb           = -10000.0f;
        s.ReverbDelay      = 0.0f;
        s.Diffusion        = 0.0f;
        s.Density          = 0.0f;
        s.HFReference      = 5000.0f;
        s.WetMix           = 0.0f;
        break;

    case AudioReverbPreset::Room:
        s.Room             = -1000.0f;
        s.RoomHF           = -454.0f;
        s.DecayTime        = 0.4f;
        s.DecayHFRatio     = 0.83f;
        s.Reflections      = -1646.0f;
        s.ReflectionsDelay = 0.002f;
        s.Reverb           = 53.0f;
        s.ReverbDelay      = 0.003f;
        s.Diffusion        = 100.0f;
        s.Density          = 100.0f;
        s.HFReference      = 5000.0f;
        s.WetMix           = 0.30f;
        break;

    case AudioReverbPreset::Corridor:
        s.Room             = -1000.0f;
        s.RoomHF           = -237.0f;
        s.DecayTime        = 2.70f;
        s.DecayHFRatio     = 0.79f;
        s.Reflections      = -1214.0f;
        s.ReflectionsDelay = 0.013f;
        s.Reverb           = 395.0f;
        s.ReverbDelay      = 0.020f;
        s.Diffusion        = 100.0f;
        s.Density          = 100.0f;
        s.HFReference      = 5000.0f;
        s.WetMix           = 0.35f;
        break;

    case AudioReverbPreset::Hall:
        s.Room             = -1000.0f;
        s.RoomHF           = -500.0f;
        s.DecayTime        = 3.92f;
        s.DecayHFRatio     = 0.70f;
        s.Reflections      = -1230.0f;
        s.ReflectionsDelay = 0.020f;
        s.Reverb           = -2.0f;
        s.ReverbDelay      = 0.029f;
        s.Diffusion        = 100.0f;
        s.Density          = 100.0f;
        s.HFReference      = 5000.0f;
        s.WetMix           = 0.45f;
        break;

    case AudioReverbPreset::Cave:
        s.Room             = -1000.0f;
        s.RoomHF           = 0.0f;
        s.DecayTime        = 2.91f;
        s.DecayHFRatio     = 1.30f;
        s.Reflections      = -602.0f;
        s.ReflectionsDelay = 0.015f;
        s.Reverb           = -302.0f;
        s.ReverbDelay      = 0.022f;
        s.Diffusion        = 100.0f;
        s.Density          = 100.0f;
        s.HFReference      = 5000.0f;
        s.WetMix           = 0.45f;
        break;

    case AudioReverbPreset::SewerPipe:
        s.Room             = -1000.0f;
        s.RoomHF           = -1000.0f;
        s.DecayTime        = 2.81f;
        s.DecayHFRatio     = 0.14f;
        s.Reflections      = 429.0f;
        s.ReflectionsDelay = 0.014f;
        s.Reverb           = 648.0f;
        s.ReverbDelay      = 0.021f;
        s.Diffusion        = 80.0f;
        s.Density          = 60.0f;
        s.HFReference      = 5000.0f;
        s.WetMix           = 0.50f;
        break;

    case AudioReverbPreset::Bunker:
        s.Room             = -1000.0f;
        s.RoomHF           = -800.0f;
        s.DecayTime        = 1.10f;
        s.DecayHFRatio     = 0.45f;
        s.Reflections      = -600.0f;
        s.ReflectionsDelay = 0.006f;
        s.Reverb           = 150.0f;
        s.ReverbDelay      = 0.014f;
        s.Diffusion        = 85.0f;
        s.Density          = 95.0f;
        s.HFReference      = 4200.0f;
        s.WetMix           = 0.40f;
        break;

    case AudioReverbPreset::Underwater:
        s.Room             = -1000.0f;
        s.RoomHF           = -4000.0f;
        s.DecayTime        = 1.49f;
        s.DecayHFRatio     = 0.10f;
        s.Reflections      = -449.0f;
        s.ReflectionsDelay = 0.007f;
        s.Reverb           = 1700.0f;
        s.ReverbDelay      = 0.011f;
        s.Diffusion        = 100.0f;
        s.Density          = 100.0f;
        s.HFReference      = 5000.0f;
        s.WetMix           = 0.55f;
        break;
    }

    s.Clamp();
    return s;
}

// I3DL2 / Unity: уровни хранятся в миллибелях, 100 единиц = 1 дБ.
// Room = -1000 -> -10 дБ -> 0.316; Reverb = 200 -> +2 дБ -> 1.259.
inline float AudioReverbMbToGain(float millibels)
{
return std::pow(10.0f, millibels / 2000.0f);
}
}