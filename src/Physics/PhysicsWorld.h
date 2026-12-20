#pragma once
#include <memory>
#include <cstdint>
#include <entt/entt.hpp>
#include <glm/glm.hpp>

namespace Binax
{
    struct PhysicsRayHit
    {
        glm::vec3 Point{0.0f};
        glm::vec3 Normal{0.0f, 1.0f, 0.0f};
        float Distance = 0.0f;
        entt::entity Entity = entt::null;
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

        void *GetNativePhysicsSystem();

        ~PhysicsWorld();

    private:
        PhysicsWorld();
        PhysicsWorld(const PhysicsWorld &) = delete;
        PhysicsWorld &operator=(const PhysicsWorld &) = delete;

        struct Impl;
        std::unique_ptr<Impl> m_Impl;
    };
}