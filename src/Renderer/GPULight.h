#pragma once
#include <glm/glm.hpp>
#include <cstdint>

namespace Binax {

struct GPULight
{
    enum Type : int { Directional = 0, Point = 1, Spot = 2 };
    glm::vec3 Position    = glm::vec3(0.0f);
    float     Range       = 10.0f;
    glm::vec3 Direction   = glm::vec3(0.0f, -1.0f, 0.0f);
    float     Intensity   = 1.0f;
    glm::vec3 Color       = glm::vec3(1.0f);
    int       LightType   = Directional;
    float     InnerCutoff = 0.9f;
    float     OuterCutoff = 0.8f;
    int   ShadowMode      = 0; 
    float ShadowStrength  = 1.0f;
    float BiasMultiplier  = 1.0f;
    int   ShadowSlot      = -1;
    float _pad0 = 0.0f;
    float _pad1 = 0.0f;
    uint32_t EntityId     = 0xFFFFFFFFu;   // owning ECS entity (CPU-side only)

    // Optional LensFlareComponent data (CPU-side only; the deferred renderer
    // uploads compact screen-space arrays to the flare pass).
    int       FlareEnabled       = 0;
    float     FlareIntensity     = 0.0f;
    float     FlareSize          = 1.0f;
    float     FlareOcclusion     = 1.0f;
    float     FlareGhostIntensity = 0.0f;
    float     FlareHaloIntensity  = 0.0f;
    int       FlareGhostCount     = 0;
    glm::vec3 FlareTint           = glm::vec3(1.0f);
};

constexpr int kMaxLights          = 32;
constexpr int kMaxLensFlares      = 16;
constexpr int kMaxSpotShadows     = 4;
constexpr int kMaxPointShadows    = 2;

}
