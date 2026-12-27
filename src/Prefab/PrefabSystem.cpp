#include "Prefab/PrefabSystem.h"

#include "ECS/Components/EditorCameraComponent.h"
#include "ECS/Components/NameComponent.h"
#include "ECS/Components/ParentComponent.h"
#include "ECS/Components/PostProcessComponent.h"
#include "ECS/Components/PrefabInstanceComponent.h"
#include "ECS/Components/SkyboxComponent.h"
#include "ECS/Components/SystemEntityTag.h"
#include "ECS/Components/Transform.h"
#include "Serialization/SceneSerializer.h"
#include "Utils/Log.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <unordered_map>
#include <unordered_set>

namespace Binax
{
namespace
{

bool IsProtected(entt::registry& registry, entt::entity entity)
{
    return registry.any_of<SystemEntityTag>(entity) ||
           registry.any_of<EditorCameraComponent>(entity) ||
           registry.any_of<SkyboxComponent>(entity) ||
           registry.any_of<PostProcessComponent>(entity);
}

} // namespace

std::uint64_t PrefabSystem::NewInstanceId()
{
    static std::atomic<std::uint64_t> next{[]()
    {
        const std::uint64_t now = static_cast<std::uint64_t>(
            std::chrono::steady_clock::now().time_since_epoch().count());
        // Keep ids positive in JSON tooling, non-zero, and odd so the static
        // counter can simply increment without ever producing zero.
        const std::uint64_t seed = ((now ^ 0x9E3779B97F4A7C15ull) &
                                    0x3FFFFFFFFFFFFFFFull);
        return std::max<std::uint64_t>(seed, 0x10000000ull) | 1ull;
    }()};
    return next.fetch_add(1, std::memory_order_relaxed);
}

entt::entity PrefabSystem::Instantiate(entt::registry& registry,
                                       const std::string& prefabPath,
                                       const glm::vec3& position,
                                       const glm::quat& rotation,
                                       const glm::vec3& scale,
                                       entt::entity parent,
                                       std::string* error)
{
    PrefabAsset asset;
    if (!PrefabAsset::LoadFromFile(prefabPath, asset, error))
    {
        const std::string reason = (error && !error->empty())
                                       ? *error
                                       : std::string("unknown error");
        BINAX_LOG_ERROR("PrefabSystem: failed to instantiate '{}': {}",
                        prefabPath, reason);
        return entt::null;
    }
    asset.SourcePath = NormalizePrefabAssetPath(prefabPath);
    return InstantiateAsset(registry, asset, position, rotation, scale,
                            parent, 0);
}

entt::entity PrefabSystem::InstantiateAsset(entt::registry& registry,
                                             const PrefabAsset& asset,
                                             const glm::vec3& position,
                                             const glm::quat& rotation,
                                             const glm::vec3& scale,
                                             entt::entity parent,
                                             std::uint64_t instanceId)
{
    const PrefabEntityData* rootData = asset.FindEntity(PrefabAsset::kRootId);
    if (!rootData || asset.Entities.empty())
    {
        BINAX_LOG_ERROR("PrefabSystem: asset '{}' has no root entity",
                        asset.SourcePath);
        return entt::null;
    }

    if (instanceId == 0)
    {
        do
        {
            instanceId = NewInstanceId();
        } while (!GetInstanceEntities(registry, instanceId).empty());
    }

    std::vector<entt::entity> created;
    std::unordered_map<int, entt::entity> byPrefabId;
    created.reserve(asset.Entities.size());
    byPrefabId.reserve(asset.Entities.size());

    try
    {
        for (const PrefabEntityData& data : asset.Entities)
        {
            const entt::entity entity = registry.create();
            created.push_back(entity);
            byPrefabId[data.Id] = entity;
        }

        for (std::size_t i = 0; i < asset.Entities.size(); ++i)
        {
            const PrefabEntityData& data = asset.Entities[i];
            entt::entity entity = created[i];
            if (const auto it = byPrefabId.find(data.Id);
                it != byPrefabId.end())
                entity = it->second;
            // ApplyEntityData consumes the scene-entity shape, while
            // PrefabEntityData stores the components object directly.
            nlohmann::json payload;
            payload["components"] = data.Components;
            SceneSerializer::ApplyEntityData(registry, entity, payload);
        }

        for (const PrefabEntityData& data : asset.Entities)
        {
            const entt::entity entity = byPrefabId.at(data.Id);
            PrefabInstanceComponent link;
            link.PrefabPath = NormalizePrefabAssetPath(asset.SourcePath);
            link.PrefabEntityId = data.Id;
            link.InstanceId = instanceId;
            registry.emplace_or_replace<PrefabInstanceComponent>(entity, link);

            if (data.Parent >= 0)
            {
                const auto parentIt = byPrefabId.find(data.Parent);
                if (parentIt != byPrefabId.end())
                    registry.get_or_emplace<ParentComponent>(entity).Parent =
                        parentIt->second;
                else
                    registry.remove<ParentComponent>(entity);
            }
            else
            {
                registry.remove<ParentComponent>(entity);
            }
        }

        const entt::entity root = byPrefabId.at(PrefabAsset::kRootId);
        Transform& rootTransform = registry.get_or_emplace<Transform>(root);
        rootTransform.Position = position;
        rootTransform.Rotation = rotation;
        rootTransform.Scale = scale;
        if (parent != entt::null && registry.valid(parent))
            registry.get_or_emplace<ParentComponent>(root).Parent = parent;

        return root;
    }
    catch (const std::exception& e)
    {
        BINAX_LOG_ERROR("PrefabSystem: failed to instantiate '{}': {}",
                        asset.SourcePath, e.what());
        for (auto it = created.rbegin(); it != created.rend(); ++it)
        {
            if (registry.valid(*it))
                registry.destroy(*it);
        }
        return entt::null;
    }
}

std::uint64_t PrefabSystem::GetInstanceId(const entt::registry& registry,
                                          entt::entity entity)
{
    if (entity == entt::null || !registry.valid(entity))
        return 0;
    const auto* link = registry.try_get<PrefabInstanceComponent>(entity);
    return link ? link->InstanceId : 0;
}

std::vector<entt::entity> PrefabSystem::GetInstanceEntities(
    const entt::registry& registry, std::uint64_t instanceId)
{
    std::vector<entt::entity> out;
    if (instanceId == 0)
        return out;
    for (const entt::entity entity :
         registry.view<const PrefabInstanceComponent>())
    {
        if (registry.get<PrefabInstanceComponent>(entity).InstanceId ==
            instanceId)
            out.push_back(entity);
    }
    return out;
}

entt::entity PrefabSystem::GetRoot(const entt::registry& registry,
                                   entt::entity instanceEntity)
{
    const std::uint64_t id = GetInstanceId(registry, instanceEntity);
    if (id == 0)
        return entt::null;
    for (const entt::entity entity :
         registry.view<const PrefabInstanceComponent>())
    {
        const auto& link = registry.get<PrefabInstanceComponent>(entity);
        if (link.InstanceId == id &&
            link.PrefabEntityId == PrefabAsset::kRootId)
            return entity;
    }
    return entt::null;
}

bool PrefabSystem::Destroy(entt::registry& registry,
                           entt::entity instanceEntity)
{
    const std::uint64_t id = GetInstanceId(registry, instanceEntity);
    if (id == 0)
        return false;

    // Children are collected first, while the registry is still intact.
    std::unordered_map<entt::entity, std::vector<entt::entity>> children;
    for (const entt::entity entity : registry.view<ParentComponent>())
    {
        const entt::entity parent =
            registry.get<ParentComponent>(entity).Parent;
        if (parent != entt::null && parent != entity &&
            registry.valid(parent))
            children[parent].push_back(entity);
    }

    std::unordered_set<entt::entity> doomed;
    std::vector<entt::entity> queue;
    for (const entt::entity entity : GetInstanceEntities(registry, id))
    {
        if (registry.valid(entity) && !IsProtected(registry, entity) &&
            doomed.insert(entity).second)
            queue.push_back(entity);
    }

    for (std::size_t i = 0; i < queue.size(); ++i)
    {
        const auto it = children.find(queue[i]);
        if (it == children.end())
            continue;
        for (const entt::entity child : it->second)
        {
            if (!registry.valid(child) || IsProtected(registry, child))
                continue;
            if (doomed.insert(child).second)
                queue.push_back(child);
        }
    }

    for (const entt::entity entity : queue)
    {
        if (registry.valid(entity))
            registry.destroy(entity);
    }
    return !queue.empty();
}

} // namespace Binax
