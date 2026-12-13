#pragma once
#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace Binax
{
    struct RagdollDebugCapsule
    {
        glm::vec3 Center{0.0f};
        glm::vec3 Axis{0.0f, 1.0f, 0.0f};
        float Radius = 0.05f;
        float HalfHeight = 0.05f;
        int Node = -1;
        bool Asleep = false;
    };

    class RagdollSystem
    {
    public:
        static void Update(entt::registry &registry, float deltaTime);
        static void Shutdown();
        static void Invalidate(entt::entity entity);
        static int GetBodyCount(entt::entity entity);
        static float GetPhysicsWeight(entt::entity entity);
        static const char *GetPhaseName(entt::entity entity);
        static bool IsSleeping(entt::entity entity);

        static bool ApplyImpulse(entt::entity entity,
                                 const glm::vec3 &worldPoint,
                                 const glm::vec3 &impulse);
        static bool ApplyImpulseToBone(entt::entity entity,
                                       const std::string &boneNamePart,
                                       const glm::vec3 &impulse);
        static int ApplyExplosion(entt::entity entity,
                                  const glm::vec3 &center,
                                  float radius,
                                  float strength);
        static bool GetDebugCapsules(entt::entity entity,
                                     std::vector<RagdollDebugCapsule> &out);
    };
}