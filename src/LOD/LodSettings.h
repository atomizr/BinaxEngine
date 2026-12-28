#pragma once

#include "ECS/Components/LodComponent.h"
#include "Renderer/LodGPU.h"

#include <algorithm>
#include <cmath>

namespace Binax::LodSettings
{

inline int ResolveLevelCount(const LodComponent& component, int generatedLevels)
{
    return std::clamp(std::min(component.LevelCount, generatedLevels + 1),
                      1, kMaxLodLevels);
}

inline float QualityForLevel(const LodComponent& component, int level)
{
    if (level <= 0)
        return 1.0f;
    const float ratio = component.SimplifyRatio *
                        std::pow(std::clamp(component.SimplifyStep, 0.05f, 1.0f),
                                 static_cast<float>(level - 1));
    return std::clamp(ratio, 0.01f, 1.0f);
}

// Distances are strictly increasing in the GPU chain. The last level doubles
// as the cull distance, so even a too-small MaxDistance is raised past the
// previous threshold instead of hiding the mesh unexpectedly.
inline float LevelMaxDistance(const LodComponent& component, int level,
                              int resolvedLevelCount)
{
    float previous = std::max(component.BaseDistance, 0.01f);
    if (level <= 0)
        return previous;

    for (int i = 1; i <= level; ++i)
    {
        if (i == resolvedLevelCount - 1)
            previous = std::max(component.MaxDistance, previous + 0.01f);
        else
            previous = std::max(previous * std::max(component.DistanceScale, 1.0f),
                                previous + 0.01f);
    }
    return previous;
}

} // namespace Binax::LodSettings
