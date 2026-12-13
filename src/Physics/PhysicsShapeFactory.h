#pragma once
#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <entt/entt.hpp>

namespace Binax
{
    class PhysicsShapeFactory
    {
    public:
        static JPH::ShapeRefC BuildShape(entt::registry& registry,
                                         entt::entity entity,
                                         bool& outIsTrigger);
    };
}