#pragma once

#include <glm/glm.hpp>
#include <string>

namespace Binax {

enum class SkyboxMode
{
    Cubemap = 0,
    Procedural = 1
};

struct SkyboxComponent
{
    bool Enabled = true;

    // Cubemap: six face textures. Procedural: analytic sky gradient with a
    // sun disc, horizon glow and animated clouds (no textures required).
    SkyboxMode Mode = SkyboxMode::Cubemap;

    
    std::string FacePX;
    std::string FaceNX;
    std::string FacePY;
    std::string FaceNY;
    std::string FacePZ;
    std::string FaceNZ;

    
    float Rotation = 0.0f;

    
    float Brightness = 1.0f;

    // ---- Procedural sky ----
    glm::vec3 SunDirection{ 0.35f, 0.55f, -0.75f };
    glm::vec3 ZenithColor{ 0.10f, 0.26f, 0.58f };
    glm::vec3 HorizonColor{ 0.72f, 0.82f, 0.93f };
    glm::vec3 GroundColor{ 0.16f, 0.14f, 0.12f };
    glm::vec3 SunColor{ 1.0f, 0.93f, 0.78f };

    float SunSize = 1.5f;        // angular diameter in degrees
    float SunIntensity = 20.0f;  // HDR sun disc brightness
    float SunGlow = 0.6f;
    float Falloff = 3.0f;        // zenith -> horizon gradient power

    float CloudCoverage = 0.35f;
    float CloudDensity = 1.0f;
    float CloudScale = 1.0f;
    float CloudSpeed = 0.02f;
};

}
