#include "Serialization/AudioReverbSerializer.h"
#include "Serialization/JsonHelpers.h"
#include "Utils/AssetPaths.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

namespace Binax {

namespace fs = std::filesystem;
using namespace Serialization::Json;

std::string AudioReverbSerializer::SanitizeFileName(const std::string& name)
{
    std::string out;
    out.reserve(name.size());
    for (char c : name)
    {
        switch (c)
        {
        case '\\': case '/': case ':': case '*': case '?':
        case '"':  case '<': case '>': case '|':
            out.push_back('_');
            break;
        default:
            out.push_back(c);
            break;
        }
    }
    while (!out.empty() && (out.front() == ' ' || out.front() == '.'))
        out.erase(out.begin());
    while (!out.empty() && (out.back() == ' ' || out.back() == '.'))
        out.pop_back();
    if (out.empty())
        out = "Default";
    return out;
}

std::string AudioReverbSerializer::MakeFileName(const std::string& presetName)
{
    return std::string(AssetFiles::kAudioReverbPrefix) +
           SanitizeFileName(presetName) +
           std::string(AssetFiles::kAudioReverbExt);
}

bool AudioReverbSerializer::IsReverbZoneFileName(const std::string& fileName)
{
    const std::string prefix = AssetFiles::kAudioReverbPrefix;
    if (fileName.size() <= prefix.size())
        return false;
    if (fileName.compare(0, prefix.size(), prefix) != 0)
        return false;

    std::string ext = Paths::ToUtf8(Paths::FromUtf8(fileName).extension());
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == AssetFiles::kAudioReverbExt;
}

bool AudioReverbSerializer::Save(const AudioReverbSettings& settings,
                                 const std::string& filepath)
{
    AudioReverbSettings s = settings;
    s.Clamp();

nlohmann::json j;
    j["format"]          = "bxcfg";
    j["version"]          = kVersion;
    j["name"]             = s.Name;
    j["room"]             = s.Room;
    j["roomHF"]           = s.RoomHF;
    j["decayTime"]        = s.DecayTime;
    j["decayHFRatio"]     = s.DecayHFRatio;
    j["reflections"]      = s.Reflections;
    j["reflectionsDelay"] = s.ReflectionsDelay;
    j["reverb"]           = s.Reverb;
    j["reverbDelay"]      = s.ReverbDelay;
    j["diffusion"]        = s.Diffusion;
    j["density"]          = s.Density;
    j["hfReference"]      = s.HFReference;
    j["wetMix"]           = s.WetMix;

    const fs::path path = Paths::FromUtf8(filepath);
    std::error_code ec;
    if (path.has_parent_path())
        fs::create_directories(path.parent_path(), ec);

    std::ofstream file(path);
    if (!file.is_open())
    {
        BINAX_LOG_ERROR("AudioReverb: cannot write '{}'", filepath);
        return false;
    }

    file << j.dump(4);
    file.flush();
    const bool ok = file.good();
    if (ok)
        BINAX_LOG_INFO("AudioReverb: saved preset '{}' -> {}", s.Name, filepath);
    else
        BINAX_LOG_ERROR("AudioReverb: write failed for '{}'", filepath);
    return ok;
}

bool AudioReverbSerializer::Load(AudioReverbSettings& settings,
                                 const std::string& filepath)
{
    std::ifstream file(Paths::FromUtf8(filepath));
    if (!file.is_open())
    {
        BINAX_LOG_WARN("AudioReverb: cannot open '{}'", filepath);
        return false;
    }

    nlohmann::json j;
    try
    {
        file >> j;
    }
    catch (const std::exception& e)
    {
        BINAX_LOG_ERROR("AudioReverb '{}': parse error: {}", filepath, e.what());
        return false;
    }

    if (!j.is_object() || j.value("format", std::string{}) != "bxcfg" ||
        Int(j, "version", 0) != kVersion)
    {
        BINAX_LOG_ERROR("AudioReverb '{}': unsupported version", filepath);
        return false;
    }

    AudioReverbSettings s;
    s.Name = String(j, "name");
    if (s.Name.empty())
        s.Name = Paths::ToUtf8(Paths::FromUtf8(filepath).stem());

    s.Room             = Number(j, "room",             s.Room);
    s.RoomHF           = Number(j, "roomHF",           s.RoomHF);
    s.DecayTime        = Number(j, "decayTime",        s.DecayTime);
    s.DecayHFRatio     = Number(j, "decayHFRatio",     s.DecayHFRatio);
    s.Reflections      = Number(j, "reflections",      s.Reflections);
    s.ReflectionsDelay = Number(j, "reflectionsDelay", s.ReflectionsDelay);
    s.Reverb           = Number(j, "reverb",           s.Reverb);
    s.ReverbDelay      = Number(j, "reverbDelay",      s.ReverbDelay);
    s.Diffusion        = Number(j, "diffusion",        s.Diffusion);
    s.Density          = Number(j, "density",          s.Density);
    s.HFReference      = Number(j, "hfReference",      s.HFReference);
    s.WetMix           = Number(j, "wetMix",           s.WetMix);

    s.Clamp();
    settings = std::move(s);
    return true;
}

uint32_t AudioReverbSerializer::SaveAll(const std::vector<AudioReverbSettings>& presets,
                                        const std::string& directory)
{
    const fs::path dir = Paths::FromUtf8(directory);
    uint32_t saved = 0;
    for (const auto& preset : presets)
    {
        if (preset.Name.empty())
            continue;
        const fs::path filePath = dir / Paths::FromUtf8(MakeFileName(preset.Name));
        if (Save(preset, Paths::ToUtf8(filePath)))
            ++saved;
    }
    BINAX_LOG_INFO("AudioReverb: {} preset(s) saved -> {}", saved, directory);
    return saved;
}
}
