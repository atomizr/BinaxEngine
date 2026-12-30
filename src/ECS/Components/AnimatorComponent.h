#pragma once
#include "Renderer/Skeleton.h"
#include "Renderer/AnimationClip.h"
#include "Animation/AnimatorRuntime.h"
#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace Binax {

struct AnimatorComponent
{
    
    std::string SkeletonName;
    int   CurrentClip = 0;
    float Speed       = 1.0f;
    bool  Looping     = true;
    bool  Playing     = true;

    
    std::vector<std::string> ClipNames;

    
    float          Time = 0.0f;
    SkeletonHandle Skeleton = kInvalidSkeleton;
    std::vector<AnimationHandle> Clips;
    std::vector<glm::mat4>       Palette;
    float LastEvalTime = -1e30f;
    int LastEvalClip = -1;
    SkeletonHandle LastEvalSkeleton = kInvalidSkeleton;

    // --- AnimatorController ---------------------------------------------
    // Name of a controller in AnimatorControllerLibrary ("" = legacy single
    // clip playback above).  When a controller is set, it drives the palette
    // and Runtime holds parameters, current state, cross-fade and root motion.
    std::string ControllerName;
    AnimatorRuntime Runtime;
};

}
