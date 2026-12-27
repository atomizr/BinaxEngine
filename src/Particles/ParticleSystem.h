#pragma once

#include <entt/entt.hpp>

#include "ECS/Components/ParticleSystemComponent.h"
#include "Renderer/ParticleGPU.h"

#include <cstdint>

namespace Binax
{

// Bridges ECS emitter settings to the renderer's GPU particle pipeline.
// Per-particle state never visits the CPU: only emitter constants, a spawn
// count and a ring-buffer cursor are uploaded each frame.
class ParticleSystem
{
public:
    static void BuildFrameData(entt::registry& registry, float delta,
                               ParticleFrameData& out);
};

}
