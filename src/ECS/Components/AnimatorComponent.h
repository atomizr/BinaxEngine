#pragma once
#include "Renderer/Skeleton.h"
#include "Renderer/AnimationClip.h"
#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace Binax {

struct AnimatorComponent
{
    // Serialized (reflection)
    std::string SkeletonName;
    int   CurrentClip = 0;
    float Speed       = 1.0f;
    bool  Looping     = true;
    bool  Playing     = true;

    // Serialized via custom block in SceneSerializer
    std::vector<std::string> ClipNames;

    // Runtime only — NOT reflected, NOT serialized
    float          Time = 0.0f;
    SkeletonHandle Skeleton = kInvalidSkeleton;
    std::vector<AnimationHandle> Clips;
    std::vector<glm::mat4>       Palette;
    float LastEvalTime = -1e30f;
    int LastEvalClip = -1;
    SkeletonHandle LastEvalSkeleton = kInvalidSkeleton;
};

}