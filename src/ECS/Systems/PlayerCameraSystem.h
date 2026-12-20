#pragma once
#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include "Core/GameMode.h"
#include "Core/Input.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/CameraComponent.h"
#include "ECS/Components/PlayerCameraComponent.h"
#include "ECS/Components/ParentComponent.h"
#include "ECS/Components/CharacterControllerComponent.h"
#include "ECS/Systems/TransformSystem.h"

namespace Binax
{
    class PlayerCameraSystem
    {
    public:
        static void Update(entt::registry &registry, float delta)
        {
            if (!GameMode::IsActive())
            {
                if (s_WasActive)
                {
                    s_WasActive = false;
                    for (auto e : registry.view<PlayerCameraComponent>())
                    {
                        auto &pc = registry.get<PlayerCameraComponent>(e);
                        pc.Initialized = false;
                        pc.HasPrevMouse = false;
                    }
                }
                return;
            }
            s_WasActive = true;

            const entt::entity cam = GameMode::FindCameraEntity(registry);
            if (cam == entt::null)
                return;

            auto &tr = registry.get<Transform>(cam);
            auto &pc = registry.get<PlayerCameraComponent>(cam);

            entt::entity parent = entt::null;
            glm::quat parentRot(1.0f, 0.0f, 0.0f, 0.0f);
            if (const auto *pcp = registry.try_get<ParentComponent>(cam))
            {
                if (pcp->Parent != entt::null && pcp->Parent != cam &&
                    registry.valid(pcp->Parent) &&
                    registry.all_of<Transform>(pcp->Parent))
                {
                    parent = pcp->Parent;
                    glm::vec3 ps(1.0f), pt(0.0f), skew(0.0f);
                    glm::vec4 persp(0.0f);
                    glm::quat pr(1.0f, 0.0f, 0.0f, 0.0f);
                    if (glm::decompose(TransformSystem::GetWorldMatrix(registry, parent),
                                       ps, pr, pt, skew, persp))
                        parentRot = glm::normalize(pr);
                }
            }
            const bool attached = (parent != entt::null);
            const bool driveBody = attached &&
                                   registry.all_of<CharacterControllerComponent>(parent);

            if (!pc.Initialized)
            {
                const glm::quat worldRot = glm::normalize(parentRot * tr.Rotation);
                const glm::vec3 fwd = worldRot * glm::vec3(0.0f, 0.0f, -1.0f);
                pc.Pitch = glm::degrees(std::asin(glm::clamp(fwd.y, -1.0f, 1.0f)));
                pc.Yaw = glm::degrees(std::atan2(-fwd.x, -fwd.z));
                pc.Initialized = true;
                pc.HasPrevMouse = false;
            }

            const bool focusRegained = Input::ConsumeFocusRegained();
            const glm::vec2 mouse = Input::GetMousePosition();
            if (!pc.HasPrevMouse || focusRegained)
            {
                pc.PrevMouse = mouse;
                pc.HasPrevMouse = true;
            }
            else
            {
                const glm::vec2 d = mouse - pc.PrevMouse;
                pc.PrevMouse = mouse;
                const float sens = std::max(pc.MouseSensitivity, 0.001f);
                pc.Yaw -= d.x * sens;
                pc.Pitch -= (pc.InvertY ? -d.y : d.y) * sens;
            }

            pc.Pitch = glm::clamp(pc.Pitch, pc.PitchMin, pc.PitchMax);
            if (pc.Yaw > 360.0f || pc.Yaw < -360.0f)
                pc.Yaw = std::fmod(pc.Yaw, 360.0f);

            const glm::quat qYaw = glm::angleAxis(glm::radians(pc.Yaw), glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::quat qPitch = glm::angleAxis(glm::radians(pc.Pitch), glm::vec3(1.0f, 0.0f, 0.0f));
            const glm::quat worldRot = glm::normalize(qYaw * qPitch);

            if (driveBody)
            {
                registry.get<Transform>(parent).Rotation = qYaw;
                tr.Rotation = qPitch;
            }
            else
            {
                tr.Rotation = glm::normalize(glm::conjugate(parentRot) * worldRot);
            }

            if (!pc.FreeFly || attached)
                return;

            float speed = std::max(pc.MoveSpeed, 0.0f) * delta;
            if (Input::IsKeyPressed(GLFW_KEY_LEFT_SHIFT))
                speed *= std::max(pc.SprintMultiplier, 1.0f);

            const glm::vec3 fwd = worldRot * glm::vec3(0.0f, 0.0f, -1.0f);
            const glm::vec3 right = worldRot * glm::vec3(1.0f, 0.0f, 0.0f);
            glm::vec3 move(0.0f);
            if (Input::IsKeyPressed(GLFW_KEY_W))
                move += fwd;
            if (Input::IsKeyPressed(GLFW_KEY_S))
                move -= fwd;
            if (Input::IsKeyPressed(GLFW_KEY_D))
                move += right;
            if (Input::IsKeyPressed(GLFW_KEY_A))
                move -= right;
            const float len2 = glm::dot(move, move);
            if (len2 > 1e-8f)
                tr.Position += (move / std::sqrt(len2)) * speed;

            float vertical = 0.0f;
            if (Input::IsKeyPressed(GLFW_KEY_SPACE))
                vertical += 1.0f;
            if (Input::IsKeyPressed(GLFW_KEY_LEFT_CONTROL))
                vertical -= 1.0f;
            if (vertical != 0.0f)
                tr.Position.y += vertical * std::max(pc.VerticalSpeed, 0.0f) * delta;
        }

    private:
        inline static bool s_WasActive = false;
    };
}