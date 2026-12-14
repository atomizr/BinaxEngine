#include "Audio/AudioReverbLibrary.h"
#include "Serialization/AudioReverbSerializer.h"
#include "Utils/AssetPaths.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include <algorithm>
#include <filesystem>
#include <system_error>

namespace Binax {

namespace fs = std::filesystem;

AudioReverbLibrary& AudioReverbLibrary::Get()
{
    static AudioReverbLibrary instance;
    return instance;
}

void AudioReverbLibrary::Clear()
{
    m_Entries.clear();
    m_ByPath.clear();
    m_ByName.clear();
    m_Failed.clear();
}

size_t AudioReverbLibrary::RegisterEntry(const AudioReverbSettings& settings,
                                         const std::string& path)
{
    const std::string key = Paths::ToUtf8(
        Paths::FromUtf8(Paths::Resolve(path)).lexically_normal());

    const auto existing = m_ByPath.find(key);
    if (existing != m_ByPath.end())
    {
        const size_t idx = existing->second;
        m_Entries[idx].Settings = settings;
        m_ByName[m_Entries[idx].Settings.Name] = idx;
        return idx;
    }

    AudioReverbEntry entry;
    entry.Settings = settings;
    entry.Path     = key;
    entry.FileName = Paths::ToUtf8(Paths::FromUtf8(key).filename());

    const size_t idx = m_Entries.size();
    m_Entries.push_back(std::move(entry));
    m_ByPath[key] = idx;
    m_ByName[m_Entries[idx].Settings.Name] = idx;
    m_Failed.erase(key);
    return idx;
}

void AudioReverbLibrary::EnsureBuiltins(const std::string& directory)
{
    m_Directory = directory;

    uint32_t written = 0;
    const fs::path dir = Paths::FromUtf8(directory);
    for (int i = 0; i < kAudioReverbPresetCount; ++i)
    {
        const auto preset = static_cast<AudioReverbPreset>(i);
        if (preset == AudioReverbPreset::Off)
            continue;

        const AudioReverbSettings settings = MakeAudioReverbPreset(preset);
        const fs::path filePath =
            dir / Paths::FromUtf8(AudioReverbSerializer::MakeFileName(settings.Name));

        std::error_code ec;
        if (fs::exists(filePath, ec) && !ec)
            continue;

        if (AudioReverbSerializer::Save(settings, Paths::ToUtf8(filePath)))
            ++written;
    }

    if (written > 0)
        BINAX_LOG_INFO("AudioReverb: {} builtin preset file(s) created in '{}'",
                       written, directory);
}

uint32_t AudioReverbLibrary::LoadAll(const std::string& directory)
{
    m_Directory = directory;
    Clear();

    std::error_code ec;
    const fs::path dir = Paths::FromUtf8(directory);
    if (!fs::exists(dir, ec) || ec || !fs::is_directory(dir, ec))
    {
        BINAX_LOG_INFO("AudioReverb: directory '{}' not found - no presets", directory);
        return 0;
    }

    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(dir, ec))
    {
        if (ec)
            break;
        std::error_code fec;
        if (!entry.is_regular_file(fec) || fec)
            continue;
        const std::string fileName = Paths::ToUtf8(entry.path().filename());
        if (!AudioReverbSerializer::IsReverbZoneFileName(fileName))
            continue;
        files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());

    uint32_t loaded = 0;
    for (const auto& file : files)
    {
        const std::string path = Paths::ToUtf8(file);
        AudioReverbSettings settings;
        if (!AudioReverbSerializer::Load(settings, path))
            continue;
        RegisterEntry(settings, path);
        ++loaded;
    }

    BINAX_LOG_INFO("AudioReverb: {} preset(s) loaded from '{}'", loaded, directory);
    return loaded;
}

const AudioReverbSettings* AudioReverbLibrary::FindByName(const std::string& name) const
{
    const auto it = m_ByName.find(name);
    if (it == m_ByName.end())
        return nullptr;
    return &m_Entries[it->second].Settings;
}

const AudioReverbSettings* AudioReverbLibrary::GetByPath(const std::string& path)
{
    if (path.empty())
        return nullptr;

    const std::string key = Paths::ToUtf8(
        Paths::FromUtf8(Paths::Resolve(path)).lexically_normal());

    const auto it = m_ByPath.find(key);
    if (it != m_ByPath.end())
        return &m_Entries[it->second].Settings;

    if (m_Failed.count(key))
        return nullptr;

    AudioReverbSettings settings;
    if (!AudioReverbSerializer::Load(settings, key))
    {
        m_Failed.insert(key);
        return nullptr;
    }

    const size_t idx = RegisterEntry(settings, key);
    return &m_Entries[idx].Settings;
}

bool AudioReverbLibrary::Reload(const std::string& path)
{
    if (path.empty())
        return false;

    const std::string key = Paths::ToUtf8(
        Paths::FromUtf8(Paths::Resolve(path)).lexically_normal());

    AudioReverbSettings settings;
    if (!AudioReverbSerializer::Load(settings, key))
        return false;

    m_Failed.erase(key);
    RegisterEntry(settings, key);
    return true;
}

bool AudioReverbLibrary::SavePreset(const AudioReverbSettings& settings)
{
    AudioReverbSettings clamped = settings;
    clamped.Clamp();

    const std::string directory =
        m_Directory.empty() ? std::string(AssetFiles::kAudioReverbDir) : m_Directory;

    const fs::path filePath = Paths::FromUtf8(directory) /
        Paths::FromUtf8(AudioReverbSerializer::MakeFileName(clamped.Name));

    const std::string path = Paths::ToUtf8(filePath);
    if (!AudioReverbSerializer::Save(clamped, path))
        return false;

    RegisterEntry(clamped, path);
    return true;
}
}