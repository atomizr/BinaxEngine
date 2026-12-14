#pragma once
#include "Audio/AudioReverbSettings.h"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Binax {

struct AudioReverbEntry
{
    AudioReverbSettings Settings;
    std::string         Path;
    std::string         FileName;
};

class AudioReverbLibrary
{
public:
    static AudioReverbLibrary& Get();

    void     EnsureBuiltins(const std::string& directory);
    uint32_t LoadAll(const std::string& directory);
    void     Clear();

    const std::vector<AudioReverbEntry>& GetAll() const { return m_Entries; }
    const std::string& GetDirectory() const { return m_Directory; }
    uint32_t GetCount() const { return static_cast<uint32_t>(m_Entries.size()); }

    const AudioReverbSettings* FindByName(const std::string& name) const;

    // Ленивая догрузка пресета по пути (для OverrideZone / PresetPath).
    // ВНИМАНИЕ: указатель живёт до следующей регистрации/LoadAll/Clear —
    // вызывающий обязан копировать настройки по значению.
    const AudioReverbSettings* GetByPath(const std::string& path);

    bool Reload(const std::string& path);
    bool SavePreset(const AudioReverbSettings& settings);

private:
    AudioReverbLibrary() = default;
    AudioReverbLibrary(const AudioReverbLibrary&) = delete;
    AudioReverbLibrary& operator=(const AudioReverbLibrary&) = delete;

    size_t RegisterEntry(const AudioReverbSettings& settings, const std::string& path);

    std::vector<AudioReverbEntry>           m_Entries;
    std::unordered_map<std::string, size_t> m_ByPath;
    std::unordered_map<std::string, size_t> m_ByName;
    std::unordered_set<std::string>         m_Failed;
    std::string                             m_Directory;
};
}