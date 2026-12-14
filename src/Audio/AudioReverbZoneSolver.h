#pragma once
#include "Audio/AudioReverbSettings.h"
#include "Audio/AudioReverbLibrary.h"
#include "ECS/Components/AudioReverbZoneComponent.h"
#include "ECS/Components/AudioSourceComponent.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/WorldTransform.h"
#include "ECS/Components/EntityFlags.h"
#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

namespace Binax {

struct AudioReverbResult
{
    AudioReverbSettings Settings;
    float        Weight = 0.0f;
    entt::entity Zone = entt::null;
    bool         FromOverride = false;

    float EffectiveWet() const { return Weight * Settings.WetMix; }
};

class AudioReverbZoneSolver
{
public:
    // BoxSize / FadeDistance трактуются в ЛОКАЛЬНЫХ метрах зоны:
    // точка переводится в local space через inverse(world), поэтому
    // поворот, позиция и масштаб Transform учитываются автоматически.
    static float ZoneWeight(const glm::mat4& world,
                            const glm::vec3& boxSize,
                            float fadeDistance,
                            const glm::vec3& worldPoint)
    {
        const glm::mat4 inv = glm::inverse(world);
        const glm::vec3 lp = glm::vec3(inv * glm::vec4(worldPoint, 1.0f));
        const glm::vec3 half = glm::max(boxSize, glm::vec3(0.0f)) * 0.5f;
        const glm::vec3 d = glm::abs(lp) - half;
        const float outside = glm::length(glm::max(d, glm::vec3(0.0f)));

        if (outside <= 0.0f)
            return 1.0f;
        if (fadeDistance <= 1e-5f)
            return 0.0f;

        const float t = 1.0f - std::clamp(outside / fadeDistance, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    static AudioReverbResult Solve(entt::registry& registry,
                                   const AudioSourceComponent& source,
                                   const glm::vec3& sourcePos,
                                   const glm::vec3& listenerPos)
    {
        AudioReverbResult out;

        if (source.ReverbMode == AudioReverbMode::IgnoreZones)
            return out;

        if (source.ReverbMode == AudioReverbMode::OverrideZone)
        {
            if (source.ReverbZonePath.empty())
                return out;
            const AudioReverbSettings* preset =
                AudioReverbLibrary::Get().GetByPath(source.ReverbZonePath);
            if (!preset)
                return out;
            out.Settings = *preset;
            out.Weight = 1.0f;
            out.FromOverride = true;
            return out;
        }

        // AutoByZone: 3D — по позиции источника, 2D — по позиции слушателя.
        const glm::vec3 probe =
            (source.Spatial == AudioSpatialMode::Mode3D) ? sourcePos : listenerPos;

        int   bestPriority = std::numeric_limits<int>::min();
        float bestWeight = 0.0f;

        auto view = registry.view<Transform, AudioReverbZoneComponent>();
        for (auto e : view)
        {
            const auto& zc = view.get<AudioReverbZoneComponent>(e);
            if (!zc.Enabled)
                continue;
            if (registry.any_of<EntityFlags>(e) &&
                !registry.get<EntityFlags>(e).Enabled)
                continue;

            const glm::mat4 world = WorldMatrix(registry, e);
            const float w = ZoneWeight(world, zc.BoxSize, zc.FadeDistance, probe);
            if (w <= 0.0f)
                continue;

            if (zc.Priority > bestPriority ||
                (zc.Priority == bestPriority && w > bestWeight))
            {
                bestPriority = zc.Priority;
                bestWeight = w;
                out.Zone = e;
                out.Settings = zc.ToSettings();
                out.FromOverride = false;
            }
        }

        out.Weight = bestWeight;
        return out;
    }

private:
    static glm::mat4 WorldMatrix(entt::registry& registry, entt::entity e)
    {
        if (const auto* wt = registry.try_get<WorldTransform>(e))
            return wt->Matrix;
        return registry.get<Transform>(e).GetModelMatrix();
    }
};
}