#pragma once
#include <memory>
#include <cstdint>
#include <entt/entt.hpp>
#include <glm/glm.hpp>

namespace Binax
{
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