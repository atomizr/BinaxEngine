#pragma once

#include <glm/glm.hpp>

namespace Binax {

enum class VolumetricShaftResolutionScale : int
{
    Full    = 0,
    Half    = 1,
    Quarter = 2
};

enum class VolumetricShaftJitterMode : int
{
    None = 0,
    IGN  = 1
};

// Cone-mesh volumetric light shaft attached to a Spot Light entity.
// The engine generates the cone proxy mesh; the shaft is shaded per-pixel
// inside it (no full-screen raymarch) with a half-res + temporal pipeline.
struct VolumetricLightShaftComponent
{
    bool  Enabled    = true;
    bool  LinkToLight = true;

    glm::vec3 Tint      { 1.0f, 0.96f, 0.90f };
    glm::vec3 EdgeTint  { 0.65f, 0.78f, 1.0f };
    float ColorGradientPower = 1.4f;

    float Intensity    = 1.2f;
    float Scattering   = 0.35f;
    float Extinction   = 0.15f;
    float Anisotropy   = 0.72f;
    float DualLobeWeight = 0.15f;
    float AmbientFloor = 0.04f;

    float ConeInnerAngle   = 22.0f;   // half-angle, degrees
    float ConeOuterAngle   = 38.0f;   // half-angle, degrees
    float ConeEdgeSoftness = 0.35f;
    float FresnelEdgeFade  = 1.6f;
    float ApexFade         = 0.15f;

    float MaxDistance      = 65.0f;
    float StartOffset      = 0.25f;
    float DistanceFadeStart = 0.75f;
    float DepthSoftness    = 0.25f;
    float HeightFalloff    = 0.08f;
    float BaseHeight       = 0.0f;

    bool  NoiseEnabled     = true;
    float NoiseScale       = 0.35f;
    float NoiseStrength    = 0.45f;
    int   NoiseOctaves     = 3;
    glm::vec3 NoiseWind    { 0.2f, 0.05f, 0.1f };
    float NoiseContrast    = 1.2f;

    int   StepCount        = 24;
    VolumetricShaftResolutionScale ResolutionScale = VolumetricShaftResolutionScale::Half;
    VolumetricShaftJitterMode      JitterMode      = VolumetricShaftJitterMode::IGN;

    int   MaxCascade       = 3;
    float ShadowBias       = 0.002f;

    float TemporalBlend    = 0.90f;
    float NeighborhoodClamp = 1.25f;
    float BilateralDepthSigma = 0.1f;
};

}
