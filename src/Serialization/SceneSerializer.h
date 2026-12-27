#pragma once

#include <entt/entt.hpp>
#include <nlohmann/json.hpp>
#include <string>

namespace Binax
{

class SceneSerializer
{
public:
    static constexpr int kSceneVersion = 4;
    static void SerializeToFile(entt::registry &registry, const std::string &filepath);
    static void Serialize(entt::registry &registry, const std::string &filepath)
    {
        SerializeToFile(registry, filepath);
    }
    static bool Deserialize(entt::registry &registry, const std::string &filepath);
    static std::string SerializeToString(entt::registry& registry);
    static bool DeserializeFromString(entt::registry& registry,
                                      const std::string& json_string);

    // Shared entity payload codec. Also used by the prefab serializer so that
    // asset references (mesh/material names, animator clips, script properties)
    // resolve exactly like in a level.
    static void SerializeEntity(entt::registry &registry,
                                entt::entity entity,
                                nlohmann::json &outJson);
    static void ApplyEntityData(entt::registry& registry,
                                entt::entity entity,
                                const nlohmann::json& json);

private:
    static nlohmann::json BuildSceneJson(entt::registry &registry);
};

}
