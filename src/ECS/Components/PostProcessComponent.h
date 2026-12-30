#pragma once

#include <glm/glm.hpp>

namespace Binax
{

enum class TonemapMode
{
    ACES = 0,
    Reinhard,
    Filmic,
    AgX,
    Linear
};

enum class FogMode
{
    Linear = 0,
    Exponential,
    ExponentialSquared
};



struct PostProcessComponent
{
    bool Enabled = true;

    
    float Exposure = 1.0f;
    TonemapMode Tonemap = TonemapMode::ACES;

    
    float Contrast    = 1.0f;   
    float Saturation  = 1.0f;   
    float Temperature = 0.0f;   
    float Tint        = 0.0f;   

    
    glm::vec3 Lift  = glm::vec3(0.0f);
    glm::vec3 Gamma = glm::vec3(1.0f);
    glm::vec3 Gain  = glm::vec3(1.0f);

    
    bool  BloomEnabled   = true;
    float BloomThreshold = 1.0f;
    float BloomIntensity = 0.15f;


        
    bool  SSAOEnabled   = true;
    float SSAORadius    = 0.5f;
    float SSAOIntensity = 1.0f;
    float SSAOBias      = 0.025f;
    float SSAOPower     = 1.5f;
    int   SSAOSamples   = 16;

    // Screen-space reflections (march the reflection ray against the depth
    // buffer, applied to the opaque HDR buffer before transparency).
    bool  SSREnabled      = true;
    float SSRMaxDistance  = 30.0f;
    float SSRThickness    = 0.35f;
    float SSRIntensity    = 1.0f;
    int   SSRSteps        = 32;
    float SSRMaxRoughness = 0.5f;

    // Screen-space contact shadows for directional lights.
    bool  ContactShadowsEnabled   = true;
    float ContactShadowsDistance  = 0.6f;
    float ContactShadowsThickness = 0.06f;
    int   ContactShadowsSteps     = 16;
    float ContactShadowsStrength  = 1.0f;

        
    bool      VolumetricFogEnabled          = false;
    glm::vec3 VolumetricFogColor            = glm::vec3(1.0f, 0.95f, 0.85f);
    float     VolumetricFogIntensity        = 1.0f;
    float     VolumetricFogDensity          = 0.02f;
    float     VolumetricFogMinHeight        = -100.0f;
    float     VolumetricFogMaxHeight        =  100.0f;
    float     VolumetricFogDistance         =  100.0f;
    int       VolumetricFogSteps            =  64;
    int       VolumetricFogBlurIterations   =  2;
    float     VolumetricFogScattering       =  0.5f;

        
    bool      VolumetricFogNoiseEnabled   = false;
    float     VolumetricFogNoiseSpeed     = 0.5f;
    float     VolumetricFogNoiseScale     = 0.1f;
    float     VolumetricFogNoiseIntensity = 0.8f;

    
    bool  MotionBlurEnabled  = true;
    float MotionBlurStrength = 0.5f;
    int   MotionBlurSamples  = 8;

    
    bool  LensDistortionEnabled = false;
    float LensDistortion        = 0.0f;   

    
    bool  ChromaticAberrationEnabled = false;
    float ChromaticAberration        = 0.0f;   

    
    bool  VignetteEnabled    = true;
    float VignetteIntensity  = 0.35f;
    float VignetteSmoothness = 0.5f;

    
    bool  FilmGrainEnabled   = false;
    float FilmGrainIntensity = 0.08f;

    
    bool    FogEnabled = false;
    FogMode Fog        = FogMode::Exponential;
    glm::vec3 FogColor   = glm::vec3(0.62f, 0.70f, 0.80f);
    float   FogDensity   = 0.04f;   
    float   FogStart     = 5.0f;    
    float   FogEnd       = 60.0f;   
};

}
