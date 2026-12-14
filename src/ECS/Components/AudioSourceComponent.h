#pragma once
#include "Audio/AudioEngine.h"
#include <string>

namespace Binax {

enum class AudioSpatialMode : int
{
    Mode2D = 0,
    Mode3D = 1
};

enum class AudioReverbMode : int
{
    AutoByZone = 0,
    OverrideZone = 1,
    IgnoreZones = 2
};

struct AudioSourceComponent
{
    std::string ClipPath;
    bool  Stream      = false;
    bool  PlayOnStart = true;
    bool  Loop        = false;
    float    Volume = 1.0f;
    float    Pitch  = 1.0f;
    AudioBus Bus    = AudioBus::SFX;
    AudioSpatialMode Spatial = AudioSpatialMode::Mode3D;
    float MinDistance   = 1.0f;
    float MaxDistance   = 25.0f;
    float Rolloff       = 1.0f;
    float DopplerFactor = 1.0f;
    AudioReverbMode ReverbMode = AudioReverbMode::AutoByZone;
    std::string ReverbZonePath;
};
}