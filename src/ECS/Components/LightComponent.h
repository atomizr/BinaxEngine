#pragma once

#include <glm/glm.hpp>

namespace Binax {

enum class LightType
{
    Directional,
    Point,
    Spot
};

enum class ShadowMode
{
    None = 0,
    Hard = 1,
    Soft = 2,
};

enum class ShadowResolutionMode
{
    Global = 0,   
    Custom = 1,   
};

struct LightComponent
{
    LightType Type = LightType::Directional;
    glm::vec3 Color = glm::vec3(1.0f);
    float Intensity = 1.0f;
    float Range = 10.0f;
    float InnerCutoff = 0.9f;
    float OuterCutoff = 0.8f;

    
    
    
    ShadowMode           Mode           = ShadowMode::None;
    ShadowResolutionMode ResolutionMode = ShadowResolutionMode::Global;
    int                  ShadowResolution     = 2048;   
    float                ShadowStrength       = 1.0f;   
    float                BiasMultiplier       = 1.0f;   
};

}