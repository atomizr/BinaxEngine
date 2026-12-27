#include "Reflect/EngineReflection.h"
#include "Reflect/Reflection.h"
#include "Reflect/ComponentRegistry.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/MeshComponent.h"
#include "ECS/Components/MaterialComponent.h"
#include "ECS/Components/CameraComponent.h"
#include "ECS/Components/LightComponent.h"
#include "ECS/Components/VolumetricLightShaftComponent.h"
#include "ECS/Components/NameComponent.h"
#include "ECS/Components/EditorCameraComponent.h"
#include "ECS/Components/SkyboxComponent.h"
#include "ECS/Components/PostProcessComponent.h"
#include "ECS/Components/EntityFlags.h"
#include "ECS/Components/ReflectionProbeComponent.h"
#include "ECS/Components/AnimatorComponent.h"
#include "ECS/Components/RigidbodyComponent.h"
#include "ECS/Components/BoxColliderComponent.h"
#include "ECS/Components/SphereColliderComponent.h"
#include "ECS/Components/CapsuleColliderComponent.h"
#include "ECS/Components/RagdollComponent.h"
#include "ECS/Components/AudioReverbZoneComponent.h"
#include "ECS/Components/AudioSourceComponent.h"
#include "ECS/Components/ScriptComponent.h"
#include "ECS/Components/CharacterControllerComponent.h"
#include "ECS/Components/PlayerCameraComponent.h"

using namespace Binax;

BINAX_REFLECT(Binax::Transform)
{
    info.Add(&Transform::Position, "Position", PropertyKind::Vec3).SetSpeed(0.1f);
    info.Add(&Transform::Rotation, "Rotation", PropertyKind::Quat);
    info.Add(&Transform::Scale,    "Scale",    PropertyKind::Vec3).SetSpeed(0.1f);
}

BINAX_REFLECT(Binax::CameraComponent)
{
    info.Add(&CameraComponent::Projection, "Projection", PropertyKind::Enum).SetEnums({
        { static_cast<int>(ProjectionType::Perspective),  "Perspective"  },
        { static_cast<int>(ProjectionType::Orthographic), "Orthographic" }
    });
    info.Add(&CameraComponent::FOV,         "FOV",         PropertyKind::Float).SetRange(1.0f, 120.0f);
    info.Add(&CameraComponent::NearPlane,   "Near Plane",  PropertyKind::Float).SetRange(0.001f, 10.0f);
    info.Add(&CameraComponent::FarPlane,    "Far Plane",   PropertyKind::Float).SetRange(1.0f, 10000.0f);
    info.Add(&CameraComponent::OrthoSize,   "Ortho Size",  PropertyKind::Float).SetSpeed(0.1f);
    info.Add(&CameraComponent::AspectRatio, "Aspect",      PropertyKind::Float)
        .SetSpeed(0.01f).SetReadOnly().SetTransient();
    info.Add(&CameraComponent::Primary,     "Primary",     PropertyKind::Bool);

    
    info.Add(&CameraComponent::FXAAEnabled,          "FXAA",                    PropertyKind::Bool);
    info.Add(&CameraComponent::FXAAEdgeThreshold,    "FXAA Edge Threshold",     PropertyKind::Float)
        .SetRange(0.0f, 0.5f).SetSpeed(0.001f);
    info.Add(&CameraComponent::FXAAEdgeThresholdMin, "FXAA Edge Threshold Min", PropertyKind::Float)
        .SetRange(0.0f, 0.2f).SetSpeed(0.001f);
    info.Add(&CameraComponent::FXAASubpixelBlending, "FXAA Subpixel Blending",  PropertyKind::Float)
        .SetRange(0.0f, 1.0f);

    
    info.Add(&CameraComponent::TAAEnabled,       "TAA",                  PropertyKind::Bool);
    info.Add(&CameraComponent::TAAHistoryWeight, "TAA History Weight",   PropertyKind::Float)
        .SetRange(0.0f, 0.98f).SetSpeed(0.01f);
}

BINAX_REFLECT(Binax::EditorCameraComponent)
{
    info.Add(&EditorCameraComponent::MoveSpeed,       "Move Speed",       PropertyKind::Float).SetRange(0.1f, 20.0f);
    info.Add(&EditorCameraComponent::RotationSpeed,   "Rotation Speed",   PropertyKind::Float).SetRange(0.1f, 10.0f);
    info.Add(&EditorCameraComponent::SpeedMultiplier, "Speed Multiplier", PropertyKind::Float).SetRange(0.1f, 10.0f);
}

BINAX_REFLECT(Binax::LightComponent)
{
    info.Add(&LightComponent::Type, "Type", PropertyKind::Enum).SetEnums({
        { static_cast<int>(LightType::Directional), "Directional" },
        { static_cast<int>(LightType::Point),       "Point"       },
        { static_cast<int>(LightType::Spot),        "Spot"        }
    });
    info.Add(&LightComponent::Color,       "Color",        PropertyKind::Color3);
    info.Add(&LightComponent::Intensity,   "Intensity",    PropertyKind::Float).SetRange(0.0f, 10.0f);
    info.Add(&LightComponent::Range,       "Range",        PropertyKind::Float).SetRange(0.1f, 100.0f);
    info.Add(&LightComponent::InnerCutoff, "Inner Cutoff", PropertyKind::Float).SetRange(0.0f, 1.0f);
    info.Add(&LightComponent::OuterCutoff, "Outer Cutoff", PropertyKind::Float).SetRange(0.0f, 1.0f);

    
    
    info.Add(&LightComponent::Mode, "Shadow Mode", PropertyKind::Enum)
        .SetEnums({
            { (int)ShadowMode::None, "None" },
            { (int)ShadowMode::Hard, "Hard" },
            { (int)ShadowMode::Soft, "Soft" }
        });

    info.Add(&LightComponent::ResolutionMode, "Shadow Res Mode", PropertyKind::Enum)
        .SetEnums({
            { (int)ShadowResolutionMode::Global, "Global" },
            { (int)ShadowResolutionMode::Custom, "Custom" }
        });

    info.Add(&LightComponent::ShadowResolution, "Shadow Resolution", PropertyKind::Int)
        .SetRange(512.0f, 4096.0f).SetSpeed(256.0f);

    info.Add(&LightComponent::ShadowStrength, "Shadow Strength", PropertyKind::Float)
        .SetRange(0.0f, 1.0f);

    info.Add(&LightComponent::BiasMultiplier, "Bias Multiplier", PropertyKind::Float)
        .SetRange(0.1f, 10.0f).SetSpeed(0.05f);
}

BINAX_REFLECT(Binax::VolumetricLightShaftComponent)
{
    const auto noiseOn = [](const void* obj) -> bool
    {
        return static_cast<const VolumetricLightShaftComponent*>(obj)->NoiseEnabled;
    };

    info.Add(&VolumetricLightShaftComponent::Enabled,     "Enabled",       PropertyKind::Bool);
    info.Add(&VolumetricLightShaftComponent::LinkToLight, "Link To Light", PropertyKind::Bool);

    info.Add(&VolumetricLightShaftComponent::Tint,      "Tint",       PropertyKind::Color3);
    info.Add(&VolumetricLightShaftComponent::EdgeTint,  "Edge Tint",  PropertyKind::Color3);
    info.Add(&VolumetricLightShaftComponent::ColorGradientPower, "Color Gradient Power", PropertyKind::Float)
        .SetRange(0.1f, 8.0f).SetSpeed(0.05f);

    info.Add(&VolumetricLightShaftComponent::Intensity,  "Intensity",  PropertyKind::Float)
        .SetRange(0.0f, 10.0f).SetSpeed(0.01f);
    info.Add(&VolumetricLightShaftComponent::Scattering, "Scattering", PropertyKind::Float)
        .SetRange(0.0f, 5.0f).SetSpeed(0.01f);
    info.Add(&VolumetricLightShaftComponent::Extinction, "Extinction", PropertyKind::Float)
        .SetRange(0.0f, 5.0f).SetSpeed(0.01f);
    info.Add(&VolumetricLightShaftComponent::Anisotropy, "Anisotropy", PropertyKind::Float)
        .SetRange(-0.9f, 0.9f).SetSpeed(0.01f);
    info.Add(&VolumetricLightShaftComponent::DualLobeWeight, "Dual Lobe Weight", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f);
    info.Add(&VolumetricLightShaftComponent::AmbientFloor, "Ambient Floor", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.005f);

    info.Add(&VolumetricLightShaftComponent::ConeInnerAngle, "Cone Inner Angle", PropertyKind::Float)
        .SetRange(0.1f, 89.0f).SetSpeed(0.5f);
    info.Add(&VolumetricLightShaftComponent::ConeOuterAngle, "Cone Outer Angle", PropertyKind::Float)
        .SetRange(0.1f, 89.0f).SetSpeed(0.5f);
    info.Add(&VolumetricLightShaftComponent::ConeEdgeSoftness, "Cone Edge Softness", PropertyKind::Float)
        .SetRange(0.01f, 1.0f).SetSpeed(0.01f);
    info.Add(&VolumetricLightShaftComponent::FresnelEdgeFade, "Fresnel Edge Fade", PropertyKind::Float)
        .SetRange(0.0f, 8.0f).SetSpeed(0.05f);
    info.Add(&VolumetricLightShaftComponent::ApexFade, "Apex Fade", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f);

    info.Add(&VolumetricLightShaftComponent::MaxDistance, "Max Distance", PropertyKind::Float)
        .SetRange(0.1f, 500.0f).SetSpeed(0.5f);
    info.Add(&VolumetricLightShaftComponent::StartOffset, "Start Offset", PropertyKind::Float)
        .SetRange(0.0f, 20.0f).SetSpeed(0.05f);
    info.Add(&VolumetricLightShaftComponent::DistanceFadeStart, "Distance Fade Start", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f);
    info.Add(&VolumetricLightShaftComponent::DepthSoftness, "Depth Softness", PropertyKind::Float)
        .SetRange(0.001f, 5.0f).SetSpeed(0.01f);
    info.Add(&VolumetricLightShaftComponent::HeightFalloff, "Height Falloff", PropertyKind::Float)
        .SetRange(0.0f, 5.0f).SetSpeed(0.005f);
    info.Add(&VolumetricLightShaftComponent::BaseHeight, "Base Height", PropertyKind::Float)
        .SetRange(-1000.0f, 1000.0f).SetSpeed(0.1f);

    info.Add(&VolumetricLightShaftComponent::NoiseEnabled, "Noise", PropertyKind::Bool);
    info.Add(&VolumetricLightShaftComponent::NoiseScale, "Noise Scale", PropertyKind::Float)
        .SetRange(0.01f, 5.0f).SetSpeed(0.005f).SetVisibleWhen(noiseOn);
    info.Add(&VolumetricLightShaftComponent::NoiseStrength, "Noise Strength", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f).SetVisibleWhen(noiseOn);
    info.Add(&VolumetricLightShaftComponent::NoiseOctaves, "Noise Octaves", PropertyKind::Int)
        .SetRange(1.0f, 6.0f).SetVisibleWhen(noiseOn);
    info.Add(&VolumetricLightShaftComponent::NoiseWind, "Noise Wind", PropertyKind::Vec3)
        .SetSpeed(0.01f).SetVisibleWhen(noiseOn);
    info.Add(&VolumetricLightShaftComponent::NoiseContrast, "Noise Contrast", PropertyKind::Float)
        .SetRange(0.0f, 5.0f).SetSpeed(0.05f).SetVisibleWhen(noiseOn);

    info.Add(&VolumetricLightShaftComponent::StepCount, "Step Count", PropertyKind::Int)
        .SetRange(4.0f, 64.0f);
    info.Add(&VolumetricLightShaftComponent::ResolutionScale, "Resolution Scale", PropertyKind::Enum)
        .SetEnums({
            { static_cast<int>(VolumetricShaftResolutionScale::Full),    "Full"    },
            { static_cast<int>(VolumetricShaftResolutionScale::Half),    "Half"    },
            { static_cast<int>(VolumetricShaftResolutionScale::Quarter), "Quarter" }
        });
    info.Add(&VolumetricLightShaftComponent::JitterMode, "Jitter Mode", PropertyKind::Enum)
        .SetEnums({
            { static_cast<int>(VolumetricShaftJitterMode::None), "None" },
            { static_cast<int>(VolumetricShaftJitterMode::IGN),  "IGN"  }
        });

    info.Add(&VolumetricLightShaftComponent::MaxCascade, "Max Cascade", PropertyKind::Int)
        .SetRange(0.0f, 4.0f);
    info.Add(&VolumetricLightShaftComponent::ShadowBias, "Shadow Bias", PropertyKind::Float)
        .SetRange(0.0f, 0.1f).SetSpeed(0.0002f);

    info.Add(&VolumetricLightShaftComponent::TemporalBlend, "Temporal Blend", PropertyKind::Float)
        .SetRange(0.0f, 0.98f).SetSpeed(0.01f);
    info.Add(&VolumetricLightShaftComponent::NeighborhoodClamp, "Neighborhood Clamp", PropertyKind::Float)
        .SetRange(0.0f, 5.0f).SetSpeed(0.05f);
    info.Add(&VolumetricLightShaftComponent::BilateralDepthSigma, "Bilateral Depth Sigma", PropertyKind::Float)
        .SetRange(0.001f, 5.0f).SetSpeed(0.01f);
}

BINAX_REFLECT(Binax::MeshComponent)
{
    
    
    info.Add(&MeshComponent::MeshId, "Mesh Id", PropertyKind::UInt)
        .SetReadOnly().SetTransient();
}

BINAX_REFLECT(Binax::MaterialComponent)
{
    info.Add(&MaterialComponent::MaterialId, "Material Id", PropertyKind::UInt)
        .SetReadOnly().SetTransient();
}

BINAX_REFLECT(Binax::SkyboxComponent)
{
    info.Add(&SkyboxComponent::Enabled,    "Enabled",    PropertyKind::Bool);
    info.Add(&SkyboxComponent::FacePX,     "Face +X",    PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&SkyboxComponent::FaceNX,     "Face -X",    PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&SkyboxComponent::FacePY,     "Face +Y",    PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&SkyboxComponent::FaceNY,     "Face -Y",    PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&SkyboxComponent::FacePZ,     "Face +Z",    PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&SkyboxComponent::FaceNZ,     "Face -Z",    PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&SkyboxComponent::Rotation,   "Rotation",   PropertyKind::Float).SetRange(-180.0f, 180.0f);
    info.Add(&SkyboxComponent::Brightness, "Brightness", PropertyKind::Float).SetRange(0.0f, 10.0f);
}

BINAX_REFLECT(Binax::EntityFlags)
{
    info.Add(&EntityFlags::Enabled, "Enabled", PropertyKind::Bool);
    info.Add(&EntityFlags::Static,  "Static",  PropertyKind::Bool);
}

BINAX_REFLECT(Binax::NameComponent)
{
    info.Add(&NameComponent::Name, "Name", PropertyKind::String);
}

BINAX_REFLECT(Binax::ReflectionProbeComponent)
{
    info.Add(&ReflectionProbeComponent::BoxExtents,    "Box Extents",    PropertyKind::Vec3)
        .SetSpeed(0.1f);
    info.Add(&ReflectionProbeComponent::Realtime,      "Realtime",       PropertyKind::Bool);
    info.Add(&ReflectionProbeComponent::BoxProjection, "Box Projection", PropertyKind::Bool);
    info.Add(&ReflectionProbeComponent::ReflectSkybox, "Reflect Skybox", PropertyKind::Bool);
    info.Add(&ReflectionProbeComponent::Resolution, "Resolution", PropertyKind::Enum)
        .SetEnums({
            { 128,  "128"  },
            { 256,  "256"  },
            { 512,  "512"  },
            { 1024, "1024" }
        })
        .SetVisibleWhen([](const void*) { return false; });
    info.Add(&ReflectionProbeComponent::ProbeIndex, "Probe Index", PropertyKind::UInt)
        .SetReadOnly().SetTransient();
    info.Add(&ReflectionProbeComponent::NeedsBake, "Needs Bake", PropertyKind::Bool)
        .SetReadOnly().SetTransient();
}

BINAX_REFLECT(Binax::AnimatorComponent)
{
    info.Add(&AnimatorComponent::SkeletonName, "Skeleton", PropertyKind::String)
        .SetReadOnly();
    info.Add(&AnimatorComponent::Speed, "Speed", PropertyKind::Float)
        .SetRange(-4.0f, 4.0f)
        .SetSpeed(0.05f);
    info.Add(&AnimatorComponent::CurrentClip, "Current Clip", PropertyKind::Int)
        .SetVisibleWhen([](const void *)
                        { return false; });
    info.Add(&AnimatorComponent::Looping, "Looping", PropertyKind::Bool)
        .SetVisibleWhen([](const void *)
                        { return false; });
    info.Add(&AnimatorComponent::Playing, "Playing", PropertyKind::Bool)
        .SetVisibleWhen([](const void *)
                        { return false; });
}

BINAX_REFLECT(Binax::PostProcessComponent)
{
    info.Add(&PostProcessComponent::Enabled,  "Enabled",  PropertyKind::Bool);
    info.Add(&PostProcessComponent::Exposure, "Exposure", PropertyKind::Float)
        .SetRange(0.1f, 4.0f).SetSpeed(0.01f);
    info.Add(&PostProcessComponent::Tonemap, "Tonemap", PropertyKind::Enum).SetEnums({
        { static_cast<int>(TonemapMode::ACES),     "ACES"    },
        { static_cast<int>(TonemapMode::Reinhard), "Reinhard" },
        { static_cast<int>(TonemapMode::Filmic),   "Filmic"   },
        { static_cast<int>(TonemapMode::AgX),      "AgX"      },
        { static_cast<int>(TonemapMode::Linear),   "Linear"   }
    });

    
    info.Add(&PostProcessComponent::Contrast,    "Contrast",    PropertyKind::Float).SetRange(0.0f, 2.0f).SetSpeed(0.01f);
    info.Add(&PostProcessComponent::Saturation,  "Saturation",  PropertyKind::Float).SetRange(0.0f, 2.0f).SetSpeed(0.01f);
    info.Add(&PostProcessComponent::Temperature, "Temperature", PropertyKind::Float).SetRange(-1.0f, 1.0f).SetSpeed(0.01f);
    info.Add(&PostProcessComponent::Tint,        "Tint",        PropertyKind::Float).SetRange(-1.0f, 1.0f).SetSpeed(0.01f);
    info.Add(&PostProcessComponent::Lift,  "Lift",  PropertyKind::Color3);
    info.Add(&PostProcessComponent::Gamma, "Gamma", PropertyKind::Color3);
    info.Add(&PostProcessComponent::Gain,  "Gain",  PropertyKind::Color3);

    
    info.Add(&PostProcessComponent::BloomEnabled,   "Bloom",           PropertyKind::Bool);
    info.Add(&PostProcessComponent::BloomThreshold, "Bloom Threshold", PropertyKind::Float)
        .SetRange(0.0f, 10.0f).SetSpeed(0.01f);
    info.Add(&PostProcessComponent::BloomIntensity, "Bloom Intensity", PropertyKind::Float)
        .SetRange(0.0f, 2.0f).SetSpeed(0.005f);

        
    info.Add(&PostProcessComponent::SSAOEnabled,   "SSAO",           PropertyKind::Bool);
    info.Add(&PostProcessComponent::SSAORadius,    "SSAO Radius",    PropertyKind::Float)
        .SetRange(0.01f, 5.0f).SetSpeed(0.01f);
    info.Add(&PostProcessComponent::SSAOIntensity, "SSAO Intensity", PropertyKind::Float)
        .SetRange(0.0f, 3.0f).SetSpeed(0.01f);
    info.Add(&PostProcessComponent::SSAOBias,      "SSAO Bias",      PropertyKind::Float)
        .SetRange(0.0f, 0.5f).SetSpeed(0.001f);
    info.Add(&PostProcessComponent::SSAOPower,     "SSAO Power",     PropertyKind::Float)
        .SetRange(0.5f, 5.0f).SetSpeed(0.01f);
    info.Add(&PostProcessComponent::SSAOSamples,   "SSAO Samples",   PropertyKind::Int)
        .SetRange(4.0f, 32.0f);

        
    info.Add(&PostProcessComponent::VolumetricFogEnabled, "Volumetric Fog", PropertyKind::Bool);
    info.Add(&PostProcessComponent::VolumetricFogColor,   "Fog Ray Color",  PropertyKind::Color3);
    info.Add(&PostProcessComponent::VolumetricFogIntensity, "Ray Brightness", PropertyKind::Float)
        .SetRange(0.0f, 10.0f).SetSpeed(0.05f);
    info.Add(&PostProcessComponent::VolumetricFogDensity, "Ray Density",    PropertyKind::Float)
        .SetRange(0.0f, 0.5f).SetSpeed(0.001f);
    info.Add(&PostProcessComponent::VolumetricFogMinHeight, "Min Height",   PropertyKind::Float)
        .SetRange(-1000.0f, 1000.0f).SetSpeed(0.5f);
    info.Add(&PostProcessComponent::VolumetricFogMaxHeight, "Max Height",   PropertyKind::Float)
        .SetRange(-1000.0f, 1000.0f).SetSpeed(0.5f);
    info.Add(&PostProcessComponent::VolumetricFogDistance,  "Max Distance", PropertyKind::Float)
        .SetRange(1.0f, 1000.0f).SetSpeed(1.0f);
    info.Add(&PostProcessComponent::VolumetricFogSteps,     "Ray Steps",    PropertyKind::Int)
        .SetRange(8.0f, 128.0f);
    info.Add(&PostProcessComponent::VolumetricFogBlurIterations, "Blur Iterations", PropertyKind::Int)
        .SetRange(0.0f, 8.0f);
    info.Add(&PostProcessComponent::VolumetricFogScattering, "Scattering",  PropertyKind::Float)
        .SetRange(0.0f, 0.95f).SetSpeed(0.01f);
        
    info.Add(&PostProcessComponent::VolumetricFogNoiseEnabled, "Noise", PropertyKind::Bool);
    info.Add(&PostProcessComponent::VolumetricFogNoiseSpeed, "Noise Speed", PropertyKind::Float)
        .SetRange(0.0f, 20.0f).SetSpeed(0.05f);
    info.Add(&PostProcessComponent::VolumetricFogNoiseScale, "Noise Scale", PropertyKind::Float)
        .SetRange(0.001f, 2.0f).SetSpeed(0.001f);
    info.Add(&PostProcessComponent::VolumetricFogNoiseIntensity, "Noise Intensity", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f);

    
    info.Add(&PostProcessComponent::MotionBlurEnabled,  "Motion Blur",         PropertyKind::Bool);
    info.Add(&PostProcessComponent::MotionBlurStrength, "Motion Blur Strength", PropertyKind::Float)
        .SetRange(0.0f, 2.0f).SetSpeed(0.01f);
    info.Add(&PostProcessComponent::MotionBlurSamples,  "Motion Blur Samples",  PropertyKind::Int)
        .SetRange(2.0f, 16.0f);

    
    info.Add(&PostProcessComponent::LensDistortionEnabled, "Lens Distortion",    PropertyKind::Bool);
    info.Add(&PostProcessComponent::LensDistortion,        "Distortion Amount",  PropertyKind::Float)
        .SetRange(-0.5f, 0.5f).SetSpeed(0.001f);

    
    info.Add(&PostProcessComponent::ChromaticAberrationEnabled, "Chromatic Aberration", PropertyKind::Bool);
    info.Add(&PostProcessComponent::ChromaticAberration,        "CA Amount",            PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.005f);

    
    info.Add(&PostProcessComponent::VignetteEnabled,    "Vignette",            PropertyKind::Bool);
    info.Add(&PostProcessComponent::VignetteIntensity,  "Vignette Intensity",  PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.005f);
    info.Add(&PostProcessComponent::VignetteSmoothness, "Vignette Smoothness", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.005f);

    
    info.Add(&PostProcessComponent::FilmGrainEnabled,   "Film Grain",           PropertyKind::Bool);
    info.Add(&PostProcessComponent::FilmGrainIntensity, "Film Grain Intensity", PropertyKind::Float)
        .SetRange(0.0f, 0.5f).SetSpeed(0.001f);

    
    info.Add(&PostProcessComponent::FogEnabled, "Fog", PropertyKind::Bool);
    info.Add(&PostProcessComponent::Fog, "Fog Mode", PropertyKind::Enum).SetEnums({
        { static_cast<int>(FogMode::Linear),             "Linear"             },
        { static_cast<int>(FogMode::Exponential),        "Exponential"        },
        { static_cast<int>(FogMode::ExponentialSquared), "Exponential Squared" }
    });
    info.Add(&PostProcessComponent::FogColor,   "Fog Color",   PropertyKind::Color3);
    info.Add(&PostProcessComponent::FogDensity, "Fog Density", PropertyKind::Float)
        .SetRange(0.0f, 0.5f).SetSpeed(0.001f);
    info.Add(&PostProcessComponent::FogStart,   "Fog Start",   PropertyKind::Float)
        .SetRange(0.0f, 500.0f).SetSpeed(0.1f);
    info.Add(&PostProcessComponent::FogEnd,     "Fog End",     PropertyKind::Float)
        .SetRange(0.0f, 2000.0f).SetSpeed(0.5f);
}
BINAX_REFLECT(Binax::RigidbodyComponent)
{
    const auto isDynamic = [](const void *obj) -> bool
    {
        return static_cast<const RigidbodyComponent *>(obj)->Motion == RigidbodyMotionType::Dynamic;
    };
    info.Add(&RigidbodyComponent::Motion, "Motion", PropertyKind::Enum).SetEnums({{static_cast<int>(RigidbodyMotionType::Static), "Static"}, {static_cast<int>(RigidbodyMotionType::Kinematic), "Kinematic"}, {static_cast<int>(RigidbodyMotionType::Dynamic), "Dynamic"}});
    info.Add(&RigidbodyComponent::Mass, "Mass", PropertyKind::Float)
        .SetRange(0.001f, 10000.0f)
        .SetSpeed(0.1f)
        .SetVisibleWhen(isDynamic);
    info.Add(&RigidbodyComponent::LinearDamping, "Linear Damping", PropertyKind::Float)
        .SetRange(0.0f, 10.0f)
        .SetSpeed(0.01f)
        .SetVisibleWhen(isDynamic);
    info.Add(&RigidbodyComponent::AngularDamping, "Angular Damping", PropertyKind::Float)
        .SetRange(0.0f, 10.0f)
        .SetSpeed(0.01f)
        .SetVisibleWhen(isDynamic);
    info.Add(&RigidbodyComponent::UseGravity, "Use Gravity", PropertyKind::Bool)
        .SetVisibleWhen(isDynamic);
    info.Add(&RigidbodyComponent::LockPositionX, "Lock Position X", PropertyKind::Bool)
        .SetVisibleWhen(isDynamic);
    info.Add(&RigidbodyComponent::LockPositionY, "Lock Position Y", PropertyKind::Bool)
        .SetVisibleWhen(isDynamic);
    info.Add(&RigidbodyComponent::LockPositionZ, "Lock Position Z", PropertyKind::Bool)
        .SetVisibleWhen(isDynamic);
    info.Add(&RigidbodyComponent::LockRotationX, "Lock Rotation X", PropertyKind::Bool)
        .SetVisibleWhen(isDynamic);
    info.Add(&RigidbodyComponent::LockRotationY, "Lock Rotation Y", PropertyKind::Bool)
        .SetVisibleWhen(isDynamic);
    info.Add(&RigidbodyComponent::LockRotationZ, "Lock Rotation Z", PropertyKind::Bool)
        .SetVisibleWhen(isDynamic);
}

BINAX_REFLECT(Binax::BoxColliderComponent)
{
    info.Add(&BoxColliderComponent::HalfExtents, "Half Extents", PropertyKind::Vec3).SetSpeed(0.05f);
    info.Add(&BoxColliderComponent::Offset, "Offset", PropertyKind::Vec3).SetSpeed(0.05f);
    info.Add(&BoxColliderComponent::IsTrigger, "Is Trigger", PropertyKind::Bool);
    info.Add(&BoxColliderComponent::Friction, "Friction", PropertyKind::Float).SetRange(0.0f, 1.0f).SetSpeed(0.01f);
    info.Add(&BoxColliderComponent::Restitution, "Restitution", PropertyKind::Float).SetRange(0.0f, 1.0f).SetSpeed(0.01f);
}

BINAX_REFLECT(Binax::SphereColliderComponent)
{
    info.Add(&SphereColliderComponent::Radius, "Radius", PropertyKind::Float).SetRange(0.001f, 1000.0f).SetSpeed(0.01f);
    info.Add(&SphereColliderComponent::Offset, "Offset", PropertyKind::Vec3).SetSpeed(0.05f);
    info.Add(&SphereColliderComponent::IsTrigger, "Is Trigger", PropertyKind::Bool);
    info.Add(&SphereColliderComponent::Friction, "Friction", PropertyKind::Float).SetRange(0.0f, 1.0f).SetSpeed(0.01f);
    info.Add(&SphereColliderComponent::Restitution, "Restitution", PropertyKind::Float).SetRange(0.0f, 1.0f).SetSpeed(0.01f);
}

BINAX_REFLECT(Binax::CapsuleColliderComponent)
{
    info.Add(&CapsuleColliderComponent::Radius, "Radius", PropertyKind::Float).SetRange(0.001f, 1000.0f).SetSpeed(0.01f);
    info.Add(&CapsuleColliderComponent::HalfHeight, "Half Height", PropertyKind::Float).SetRange(0.0f, 1000.0f).SetSpeed(0.01f);
    info.Add(&CapsuleColliderComponent::Offset, "Offset", PropertyKind::Vec3).SetSpeed(0.05f);
    info.Add(&CapsuleColliderComponent::IsTrigger, "Is Trigger", PropertyKind::Bool);
    info.Add(&CapsuleColliderComponent::Friction, "Friction", PropertyKind::Float).SetRange(0.0f, 1.0f).SetSpeed(0.01f);
    info.Add(&CapsuleColliderComponent::Restitution, "Restitution", PropertyKind::Float).SetRange(0.0f, 1.0f).SetSpeed(0.01f);
}
BINAX_REFLECT(Binax::RagdollComponent)
{
    info.Add(&RagdollComponent::Enabled, "Enabled", PropertyKind::Bool);
    info.Add(&RagdollComponent::Active, "Active", PropertyKind::Bool)
        .SetVisibleWhen([](const void *)
                        { return false; });
    info.Add(&RagdollComponent::BlendInTime, "Blend In Time", PropertyKind::Float)
        .SetRange(0.0f, 2.0f)
        .SetSpeed(0.01f);
    info.Add(&RagdollComponent::GetUpTime, "Get Up Time", PropertyKind::Float)
        .SetRange(0.05f, 5.0f)
        .SetSpeed(0.05f);
    info.Add(&RagdollComponent::RadiusScale, "Radius Scale", PropertyKind::Float)
        .SetRange(0.05f, 0.34f)
        .SetSpeed(0.01f);
    info.Add(&RagdollComponent::MinRadius, "Min Radius", PropertyKind::Float)
        .SetRange(0.005f, 0.5f)
        .SetSpeed(0.005f);
    info.Add(&RagdollComponent::TotalMass, "Total Mass", PropertyKind::Float)
        .SetRange(1.0f, 500.0f)
        .SetSpeed(1.0f);
    info.Add(&RagdollComponent::LinearDamping, "Linear Damping", PropertyKind::Float)
        .SetRange(0.0f, 5.0f)
        .SetSpeed(0.01f);
    info.Add(&RagdollComponent::AngularDamping, "Angular Damping", PropertyKind::Float)
        .SetRange(0.0f, 5.0f)
        .SetSpeed(0.01f);
    info.Add(&RagdollComponent::Friction, "Friction", PropertyKind::Float)
        .SetRange(0.0f, 1.0f)
        .SetSpeed(0.01f);
    info.Add(&RagdollComponent::JointLimitScale, "Joint Limit Scale", PropertyKind::Float)
        .SetRange(0.1f, 1.5f)
        .SetSpeed(0.05f);
    info.Add(&RagdollComponent::JointFriction, "Joint Friction", PropertyKind::Float)
        .SetRange(0.0f, 30.0f)
        .SetSpeed(0.5f);
    info.Add(&RagdollComponent::SelfCollision, "Self Collision", PropertyKind::Bool);
    info.Add(&RagdollComponent::CapsuleFill, "Capsule Fill", PropertyKind::Float)
        .SetRange(0.4f, 1.0f)
        .SetSpeed(0.01f);
    info.Add(&RagdollComponent::InheritVelocity, "Inherit Velocity", PropertyKind::Bool);
    info.Add(&RagdollComponent::MaxInheritSpeed, "Max Inherit Speed", PropertyKind::Float)
        .SetRange(0.0f, 20.0f)
        .SetSpeed(0.25f);
    info.Add(&RagdollComponent::MaxBodies, "Max Bodies", PropertyKind::Int)
        .SetRange(1.0f, 64.0f);
    info.Add(&RagdollComponent::BoneFilter, "Bone Filter", PropertyKind::String);
}
BINAX_REFLECT(Binax::AudioSourceComponent)
{
    info.Add(&AudioSourceComponent::ClipPath, "Clip Path", PropertyKind::Asset)
        .SetAssetType("Audio");
    info.Add(&AudioSourceComponent::Stream, "Stream From Disk", PropertyKind::Bool);
    info.Add(&AudioSourceComponent::PlayOnStart, "Play On Start", PropertyKind::Bool);
    info.Add(&AudioSourceComponent::Loop, "Loop", PropertyKind::Bool);
    info.Add(&AudioSourceComponent::Volume, "Volume", PropertyKind::Float)
        .SetRange(0.0f, 2.0f)
        .SetSpeed(0.01f);
    info.Add(&AudioSourceComponent::Pitch, "Pitch", PropertyKind::Float)
        .SetRange(0.1f, 3.0f)
        .SetSpeed(0.01f);
    info.Add(&AudioSourceComponent::Bus, "Bus", PropertyKind::Enum).SetEnums({{static_cast<int>(AudioBus::Master), "Master"}, {static_cast<int>(AudioBus::Music), "Music"}, {static_cast<int>(AudioBus::SFX), "SFX"}, {static_cast<int>(AudioBus::Ambience), "Ambience"}, {static_cast<int>(AudioBus::UI), "UI"}});
    info.Add(&AudioSourceComponent::Spatial, "Spatial", PropertyKind::Enum).SetEnums({{static_cast<int>(AudioSpatialMode::Mode2D), "2D"}, {static_cast<int>(AudioSpatialMode::Mode3D), "3D"}});
    const auto is3D = [](const void *obj) -> bool
    {
        return static_cast<const AudioSourceComponent *>(obj)->Spatial ==
               AudioSpatialMode::Mode3D;
    };
    info.Add(&AudioSourceComponent::MinDistance, "Min Distance", PropertyKind::Float)
        .SetRange(0.01f, 1000.0f)
        .SetSpeed(0.1f)
        .SetVisibleWhen(is3D);
    info.Add(&AudioSourceComponent::MaxDistance, "Max Distance", PropertyKind::Float)
        .SetRange(0.1f, 10000.0f)
        .SetSpeed(0.5f)
        .SetVisibleWhen(is3D);
    info.Add(&AudioSourceComponent::Rolloff, "Rolloff", PropertyKind::Float)
        .SetRange(0.0f, 10.0f)
        .SetSpeed(0.05f)
        .SetVisibleWhen(is3D);
    info.Add(&AudioSourceComponent::DopplerFactor, "Doppler Factor", PropertyKind::Float)
        .SetRange(0.0f, 5.0f)
        .SetSpeed(0.05f)
        .SetVisibleWhen(is3D);
    info.Add(&AudioSourceComponent::ReverbMode, "Reverb Mode", PropertyKind::Enum).SetEnums({{static_cast<int>(AudioReverbMode::AutoByZone), "Auto By Zone"}, {static_cast<int>(AudioReverbMode::OverrideZone), "Override Zone"}, {static_cast<int>(AudioReverbMode::IgnoreZones), "Ignore Zones"}});
    info.Add(&AudioSourceComponent::ReverbZonePath, "Reverb Zone", PropertyKind::Asset)
        .SetAssetType("AudioReverb")
        .SetVisibleWhen([](const void *obj) -> bool
                        { return static_cast<const AudioSourceComponent *>(obj)->ReverbMode ==
                                 AudioReverbMode::OverrideZone; });
}
BINAX_REFLECT(Binax::AudioReverbZoneComponent)
{
    info.Add(&AudioReverbZoneComponent::Enabled, "Enabled", PropertyKind::Bool);
    info.Add(&AudioReverbZoneComponent::PresetPath, "Preset Path", PropertyKind::Asset)
        .SetAssetType("AudioReverb");
    info.Add(&AudioReverbZoneComponent::BoxSize, "Box Size", PropertyKind::Vec3)
        .SetSpeed(0.1f);
    info.Add(&AudioReverbZoneComponent::FadeDistance, "Fade Distance", PropertyKind::Float)
        .SetRange(0.0f, 200.0f)
        .SetSpeed(0.1f);
    info.Add(&AudioReverbZoneComponent::Priority, "Priority", PropertyKind::Int)
        .SetRange(-100.0f, 100.0f)
        .SetSpeed(1.0f);
    info.Add(&AudioReverbZoneComponent::PresetName, "Preset Name", PropertyKind::String);
    info.Add(&AudioReverbZoneComponent::Room, "Room (mB)", PropertyKind::Float)
        .SetRange(-10000.0f, 0.0f)
        .SetSpeed(10.0f);
    info.Add(&AudioReverbZoneComponent::RoomHF, "Room HF (mB)", PropertyKind::Float)
        .SetRange(-10000.0f, 0.0f)
        .SetSpeed(10.0f);
    info.Add(&AudioReverbZoneComponent::DecayTime, "Decay Time (s)", PropertyKind::Float)
        .SetRange(0.1f, 20.0f)
        .SetSpeed(0.01f);
    info.Add(&AudioReverbZoneComponent::DecayHFRatio, "Decay HF Ratio", PropertyKind::Float)
        .SetRange(0.1f, 2.0f)
        .SetSpeed(0.01f);
    info.Add(&AudioReverbZoneComponent::Reflections, "Reflections (mB)", PropertyKind::Float)
        .SetRange(-10000.0f, 1000.0f)
        .SetSpeed(10.0f);
    info.Add(&AudioReverbZoneComponent::ReflectionsDelay, "Reflections Delay (s)", PropertyKind::Float)
        .SetRange(0.0f, 0.3f)
        .SetSpeed(0.001f);
    info.Add(&AudioReverbZoneComponent::Reverb, "Reverb (mB)", PropertyKind::Float)
        .SetRange(-10000.0f, 2000.0f)
        .SetSpeed(10.0f);
    info.Add(&AudioReverbZoneComponent::ReverbDelay, "Reverb Delay (s)", PropertyKind::Float)
        .SetRange(0.0f, 0.1f)
        .SetSpeed(0.001f);
    info.Add(&AudioReverbZoneComponent::Diffusion, "Diffusion (%)", PropertyKind::Float)
        .SetRange(0.0f, 100.0f)
        .SetSpeed(0.5f);
    info.Add(&AudioReverbZoneComponent::Density, "Density (%)", PropertyKind::Float)
        .SetRange(0.0f, 100.0f)
        .SetSpeed(0.5f);
    info.Add(&AudioReverbZoneComponent::HFReference, "HF Reference (Hz)", PropertyKind::Float)
        .SetRange(20.0f, 20000.0f)
        .SetSpeed(50.0f);
    info.Add(&AudioReverbZoneComponent::WetMix, "Wet Mix", PropertyKind::Float)
        .SetRange(0.0f, 1.0f)
        .SetSpeed(0.01f);
}

BINAX_REFLECT(Binax::ScriptComponent)
{
    info.Add(&ScriptComponent::ScriptPath, "Script Path", PropertyKind::Asset)
        .SetAssetType("Lua");
}

BINAX_REFLECT(Binax::CharacterControllerComponent)
{
    info.Add(&CharacterControllerComponent::Enabled, "Enabled", PropertyKind::Bool);
    info.Add(&CharacterControllerComponent::Radius, "Radius", PropertyKind::Float)
        .SetRange(0.05f, 2.0f)
        .SetSpeed(0.01f);
    info.Add(&CharacterControllerComponent::HalfHeight, "Half Height", PropertyKind::Float)
        .SetRange(0.0f, 3.0f)
        .SetSpeed(0.01f);
    info.Add(&CharacterControllerComponent::Offset, "Capsule Offset", PropertyKind::Vec3)
        .SetSpeed(0.05f);
    info.Add(&CharacterControllerComponent::SkinWidth, "Skin Width", PropertyKind::Float)
        .SetRange(0.002f, 0.2f)
        .SetSpeed(0.005f);
    info.Add(&CharacterControllerComponent::StepOffset, "Step Offset", PropertyKind::Float)
        .SetRange(0.0f, 1.0f)
        .SetSpeed(0.01f);
    info.Add(&CharacterControllerComponent::MaxSlopeAngle, "Max Slope (deg)", PropertyKind::Float)
        .SetRange(0.0f, 80.0f)
        .SetSpeed(1.0f);
    info.Add(&CharacterControllerComponent::Gravity, "Gravity", PropertyKind::Float)
        .SetRange(-60.0f, 0.0f)
        .SetSpeed(0.5f);
    info.Add(&CharacterControllerComponent::JumpSpeed, "Jump Speed", PropertyKind::Float)
        .SetRange(0.0f, 20.0f)
        .SetSpeed(0.1f);
    info.Add(&CharacterControllerComponent::GroundSnap, "Ground Snap", PropertyKind::Float)
        .SetRange(0.01f, 0.5f)
        .SetSpeed(0.01f);
    info.Add(&CharacterControllerComponent::MoveSpeed, "Move Speed", PropertyKind::Float)
        .SetRange(0.0f, 20.0f)
        .SetSpeed(0.1f);
    info.Add(&CharacterControllerComponent::SprintMultiplier, "Sprint Multiplier", PropertyKind::Float)
        .SetRange(1.0f, 5.0f)
        .SetSpeed(0.1f);
    info.Add(&CharacterControllerComponent::Acceleration, "Acceleration", PropertyKind::Float)
        .SetRange(1.0f, 100.0f)
        .SetSpeed(1.0f);
    info.Add(&CharacterControllerComponent::AirControl, "Air Control", PropertyKind::Float)
        .SetRange(0.0f, 1.0f)
        .SetSpeed(0.05f);
    info.Add(&CharacterControllerComponent::UseBuiltInInput, "Built-in WASD", PropertyKind::Bool);
    info.Add(&CharacterControllerComponent::Grounded, "Grounded", PropertyKind::Bool)
        .SetReadOnly()
        .SetTransient();
    info.Add(&CharacterControllerComponent::Velocity, "Velocity", PropertyKind::Vec3)
        .SetReadOnly()
        .SetTransient();
    info.Add(&CharacterControllerComponent::GroundNormal, "Ground Normal", PropertyKind::Vec3)
        .SetReadOnly()
        .SetTransient();
}

BINAX_REFLECT(Binax::PlayerCameraComponent)
{
    info.Add(&PlayerCameraComponent::MouseSensitivity, "Mouse Sensitivity", PropertyKind::Float)
        .SetRange(0.01f, 1.0f)
        .SetSpeed(0.005f);
    info.Add(&PlayerCameraComponent::PitchMin, "Pitch Min", PropertyKind::Float)
        .SetRange(-89.0f, 0.0f)
        .SetSpeed(1.0f);
    info.Add(&PlayerCameraComponent::PitchMax, "Pitch Max", PropertyKind::Float)
        .SetRange(0.0f, 89.0f)
        .SetSpeed(1.0f);
    info.Add(&PlayerCameraComponent::InvertY, "Invert Y", PropertyKind::Bool);
    info.Add(&PlayerCameraComponent::FreeFly, "Free Fly", PropertyKind::Bool);
    info.Add(&PlayerCameraComponent::MoveSpeed, "Move Speed", PropertyKind::Float)
        .SetRange(0.0f, 30.0f)
        .SetSpeed(0.1f);
    info.Add(&PlayerCameraComponent::SprintMultiplier, "Sprint Multiplier", PropertyKind::Float)
        .SetRange(1.0f, 5.0f)
        .SetSpeed(0.1f);
    info.Add(&PlayerCameraComponent::VerticalSpeed, "Vertical Speed", PropertyKind::Float)
        .SetRange(0.0f, 30.0f)
        .SetSpeed(0.1f);
    info.Add(&PlayerCameraComponent::Yaw, "Yaw", PropertyKind::Float)
        .SetReadOnly()
        .SetTransient()
        .SetVisibleWhen([](const void *)
                        { return false; });
    info.Add(&PlayerCameraComponent::Pitch, "Pitch", PropertyKind::Float)
        .SetReadOnly()
        .SetTransient()
        .SetVisibleWhen([](const void *)
                        { return false; });
    info.Add(&PlayerCameraComponent::Initialized, "Initialized", PropertyKind::Bool)
        .SetReadOnly()
        .SetTransient()
        .SetVisibleWhen([](const void *)
                        { return false; });
    info.Add(&PlayerCameraComponent::HasPrevMouse, "Has Prev Mouse", PropertyKind::Bool)
        .SetReadOnly()
        .SetTransient()
        .SetVisibleWhen([](const void *)
                        { return false; });
    info.Add(&PlayerCameraComponent::PrevMouse, "Prev Mouse", PropertyKind::Vec2)
        .SetReadOnly()
        .SetTransient()
        .SetVisibleWhen([](const void *)
                        { return false; });
}

namespace Binax::Reflect
{
    void RegisterEngineComponents()
    {
        static bool done = false;
        if (done)
            return;
        done = true;

        auto &cr = ComponentRegistry::Get();
        cr.Register<Transform>("Transform");
        cr.Register<MeshComponent>("Mesh Component");
        cr.Register<MaterialComponent>("Material");
        cr.Register<LightComponent>("Light Component");
        cr.Register<VolumetricLightShaftComponent>("Volumetric Light Shaft");
        cr.Register<CameraComponent>("Camera Component");
        cr.Register<NameComponent>("Name", true, false);
        cr.Register<EntityFlags>("EntityFlags", true, false);
        cr.Register<EditorCameraComponent>("EditorCameraComponent", true, true);
        cr.Register<SkyboxComponent>("Skybox");
        cr.Register<PostProcessComponent>("Post Processing");
        cr.Register<ReflectionProbeComponent>("Reflection Probe");
        cr.Register<AnimatorComponent>("Animator");
        cr.Register<RigidbodyComponent>("Rigidbody");
        cr.Register<BoxColliderComponent>("Box Collider");
        cr.Register<SphereColliderComponent>("Sphere Collider");
        cr.Register<CapsuleColliderComponent>("Capsule Collider");
        cr.Register<RagdollComponent>("Ragdoll");
        cr.Register<AudioSourceComponent>("Audio Source");
        cr.Register<AudioReverbZoneComponent>("Audio Reverb Zone");
        cr.Register<ScriptComponent>("Script");
        cr.Register<PlayerCameraComponent>("Player Camera");
        cr.Register<CharacterControllerComponent>("Character Controller");
    }
}
