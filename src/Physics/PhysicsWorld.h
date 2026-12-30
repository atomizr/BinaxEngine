#pragma once
#include <functional>
#include <map>
#include <memory>
#include <cstdint>
#include <mutex>
#include <vector>
#include <entt/entt.hpp>
#include <glm/glm.hpp>

namespace Binax
{
    enum class PhysicsContactPhase : uint8_t
    {
        Added = 0,
        Persisted,
        Removed
    };

    // A single contact reported by Jolt. The event is queued while the physics
    // simulation is locked and delivered on the main thread after the step.
    // EntityA/EntityB follow Jolt's deterministic body order, not the order in
    // which colliders were created. IsTrigger is true when either body is a
    // sensor (a trigger collider).
    struct PhysicsContactEvent
    {
        PhysicsContactPhase Phase = PhysicsContactPhase::Added;
        entt::entity EntityA = entt::null;
        entt::entity EntityB = entt::null;
        glm::vec3 Point{0.0f};
        glm::vec3 Normal{0.0f, 1.0f, 0.0f};
        float PenetrationDepth = 0.0f;
        bool IsTrigger = false;
    };

    using PhysicsContactCallback = std::function<void(const PhysicsContactEvent &)>;

    struct PhysicsRayHit
    {
        glm::vec3 Point{0.0f};
        glm::vec3 Normal{0.0f, 1.0f, 0.0f};
        float Distance = 0.0f;
        entt::entity Entity = entt::null;
        bool IsTrigger = false;
    };

    class PhysicsWorld
    {
    public:
        static PhysicsWorld &Get();

        bool Init();
        void Shutdown();
        bool IsInitialized() const;

        void StartSimulation(entt::registry &registry);
        void StopSimulation(entt::registry &registry);
        bool IsSimulating() const;
        void Step(entt::registry &registry, float deltaTime);

        uint32_t GetBodyCount() const;
        float GetLastStepMs() const;
        bool GetBodyVelocity(entt::entity entity, glm::vec3 &outVelocity) const;
        bool IsBodyAwake(entt::entity entity) const;
        bool AddImpulse(entt::entity entity, const glm::vec3 &impulse);
        bool SetBodyVelocity(entt::entity entity, const glm::vec3 &velocity);
        bool AddForce(entt::entity entity, const glm::vec3 &force);
        bool AddTorque(entt::entity entity, const glm::vec3 &torque);
        bool GetAngularVelocity(entt::entity entity, glm::vec3 &outVelocity) const;
        bool SetAngularVelocity(entt::entity entity, const glm::vec3 &velocity);

        bool Raycast(const glm::vec3 &origin, const glm::vec3 &direction,
                     float maxDistance, PhysicsRayHit &outHit) const;

        bool Raycast(const glm::vec3 &origin, const glm::vec3 &direction,
                     float maxDistance, PhysicsRayHit &outHit, entt::entity ignoreEntity) const;

        bool Raycast(const glm::vec3 &origin, const glm::vec3 &direction,
                     float maxDistance, PhysicsRayHit &outHit, entt::entity ignoreEntity,
                     bool ignoreTriggers) const;

        // Contact listeners are invoked on the main thread once per physics
        // step, after body transforms have been copied back to the registry.
        // AddContactListener returns an id (> 0) that can be passed to
        // RemoveContactListener. SetContactCallback manages the reserved id 1
        // for callers that only need one listener.
        uint64_t AddContactListener(PhysicsContactCallback callback);
        bool RemoveContactListener(uint64_t listenerId);
        void SetContactCallback(PhysicsContactCallback callback);
        void ClearContactCallback();

        void *GetNativePhysicsSystem();

        ~PhysicsWorld();

    private:
        PhysicsWorld();
        PhysicsWorld(const PhysicsWorld &) = delete;
        PhysicsWorld &operator=(const PhysicsWorld &) = delete;

        void DispatchContactEvents(const std::vector<PhysicsContactEvent> &events);

        struct Impl;
        std::unique_ptr<Impl> m_Impl;
        std::mutex m_ContactListenerMutex;
        std::map<uint64_t, PhysicsContactCallback> m_ContactListeners;
        uint64_t m_NextContactListenerId = 2;
    };
}
