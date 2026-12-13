#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>

#include "Physics/PhysicsShapeFactory.h"
#include "Physics/PhysicsConvert.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/BoxColliderComponent.h"
#include "ECS/Components/SphereColliderComponent.h"
#include "ECS/Components/CapsuleColliderComponent.h"
#include "Utils/Log.h"

#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>

namespace
{
    
    
    

    JPH::ShapeRefC WrapOffset(const JPH::ShapeRefC &inner, const glm::vec3 &offset)
    {
        if (glm::length(offset) < 1e-6f)
            return inner;

        JPH::RotatedTranslatedShapeSettings settings(
            Binax::PhysicsConvert::ToJolt(offset),
            JPH::Quat::sIdentity(),
            inner.GetPtr());

        JPH::Shape::ShapeResult result = settings.Create();
        if (!result.IsValid())
        {
            BINAX_LOG_ERROR("PhysicsShapeFactory: offset wrap failed: {}",
                            result.GetError().c_str());
            return inner;
        }
        return result.Get();
    }
}

namespace Binax
{
    JPH::ShapeRefC PhysicsShapeFactory::BuildShape(entt::registry &registry,
                                                   entt::entity entity,
                                                   bool &outIsTrigger)
    {
        outIsTrigger = false;

        if (!registry.valid(entity) || !registry.any_of<Transform>(entity))
            return nullptr;

        const auto &tr = registry.get<Transform>(entity);
        const glm::vec3 absScale = glm::abs(tr.Scale);

        JPH::ShapeRefC inner;
        glm::vec3 offset(0.0f);

        if (const auto *box = registry.try_get<BoxColliderComponent>(entity))
        {
            const glm::vec3 half = glm::max(box->HalfExtents * absScale,
                                            glm::vec3(1e-3f));
            JPH::BoxShapeSettings settings(PhysicsConvert::ToJolt(half));
            JPH::Shape::ShapeResult result = settings.Create();
            if (!result.IsValid())
            {
                BINAX_LOG_ERROR("PhysicsShapeFactory: box failed: {}",
                                result.GetError().c_str());
                return nullptr;
            }
            inner = result.Get();
            offset = box->Offset * tr.Scale;
            outIsTrigger = box->IsTrigger;
        }
        else if (const auto *capsule = registry.try_get<CapsuleColliderComponent>(entity))
        {
            const float radius = std::max(
                capsule->Radius * std::max(absScale.x, absScale.z), 1e-3f);
            const float halfHeight = std::max(capsule->HalfHeight * absScale.y, 0.0f);

            if (std::abs(absScale.x - absScale.z) > 1e-3f)
                BINAX_LOG_WARN("PhysicsShapeFactory: non-uniform XZ scale on capsule "
                               "entity {} - using max axis",
                               static_cast<uint32_t>(entity));

            JPH::CapsuleShapeSettings settings(halfHeight, radius);
            JPH::Shape::ShapeResult result = settings.Create();
            if (!result.IsValid())
            {
                BINAX_LOG_ERROR("PhysicsShapeFactory: capsule failed: {}",
                                result.GetError().c_str());
                return nullptr;
            }
            inner = result.Get();
            offset = capsule->Offset * tr.Scale;
            outIsTrigger = capsule->IsTrigger;
        }
        else if (const auto *sphere = registry.try_get<SphereColliderComponent>(entity))
        {
            const float maxAxis = std::max(absScale.x,
                                           std::max(absScale.y, absScale.z));
            const float radius = std::max(sphere->Radius * maxAxis, 1e-3f);

            if (std::abs(absScale.x - absScale.y) > 1e-3f ||
                std::abs(absScale.x - absScale.z) > 1e-3f)
                BINAX_LOG_WARN("PhysicsShapeFactory: non-uniform scale on sphere "
                               "entity {} - using max axis",
                               static_cast<uint32_t>(entity));

            JPH::SphereShapeSettings settings(radius);
            JPH::Shape::ShapeResult result = settings.Create();
            if (!result.IsValid())
            {
                BINAX_LOG_ERROR("PhysicsShapeFactory: sphere failed: {}",
                                result.GetError().c_str());
                return nullptr;
            }
            inner = result.Get();
            offset = sphere->Offset * tr.Scale;
            outIsTrigger = sphere->IsTrigger;
        }
        else
        {
            return nullptr;
        }

        inner = WrapOffset(inner, offset);
        return inner;
    }
}