#include "Physics/PhysicsSelfTest.h"

#include "ECS/Components/BoxColliderComponent.h"
#include "ECS/Components/EntityFlags.h"
#include "ECS/Components/NameComponent.h"
#include "ECS/Components/RigidbodyComponent.h"
#include "ECS/Components/ScriptComponent.h"
#include "ECS/Components/Transform.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/PhysicsLayers.h"
#include "Physics/PhysicsLayerSettings.h"
#include "Scripting/ScriptEngine.h"
#include "Scripting/ScriptSystem.h"
#include "Utils/Paths.h"

#include <sol/sol.hpp>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace Binax
{
namespace
{

int g_Failures = 0;

void Check(bool condition, const char* label)
{
    std::printf("[%s] %s\n", condition ? "PASS" : "FAIL", label);
    if (!condition)
        ++g_Failures;
}

const char *kTestScript = R"LUA(
local S = {
    collisionEnter = 0, collisionStay = 0, collisionExit = 0,
    triggerEnter = 0, triggerStay = 0, triggerExit = 0,
    rayHit = false
}

function OnStart(self)
    _G.__physics_test = S
end

function OnCollisionEnter(self, other, contact)
    S.collisionEnter = S.collisionEnter + 1
    S.collisionOther = other:GetName()
    S.collisionFlag = contact.isTrigger
    S.collisionPhase = contact.phase
    S.collisionHasPoint = contact.point ~= nil
end

function OnCollisionStay(self, other, contact)
    S.collisionStay = S.collisionStay + 1
end

function OnCollisionExit(self, other, contact)
    S.collisionExit = S.collisionExit + 1
end

function OnTriggerEnter(self, other, contact)
    S.triggerEnter = S.triggerEnter + 1
    S.triggerOther = other:GetName()
    S.triggerFlag = contact.isTrigger
    S.triggerPhase = contact.phase
end

function OnTriggerStay(self, other, contact)
    S.triggerStay = S.triggerStay + 1
end

function OnTriggerExit(self, other, contact)
    S.triggerExit = S.triggerExit + 1
    S.triggerExitPhase = contact.phase
end

function OnUpdate(self, dt)
    local ray = Physics.Raycast(Vec3(20, -0.5, 0), Vec3(-1, 0, 0), 100)
    if ray.hit and not S.rayHit then
        S.rayHit = true
        S.rayName = ray.entity:GetName()
        S.rayDistance = ray.distance
        S.rayNormalY = ray.normal.y
        S.rayTrigger = ray.trigger
    end

    local down = Vec3(0, -1, 0)
    local filtered = Physics.Raycast(Vec3(0, 20, 0), down, 100, self.entity, true)
    if filtered.hit then
        S.filteredRayName = filtered.entity:GetName()
        S.filteredRayTrigger = filtered.trigger
    end

    local top = Physics.Raycast(Vec3(0, 20, 0), down, 100, nil, false)
    if top.hit then
        S.topRayName = top.entity:GetName()
        S.topRayTrigger = top.trigger
    end

    S.fallerLayer = self.entity:GetLayer()
    S.fallerLayerName = self.entity:GetLayerName()
    S.ragdollMask = Physics.GetLayerMask("Ragdoll")
    S.playerMask = Physics.GetLayerMask("Player")
    S.maskList = Physics.GetLayerMask({"Trigger", "Projectile"})
    S.maskIndex = Physics.GetLayerMask(5)

    local masked = Physics.Raycast(Vec3(0, 20, 0), down, 100, nil, true, S.ragdollMask)
    if masked.hit then
        S.maskedRayName = masked.entity:GetName()
        S.maskedRayLayer = masked.entity:GetLayer()
    end

    local excluded = Physics.Raycast(Vec3(0, 20, 0), down, 100, nil, true, S.playerMask)
    S.excludedRayHit = excluded.hit
end
)LUA";

} // namespace

bool RunPhysicsSelfTest()
{
    g_Failures = 0;
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    std::filesystem::path scriptPath = Paths::GetExecutableDir();
    if (scriptPath.empty())
        scriptPath = std::filesystem::temp_directory_path();
    scriptPath /= "physics_selftest.lua";
    {
        std::ofstream out(scriptPath, std::ios::binary | std::ios::trunc);
        out << kTestScript;
    }

    entt::registry registry;
    PhysicsWorld &physics = PhysicsWorld::Get();
    ScriptEngine &engine = ScriptEngine::Get();
    bool initialized = false;
    auto cleanup = [&]()
    {
        if (initialized)
        {
            physics.ClearContactCallback();
            ScriptSystem::Shutdown();
            engine.Shutdown();
            physics.Shutdown();
        }
        std::error_code ec;
        std::filesystem::remove(scriptPath, ec);
    };

    const glm::quat identity(1.0f, 0.0f, 0.0f, 0.0f);
    auto addBox = [&](const char *name, const glm::vec3 &position,
                      const glm::vec3 &halfExtents, bool trigger,
                      RigidbodyMotionType motion)
    {
        const entt::entity e = registry.create();
        registry.emplace<NameComponent>(e, name);
        registry.emplace<Transform>(e, position, identity, glm::vec3(1.0f));
        BoxColliderComponent box;
        box.HalfExtents = halfExtents;
        box.IsTrigger = trigger;
        registry.emplace<BoxColliderComponent>(e, box);
        if (motion != RigidbodyMotionType::Static)
        {
            RigidbodyComponent body;
            body.Motion = motion;
            registry.emplace<RigidbodyComponent>(e, body);
        }
        return e;
    };

    const entt::entity ground = addBox(
        "PhysicsGround", glm::vec3(0.0f, -0.5f, 0.0f),
        glm::vec3(10.0f, 0.5f, 10.0f), false, RigidbodyMotionType::Static);
    const entt::entity trigger = addBox(
        "PhysicsTrigger", glm::vec3(0.0f, 4.0f, 0.0f),
        glm::vec3(0.5f, 0.5f, 0.5f), true, RigidbodyMotionType::Static);
    const entt::entity faller = addBox(
        "PhysicsFaller", glm::vec3(0.0f, 7.0f, 0.0f),
        glm::vec3(0.5f, 0.5f, 0.5f), false, RigidbodyMotionType::Dynamic);
    // Put the faller on the built-in "Ragdoll" layer to exercise layer masks.
    registry.emplace<EntityFlags>(faller).Layer = 5;
    registry.emplace<ScriptComponent>(
        faller, ScriptComponent{Paths::ToUtf8(scriptPath), {}, false, false, {}});

    initialized = true;
    Check(physics.Init(), "physics world initializes");
    if (!physics.IsInitialized())
    {
        cleanup();
        return false;
    }
    Check(engine.Init(), "Lua scripting initializes");
    if (!engine.IsInitialized())
    {
        cleanup();
        return false;
    }

    int collisionAdded = 0, collisionPersisted = 0, collisionRemoved = 0;
    int triggerAdded = 0, triggerPersisted = 0, triggerRemoved = 0;
    int deliveredEvents = 0;
    entt::entity firstCollisionOther = entt::null;
    bool collisionPointFinite = false;
    bool triggerPointFinite = false;
    physics.SetContactCallback([&](const PhysicsContactEvent &event)
    {
        ++deliveredEvents;
        const entt::entity other =
            event.EntityA == faller ? event.EntityB : event.EntityA;
        if (event.IsTrigger)
        {
            if (event.Phase == PhysicsContactPhase::Added)
            {
                ++triggerAdded;
                triggerPointFinite =
                    std::isfinite(event.Point.x) && std::isfinite(event.Point.y) &&
                    std::isfinite(event.Point.z);
            }
            else if (event.Phase == PhysicsContactPhase::Persisted)
                ++triggerPersisted;
            else
                ++triggerRemoved;
        }
        else
        {
            if (event.Phase == PhysicsContactPhase::Added)
            {
                ++collisionAdded;
                firstCollisionOther = other;
                collisionPointFinite =
                    std::isfinite(event.Point.x) && std::isfinite(event.Point.y) &&
                    std::isfinite(event.Point.z);
            }
            else if (event.Phase == PhysicsContactPhase::Persisted)
                ++collisionPersisted;
            else
                ++collisionRemoved;
        }
    });

    physics.StartSimulation(registry);
    Check(physics.IsSimulating(), "simulation starts");
    constexpr float dt = 1.0f / 60.0f;
    for (int i = 0; i < 150; ++i)
    {
        ScriptSystem::Update(registry, dt);
        physics.Step(registry, dt);
    }

    Check(collisionAdded >= 1, "C++ listener receives collision added");
    Check(collisionPersisted >= 1, "C++ listener receives collision persisted");
    Check(collisionRemoved == 0,
          "sleeping on the ground does not produce a collision exit");
    Check(collisionPointFinite, "collision event carries a finite contact point");
    Check(firstCollisionOther == ground, "collision event identifies the ground entity");
    Check(triggerAdded == 1, "C++ listener receives one trigger added event");
    Check(triggerPersisted >= 1, "C++ listener receives trigger stay events");
    Check(triggerRemoved == 1, "C++ listener receives one trigger removed event");
    Check(triggerPointFinite, "trigger event carries a finite contact point");
    std::printf("  C++ contacts: collision %d/%d/%d, trigger %d/%d/%d\n",
                collisionAdded, collisionPersisted, collisionRemoved,
                triggerAdded, triggerPersisted, triggerRemoved);

    {
        sol::state &lua = engine.GetState();
        sol::object statsObject = lua["__physics_test"];
        const bool hasStats = statsObject.get_type() == sol::type::table;
        Check(hasStats, "Lua contact script started");
        if (hasStats)
        {
            sol::table stats = statsObject.as<sol::table>();
            auto number = [&](const char *key) -> int
            {
                return stats.get_or(key, 0);
            };
            auto text = [&](const char *key) -> std::string
            {
                return stats.get_or(key, std::string{});
            };
            auto flag = [&](const char *key) -> bool
            {
                return stats.get_or(key, false);
            };

            Check(number("collisionEnter") == 1, "Lua OnCollisionEnter fires once");
            Check(number("collisionStay") >= 1, "Lua OnCollisionStay fires");
            Check(number("collisionExit") == 0,
                  "Lua does not receive a collision exit while resting");
            Check(text("collisionOther") == "PhysicsGround",
                  "Lua collision callback receives the other entity");
            Check(flag("collisionHasPoint"), "Lua contact table has a contact point");
            Check(!flag("collisionFlag") && text("collisionPhase") == "added",
                  "Lua collision callback metadata is correct");
            Check(number("triggerEnter") == 1, "Lua OnTriggerEnter fires once");
            Check(number("triggerStay") >= 1, "Lua OnTriggerStay fires");
            Check(number("triggerExit") == 1, "Lua OnTriggerExit fires once");
            Check(text("triggerOther") == "PhysicsTrigger",
                  "Lua trigger callback receives the trigger entity");
            Check(flag("triggerFlag") && text("triggerPhase") == "added",
                  "Lua trigger callback metadata is correct");
            Check(text("triggerExitPhase") == "removed",
                  "Lua trigger exit metadata is correct");

            Check(flag("rayHit") && text("rayName") == "PhysicsGround",
                  "Physics.Raycast from Lua hits the ground");
            Check(std::abs(stats.get_or("rayDistance", 0.0f) - 10.0f) < 1e-3f &&
                      std::abs(stats.get_or("rayNormalY", 1.0f)) < 1e-3f,
                  "Lua raycast returns distance and surface normal");
            Check(!flag("rayTrigger"), "Lua raycast reports trigger=false for solid hits");
            Check(text("filteredRayName") == "PhysicsGround" &&
                      !flag("filteredRayTrigger"),
                  "Lua raycast ignores one entity and trigger colliders");
            Check(text("topRayName") == "PhysicsTrigger" && flag("topRayTrigger"),
                  "Lua raycast reports trigger hits when they are not filtered");

            Check(number("fallerLayer") == 5 && text("fallerLayerName") == "Ragdoll",
                  "Lua entity:GetLayer/GetLayerName report the entity layer");
            Check(static_cast<uint32_t>(number("ragdollMask")) == (1u << 5) &&
                      static_cast<uint32_t>(number("playerMask")) == (1u << 3) &&
                      static_cast<uint32_t>(number("maskIndex")) == (1u << 5),
                  "Physics.GetLayerMask resolves names and indices");
            Check(static_cast<uint32_t>(number("maskList")) == ((1u << 4) | (1u << 6)),
                  "Physics.GetLayerMask accepts a table of layer names");
            Check(text("maskedRayName") == "PhysicsFaller" && number("maskedRayLayer") == 5,
                  "Lua raycast layerMask hits only the selected layer");
            Check(!flag("excludedRayHit"),
                  "Lua raycast layerMask excludes objects on other layers");
        }
    }

    const glm::vec3 down(0.0f, -1.0f, 0.0f);
    PhysicsRayHit hit;
    Check(physics.Raycast(glm::vec3(0.0f, 20.0f, 0.0f), down, 100.0f, hit) &&
              hit.Entity == trigger && hit.IsTrigger,
          "C++ raycast returns the nearest trigger and its flag");
    Check(physics.Raycast(glm::vec3(0.0f, 20.0f, 0.0f), down, 100.0f, hit,
                          entt::null, true) &&
              hit.Entity == faller && !hit.IsTrigger,
          "C++ raycast can ignore triggers");
    Check(physics.Raycast(glm::vec3(0.0f, 20.0f, 0.0f), down, 100.0f, hit,
                          faller, true) &&
              hit.Entity == ground,
          "C++ raycast can ignore an entity and triggers together");
    Check(!physics.Raycast(glm::vec3(0.0f, 20.0f, 0.0f), glm::vec3(0.0f),
                           100.0f, hit),
          "zero-direction raycast misses safely");
    Check(physics.Raycast(glm::vec3(0.0f, 20.0f, 0.0f), down, 100.0f, hit,
                          entt::null, true, 1u << 5) &&
              hit.Entity == faller,
          "C++ raycast layerMask selects the faller's layer");
    Check(!physics.Raycast(glm::vec3(0.0f, 20.0f, 0.0f), down, 100.0f, hit,
                           entt::null, true, 1u << 3),
          "C++ raycast layerMask excludes other layers");
    Check(physics.Raycast(glm::vec3(0.0f, 20.0f, 0.0f), down, 100.0f, hit,
                          entt::null, true, 0xFFFFFFFFu) &&
              hit.Entity == faller,
          "C++ raycast default layerMask hits every layer");

    Check(registry.get<EntityFlags>(faller).Layer == 5,
          "EntityFlags.Layer stores the entity physics layer");

    // Changing the layer must rebuild the Jolt body with the new object layer.
    registry.get<EntityFlags>(faller).Layer = 6;
    ScriptSystem::Update(registry, dt);
    physics.Step(registry, dt);
    Check(physics.Raycast(glm::vec3(0.0f, 20.0f, 0.0f), down, 100.0f, hit,
                          entt::null, true, 1u << 6) &&
              hit.Entity == faller,
          "changing Layer rebuilds the Jolt body on the new layer");
    const bool oldMaskHit = physics.Raycast(glm::vec3(0.0f, 20.0f, 0.0f), down,
                                            100.0f, hit, entt::null, true, 1u << 5);
    if (oldMaskHit)
    {
        const auto *hitName = registry.try_get<NameComponent>(hit.Entity);
        const auto *hitFlags = registry.try_get<EntityFlags>(hit.Entity);
        std::printf("  old-mask hit: entity %u '%s' layer %d\n",
                    static_cast<uint32_t>(hit.Entity),
                    hitName ? hitName->Name.c_str() : "?",
                    hitFlags ? hitFlags->Layer : -1);
    }
    Check(!oldMaskHit, "old layer no longer matches after the layer change");

    {
        PhysicsLayerSettings &layers = PhysicsLayerSettings::Active();
        layers.SetCollide(9, 17, false);
        PhysicsLayers::ObjectLayerPairFilterImpl pairFilter;
        Check(!pairFilter.ShouldCollide(9, 17) &&
                  !pairFilter.ShouldCollide(17, 9),
              "collision matrix toggle is symmetric and drives the Jolt pair filter");
        layers.SetCollide(9, 17, true);
        Check(pairFilter.ShouldCollide(9, 17) &&
                  pairFilter.ShouldCollide(17, 9),
              "collision matrix toggle can be restored");
    }

    {
        const std::filesystem::path layerPath =
            std::filesystem::temp_directory_path() / "physics_layers_selftest.bxdata";
        const std::string layerPathStr = Paths::ToUtf8(layerPath);
        PhysicsLayerSettings saved = PhysicsLayerSettings::Active();
        saved.Names[8] = "Enemies";
        saved.SetCollide(8, 3, false);
        Check(PhysicsLayerSettingsSerializer::Save(saved, layerPathStr),
              "physics layer settings save");
        PhysicsLayerSettings loaded;
        Check(PhysicsLayerSettingsSerializer::Load(loaded, layerPathStr),
              "physics layer settings load");
        Check(loaded.Names[8] == "Enemies" && loaded.Names[0] == "Default",
              "layer names round-trip through physics_layers.bxdata");
        Check(!loaded.ShouldCollide(8, 3) && !loaded.ShouldCollide(3, 8) &&
                  loaded.ShouldCollide(8, 8),
              "collision matrix round-trips symmetrically");
        Check(loaded.GetLayerName(5) == "Ragdoll" &&
                  loaded.GetLayerName(31) == "Layer 31",
              "built-in and user layer default names are preserved");
        std::error_code removeEc;
        std::filesystem::remove(layerPath, removeEc);
    }

    const int deliveredBefore = deliveredEvents;
    physics.ClearContactCallback();
    Check(physics.AddImpulse(faller, glm::vec3(0.0f, 4.0f, 0.0f)),
          "resting body can be woken for the listener-removal check");
    for (int i = 0; i < 5; ++i)
    {
        ScriptSystem::Update(registry, dt);
        physics.Step(registry, dt);
    }
    Check(deliveredEvents == deliveredBefore,
          "ClearContactCallback stops C++ event delivery");

    physics.StopSimulation(registry);
    Check(!physics.IsSimulating(), "simulation stops");
    cleanup();

    std::printf("Physics self-test: %d failure(s)\n", g_Failures);
    return g_Failures == 0;
}

} // namespace Binax
