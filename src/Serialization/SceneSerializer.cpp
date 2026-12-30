#include "SceneSerializer.h"
#include "Serialization/JsonHelpers.h"
#include "ECS/Components/SystemEntityTag.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/NameComponent.h"
#include "ECS/Components/MeshComponent.h"
#include "ECS/Components/MaterialComponent.h"
#include "ECS/Components/ParentComponent.h"
#include "ECS/Components/AnimatorComponent.h"
#include "ECS/Components/ScriptComponent.h"
#include "ECS/Components/EditorCameraComponent.h"
#include "ECS/Components/SkyboxComponent.h"
#include "ECS/Components/PrefabInstanceComponent.h"
#include "Serialization/PropertySerializer.h"
#include "Serialization/MeshCache.h"
#include "Reflect/ComponentRegistry.h"
#include "Renderer/MeshLibrary.h"
#include "Renderer/MaterialLibrary.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"

#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <unordered_map>
#include <filesystem>

namespace Binax
{

using namespace Serialization::Json;




static bool ValidateSceneJson(const nlohmann::json& root)
{
    if (!root.is_object())
        return false;

    const auto version = root.find("version");
    if (version == root.end() || !version->is_number_integer())
        return false;

    const auto entities = root.find("entities");
    if (entities != root.end())
    {
        if (!entities->is_array())
            return false;
        for (const auto& ej : *entities)
            if (!ej.is_object())
                return false;
    }

    return true;
}

static bool IsSerializableSceneEntity(entt::registry &registry, entt::entity entity)
{
    if (entity == entt::null || !registry.valid(entity))
        return false;
    if (registry.any_of<SystemEntityTag>(entity))
        return false;
    if (registry.any_of<EditorCameraComponent>(entity))
        return false;
    if (!registry.any_of<Transform>(entity) &&
        !registry.any_of<SkyboxComponent>(entity))
        return false;
    return true;
}
static bool HasSerializedPayload(const nlohmann::json &entityJson)
{
    const auto it = entityJson.find("components");
    return it != entityJson.end() && it->is_object() && !it->empty();
}

void SceneSerializer::SerializeToFile(entt::registry &registry, const std::string &filepath)
{
    const nlohmann::json root = BuildSceneJson(registry);
    const std::string json = root.dump(4);
    std::ofstream file(Paths::FromUtf8(filepath));
    if (!file.is_open())
    {
        BINAX_LOG_ERROR("Failed to save level to {0}", filepath);
        return;
    }

    file << json;
    file.flush();
    const bool writeOk = file.good();
    file.close();

    if (!writeOk)
    {
        BINAX_LOG_ERROR("Failed to write level to {0}", filepath);
        return;
    }

    BINAX_LOG_INFO("Level saved to {0} (v{1}, {2} entities, {3} materials)",
                   filepath, kSceneVersion, root["entities"].size(),
                   MaterialLibrary::Get().GetMaterialCount());
}

std::string SceneSerializer::SerializeToString(entt::registry &registry)
{
    return BuildSceneJson(registry).dump();
}
nlohmann::json SceneSerializer::BuildSceneJson(entt::registry &registry)
{
    nlohmann::json root;
    root["version"] = kSceneVersion;
    root["entities"] = nlohmann::json::array();
    std::vector<entt::entity> entities;
    std::vector<nlohmann::json> payloads;
    entities.reserve(64);
    payloads.reserve(64);
    for (auto entity : registry.storage<entt::entity>())
    {
        if (!IsSerializableSceneEntity(registry, entity))
            continue;
        nlohmann::json entityJson;
        SerializeEntity(registry, entity, entityJson);
        if (!HasSerializedPayload(entityJson))
            continue;
        entities.push_back(entity);
        payloads.push_back(std::move(entityJson));
    }
    std::unordered_map<entt::entity, int> ids;
    ids.reserve(entities.size());
    for (size_t i = 0; i < entities.size(); ++i)
        ids[entities[i]] = static_cast<int>(i);
    for (size_t i = 0; i < entities.size(); ++i)
    {
        nlohmann::json &entityJson = payloads[i];
        entityJson["id"] = static_cast<int>(i);
        const entt::entity entity = entities[i];
        if (const auto *pc = registry.try_get<ParentComponent>(entity))
        {
            const auto it = ids.find(pc->Parent);
            if (it != ids.end() && pc->Parent != entity)
                entityJson["parent"] = it->second;
        }
        if (const auto *link =
                registry.try_get<PrefabInstanceComponent>(entity))
        {
            // Instances are stored as snapshots: their current components are
            // already in the entity payload above, and this block keeps the
            // asset link plus the local prefab id for inspector/runtime use.
            entityJson["prefab"] = {
                {"path", link->PrefabPath},
                {"instance", link->InstanceId},
                {"entity", link->PrefabEntityId},
                {"root", link->PrefabEntityId == 0}
            };
        }
        root["entities"].push_back(std::move(entityJson));
    }
    return root;
}

bool SceneSerializer::Deserialize(entt::registry& registry, const std::string& filepath)
{
    std::ifstream file(Paths::FromUtf8(filepath));
    if (!file.is_open())
    {
        BINAX_LOG_ERROR("Failed to open level file '{0}'", filepath);
        return false;
    }

    std::stringstream ss;
    ss << file.rdbuf();
    file.close();

    return DeserializeFromString(registry, ss.str());
}




bool SceneSerializer::DeserializeFromString(entt::registry& registry,
                                            const std::string& json_string)
{
    nlohmann::json root;
    try
    {
        root = nlohmann::json::parse(json_string);
    }
    catch (const std::exception& e)
    {
        BINAX_LOG_ERROR("Failed to parse level JSON: {0}", e.what());
        return false;
    }

    if (!ValidateSceneJson(root))
    {
        BINAX_LOG_ERROR("Level JSON has invalid structure (expected object with "
                        "integer 'version' and array of objects 'entities')");
        return false;
    }

    const int fileVersion = root["version"].get<int>();
    if (fileVersion != kSceneVersion)
    {
        BINAX_LOG_ERROR("Level version {0} != engine version {1}. "
                        "Re-save the level with the current engine.",
                        fileVersion, kSceneVersion);
        return false;
    }

    
    
    const std::string backup = SerializeToString(registry);

    
    std::vector<entt::entity> toDestroy;
    for (auto e : registry.storage<entt::entity>())
    {
        if (!registry.any_of<SystemEntityTag>(e))
            toDestroy.push_back(e);
    }
    for (auto e : toDestroy)
        registry.destroy(e);

    const auto entitiesIt = root.find("entities");
    if (entitiesIt == root.end() || entitiesIt->empty())
        return true;

    std::vector<std::pair<entt::entity, const nlohmann::json*>> created;
    created.reserve(entitiesIt->size());

    std::unordered_map<int, entt::entity> byId;
    byId.reserve(entitiesIt->size());

    int fallbackId = 0;
    for (const auto &entityJson : *entitiesIt)
    {
        const entt::entity entity = registry.create();
        int localId = Int(entityJson, "id", -1);
        if (localId < 0 || byId.find(localId) != byId.end())
        {
            while (byId.find(fallbackId) != byId.end())
                ++fallbackId;
            localId = fallbackId++;
        }
        byId[localId] = entity;
        created.emplace_back(entity, &entityJson);
    }

    bool applyOk = true;
    try
    {
        for (auto& [entity, entityJson] : created)
            ApplyEntityData(registry, entity, *entityJson);
    }
    catch (const std::exception& e)
    {
        BINAX_LOG_ERROR("Failed to load entities from JSON: {0}", e.what());
        applyOk = false;
    }

    if (!applyOk)
    {
        
        static thread_local bool s_IsRestoring = false;
        if (s_IsRestoring)
        {
            BINAX_LOG_CRITICAL("Restore-from-backup also failed — scene is broken");
            return false;
        }

        BINAX_LOG_WARN("Restoring previous scene after failed load");
        s_IsRestoring = true;
        const bool restored = DeserializeFromString(registry, backup);
        s_IsRestoring = false;

        if (!restored)
            BINAX_LOG_CRITICAL("Restore-from-backup failed — scene is broken");
        return false;
    }

    for (auto &[entity, entityJson] : created)
    {
        const int parentId = Int(*entityJson, "parent", -1);
        if (parentId < 0)
            continue;
        const auto it = byId.find(parentId);
        if (it == byId.end() || it->second == entity || !registry.valid(it->second))
            continue;
        bool cycle = false;
        entt::entity cursor = it->second;
        int guard = 0;
        while (cursor != entt::null && registry.valid(cursor) && guard++ < 64)
        {
            if (cursor == entity)
            {
                cycle = true;
                break;
            }
            const auto *pc = registry.try_get<ParentComponent>(cursor);
            if (!pc || pc->Parent == entt::null)
                break;
            cursor = pc->Parent;
        }
        if (cycle)
        {
            BINAX_LOG_WARN("Level: parent cycle for entity {0} - link skipped",
                           static_cast<uint32_t>(entity));
            continue;
        }
        registry.emplace_or_replace<ParentComponent>(entity,
                                                     ParentComponent{it->second});
    }

    for (auto &[entity, entityJson] : created)
    {
        const auto prefabIt = entityJson->find("prefab");
        if (prefabIt == entityJson->end() || !prefabIt->is_object())
            continue;
        const std::string prefabPath = String(*prefabIt, "path");
        std::uint64_t instanceId = 0;
        if (const auto instanceIt = prefabIt->find("instance");
            instanceIt != prefabIt->end() && instanceIt->is_number_unsigned())
            instanceId = instanceIt->get<std::uint64_t>();
        else if (instanceIt != prefabIt->end() &&
                 instanceIt->is_number_integer())
        {
            const long long raw = instanceIt->get<long long>();
            if (raw > 0)
                instanceId = static_cast<std::uint64_t>(raw);
        }
        const int prefabEntityId = Int(*prefabIt, "entity", -1);
        if (prefabPath.empty() || instanceId == 0 || prefabEntityId < 0)
        {
            BINAX_LOG_WARN("Level: invalid prefab link on entity {} - ignored",
                           static_cast<uint32_t>(entity));
            continue;
        }
        PrefabInstanceComponent link;
        link.PrefabPath = prefabPath;
        link.InstanceId = instanceId;
        link.PrefabEntityId = prefabEntityId;
        registry.emplace_or_replace<PrefabInstanceComponent>(entity,
                                                              std::move(link));
    }

    MeshLibrary::Get().Flush();

    return true;
}




void SceneSerializer::SerializeEntity(entt::registry& registry,
                                      entt::entity entity,
                                      nlohmann::json& outJson)
{
    outJson["components"] = Serialization::PropertySerializer::SerializeEntity(registry, entity);

    if (registry.any_of<MeshComponent>(entity))
    {
        const auto& mc = registry.get<MeshComponent>(entity);
        const std::string name = MeshLibrary::Get().IsValid(mc.MeshId)
                                     ? MeshLibrary::Get().GetName(mc.MeshId)
                                     : std::string{};

        auto& mcJson = outJson["components"]["Mesh Component"];
        mcJson["MeshName"] = name;
        if (!mc.SourcePath.empty())
            mcJson["MeshSourcePath"] = mc.SourcePath;
    }

    if (registry.any_of<MaterialComponent>(entity))
    {
        auto h = registry.get<MaterialComponent>(entity).MaterialId;
        const std::string name = MaterialLibrary::Get().IsValid(h)
                                     ? MaterialLibrary::Get().GetName(h)
                                     : std::string{};
        outJson["components"]["Material"]["MaterialName"] = name;
    }
    if (registry.any_of<AnimatorComponent>(entity))
    {
        const auto &ac = registry.get<AnimatorComponent>(entity);
        auto &acJson = outJson["components"]["Animator"];
        acJson["Clips"] = ac.ClipNames;
        acJson["Controller"] = ac.ControllerName;
    }
    if (registry.any_of<ScriptComponent>(entity))
    {
        const auto &sc = registry.get<ScriptComponent>(entity);
        auto &scJson = outJson["components"]["Script"];
        scJson["Properties"] = nlohmann::json::array();
        for (const auto &p : sc.Properties)
        {
            nlohmann::json pj;
            pj["name"] = p.Name;
            pj["type"] = static_cast<int>(p.Type);
            switch (p.Type)
            {
            case ScriptPropertyType::Bool:
                pj["value"] = p.BoolValue;
                break;
            case ScriptPropertyType::Int:
                pj["value"] = p.IntValue;
                break;
            case ScriptPropertyType::Float:
                pj["value"] = p.FloatValue;
                break;
            case ScriptPropertyType::Vec3:
            case ScriptPropertyType::Color3:
                pj["value"] = {p.Vec3Value.x, p.Vec3Value.y, p.Vec3Value.z};
                break;
            case ScriptPropertyType::String:
                pj["value"] = p.StringValue;
                break;
            }
            scJson["Properties"].push_back(std::move(pj));
        }
    }
}

void SceneSerializer::ApplyEntityData(entt::registry& registry,
                                      entt::entity entity,
                                      const nlohmann::json& json)
{
    if (json.contains("components") && json["components"].is_object())
    {
        Serialization::PropertySerializer::DeserializeEntity(registry, entity, json["components"]);

        const auto& c = json["components"];

        if (c.contains("Mesh Component") && registry.any_of<MeshComponent>(entity))
        {
            const auto& mcJson = c["Mesh Component"];
            const std::string name    = String(mcJson, "MeshName");
            const std::string srcPath = String(mcJson, "MeshSourcePath");

            auto& mc = registry.get<MeshComponent>(entity);
            mc.SourcePath = srcPath;

            if (!name.empty())
            {
                MeshHandle h = MeshLibrary::Get().Find(name);

                
                
                
                
                
                if (h == kInvalidMesh && !srcPath.empty())
                {
                    std::vector<Vertex> verts;
                    std::vector<uint32_t> idx;
                    MeshSkinData skin;
                    if (MeshCache::Load(Paths::Resolve(srcPath), verts, idx, &skin) &&
                        !verts.empty() && !idx.empty())
                    {
                        h = MeshLibrary::Get().Add(name, verts, idx, skin);
                        BINAX_LOG_INFO("Level: loaded mesh '{}' from cache{}",
                                       name, skin.HasSkin ? " (skinned)" : "");
                    }
                }

                mc.MeshId = h;
                if (h == kInvalidMesh)
                    BINAX_LOG_WARN("Level: unknown mesh '{}' (cache missing at '{}')",
                                   name, srcPath);
            }
        }

        if (c.contains("Material") && registry.any_of<MaterialComponent>(entity))
        {
            auto name = String(c["Material"], "MaterialName");
            if (!name.empty())
            {
                MaterialHandle h = MaterialLibrary::Get().Find(name);
                registry.get<MaterialComponent>(entity).MaterialId = h;
                if (h == kInvalidMaterial)
                    BINAX_LOG_WARN("Level: unknown material '{}' (.bxmat not found?)", name);
            }
        }
        if (c.contains("Animator") && registry.any_of<AnimatorComponent>(entity))
        {
            auto &ac = registry.get<AnimatorComponent>(entity);
            ac.ClipNames.clear();
            ac.Clips.clear();
            const auto &acJson = c["Animator"];
            ac.ControllerName = acJson.value("Controller", std::string{});
            // Force a fresh runtime bind (parameters, default state).
            ac.Runtime = AnimatorRuntime{};
            if (acJson.contains("Clips") && acJson["Clips"].is_array())
            {
                for (const auto &cj : acJson["Clips"])
                    if (cj.is_string())
                        ac.ClipNames.push_back(cj.get<std::string>());
            }
            ac.Skeleton = SkeletonLibrary::Get().Find(ac.SkeletonName);
            ac.Time = 0.0f;
            if (ac.CurrentClip < 0 || ac.CurrentClip >= (int)ac.ClipNames.size())
                ac.CurrentClip = 0;
        }
        if (c.contains("Script") && registry.any_of<ScriptComponent>(entity))
        {
            auto &sc = registry.get<ScriptComponent>(entity);
            sc.Properties.clear();
            const auto &scJson = c["Script"];
            if (scJson.contains("Properties") && scJson["Properties"].is_array())
            {
                for (const auto &pj : scJson["Properties"])
                {
                    if (!pj.is_object())
                        continue;
                    ScriptProperty p;
                    p.Name = String(pj, "name");
                    const int t = Int(pj, "type", static_cast<int>(ScriptPropertyType::Float));
                    if (t < static_cast<int>(ScriptPropertyType::Bool) ||
                        t > static_cast<int>(ScriptPropertyType::String))
                        continue;
                    p.Type = static_cast<ScriptPropertyType>(t);
                    const nlohmann::json v = pj.value("value", nlohmann::json());
                    switch (p.Type)
                    {
                    case ScriptPropertyType::Bool:
                        if (v.is_boolean())
                            p.BoolValue = v.get<bool>();
                        break;
                    case ScriptPropertyType::Int:
                        if (v.is_number_integer())
                            p.IntValue = v.get<int>();
                        break;
                    case ScriptPropertyType::Float:
                        if (v.is_number())
                            p.FloatValue = v.get<float>();
                        break;
                    case ScriptPropertyType::Vec3:
                    case ScriptPropertyType::Color3:
                        if (v.is_array() && v.size() >= 3 &&
                            v[0].is_number() && v[1].is_number() && v[2].is_number())
                            p.Vec3Value = glm::vec3(v[0].get<float>(), v[1].get<float>(), v[2].get<float>());
                        break;
                    case ScriptPropertyType::String:
                        if (v.is_string())
                            p.StringValue = v.get<std::string>();
                        break;
                    }
                    sc.Properties.push_back(std::move(p));
                }
            }
        }
    }

    if (!registry.any_of<Transform>(entity))
        registry.emplace<Transform>(entity);

    if (!registry.any_of<NameComponent>(entity))
    {
        registry.emplace<NameComponent>(entity,
            "Entity " + std::to_string(static_cast<uint32_t>(entity)));
    }
}

} 
