#pragma once
#include "Audio/AudioReverbSettings.h"
#include "Audio/AudioReverbLibrary.h"
#include <glm/glm.hpp>
#include <string>

namespace Binax {

struct AudioReverbZoneComponent
{
    std::string PresetPath;

    glm::vec3 BoxSize      = glm::vec3(10.0f, 4.0f, 10.0f);
    float     FadeDistance = 2.0f;
    int       Priority     = 0;
    bool      Enabled      = true;

    std::string PresetName = "Default";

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

    AudioReverbSettings ToSettings() const
    {
        AudioReverbSettings s;
        s.Name             = PresetName.empty() ? std::string("Default") : PresetName;
        s.Room             = Room;
        s.RoomHF           = RoomHF;
        s.DecayTime        = DecayTime;
        s.DecayHFRatio     = DecayHFRatio;
        s.Reflections      = Reflections;
        s.ReflectionsDelay = ReflectionsDelay;
        s.Reverb           = Reverb;
        s.ReverbDelay      = ReverbDelay;
        s.Diffusion        = Diffusion;
        s.Density          = Density;
        s.HFReference      = HFReference;
        s.WetMix           = WetMix;
        s.Clamp();
        return s;
    }

    void ApplySettings(const AudioReverbSettings& settings)
    {
        AudioReverbSettings s = settings;
        s.Clamp();
        PresetName       = s.Name;
        Room             = s.Room;
        RoomHF           = s.RoomHF;
        DecayTime        = s.DecayTime;
        DecayHFRatio     = s.DecayHFRatio;
        Reflections      = s.Reflections;
        ReflectionsDelay = s.ReflectionsDelay;
        Reverb           = s.Reverb;
        ReverbDelay      = s.ReverbDelay;
        Diffusion        = s.Diffusion;
        Density          = s.Density;
        HFReference      = s.HFReference;
        WetMix           = s.WetMix;
    }

    bool LoadPreset()
    {
        if (PresetPath.empty())
            return false;
        const AudioReverbSettings* s = AudioReverbLibrary::Get().GetByPath(PresetPath);
        if (!s)
            return false;
        ApplySettings(*s);
        return true;
    }

    bool SavePreset()
    {
        auto& lib = AudioReverbLibrary::Get();
        const AudioReverbSettings s = ToSettings();
        if (!lib.SavePreset(s))
            return false;
        for (const auto& entry : lib.GetAll())
        {
            if (entry.Settings.Name == s.Name)
            {
                PresetPath = entry.Path;
                break;
            }
        }
        return true;
    }

    void ApplyBuiltin(AudioReverbPreset preset)
    {
        ApplySettings(MakeAudioReverbPreset(preset));
        PresetPath.clear();
        for (const auto& entry : AudioReverbLibrary::Get().GetAll())
        {
            if (entry.Settings.Name == PresetName)
            {
                PresetPath = entry.Path;
                break;
            }
        }
    }
};
}