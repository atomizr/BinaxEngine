#pragma once
#include <Jolt/Jolt.h>
#include <Jolt/Physics/PhysicsSystem.h>

#include <entt/entt.hpp>

#include "Physics/PhysicsLayerSettings.h"
#include "ECS/Components/EntityFlags.h"

namespace Binax::PhysicsLayers
{
    // Jolt's object layer is the user layer index from physics_layers.bxdata
    // (0..31). The broad phase layer stays compact: a single layer for all
    // objects. Fine-grained filtering is done by ObjectLayerPairFilterImpl
    // using the symmetric 32x32 collision matrix.
    namespace Layers
    {
        static constexpr JPH::ObjectLayer NUM_LAYERS = PhysicsLayerSettings::LayerCount;
    }

    namespace BroadPhaseLayers
    {
        static constexpr JPH::BroadPhaseLayer MAIN(0);
        static constexpr JPH::uint NUM_LAYERS = 1;
    }

    class BPLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface
    {
    public:
        JPH::uint GetNumBroadPhaseLayers() const override
        {
            return BroadPhaseLayers::NUM_LAYERS;
        }

        JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const override
        {
            (void)inLayer;
            return BroadPhaseLayers::MAIN;
        }

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
        const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer inLayer) const override
        {
            return (inLayer == BroadPhaseLayers::MAIN) ? "MAIN" : "INVALID";
        }
#endif
    };

    class ObjectVsBroadPhaseLayerFilterImpl final : public JPH::ObjectVsBroadPhaseLayerFilter
    {
    public:
        bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const override
        {
            return inLayer1 < Layers::NUM_LAYERS && inLayer2 == BroadPhaseLayers::MAIN;
        }
    };

    class ObjectLayerPairFilterImpl final : public JPH::ObjectLayerPairFilter
    {
    public:
        bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::ObjectLayer inLayer2) const override
        {
            if (inLayer1 >= Layers::NUM_LAYERS || inLayer2 >= Layers::NUM_LAYERS)
                return false;
            return PhysicsLayerSettings::Active().ShouldCollide(
                static_cast<int>(inLayer1), static_cast<int>(inLayer2));
        }
    };

    inline int GetEntityLayer(const entt::registry &registry, entt::entity entity)
    {
        if (entity == entt::null || !registry.valid(entity))
            return 0;
        const auto *flags = registry.try_get<EntityFlags>(entity);
        return PhysicsLayerSettings::ClampLayer(flags ? flags->Layer : 0);
    }
}
