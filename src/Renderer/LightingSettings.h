#pragma once
#include <cstdint>
#include <string>
#include <glm/glm.hpp>

namespace Binax {


struct LightingSettings
{
    
    bool  Enabled            = true;
    int   CascadeCount       = 3;
    int   GlobalResolution   = 2048;
    float MaxShadowDistance  = 80.0f;
    float CascadeSplitLambda = 0.75f;
    float DepthBias          = 0.002f;
    float NormalBias         = 0.02f;
    float ShadowSoftness     = 1.0f;
    float FadeOutDistance    = 10.0f;
    // Bit mask of physics layers whose objects cast shadows in the CSM
    // (directional), spot and point shadow passes. Default: all 32 layers.
    uint32_t ShadowLayerMask = 0xFFFFFFFFu;

    
    
    
    glm::vec3 AmbientColor     = glm::vec3(0.0f);
    float     AmbientIntensity = 1.0f;

    static constexpr int kVersion = 3;
};

class LightingSettingsSerializer
{
public:
    static bool Save(const LightingSettings& s, const std::string& filepath);
    static bool Load(LightingSettings& s, const std::string& filepath);
};


using ShadowSettings           = LightingSettings;
using ShadowSettingsSerializer = LightingSettingsSerializer;

}
