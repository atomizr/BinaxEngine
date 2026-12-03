#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>

namespace Binax {

using SkeletonHandle = uint32_t;
constexpr SkeletonHandle kInvalidSkeleton = 0xFFFFFFFFu;

struct SkeletonNode
{
    std::string Name;
    int       Parent = -1;
    glm::mat4 Local{ 1.0f };
    glm::vec3 DefaultPosition{ 0.0f };
    glm::quat DefaultRotation{ 1.0f, 0.0f, 0.0f, 0.0f };
    glm::vec3 DefaultScale{ 1.0f };
};

struct SkeletonBone
{
    std::string Name;
    int       Node = -1;
    glm::mat4 Offset{ 1.0f };
};

struct SkeletonAsset
{
    std::string Name;
    glm::mat4   GlobalInverse{ 1.0f };
    std::vector<SkeletonNode> Nodes;
    std::vector<SkeletonBone> Bones;
    std::unordered_map<std::string, int> NodeByName;
    std::vector<glm::mat4> BindPalette;

    void Rebuild();
};

class SkeletonLibrary
{
public:
    static SkeletonLibrary& Get();

    SkeletonHandle Add(const std::string& name, SkeletonAsset asset);
    SkeletonHandle Find(const std::string& name) const;
    bool IsValid(SkeletonHandle h) const { return h < m_Assets.size(); }
    const SkeletonAsset& Get(SkeletonHandle h) const { return m_Assets[h]; }
    const std::string& GetName(SkeletonHandle h) const { return m_Assets[h].Name; }
    uint32_t GetCount() const { return (uint32_t)m_Assets.size(); }
    void Clear();

    bool Save(SkeletonHandle h, const std::string& filepath) const;
    bool Load(const std::string& filepath);
    uint32_t LoadAll(const std::string& directory);
    uint32_t SaveAll(const std::string& directory) const;

private:
    SkeletonLibrary() = default;
    std::vector<SkeletonAsset> m_Assets;
    std::unordered_map<std::string, SkeletonHandle> m_ByName;
};

}