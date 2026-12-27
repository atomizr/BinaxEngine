#include "Particles/ParticleSystem.h"

#include "ECS/Components/EntityFlags.h"
#include "ECS/Components/WorldTransform.h"
#include "ECS/Systems/TransformSystem.h"
#include "Renderer/AssetRegistry.h"
#include "Renderer/TextureHandle.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace Binax
{
namespace
{

constexpr float kMaxParticleDelta = 0.1f;

void AddFloatToRotation(glm::vec4& rotationParams, float minDeg,
                        float maxDeg, float angMinDeg, float angMaxDeg)
{
    rotationParams.x = glm::radians(minDeg);
    rotationParams.y = glm::radians(maxDeg);
    rotationParams.z = glm::radians(angMinDeg);
    rotationParams.w = glm::radians(angMaxDeg);
}

// Advances emission timing and returns how many particles should be spawned
// this frame. Capacity is enforced here; the GPU emit pass performs the
// actual ring-buffer writes with a branch-free per-particle init.
std::uint32_t AdvanceEmission(ParticleSystemComponent& c,
                              std::uint32_t capacity, float delta)
{
    c.SystemTime += delta;
    if (!c.RuntimeStarted)
    {
        c.RuntimeStarted = true;
        c.DelayRemaining = std::max(c.StartDelay, 0.0f);
        c.CycleTime = 0.0f;
        c.EmissionAccumulator = 0.0f;
        c.BurstsFired = 0;
    }

    float remaining = delta;
    if (c.DelayRemaining > 0.0f)
    {
        const float used = std::min(remaining, c.DelayRemaining);
        c.DelayRemaining -= used;
        remaining -= used;
        if (c.DelayRemaining <= 1e-6f)
            c.DelayRemaining = 0.0f;
    }

    const float duration = std::max(c.Duration, 0.01f);
    const float rate = std::max(c.EmissionRate, 0.0f);
    const int burstCount = std::max(c.BurstCount, 0);
    const int repeatLimit = c.BurstRepeatCount > 0
                                ? c.BurstRepeatCount
                                : std::numeric_limits<int>::max();
    const float burstInterval =
        c.BurstInterval > 0.0f ? c.BurstInterval : duration + 1.0f;

    std::uint64_t spawn = 0;
    int cycleGuard = 0;
    while (remaining > 1e-7f && cycleGuard++ < 32)
    {
        if (c.CycleTime >= duration - 1e-6f)
        {
            if (c.Looping)
            {
                c.CycleTime = 0.0f;
                c.BurstsFired = 0;
            }
            else
            {
                break;
            }
        }

        const float step = std::min(remaining, std::max(duration - c.CycleTime, 0.0f));
        if (step <= 1e-7f)
        {
            if (c.Looping)
            {
                c.CycleTime = 0.0f;
                c.BurstsFired = 0;
                continue;
            }
            break;
        }

        if (c.Emitting)
        {
            c.EmissionAccumulator += rate * step;
            if (c.EmissionAccumulator >= 1.0f)
            {
                // Small epsilon avoids losing a particle when an exact boundary
                // such as 0.2 - 0.1 + 0.05 lands a few ULPs below 5.0.
                const float whole = std::floor(c.EmissionAccumulator + 1e-4f);
                c.EmissionAccumulator = std::max(c.EmissionAccumulator - whole, 0.0f);
                spawn += static_cast<std::uint64_t>(
                    std::min(whole, static_cast<float>(capacity)));
            }

            if (burstCount > 0)
            {
                const float stepEnd = c.CycleTime + step;
                int burstGuard = 0;
                while (c.BurstsFired < repeatLimit && burstGuard++ < 512)
                {
                    const float burstAt =
                        c.BurstTime + static_cast<float>(c.BurstsFired) * burstInterval;
                    if (burstAt > stepEnd + 1e-5f)
                        break;
                    spawn += static_cast<std::uint64_t>(burstCount);
                    ++c.BurstsFired;
                }
            }
        }

        c.CycleTime += step;
        remaining -= step;
        if (c.CycleTime >= duration - 1e-6f)
        {
            if (c.Looping)
            {
                c.CycleTime = 0.0f;
                c.BurstsFired = 0;
            }
            else
            {
                c.CycleTime = duration;
                break;
            }
        }
    }

    return static_cast<std::uint32_t>(
        std::min<std::uint64_t>(spawn, capacity));
}

void FillEmitterGPU(ParticleEmitterGPU& g, const ParticleSystemComponent& c,
                    const glm::mat4& model, std::uint32_t entityId,
                    std::uint32_t emitterIndex,
                    std::uint32_t startIndex, std::uint32_t capacity,
                    std::uint32_t spawnCount, std::uint32_t spawnStart)
{
    g = {};
    g.Model = model;
    g.ShapeParams = {
        static_cast<float>(static_cast<int>(c.Shape)),
        std::max(c.ShapeRadius, 0.0f),
        std::clamp(c.ShapeRadiusInner, 0.0f, std::max(c.ShapeRadius, 0.0f)),
        std::max(c.ShapeHeight, 0.0f)
    };
    g.ShapeExtents = {
        std::max(c.ShapeExtents.x, 0.0f),
        std::max(c.ShapeExtents.y, 0.0f),
        std::max(c.ShapeExtents.z, 0.0f),
        c.EmitFromSurface ? 1.0f : 0.0f
    };

    glm::vec3 direction = c.Direction;
    if (glm::dot(direction, direction) < 1e-10f)
        direction = glm::vec3(0.0f, 1.0f, 0.0f);
    direction = glm::normalize(direction);
    g.Direction = {
        direction,
        glm::radians(std::clamp(c.SpreadDegrees, 0.0f, 180.0f))
    };

    const float lifeMin = std::max(c.LifetimeMin, 0.01f);
    const float lifeMax = std::max(c.LifetimeMax, lifeMin);
    const float speedMin = std::max(c.SpeedMin, 0.0f);
    const float speedMax = std::max(c.SpeedMax, speedMin);
    g.LifeSpeed = { lifeMin, lifeMax, speedMin, speedMax };
    g.GravityDrag = { c.Gravity, std::max(c.Drag, 0.0f) };
    g.Turbulence = {
        std::max(c.TurbulenceStrength, 0.0f),
        std::max(c.TurbulenceFrequency, 1e-4f),
        c.TurbulenceSpeed,
        c.RadialAcceleration
    };
    g.ColorStart = c.ColorStart;
    g.ColorMid = c.ColorMid;
    g.ColorEnd = c.ColorEnd;
    g.SizeCurve = {
        std::max(c.SizeStart, 0.0f),
        std::max(c.SizeMid, 0.0f),
        std::max(c.SizeEnd, 0.0f),
        std::clamp(c.ColorMidPoint, 0.001f, 0.999f)
    };
    AddFloatToRotation(g.RotationParams, c.RotationMinDegrees,
                       c.RotationMaxDegrees, c.AngularVelocityMinDegrees,
                       c.AngularVelocityMaxDegrees);
    g.Collision = {
        c.GroundCollision ? 1.0f : 0.0f,
        c.GroundHeight,
        std::clamp(c.Restitution, 0.0f, 1.0f),
        std::clamp(c.GroundFriction, 0.0f, 1.0f)
    };
    g.Misc = {
        std::max(c.Intensity, 0.0f),
        std::max(c.SoftDistance, 0.0001f),
        std::max(c.MaxRenderDistance, 0.0f),
        std::clamp(c.EdgeSoftness, 0.01f, 1.0f)
    };
    g.Flags = {
        c.LocalSpace ? 1u : 0u,
        static_cast<std::uint32_t>(c.BlendMode),
        c.SoftParticles ? 1u : 0u,
        static_cast<std::uint32_t>(c.RandomSeed)
    };
    g.Range = { startIndex, capacity, spawnCount, spawnStart };

    const TextureHandle handle = c.TexturePath.empty()
                                     ? kInvalidTextureHandle
                                     : AssetRegistry::Get().GetTextureHandle(
                                           c.TexturePath, true);
    g.Texture = {
        static_cast<std::uint32_t>(handle & 0xFFFFFFFFull),
        static_cast<std::uint32_t>(handle >> 32),
        0u, 0u
    };
    g.Identity = { entityId, emitterIndex, 0u, 0u };
}

} // namespace

void ParticleSystem::BuildFrameData(entt::registry& registry, float delta,
                                    ParticleFrameData& out)
{
    out.Emitters.clear();
    out.DeltaTime = std::clamp(delta, 0.0f, kMaxParticleDelta);
    out.SpawnedThisFrame = 0;

    std::vector<entt::entity> order;
    const auto view = registry.view<ParticleSystemComponent>();
    order.reserve(16);
    for (const entt::entity entity : view)
    {
        const auto& c = view.get<ParticleSystemComponent>(entity);
        if (!c.Enabled)
            continue;
        if (registry.any_of<EntityFlags>(entity) &&
            !registry.get<EntityFlags>(entity).Enabled)
            continue;
        order.push_back(entity);
    }
    std::sort(order.begin(), order.end(),
              [](entt::entity a, entt::entity b)
              {
                  return entt::to_integral(a) < entt::to_integral(b);
              });

    out.Emitters.reserve(order.size());
    std::uint32_t nextStart = 0;
    for (const entt::entity entity : order)
    {
        const std::uint32_t remaining = kMaxTotalParticles - nextStart;
        if (remaining == 0)
            break;

        ParticleSystemComponent& c =
            registry.get<ParticleSystemComponent>(entity);
        std::uint32_t requested = static_cast<std::uint32_t>(
            std::clamp(c.MaxParticles, 1, static_cast<int>(kMaxParticlesPerEmitter)));
        const std::uint32_t capacity = std::min(requested, remaining);
        if (capacity == 0)
            continue;

        const std::uint32_t spawnStart = c.EmissionCursor % capacity;
        const std::uint32_t spawnCount =
            AdvanceEmission(c, capacity, out.DeltaTime);
        c.EmissionCursor = (spawnStart + spawnCount) % capacity;

        ParticleEmitterGPU emitter;
        const glm::mat4 model = TransformSystem::GetWorldMatrix(registry, entity);
        FillEmitterGPU(emitter, c, model, entt::to_integral(entity),
                       static_cast<std::uint32_t>(out.Emitters.size()),
                       nextStart, capacity, spawnCount, spawnStart);
        out.Emitters.push_back(emitter);

        nextStart += capacity;
        out.SpawnedThisFrame += spawnCount;
    }
}

} // namespace Binax
