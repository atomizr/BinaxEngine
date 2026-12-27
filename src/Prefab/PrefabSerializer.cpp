#include "Prefab/PrefabSerializer.h"

#include "ECS/Components/EditorCameraComponent.h"
#include "ECS/Components/NameComponent.h"
#include "ECS/Components/ParentComponent.h"
#include "ECS/Components/PostProcessComponent.h"
#include "ECS/Components/PrefabInstanceComponent.h"
#include "ECS/Components/SkyboxComponent.h"
#include "ECS/Components/SystemEntityTag.h"
#include "ECS/Components/Transform.h"
#include "Prefab/PrefabAsset.h"
#include "Prefab/PrefabSystem.h"
#include "Serialization/SceneSerializer.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"

#include <filesystem>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Binax
{
namespace
{

bool CanCapture(entt::registry& registry, entt::entity entity)
{
    if (entity == entt::null || !registry.valid(entity))
        return false;
    if (!registry.any_of<Transform>(entity))
        return false;
    return !registry.any_of<SystemEntityTag>(entity) &&
           !registry.any_of<EditorCameraComponent>(entity) &&
           !registry.any_of<SkyboxComponent>(entity) &&
           !registry.any_of<PostProcessComponent>(entity);
}

} // namespace

bool PrefabSerializer::SaveFromEntity(entt::registry& registry,
                                      entt::entity rootEntity,
                                      const std::string& filepath,
                                      std::string* error,
                                      int* outEntityCount)
{
    if (outEntityCount)
        *outEntityCount = 0;
    if (!CanCapture(registry, rootEntity))
    {
        if (error)
            *error = "only ordinary Transform entities can be saved as a prefab";
        return false;
    }
    if (filepath.empty())
    {
        if (error)
            *error = "prefab destination path is empty";
        return false;
    }

    std::unordered_map<entt::entity, std::vector<entt::entity>> children;
    for (const entt::entity entity : registry.view<ParentComponent>())
    {
        const entt::entity parent =
            registry.get<ParentComponent>(entity).Parent;
        if (parent != entt::null && parent != entity &&
            registry.valid(parent))
            children[parent].push_back(entity);
    }

    struct QueueItem
    {
        entt::entity Entity = entt::null;
        int ParentId = -1;
        bool Include = false;
    };

    std::vector<QueueItem> queue;
    queue.push_back({rootEntity, -1, true});
    std::unordered_set<entt::entity> visited{rootEntity};
    std::vector<entt::entity> capturedEntities;

    PrefabAsset asset;
    const std::filesystem::path path = Paths::FromUtf8(filepath);
    asset.Name = Paths::ToUtf8(path.stem());
    if (asset.Name.empty())
    {
        const auto* name = registry.try_get<NameComponent>(rootEntity);
        asset.Name = name ? name->Name : std::string("Prefab");
    }

    try
    {
        for (std::size_t i = 0; i < queue.size(); ++i)
        {
            const QueueItem item = queue[i];
            int capturedId = item.ParentId;

            if (item.Include)
            {
                nlohmann::json entityJson;
                SceneSerializer::SerializeEntity(registry, item.Entity, entityJson);
                PrefabEntityData data;
                data.Id = static_cast<int>(capturedEntities.size());
                data.Parent = item.ParentId;
                data.Components =
                    std::move(entityJson.value("components", nlohmann::json::object()));
                asset.Entities.push_back(std::move(data));
                capturedEntities.push_back(item.Entity);
                capturedId = static_cast<int>(capturedEntities.size()) - 1;
            }

            const auto childIt = children.find(item.Entity);
            if (childIt == children.end())
                continue;
            for (const entt::entity child : childIt->second)
            {
                if (!visited.insert(child).second)
                    continue;
                queue.push_back({child, capturedId, CanCapture(registry, child)});
            }
        }
    }
    catch (const std::exception& e)
    {
        if (error)
            *error = std::string("failed to capture prefab: ") + e.what();
        return false;
    }

    if (!PrefabAsset::WriteToFile(asset, filepath, error))
        return false;

    const std::string storedPath = NormalizePrefabAssetPath(filepath);
    const std::uint64_t instanceId = PrefabSystem::NewInstanceId();
    for (std::size_t i = 0; i < capturedEntities.size(); ++i)
    {
        PrefabInstanceComponent link;
        link.PrefabPath = storedPath;
        link.PrefabEntityId = static_cast<int>(i);
        link.InstanceId = instanceId;
        registry.emplace_or_replace<PrefabInstanceComponent>(
            capturedEntities[i], std::move(link));
    }

    if (outEntityCount)
        *outEntityCount = static_cast<int>(capturedEntities.size());
    BINAX_LOG_INFO("Prefab saved to {} ({} entities)",
                   filepath, capturedEntities.size());
    return true;
}

} // namespace Binax
