#pragma once
#include <entt/entt.hpp>
#include <GLFW/glfw3.h>
#include "Core/Input.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/CameraComponent.h"
#include "ECS/Components/PlayerCameraComponent.h"
#include "ECS/Components/EntityFlags.h"
namespace Binax
{
    class GameMode
    {
    public:
        static bool IsActive() { return s_Active; }
        static void SetActive(bool active)
        {
            if (s_Active == active)
                return;
            s_Active = active;
            if (active)
            {
                s_Entered = true;
                Input::Reset();
                Input::SetCursorMode(GLFW_CURSOR_DISABLED);
            }
            else
            {
                s_Exited = true;
                Input::SetCursorMode(GLFW_CURSOR_NORMAL);
            }
        }
        static bool ConsumeEntered()
        {
            const bool v = s_Entered;
            s_Entered = false;
            return v;
        }
        static bool ConsumeExited()
        {
            const bool v = s_Exited;
            s_Exited = false;
            return v;
        }
        static entt::entity FindCameraEntity(entt::registry &registry)
        {
            auto view = registry.view<Transform, PlayerCameraComponent, CameraComponent>();
            for (auto e : view)
            {
                if (const auto *flags = registry.try_get<EntityFlags>(e))
                {
                    if (!flags->Enabled)
                        continue;
                }
                return e;
            }
            return entt::null;
        }
        static bool HasCamera(entt::registry &registry)
        {
            return FindCameraEntity(registry) != entt::null;
        }

    private:
        GameMode() = delete;
        inline static bool s_Active = false;
        inline static bool s_Entered = false;
        inline static bool s_Exited = false;
    };
}