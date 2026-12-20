#pragma once
#include <glm/glm.hpp>
#include <entt/entt.hpp>
namespace Binax
{
    struct CharacterControllerComponent
    {
        float Radius = 0.30f;
        float HalfHeight = 0.60f;
        glm::vec3 Offset{0.0f};
        float SkinWidth = 0.02f;
        float StepOffset = 0.35f;
        float MaxSlopeAngle = 50.0f;
        float Gravity = -18.0f;
        float JumpSpeed = 6.0f;
        float GroundSnap = 0.10f;
        float MoveSpeed = 3.0f;
        float SprintMultiplier = 1.8f;
        float Acceleration = 25.0f;
        float AirControl = 0.25f;
        bool UseBuiltInInput = true;
        bool Enabled = true;
        glm::vec3 Velocity{0.0f};
        glm::vec3 WishDir{0.0f};
        float WishSpeed = 0.0f;
        bool Sprint = false;
        bool JumpQueued = false;
        bool Grounded = false;
        bool WasGrounded = false;
        glm::vec3 GroundNormal{0.0f, 1.0f, 0.0f};
        entt::entity GroundEntity = entt::null;
        float GroundDistance = 0.0f;
        bool TeleportQueued = false;
        glm::vec3 TeleportTarget{0.0f};
    };
}