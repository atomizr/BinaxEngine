#include "Prefab/PrefabSelfTest.h"

#include "ECS/Components/EntityFlags.h"
#include "ECS/Components/NameComponent.h"
#include "ECS/Components/ParentComponent.h"
#include "ECS/Components/PrefabInstanceComponent.h"
#include "ECS/Components/Transform.h"
#include "Prefab/PrefabAsset.h"
#include "Prefab/PrefabSerializer.h"
#include "Prefab/PrefabSystem.h"
#include "Reflect/EngineReflection.h"
#include "Scripting/ScriptBindings.h"
#include "Serialization/SceneSerializer.h"
#include "Utils/Paths.h"

#include <glm/gtc/quaternion.hpp>
#include <nlohmann/json.hpp>
#include <sol/sol.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace Binax
{
namespace
{

namespace fs = std::filesystem;

int g_Failures = 0;

void Check(bool condition, const char* label)
{
    std::printf("[%s] %s\n", condition ? "PASS" : "FAIL", label);
    if (!condition)
        ++g_Failures;
}

std::size_t TaggedEntityCount(const entt::registry& registry)
{
    std::size_t count = 0;
    for (const entt::entity entity :
         registry.view<const PrefabInstanceComponent>())
    {
        (void)entity;
        ++count;
    }
    return count;
}

entt::entity FindInstanceEntity(entt::registry& registry,
                                std::uint64_t instanceId, int prefabEntityId)
{
    for (const entt::entity entity :
         PrefabSystem::GetInstanceEntities(registry, instanceId))
    {
        const auto& link = registry.get<PrefabInstanceComponent>(entity);
        if (link.PrefabEntityId == prefabEntityId)
            return entity;
    }
    return entt::null;
}

struct TemporaryFiles
{
    std::vector<fs::path> Paths;
    ~TemporaryFiles()
    {
        for (const fs::path& path : Paths)
        {
            std::error_code ec;
            fs::remove(path, ec);
        }
    }
};

} // namespace

bool RunPrefabSelfTest()
{
    g_Failures = 0;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    Reflect::RegisterEngineComponents();

    fs::path directory = Paths::GetExecutableDir();
    if (directory.empty())
        directory = fs::temp_directory_path();
    const fs::path goodPath = directory / "prefab_selftest.bxprefab";
    const fs::path badPath = directory / "prefab_selftest_bad.bxprefab";
    TemporaryFiles cleanup{{goodPath, badPath}};

    const std::string goodPathUtf8 = Paths::ToUtf8(goodPath);
    const std::string badPathUtf8 = Paths::ToUtf8(badPath);
    std::error_code ec;
    fs::remove(goodPath, ec);
    fs::remove(badPath, ec);

    const glm::quat identity(1.0f, 0.0f, 0.0f, 0.0f);
    entt::registry registry;

    const entt::entity root = registry.create();
    registry.emplace<NameComponent>(root, "Crate Root");
    registry.emplace<Transform>(root, glm::vec3(1.0f, 2.0f, 3.0f), identity,
                                glm::vec3(1.0f));
    registry.emplace<EntityFlags>(root, EntityFlags{true, true});

    const entt::entity lid = registry.create();
    registry.emplace<NameComponent>(lid, "Lid");
    registry.emplace<Transform>(lid, glm::vec3(0.0f, 1.0f, 0.0f), identity,
                                glm::vec3(1.0f));
    registry.emplace<ParentComponent>(lid, ParentComponent{root});

    const entt::entity hinge = registry.create();
    registry.emplace<NameComponent>(hinge, "Hinge");
    registry.emplace<Transform>(hinge, glm::vec3(0.25f, 0.0f, 0.0f), identity,
                                glm::vec3(1.0f));
    registry.emplace<ParentComponent>(hinge, ParentComponent{lid});

    std::string error;
    int savedCount = 0;
    const bool saved = PrefabSerializer::SaveFromEntity(
        registry, root, goodPathUtf8, &error, &savedCount);
    Check(saved, "save hierarchy as .bxprefab");
    Check(savedCount == 3, "prefab contains root and two descendants");
    Check(registry.all_of<PrefabInstanceComponent>(root) &&
              registry.all_of<PrefabInstanceComponent>(lid) &&
              registry.all_of<PrefabInstanceComponent>(hinge),
          "source hierarchy is linked to the saved prefab");
    const std::uint64_t sourceInstanceId =
        registry.get<PrefabInstanceComponent>(root).InstanceId;
    Check(sourceInstanceId != 0 &&
              registry.get<PrefabInstanceComponent>(hinge).InstanceId ==
                  sourceInstanceId,
          "source entities share one prefab instance id");

    PrefabAsset asset;
    const bool loaded = PrefabAsset::LoadFromFile(goodPathUtf8, asset, &error);
    Check(loaded && asset.Entities.size() == 3,
          "prefab file loads and validates");
    const PrefabEntityData* rootData = asset.FindEntity(0);
    const PrefabEntityData* lidData = asset.FindEntity(1);
    const PrefabEntityData* hingeData = asset.FindEntity(2);
    Check(rootData && rootData->Parent == -1 && lidData &&
              lidData->Parent == 0 && hingeData &&
              hingeData->Parent == 1,
          "prefab hierarchy parent ids survive a file round-trip");
    Check(rootData && rootData->Components.contains("Transform") &&
              rootData->Components.contains("Name"),
          "prefab stores reflected entity components");

    const glm::vec3 spawnPosition(10.0f, 20.0f, 30.0f);
    const glm::quat spawnRotation =
        glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::vec3 spawnScale(2.0f, 2.0f, 2.0f);
    const entt::entity instanceRoot =
        PrefabSystem::Instantiate(registry, goodPathUtf8, spawnPosition,
                                  spawnRotation, spawnScale, entt::null, &error);
    Check(instanceRoot != entt::null, "Instantiate returns the new root");
    const std::uint64_t instanceId =
        PrefabSystem::GetInstanceId(registry, instanceRoot);
    Check(instanceId != 0 && instanceId != sourceInstanceId,
          "new instance gets its own id");
    Check(TaggedEntityCount(registry) == 6,
          "Instantiate creates every prefab entity");
    Check(PrefabSystem::GetRoot(registry, instanceRoot) == instanceRoot &&
              PrefabSystem::GetInstanceEntities(registry, instanceId).size() ==
                  3,
          "instance lookup returns root and all member entities");

    const Transform& spawnedRootTransform =
        registry.get<Transform>(instanceRoot);
    Check(glm::distance(spawnedRootTransform.Position, spawnPosition) < 1e-5f &&
              glm::abs(glm::dot(spawnedRootTransform.Rotation, spawnRotation)) >
                  0.99999f &&
              glm::distance(spawnedRootTransform.Scale, spawnScale) < 1e-5f,
          "Instantiate applies root position/rotation/scale");

    const entt::entity spawnedLid =
        FindInstanceEntity(registry, instanceId, 1);
    const entt::entity spawnedHinge =
        FindInstanceEntity(registry, instanceId, 2);
    Check(spawnedLid != entt::null && spawnedHinge != entt::null,
          "instance exposes prefab-local entity ids");
    if (spawnedLid != entt::null && spawnedHinge != entt::null)
    {
        Check(glm::distance(registry.get<Transform>(spawnedLid).Position,
                            glm::vec3(0.0f, 1.0f, 0.0f)) < 1e-5f,
              "child local transform is preserved");
        Check(registry.get<ParentComponent>(spawnedLid).Parent ==
                      instanceRoot &&
                  registry.get<ParentComponent>(spawnedHinge).Parent ==
                      spawnedLid,
              "instantiated hierarchy keeps its parent links");
        Check(PrefabSystem::GetRoot(registry, spawnedHinge) == instanceRoot,
              "root lookup works from a nested prefab entity");
    }
    Check(registry.get<EntityFlags>(instanceRoot).Static,
          "root component values are copied from the prefab");

    const std::string sceneJson = SceneSerializer::SerializeToString(registry);
    nlohmann::json scene = nlohmann::json::parse(sceneJson);
    int prefabLinks = 0;
    bool sawRootLink = false;
    for (const nlohmann::json& entityJson : scene["entities"])
    {
        if (!entityJson.contains("prefab"))
            continue;
        ++prefabLinks;
        const auto& prefab = entityJson["prefab"];
        if (prefab.value("root", false) &&
            prefab.value("instance", 0LL) > 0 &&
            prefab.value("entity", -1) == 0)
            sawRootLink = true;
    }
    Check(prefabLinks == 6 && sawRootLink,
          "scene JSON persists every prefab link and the instance root marker");

    entt::registry restored;
    const bool restoreOk =
        SceneSerializer::DeserializeFromString(restored, sceneJson);
    Check(restoreOk, "scene JSON restores");
    Check(TaggedEntityCount(restored) == 6,
          "restored scene keeps all prefab instance metadata");
    const entt::entity restoredRoot =
        PrefabSystem::GetRoot(restored,
                              FindInstanceEntity(restored, instanceId, 2));
    Check(restoredRoot != entt::null &&
              PrefabSystem::GetInstanceId(restored, restoredRoot) ==
                  instanceId,
          "restored child resolves back to its prefab root");

    const entt::entity attached = registry.create();
    registry.emplace<NameComponent>(attached, "Attached");
    registry.emplace<Transform>(attached);
    registry.emplace<ParentComponent>(attached,
                                      ParentComponent{instanceRoot});
    Check(PrefabSystem::Destroy(registry, instanceRoot),
          "Destroy reports that an instance was removed");
    Check(!registry.valid(instanceRoot) && !registry.valid(spawnedLid) &&
              !registry.valid(spawnedHinge) && !registry.valid(attached),
          "Destroy removes the whole instance and runtime-attached children");
    Check(registry.valid(root) && registry.valid(lid) &&
              registry.valid(hinge) && TaggedEntityCount(registry) == 3,
          "Destroy leaves the separate authoring hierarchy intact");

    Check(PrefabSystem::Destroy(restored, restoredRoot) &&
              TaggedEntityCount(restored) == 3,
          "a scene-restored instance can be destroyed");
    const entt::entity plainEntity = registry.create();
    registry.emplace<Transform>(plainEntity);
    Check(!PrefabSystem::Destroy(registry, plainEntity) &&
              registry.valid(plainEntity),
          "Destroy without an instance link is a no-op");
    registry.destroy(plainEntity);

    const std::size_t beforeInvalid = TaggedEntityCount(registry);
    {
        std::ofstream badFile(badPath, std::ios::binary | std::ios::trunc);
        badFile << "{ not valid json";
    }
    error.clear();
    Check(PrefabSystem::Instantiate(registry, badPathUtf8,
                                    glm::vec3(0.0f), identity,
                                    glm::vec3(1.0f), entt::null,
                                    &error) == entt::null &&
              !error.empty(),
          "malformed prefab JSON is rejected with an error");
    Check(TaggedEntityCount(registry) == beforeInvalid,
          "failed instantiation leaves no partial entities");

    nlohmann::json cyclic = asset.ToJson();
    cyclic["entities"][1]["parent"] = 2;
    cyclic["entities"][2]["parent"] = 1;
    {
        std::ofstream badFile(badPath, std::ios::binary | std::ios::trunc);
        badFile << cyclic.dump(2);
    }
    PrefabAsset invalidAsset;
    error.clear();
    Check(!PrefabAsset::LoadFromFile(badPathUtf8, invalidAsset, &error) &&
              !error.empty(),
          "cyclic prefab hierarchy is rejected by validation");

    cyclic = asset.ToJson();
    cyclic["version"] = 999;
    {
        std::ofstream badFile(badPath, std::ios::binary | std::ios::trunc);
        badFile << cyclic.dump(2);
    }
    error.clear();
    Check(!PrefabAsset::LoadFromFile(badPathUtf8, invalidAsset, &error) &&
              !error.empty(),
          "unsupported prefab version is rejected");

    {
        entt::registry luaRegistry;
        ScriptBindings::SetRegistry(&luaRegistry);
        sol::state lua;
        lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string,
                           sol::lib::table);
        ScriptBindings::Register(lua);
        const std::string luaScript =
            "local a = Prefab.Instantiate([==[" + goodPathUtf8 +
            "]==], Vec3(3, 4, 5))\n"
            "assert(a:IsValid(), 'Instantiate returned an invalid entity')\n"
            "local p = a:GetPosition()\n"
            "assert(math.abs(p.x - 3) < 0.001 and math.abs(p.y - 4) < 0.001 "
            "and math.abs(p.z - 5) < 0.001, 'spawn position')\n"
            "assert(a:GetChildCount() == 1, 'prefab hierarchy')\n"
            "assert(Prefab.Destroy(a), 'Destroy failed')\n"
            "assert(not a:IsValid(), 'Destroy did not invalidate the handle')\n"
            "local b = Prefab.Instantiate([==[" + goodPathUtf8 + "]==])\n"
            "assert(b:IsValid(), 'default Instantiate failed')\n"
            "assert(Prefab.Destroy(b), 'second Destroy failed')\n";
        const sol::protected_function_result result =
            lua.safe_script(luaScript, sol::script_pass_on_error);
        if (!result.valid())
        {
            sol::error err = result;
            std::printf("Lua prefab API error: %s\n", err.what());
        }
        Check(result.valid(), "Lua Prefab.Instantiate / Prefab.Destroy");
        Check(TaggedEntityCount(luaRegistry) == 0,
              "Lua Destroy leaves no prefab entities behind");
        ScriptBindings::SetRegistry(nullptr);
    }

    std::printf("Prefab self-test: %s (%d failure%s)\n",
                g_Failures == 0 ? "PASSED" : "FAILED", g_Failures,
                g_Failures == 1 ? "" : "s");
    return g_Failures == 0;
}

} // namespace Binax
