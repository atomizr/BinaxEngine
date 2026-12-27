#pragma once

#include <entt/entt.hpp>
#include <nlohmann/json.hpp>

#include <string>

namespace Binax
{

// Editor/runtime authoring helpers. Runtime spawning lives in PrefabSystem.
class PrefabSerializer
{
public:
    // Captures rootEntity and all of its serializable descendants into a
    // .bxprefab file. On success the captured entities become an instance of
    // the new file (their old prefab links are replaced).
    static bool SaveFromEntity(entt::registry& registry, entt::entity rootEntity,
                               const std::string& filepath,
                               std::string* error = nullptr,
                               int* outEntityCount = nullptr);
};

}
