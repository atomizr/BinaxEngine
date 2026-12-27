#pragma once

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include "Prefab/PrefabAsset.h"

namespace Binax
{

// Runtime prefab API. Instantiate creates a brand-new entity hierarchy from a
// .bxprefab file; Destroy removes the complete hierarchy of one instance.
class PrefabSystem
{
public:
    // The root transform is overridden by position/rotation/scale. When parent
    // is valid, the transform is local to it. Returns entt::null on failure.
    static entt::entity Instantiate(
        entt::registry& registry,
        const std::string& prefabPath,
        const glm::vec3& position = glm::vec3(0.0f),
        const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
        const glm::vec3& scale = glm::vec3(1.0f),
        entt::entity parent = entt::null,
        std::string* error = nullptr);

    // Same as Instantiate, for an asset that is already loaded. SourcePath is
    // stored in the instance link, so set it when constructing assets by hand.
    static entt::entity InstantiateAsset(
        entt::registry& registry,
        const PrefabAsset& asset,
        const glm::vec3& position = glm::vec3(0.0f),
        const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
        const glm::vec3& scale = glm::vec3(1.0f),
        entt::entity parent = entt::null,
        std::uint64_t instanceId = 0);

    // Destroys all entities belonging to the instance of instanceEntity,
    // including children attached to the instance at runtime. Protected
    // system entities are never destroyed. Returns true if anything was
    // removed.
    static bool Destroy(entt::registry& registry, entt::entity instanceEntity);

    static std::uint64_t GetInstanceId(const entt::registry& registry,
                                       entt::entity entity);
    static entt::entity GetRoot(const entt::registry& registry,
                                entt::entity instanceEntity);
    static std::vector<entt::entity> GetInstanceEntities(
        const entt::registry& registry, std::uint64_t instanceId);

    // Generates a process-wide unique, non-zero id (scene restores may carry
    // their own saved ids).
    static std::uint64_t NewInstanceId();
};

}
