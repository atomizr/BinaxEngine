#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>

namespace Binax {

using AnimationHandle = uint32_t;
constexpr AnimationHandle kInvalidAnimation = 0xFFFFFFFFu;

struct AnimationVec3Key
{
    float     Time = 0.0f;
    glm::vec3 Value{ 0.0f };
};

struct AnimationQuatKey
{
    float     Time = 0.0f;
    glm::quat Value{ 1.0f, 0.0f, 0.0f, 0.0f };
};

struct AnimationChannel
{
    std::string NodeName;
    std::vector<AnimationVec3Key> Positions;
    std::vector<AnimationQuatKey> Rotations;
    std::vector<AnimationVec3Key> Scales;
};

struct AnimationClip
{
    std::string Name;
    float Duration = 0.0f;
    float TicksPerSecond = 25.0f;
    std::vector<AnimationChannel> Channels;
    std::unordered_map<std::string, size_t> ChannelByNode;

    void Rebuild();
    const AnimationChannel* FindChannel(const std::string& node) const;
};

glm::vec3 SampleVec3Keys(const std::vector<AnimationVec3Key>& keys,
                         float t, const glm::vec3& fallback);
glm::quat SampleQuatKeys(const std::vector<AnimationQuatKey>& keys,
                         float t, const glm::quat& fallback);

class AnimationLibrary
{
public:
    static AnimationLibrary& Get();

    AnimationHandle Add(const std::string& name, AnimationClip clip);
    AnimationHandle Find(const std::string& name) const;
    bool IsValid(AnimationHandle h) const { return h < m_Clips.size(); }
    const AnimationClip& Get(AnimationHandle h) const { return m_Clips[h]; }
    const std::string& GetName(AnimationHandle h) const { return m_Clips[h].Name; }
    uint32_t GetCount() const { return (uint32_t)m_Clips.size(); }
    void Clear();

    bool Save(AnimationHandle h, const std::string& filepath) const;
    bool Load(const std::string& filepath);
    uint32_t LoadAll(const std::string& directory);

private:
    AnimationLibrary() = default;
    std::vector<AnimationClip> m_Clips;
    std::unordered_map<std::string, AnimationHandle> m_ByName;
};

}