#include "Renderer/AnimationClip.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include "Utils/AssetPaths.h"
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <cmath>

namespace Binax {

using nlohmann::json;

void AnimationClip::Rebuild()
{
    ChannelByNode.clear();
    float maxTime = 0.0f;
    for (size_t i = 0; i < Channels.size(); ++i)
    {
        ChannelByNode.emplace(Channels[i].NodeName, i);
        for (const auto& k : Channels[i].Positions) maxTime = std::max(maxTime, k.Time);
        for (const auto& k : Channels[i].Rotations) maxTime = std::max(maxTime, k.Time);
        for (const auto& k : Channels[i].Scales)    maxTime = std::max(maxTime, k.Time);
    }
    if (Duration <= 1e-6f)
        Duration = maxTime;
}

const AnimationChannel* AnimationClip::FindChannel(const std::string& node) const
{
    auto it = ChannelByNode.find(node);
    return it == ChannelByNode.end() ? nullptr : &Channels[it->second];
}

glm::vec3 SampleVec3Keys(const std::vector<AnimationVec3Key>& keys,
                         float t, const glm::vec3& fallback)
{
    if (keys.empty()) return fallback;
    if (t <= keys.front().Time) return keys.front().Value;
    if (t >= keys.back().Time)  return keys.back().Value;
    size_t lo = 0, hi = keys.size() - 1;
    while (hi - lo > 1)
    {
        const size_t mid = (lo + hi) / 2;
        if (keys[mid].Time <= t) lo = mid;
        else                     hi = mid;
    }
    const float span = keys[hi].Time - keys[lo].Time;
    const float f = (span > 1e-8f) ? (t - keys[lo].Time) / span : 0.0f;
    return glm::mix(keys[lo].Value, keys[hi].Value, f);
}

glm::quat SampleQuatKeys(const std::vector<AnimationQuatKey>& keys,
                         float t, const glm::quat& fallback)
{
    if (keys.empty()) return fallback;
    if (t <= keys.front().Time) return keys.front().Value;
    if (t >= keys.back().Time)  return keys.back().Value;
    size_t lo = 0, hi = keys.size() - 1;
    while (hi - lo > 1)
    {
        const size_t mid = (lo + hi) / 2;
        if (keys[mid].Time <= t) lo = mid;
        else                     hi = mid;
    }
    const float span = keys[hi].Time - keys[lo].Time;
    const float f = (span > 1e-8f) ? (t - keys[lo].Time) / span : 0.0f;
    return glm::normalize(glm::slerp(keys[lo].Value, keys[hi].Value, f));
}

AnimationLibrary& AnimationLibrary::Get()
{
    static AnimationLibrary instance;
    return instance;
}

AnimationHandle AnimationLibrary::Add(const std::string& name, AnimationClip clip)
{
    clip.Name = name;
    clip.Rebuild();
    auto it = m_ByName.find(name);
    if (it != m_ByName.end())
    {
        m_Clips[it->second] = std::move(clip);
        return it->second;
    }
    AnimationHandle h = (AnimationHandle)m_Clips.size();
    m_Clips.push_back(std::move(clip));
    m_ByName[name] = h;
    return h;
}

AnimationHandle AnimationLibrary::Find(const std::string& name) const
{
    auto it = m_ByName.find(name);
    return it == m_ByName.end() ? kInvalidAnimation : it->second;
}

void AnimationLibrary::Clear()
{
    m_Clips.clear();
    m_ByName.clear();
}

bool AnimationLibrary::Save(AnimationHandle h, const std::string& filepath) const
{
    if (!IsValid(h))
        return false;
    const AnimationClip& c = m_Clips[h];

    json j;
    j["version"] = 1;
    j["name"] = c.Name;
    j["duration"] = c.Duration;
    j["ticksPerSecond"] = c.TicksPerSecond;
    j["channels"] = json::array();
    for (const auto& ch : c.Channels)
    {
        json jc;
        jc["node"] = ch.NodeName;
        jc["positions"] = json::array();
        for (const auto& k : ch.Positions)
            jc["positions"].push_back({ k.Time, k.Value.x, k.Value.y, k.Value.z });
        jc["rotations"] = json::array();
        for (const auto& k : ch.Rotations)
            jc["rotations"].push_back({ k.Time, k.Value.w, k.Value.x, k.Value.y, k.Value.z });
        jc["scales"] = json::array();
        for (const auto& k : ch.Scales)
            jc["scales"].push_back({ k.Time, k.Value.x, k.Value.y, k.Value.z });
        j["channels"].push_back(std::move(jc));
    }

    const std::filesystem::path path = Paths::FromUtf8(filepath);
    std::error_code ec;
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream file(path);
    if (!file.is_open())
    {
        BINAX_LOG_ERROR("Animation: cannot write '{}'", filepath);
        return false;
    }
    file << j.dump(2);
    file.flush();
    return file.good();
}

bool AnimationLibrary::Load(const std::string& filepath)
{
    std::ifstream file(Paths::FromUtf8(filepath));
    if (!file.is_open())
        return false;
    json j;
    try { file >> j; }
    catch (const std::exception& e)
    {
        BINAX_LOG_ERROR("Animation '{}': parse error: {}", filepath, e.what());
        return false;
    }
    if (!j.is_object() || !j.contains("channels") || !j["channels"].is_array())
    {
        BINAX_LOG_ERROR("Animation '{}': invalid structure", filepath);
        return false;
    }

    AnimationClip c;
    c.Name = j.value("name", std::string{});
    if (c.Name.empty())
        c.Name = Paths::ToUtf8(Paths::FromUtf8(filepath).stem());
    c.Duration = j.value("duration", 0.0f);
    c.TicksPerSecond = j.value("ticksPerSecond", 25.0f);

    for (const auto& jc : j["channels"])
    {
        AnimationChannel ch;
        ch.NodeName = jc.value("node", std::string{});
        if (jc.contains("positions") && jc["positions"].is_array())
            for (const auto& k : jc["positions"])
                if (k.is_array() && k.size() == 4)
                    ch.Positions.push_back({ k[0].get<float>(),
                        glm::vec3(k[1].get<float>(), k[2].get<float>(), k[3].get<float>()) });
        if (jc.contains("rotations") && jc["rotations"].is_array())
            for (const auto& k : jc["rotations"])
                if (k.is_array() && k.size() == 5)
                    ch.Rotations.push_back({ k[0].get<float>(),
                        glm::quat(k[1].get<float>(), k[2].get<float>(),
                                  k[3].get<float>(), k[4].get<float>()) });
        if (jc.contains("scales") && jc["scales"].is_array())
            for (const auto& k : jc["scales"])
                if (k.is_array() && k.size() == 4)
                    ch.Scales.push_back({ k[0].get<float>(),
                        glm::vec3(k[1].get<float>(), k[2].get<float>(), k[3].get<float>()) });
        c.Channels.push_back(std::move(ch));
    }

    const std::string name = c.Name;
    Add(name, std::move(c));
    return true;
}

uint32_t AnimationLibrary::LoadAll(const std::string& directory)
{
    uint32_t loaded = 0;
    std::error_code ec;
    const std::filesystem::path dir = Paths::FromUtf8(directory);
    if (!std::filesystem::exists(dir, ec) || ec ||
        !std::filesystem::is_directory(dir, ec))
        return 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
    {
        if (ec) break;
        std::error_code fec;
        if (!entry.is_regular_file(fec) || fec) continue;
        if (entry.path().extension() != AssetFiles::kAnimationExt) continue;
        if (Load(Paths::ToUtf8(entry.path()))) ++loaded;
    }
    BINAX_LOG_INFO("Animations loaded from {}: {}", directory, loaded);
    return loaded;
}

}