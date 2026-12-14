#pragma once
#include "Audio/AudioReverbSettings.h"
#include <cstdint>
#include <string>
#include <vector>

namespace Binax {

class AudioReverbSerializer
{
public:
    static constexpr int kVersion = 1;

    static bool Save(const AudioReverbSettings& settings, const std::string& filepath);
    static bool Load(AudioReverbSettings& settings, const std::string& filepath);

    static uint32_t SaveAll(const std::vector<AudioReverbSettings>& presets,
                            const std::string& directory);

    static std::string SanitizeFileName(const std::string& name);
    static std::string MakeFileName(const std::string& presetName);
    static bool IsReverbZoneFileName(const std::string& fileName);
};
}