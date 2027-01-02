#include "Reflect/EngineReflection.h"
#include "Reflect/Reflection.h"
#include "Reflect/ComponentRegistry.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/MeshComponent.h"
#include "ECS/Components/MaterialComponent.h"
#include "ECS/Components/CameraComponent.h"
#include "ECS/Components/LightComponent.h"
#include "ECS/Components/LensFlareComponent.h"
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
#include "ECS/Components/ParticleSystemComponent.h"
#include "ECS/Components/LodComponent.h"
#include "ECS/Components/DecalComponent.h"
#include "UI/UIComponents.h"
#include "Renderer/ParticleGPU.h"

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

BINAX_REFLECT(Binax::LensFlareComponent)
{
    info.Add(&LensFlareComponent::Enabled, "Enabled", PropertyKind::Bool);
    info.Add(&LensFlareComponent::Intensity, "Intensity", PropertyKind::Float)
        .SetRange(0.0f, 5.0f).SetSpeed(0.02f);
    info.Add(&LensFlareComponent::Size, "Size", PropertyKind::Float)
        .SetRange(0.1f, 5.0f).SetSpeed(0.02f);
    info.Add(&LensFlareComponent::Tint, "Tint", PropertyKind::Color3);
    info.Add(&LensFlareComponent::GhostIntensity, "Ghost Intensity", PropertyKind::Float)
        .SetRange(0.0f, 2.0f).SetSpeed(0.02f);
    info.Add(&LensFlareComponent::HaloIntensity, "Halo Intensity", PropertyKind::Float)
        .SetRange(0.0f, 2.0f).SetSpeed(0.02f);
    info.Add(&LensFlareComponent::GhostCount, "Ghost Count", PropertyKind::Int)
        .SetRange(0.0f, 8.0f).SetSpeed(1.0f);
    info.Add(&LensFlareComponent::Occlusion, "Occlusion", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.02f);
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
    info.Add(&SkyboxComponent::Mode, "Sky Mode", PropertyKind::Enum).SetEnums({
        { static_cast<int>(SkyboxMode::Cubemap),    "Cubemap"    },
        { static_cast<int>(SkyboxMode::Procedural), "Procedural" }
    });
    const auto showCubemap = [](const void* obj)
    {
        return static_cast<const SkyboxComponent*>(obj)->Mode == SkyboxMode::Cubemap;
    };
    const auto showProcedural = [](const void* obj)
    {
        return static_cast<const SkyboxComponent*>(obj)->Mode == SkyboxMode::Procedural;
    };
    info.Add(&SkyboxComponent::FacePX,     "Face +X",    PropertyKind::Asset).SetAssetType("Texture").SetVisibleWhen(showCubemap);
    info.Add(&SkyboxComponent::FaceNX,     "Face -X",    PropertyKind::Asset).SetAssetType("Texture").SetVisibleWhen(showCubemap);
    info.Add(&SkyboxComponent::FacePY,     "Face +Y",    PropertyKind::Asset).SetAssetType("Texture").SetVisibleWhen(showCubemap);
    info.Add(&SkyboxComponent::FaceNY,     "Face -Y",    PropertyKind::Asset).SetAssetType("Texture").SetVisibleWhen(showCubemap);
    info.Add(&SkyboxComponent::FacePZ,     "Face +Z",    PropertyKind::Asset).SetAssetType("Texture").SetVisibleWhen(showCubemap);
    info.Add(&SkyboxComponent::FaceNZ,     "Face -Z",    PropertyKind::Asset).SetAssetType("Texture").SetVisibleWhen(showCubemap);
    info.Add(&SkyboxComponent::Rotation,   "Rotation",   PropertyKind::Float).SetRange(-180.0f, 180.0f).SetVisibleWhen(showCubemap);
    info.Add(&SkyboxComponent::Brightness, "Brightness", PropertyKind::Float).SetRange(0.0f, 10.0f);

    info.Add(&SkyboxComponent::SunDirection, "Sun Direction", PropertyKind::Vec3)
        .SetSpeed(0.05f).SetVisibleWhen(showProcedural);
    info.Add(&SkyboxComponent::SunColor, "Sun Color", PropertyKind::Color3)
        .SetVisibleWhen(showProcedural);
    info.Add(&SkyboxComponent::SunSize, "Sun Size (deg)", PropertyKind::Float)
        .SetRange(0.05f, 20.0f).SetSpeed(0.05f).SetVisibleWhen(showProcedural);
    info.Add(&SkyboxComponent::SunIntensity, "Sun Intensity", PropertyKind::Float)
        .SetRange(0.0f, 100.0f).SetSpeed(0.5f).SetVisibleWhen(showProcedural);
    info.Add(&SkyboxComponent::SunGlow, "Sun Glow", PropertyKind::Float)
        .SetRange(0.0f, 5.0f).SetSpeed(0.05f).SetVisibleWhen(showProcedural);
    info.Add(&SkyboxComponent::ZenithColor, "Zenith Color", PropertyKind::Color3)
        .SetVisibleWhen(showProcedural);
    info.Add(&SkyboxComponent::HorizonColor, "Horizon Color", PropertyKind::Color3)
        .SetVisibleWhen(showProcedural);
    info.Add(&SkyboxComponent::GroundColor, "Ground Color", PropertyKind::Color3)
        .SetVisibleWhen(showProcedural);
    info.Add(&SkyboxComponent::Falloff, "Gradient Falloff", PropertyKind::Float)
        .SetRange(0.1f, 12.0f).SetSpeed(0.05f).SetVisibleWhen(showProcedural);
    info.Add(&SkyboxComponent::CloudCoverage, "Cloud Coverage", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f).SetVisibleWhen(showProcedural);
    info.Add(&SkyboxComponent::CloudDensity, "Cloud Density", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f).SetVisibleWhen(showProcedural);
    info.Add(&SkyboxComponent::CloudScale, "Cloud Scale", PropertyKind::Float)
        .SetRange(0.05f, 10.0f).SetSpeed(0.05f).SetVisibleWhen(showProcedural);
    info.Add(&SkyboxComponent::CloudSpeed, "Cloud Speed", PropertyKind::Float)
        .SetRange(0.0f, 2.0f).SetSpeed(0.01f).SetVisibleWhen(showProcedural);
}

BINAX_REFLECT(Binax::EntityFlags)
{
    info.Add(&EntityFlags::Enabled, "Enabled", PropertyKind::Bool);
    info.Add(&EntityFlags::Static,  "Static",  PropertyKind::Bool);
    // Edited in the Inspector header (Layer combo), not in the component
    // list. It is still serialized with the rest of EntityFlags.
    info.Add(&EntityFlags::Layer, "Layer", PropertyKind::Int)
        .SetRange(0.0f, 31.0f).SetSpeed(1.0f)
        .SetVisibleWhen([](const void *) { return false; });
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
    info.Add(&AnimatorComponent::ControllerName, "Controller", PropertyKind::String)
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

    info.Add(&PostProcessComponent::SSREnabled, "SSR", PropertyKind::Bool);
    info.Add(&PostProcessComponent::SSRMaxDistance, "SSR Max Distance", PropertyKind::Float)
        .SetRange(1.0f, 200.0f).SetSpeed(0.5f);
    info.Add(&PostProcessComponent::SSRThickness, "SSR Thickness", PropertyKind::Float)
        .SetRange(0.01f, 2.0f).SetSpeed(0.005f);
    info.Add(&PostProcessComponent::SSRIntensity, "SSR Intensity", PropertyKind::Float)
        .SetRange(0.0f, 3.0f).SetSpeed(0.01f);
    info.Add(&PostProcessComponent::SSRSteps, "SSR Steps", PropertyKind::Int)
        .SetRange(8.0f, 128.0f);
    info.Add(&PostProcessComponent::SSRMaxRoughness, "SSR Max Roughness", PropertyKind::Float)
        .SetRange(0.05f, 1.0f).SetSpeed(0.01f);

    info.Add(&PostProcessComponent::ContactShadowsEnabled, "Contact Shadows", PropertyKind::Bool);
    info.Add(&PostProcessComponent::ContactShadowsDistance, "Contact Shadow Distance", PropertyKind::Float)
        .SetRange(0.05f, 5.0f).SetSpeed(0.01f);
    info.Add(&PostProcessComponent::ContactShadowsThickness, "Contact Shadow Thickness", PropertyKind::Float)
        .SetRange(0.005f, 0.5f).SetSpeed(0.001f);
    info.Add(&PostProcessComponent::ContactShadowsSteps, "Contact Shadow Steps", PropertyKind::Int)
        .SetRange(4.0f, 64.0f);
    info.Add(&PostProcessComponent::ContactShadowsStrength, "Contact Shadow Strength", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f);

        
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

BINAX_REFLECT(Binax::ParticleSystemComponent)
{
    auto visibleWhen = [](std::function<bool(const ParticleSystemComponent&)> pred)
    {
        return [pred = std::move(pred)](const void* ptr)
        {
            return pred(*static_cast<const ParticleSystemComponent*>(ptr));
        };
    };
    const auto hasBursts = visibleWhen(
        [](const ParticleSystemComponent& p) { return p.BurstCount > 0; });
    const auto hasRadius = visibleWhen(
        [](const ParticleSystemComponent& p)
        {
            return p.Shape == ParticleEmissionShape::Sphere ||
                   p.Shape == ParticleEmissionShape::Hemisphere ||
                   p.Shape == ParticleEmissionShape::Cone ||
                   p.Shape == ParticleEmissionShape::Circle;
        });
    const auto hasInnerRadius = visibleWhen(
        [](const ParticleSystemComponent& p)
        {
            return p.Shape == ParticleEmissionShape::Sphere ||
                   p.Shape == ParticleEmissionShape::Hemisphere ||
                   p.Shape == ParticleEmissionShape::Circle;
        });
    const auto hasHeight = visibleWhen(
        [](const ParticleSystemComponent& p)
        { return p.Shape == ParticleEmissionShape::Cone; });
    const auto hasExtents = visibleWhen(
        [](const ParticleSystemComponent& p)
        { return p.Shape == ParticleEmissionShape::Box; });
    const auto hasSurface = visibleWhen(
        [](const ParticleSystemComponent& p)
        {
            return p.Shape == ParticleEmissionShape::Sphere ||
                   p.Shape == ParticleEmissionShape::Hemisphere ||
                   p.Shape == ParticleEmissionShape::Box ||
                   p.Shape == ParticleEmissionShape::Circle;
        });
    const auto hasTurbulence = visibleWhen(
        [](const ParticleSystemComponent& p)
        { return p.TurbulenceStrength > 0.0f; });
    const auto hasCollision = visibleWhen(
        [](const ParticleSystemComponent& p) { return p.GroundCollision; });
    const auto hasSoftParticles = visibleWhen(
        [](const ParticleSystemComponent& p) { return p.SoftParticles; });
    const auto hidden = [](const void*) { return false; };
    const auto hideRuntime = [&](PropertyInfo& p) -> PropertyInfo&
    {
        return p.SetReadOnly().SetTransient().SetVisibleWhen(hidden);
    };

    info.Add(&ParticleSystemComponent::Enabled, "Enabled", PropertyKind::Bool);
    info.Add(&ParticleSystemComponent::Emitting, "Emitting", PropertyKind::Bool);
    info.Add(&ParticleSystemComponent::Looping, "Looping", PropertyKind::Bool);
    info.Add(&ParticleSystemComponent::Duration, "Duration", PropertyKind::Float)
        .SetRange(0.05f, 60.0f).SetSpeed(0.05f);
    info.Add(&ParticleSystemComponent::StartDelay, "Start Delay", PropertyKind::Float)
        .SetRange(0.0f, 30.0f).SetSpeed(0.05f);
    info.Add(&ParticleSystemComponent::EmissionRate, "Emission Rate", PropertyKind::Float)
        .SetRange(0.0f, 2000.0f).SetSpeed(1.0f);
    info.Add(&ParticleSystemComponent::BurstCount, "Burst Count", PropertyKind::Int)
        .SetRange(0.0f, 8192.0f).SetSpeed(1.0f);
    info.Add(&ParticleSystemComponent::BurstTime, "Burst Time", PropertyKind::Float)
        .SetRange(0.0f, 60.0f).SetSpeed(0.05f).SetVisibleWhen(hasBursts);
    info.Add(&ParticleSystemComponent::BurstInterval, "Burst Interval", PropertyKind::Float)
        .SetRange(0.0f, 60.0f).SetSpeed(0.05f).SetVisibleWhen(hasBursts);
    info.Add(&ParticleSystemComponent::BurstRepeatCount, "Burst Repeat Count", PropertyKind::Int)
        .SetRange(0.0f, 1000.0f).SetSpeed(1.0f).SetVisibleWhen(hasBursts);
    info.Add(&ParticleSystemComponent::MaxParticles, "Max Particles", PropertyKind::Int)
        .SetRange(1.0f, static_cast<float>(kMaxParticlesPerEmitter)).SetSpeed(1.0f);
    info.Add(&ParticleSystemComponent::RandomSeed, "Random Seed", PropertyKind::Int)
        .SetSpeed(1.0f);

    info.Add(&ParticleSystemComponent::Shape, "Emission Shape", PropertyKind::Enum)
        .SetEnums({
            { static_cast<int>(ParticleEmissionShape::Point),      "Point" },
            { static_cast<int>(ParticleEmissionShape::Sphere),     "Sphere" },
            { static_cast<int>(ParticleEmissionShape::Hemisphere), "Hemisphere" },
            { static_cast<int>(ParticleEmissionShape::Cone),       "Cone (+Y)" },
            { static_cast<int>(ParticleEmissionShape::Box),        "Box" },
            { static_cast<int>(ParticleEmissionShape::Circle),     "Circle (XZ)" }
        });
    info.Add(&ParticleSystemComponent::ShapeRadius, "Shape Radius", PropertyKind::Float)
        .SetRange(0.0f, 20.0f).SetSpeed(0.01f).SetVisibleWhen(hasRadius);
    info.Add(&ParticleSystemComponent::ShapeRadiusInner, "Shape Inner Radius", PropertyKind::Float)
        .SetRange(0.0f, 20.0f).SetSpeed(0.01f).SetVisibleWhen(hasInnerRadius);
    info.Add(&ParticleSystemComponent::ShapeHeight, "Shape Height", PropertyKind::Float)
        .SetRange(0.0f, 20.0f).SetSpeed(0.01f).SetVisibleWhen(hasHeight);
    info.Add(&ParticleSystemComponent::ShapeExtents, "Shape Extents", PropertyKind::Vec3)
        .SetSpeed(0.01f).SetVisibleWhen(hasExtents);
    info.Add(&ParticleSystemComponent::EmitFromSurface, "Emit From Surface", PropertyKind::Bool)
        .SetVisibleWhen(hasSurface);
    info.Add(&ParticleSystemComponent::Direction, "Direction", PropertyKind::Vec3)
        .SetSpeed(0.05f);
    info.Add(&ParticleSystemComponent::SpreadDegrees, "Spread (deg)", PropertyKind::Float)
        .SetRange(0.0f, 180.0f).SetSpeed(0.5f);
    info.Add(&ParticleSystemComponent::LocalSpace, "Local Space", PropertyKind::Bool);

    info.Add(&ParticleSystemComponent::LifetimeMin, "Lifetime Min", PropertyKind::Float)
        .SetRange(0.01f, 60.0f).SetSpeed(0.05f);
    info.Add(&ParticleSystemComponent::LifetimeMax, "Lifetime Max", PropertyKind::Float)
        .SetRange(0.01f, 60.0f).SetSpeed(0.05f);
    info.Add(&ParticleSystemComponent::SpeedMin, "Speed Min", PropertyKind::Float)
        .SetRange(0.0f, 50.0f).SetSpeed(0.05f);
    info.Add(&ParticleSystemComponent::SpeedMax, "Speed Max", PropertyKind::Float)
        .SetRange(0.0f, 50.0f).SetSpeed(0.05f);
    info.Add(&ParticleSystemComponent::Gravity, "Gravity", PropertyKind::Vec3)
        .SetSpeed(0.1f);
    info.Add(&ParticleSystemComponent::Drag, "Drag", PropertyKind::Float)
        .SetRange(0.0f, 20.0f).SetSpeed(0.01f);
    info.Add(&ParticleSystemComponent::RadialAcceleration, "Radial Acceleration", PropertyKind::Float)
        .SetRange(-50.0f, 50.0f).SetSpeed(0.1f);
    info.Add(&ParticleSystemComponent::TurbulenceStrength, "Turbulence Strength", PropertyKind::Float)
        .SetRange(0.0f, 50.0f).SetSpeed(0.1f);
    info.Add(&ParticleSystemComponent::TurbulenceFrequency, "Turbulence Frequency", PropertyKind::Float)
        .SetRange(0.01f, 10.0f).SetSpeed(0.05f).SetVisibleWhen(hasTurbulence);
    info.Add(&ParticleSystemComponent::TurbulenceSpeed, "Turbulence Speed", PropertyKind::Float)
        .SetRange(0.0f, 10.0f).SetSpeed(0.05f).SetVisibleWhen(hasTurbulence);

    info.Add(&ParticleSystemComponent::GroundCollision, "Ground Collision", PropertyKind::Bool);
    info.Add(&ParticleSystemComponent::GroundHeight, "Ground Height", PropertyKind::Float)
        .SetRange(-100.0f, 100.0f).SetSpeed(0.05f).SetVisibleWhen(hasCollision);
    info.Add(&ParticleSystemComponent::Restitution, "Restitution", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f).SetVisibleWhen(hasCollision);
    info.Add(&ParticleSystemComponent::GroundFriction, "Ground Friction", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f).SetVisibleWhen(hasCollision);

    info.Add(&ParticleSystemComponent::ColorStart, "Color Start", PropertyKind::Color4);
    info.Add(&ParticleSystemComponent::ColorMid, "Color Mid", PropertyKind::Color4);
    info.Add(&ParticleSystemComponent::ColorEnd, "Color End", PropertyKind::Color4);
    info.Add(&ParticleSystemComponent::ColorMidPoint, "Color/Size Mid Point", PropertyKind::Float)
        .SetRange(0.01f, 0.99f).SetSpeed(0.01f);
    info.Add(&ParticleSystemComponent::SizeStart, "Size Start", PropertyKind::Float)
        .SetRange(0.0f, 20.0f).SetSpeed(0.01f);
    info.Add(&ParticleSystemComponent::SizeMid, "Size Mid", PropertyKind::Float)
        .SetRange(0.0f, 20.0f).SetSpeed(0.01f);
    info.Add(&ParticleSystemComponent::SizeEnd, "Size End", PropertyKind::Float)
        .SetRange(0.0f, 20.0f).SetSpeed(0.01f);
    info.Add(&ParticleSystemComponent::RotationMinDegrees, "Rotation Min (deg)", PropertyKind::Float)
        .SetRange(-360.0f, 360.0f).SetSpeed(1.0f);
    info.Add(&ParticleSystemComponent::RotationMaxDegrees, "Rotation Max (deg)", PropertyKind::Float)
        .SetRange(-360.0f, 360.0f).SetSpeed(1.0f);
    info.Add(&ParticleSystemComponent::AngularVelocityMinDegrees, "Angular Velocity Min", PropertyKind::Float)
        .SetRange(-720.0f, 720.0f).SetSpeed(1.0f);
    info.Add(&ParticleSystemComponent::AngularVelocityMaxDegrees, "Angular Velocity Max", PropertyKind::Float)
        .SetRange(-720.0f, 720.0f).SetSpeed(1.0f);
    info.Add(&ParticleSystemComponent::EdgeSoftness, "Edge Softness", PropertyKind::Float)
        .SetRange(0.05f, 1.0f).SetSpeed(0.01f);
    info.Add(&ParticleSystemComponent::Intensity, "Intensity", PropertyKind::Float)
        .SetRange(0.0f, 20.0f).SetSpeed(0.05f);
    info.Add(&ParticleSystemComponent::BlendMode, "Blend Mode", PropertyKind::Enum)
        .SetEnums({
            { static_cast<int>(ParticleBlendMode::Alpha),    "Alpha" },
            { static_cast<int>(ParticleBlendMode::Additive), "Additive" }
        });
    info.Add(&ParticleSystemComponent::SoftParticles, "Soft Particles", PropertyKind::Bool);
    info.Add(&ParticleSystemComponent::SoftDistance, "Soft Distance", PropertyKind::Float)
        .SetRange(0.01f, 10.0f).SetSpeed(0.01f).SetVisibleWhen(hasSoftParticles);
    info.Add(&ParticleSystemComponent::MaxRenderDistance, "Max Render Distance", PropertyKind::Float)
        .SetRange(0.0f, 500.0f).SetSpeed(0.5f);
    info.Add(&ParticleSystemComponent::TexturePath, "Texture", PropertyKind::Asset)
        .SetAssetType("Texture");

    hideRuntime(info.Add(&ParticleSystemComponent::RuntimeStarted, "Runtime Started", PropertyKind::Bool));
    hideRuntime(info.Add(&ParticleSystemComponent::DelayRemaining, "Delay Remaining", PropertyKind::Float));
    hideRuntime(info.Add(&ParticleSystemComponent::CycleTime, "Cycle Time", PropertyKind::Float));
    hideRuntime(info.Add(&ParticleSystemComponent::EmissionAccumulator, "Emission Accumulator", PropertyKind::Float));
    hideRuntime(info.Add(&ParticleSystemComponent::BurstsFired, "Bursts Fired", PropertyKind::Int));
    hideRuntime(info.Add(&ParticleSystemComponent::SystemTime, "System Time", PropertyKind::Float));
    hideRuntime(info.Add(&ParticleSystemComponent::EmissionCursor, "Emission Cursor", PropertyKind::UInt));
}

BINAX_REFLECT(Binax::LodComponent)
{
    info.Add(&LodComponent::Enabled, "Enabled", PropertyKind::Bool);
    info.Add(&LodComponent::LodAssetPath, "LOD Asset", PropertyKind::String);
    info.Add(&LodComponent::LevelCount, "Levels (incl. Base)", PropertyKind::Int)
        .SetRange(1.0f, 8.0f).SetSpeed(1.0f);
    info.Add(&LodComponent::BaseDistance, "Base Distance", PropertyKind::Float)
        .SetRange(0.01f, 10000.0f).SetSpeed(0.5f);
    info.Add(&LodComponent::DistanceScale, "Distance Scale", PropertyKind::Float)
        .SetRange(1.0f, 8.0f).SetSpeed(0.05f);
    info.Add(&LodComponent::MaxDistance, "Max Distance", PropertyKind::Float)
        .SetRange(0.02f, 20000.0f).SetSpeed(1.0f);
    info.Add(&LodComponent::SimplifyRatio, "LOD 1 Quality (triangle ratio)", PropertyKind::Float)
        .SetRange(0.01f, 1.0f).SetSpeed(0.01f);
    info.Add(&LodComponent::SimplifyStep, "Quality Step", PropertyKind::Float)
        .SetRange(0.05f, 1.0f).SetSpeed(0.01f);
    info.Add(&LodComponent::LodBias, "LOD Bias", PropertyKind::Float)
        .SetRange(0.05f, 8.0f).SetSpeed(0.05f);
    info.Add(&LodComponent::ForcedLevel, "Forced Level (-1 Auto)", PropertyKind::Int)
        .SetRange(-1.0f, 7.0f).SetSpeed(1.0f);
}

BINAX_REFLECT(Binax::DecalComponent)
{
    info.Add(&DecalComponent::Enabled, "Enabled", PropertyKind::Bool);
    info.Add(&DecalComponent::AlbedoTexture, "Albedo Texture", PropertyKind::Asset)
        .SetAssetType("Texture");
    info.Add(&DecalComponent::NormalTexture, "Normal Texture", PropertyKind::Asset)
        .SetAssetType("Texture");
    info.Add(&DecalComponent::Color, "Color", PropertyKind::Color3);
    info.Add(&DecalComponent::Opacity, "Opacity", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f);
    info.Add(&DecalComponent::Roughness, "Roughness", PropertyKind::Float)
        .SetRange(0.04f, 1.0f).SetSpeed(0.01f);
    info.Add(&DecalComponent::Metallic, "Metallic", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f);
    info.Add(&DecalComponent::NormalStrength, "Normal Strength", PropertyKind::Float)
        .SetRange(0.0f, 4.0f).SetSpeed(0.01f);
    info.Add(&DecalComponent::EdgeFade, "Edge Fade", PropertyKind::Float)
        .SetRange(0.001f, 0.5f).SetSpeed(0.005f);
}

BINAX_REFLECT(Binax::UI::UIRectComponent)
{
    info.Add(&UI::UIRectComponent::Position, "Position", PropertyKind::Vec2).SetSpeed(1.0f);
    info.Add(&UI::UIRectComponent::Size, "Size", PropertyKind::Vec2).SetSpeed(1.0f);
    info.Add(&UI::UIRectComponent::AnchorMin, "Anchor Min", PropertyKind::Vec2).SetSpeed(0.01f);
    info.Add(&UI::UIRectComponent::AnchorMax, "Anchor Max", PropertyKind::Vec2).SetSpeed(0.01f);
    info.Add(&UI::UIRectComponent::Pivot, "Pivot", PropertyKind::Vec2).SetSpeed(0.01f);
    info.Add(&UI::UIRectComponent::Visible, "Visible", PropertyKind::Bool);
    info.Add(&UI::UIRectComponent::Interactable, "Interactable", PropertyKind::Bool);
    info.Add(&UI::UIRectComponent::ZOrder, "Z Order", PropertyKind::Int).SetSpeed(1.0f);
}

BINAX_REFLECT(Binax::UI::UICanvasGroupComponent)
{
    info.Add(&UI::UICanvasGroupComponent::Alpha, "Alpha", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f);
    info.Add(&UI::UICanvasGroupComponent::BlocksRaycasts, "Blocks Raycasts", PropertyKind::Bool);
    info.Add(&UI::UICanvasGroupComponent::Interactable, "Interactable", PropertyKind::Bool);
}

BINAX_REFLECT(Binax::UI::UIAnimationComponent)
{
    info.Add(&UI::UIAnimationComponent::Preset, "Preset", PropertyKind::Enum).SetEnums({
        { static_cast<int>(UI::UIAnimationPreset::FadeIn),  "Fade In"  },
        { static_cast<int>(UI::UIAnimationPreset::FadeOut), "Fade Out" },
        { static_cast<int>(UI::UIAnimationPreset::PopIn),   "Pop In"   },
        { static_cast<int>(UI::UIAnimationPreset::Pulse),   "Pulse"    },
        { static_cast<int>(UI::UIAnimationPreset::SlideIn), "Slide In" }
    });
    info.Add(&UI::UIAnimationComponent::Duration, "Duration", PropertyKind::Float)
        .SetRange(0.01f, 5.0f).SetSpeed(0.01f);
    info.Add(&UI::UIAnimationComponent::Ease, "Ease (ImAnim)", PropertyKind::Enum).SetEnums({
        { 0, "Linear" }, { 1, "In Quad" }, { 2, "Out Quad" }, { 3, "In Out Quad" },
        { 4, "In Cubic" }, { 5, "Out Cubic" }, { 6, "In Out Cubic" },
        { 7, "In Quart" }, { 8, "Out Quart" }, { 9, "In Out Quart" },
        { 10, "In Quint" }, { 11, "Out Quint" }, { 12, "In Out Quint" },
        { 13, "In Sine" }, { 14, "Out Sine" }, { 15, "In Out Sine" },
        { 16, "In Expo" }, { 17, "Out Expo" }, { 18, "In Out Expo" },
        { 19, "In Circ" }, { 20, "Out Circ" }, { 21, "In Out Circ" },
        { 22, "In Back" }, { 23, "Out Back" }, { 24, "In Out Back" }
    });
    info.Add(&UI::UIAnimationComponent::ScaleFrom, "Scale From", PropertyKind::Float)
        .SetRange(0.0f, 4.0f).SetSpeed(0.01f);
    info.Add(&UI::UIAnimationComponent::OffsetFrom, "Offset From", PropertyKind::Vec2).SetSpeed(1.0f);
    info.Add(&UI::UIAnimationComponent::FadeFrom, "Fade From", PropertyKind::Float)
        .SetRange(0.0f, 1.0f).SetSpeed(0.01f);
    info.Add(&UI::UIAnimationComponent::AutoPlay, "Auto Play", PropertyKind::Bool);
    info.Add(&UI::UIAnimationComponent::Loop, "Loop", PropertyKind::Bool);
}

BINAX_REFLECT(Binax::UI::UIButtonComponent)
{
    info.Add(&UI::UIButtonComponent::Text, "Text", PropertyKind::String);
    info.Add(&UI::UIButtonComponent::FontAsset, "Font Asset", PropertyKind::Asset).SetAssetType("Font");
    info.Add(&UI::UIButtonComponent::FontSize, "Font Size", PropertyKind::Float)
        .SetRange(6.0f, 160.0f).SetSpeed(0.5f);
    info.Add(&UI::UIButtonComponent::TextColor, "Text Color", PropertyKind::Color4);
    info.Add(&UI::UIButtonComponent::HoveredTextColor, "Text Hovered", PropertyKind::Color4);
    info.Add(&UI::UIButtonComponent::PressedTextColor, "Text Pressed", PropertyKind::Color4);
    info.Add(&UI::UIButtonComponent::DisabledTextColor, "Text Disabled", PropertyKind::Color4);
    info.Add(&UI::UIButtonComponent::NormalColor, "Normal", PropertyKind::Color4);
    info.Add(&UI::UIButtonComponent::HoveredColor, "Hovered", PropertyKind::Color4);
    info.Add(&UI::UIButtonComponent::PressedColor, "Pressed", PropertyKind::Color4);
    info.Add(&UI::UIButtonComponent::DisabledColor, "Disabled", PropertyKind::Color4);
    info.Add(&UI::UIButtonComponent::BorderColor, "Border Color", PropertyKind::Color4);
    info.Add(&UI::UIButtonComponent::NormalTexture, "Normal Texture", PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&UI::UIButtonComponent::HoveredTexture, "Hovered Texture", PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&UI::UIButtonComponent::PressedTexture, "Pressed Texture", PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&UI::UIButtonComponent::DisabledTexture, "Disabled Texture", PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&UI::UIButtonComponent::CornerRadius, "Corner Radius", PropertyKind::Float)
        .SetRange(0.0f, 128.0f).SetSpeed(0.5f);
    info.Add(&UI::UIButtonComponent::BorderWidth, "Border Width", PropertyKind::Float)
        .SetRange(0.0f, 16.0f).SetSpeed(0.25f);
    info.Add(&UI::UIButtonComponent::HoverScale, "Hover Scale", PropertyKind::Float)
        .SetRange(0.5f, 2.0f).SetSpeed(0.005f);
    info.Add(&UI::UIButtonComponent::PressedScale, "Pressed Scale", PropertyKind::Float)
        .SetRange(0.5f, 2.0f).SetSpeed(0.005f);
    info.Add(&UI::UIButtonComponent::HoverOffset, "Hover Offset", PropertyKind::Vec2).SetSpeed(0.5f);
    info.Add(&UI::UIButtonComponent::PressedOffset, "Pressed Offset", PropertyKind::Vec2).SetSpeed(0.5f);
    info.Add(&UI::UIButtonComponent::HoverAlpha, "Hover Alpha", PropertyKind::Float).SetRange(0.0f, 1.0f);
    info.Add(&UI::UIButtonComponent::PressedAlpha, "Pressed Alpha", PropertyKind::Float).SetRange(0.0f, 1.0f);
}

BINAX_REFLECT(Binax::UI::UISliderComponent)
{
    info.Add(&UI::UISliderComponent::Min, "Min", PropertyKind::Float).SetSpeed(0.05f);
    info.Add(&UI::UISliderComponent::Max, "Max", PropertyKind::Float).SetSpeed(0.05f);
    info.Add(&UI::UISliderComponent::Value, "Value", PropertyKind::Float).SetSpeed(0.01f);
    info.Add(&UI::UISliderComponent::Step, "Step", PropertyKind::Float).SetRange(0.0f, 1000.0f).SetSpeed(0.01f);
    info.Add(&UI::UISliderComponent::Vertical, "Vertical", PropertyKind::Bool);
    info.Add(&UI::UISliderComponent::TrackTexture, "Track Texture", PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&UI::UISliderComponent::FillTexture, "Fill Texture", PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&UI::UISliderComponent::HandleTexture, "Handle Texture", PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&UI::UISliderComponent::TrackColor, "Track Color", PropertyKind::Color4);
    info.Add(&UI::UISliderComponent::FillColor, "Fill Color", PropertyKind::Color4);
    info.Add(&UI::UISliderComponent::HandleColor, "Handle Color", PropertyKind::Color4);
    info.Add(&UI::UISliderComponent::BorderColor, "Border Color", PropertyKind::Color4);
    info.Add(&UI::UISliderComponent::TrackThickness, "Track Thickness", PropertyKind::Float)
        .SetRange(1.0f, 128.0f).SetSpeed(0.5f);
    info.Add(&UI::UISliderComponent::HandleWidth, "Handle Width", PropertyKind::Float)
        .SetRange(2.0f, 256.0f).SetSpeed(0.5f);
    info.Add(&UI::UISliderComponent::HandleHeight, "Handle Height", PropertyKind::Float)
        .SetRange(2.0f, 256.0f).SetSpeed(0.5f);
    info.Add(&UI::UISliderComponent::CornerRadius, "Corner Radius", PropertyKind::Float)
        .SetRange(0.0f, 64.0f).SetSpeed(0.5f);
    info.Add(&UI::UISliderComponent::ShowValue, "Show Value", PropertyKind::Bool);
    info.Add(&UI::UISliderComponent::FontAsset, "Font Asset", PropertyKind::Asset).SetAssetType("Font");
    info.Add(&UI::UISliderComponent::FontSize, "Font Size", PropertyKind::Float)
        .SetRange(6.0f, 96.0f).SetSpeed(0.5f);
    info.Add(&UI::UISliderComponent::TextColor, "Text Color", PropertyKind::Color4);
}

BINAX_REFLECT(Binax::UI::UIDropdownComponent)
{
    info.Add(&UI::UIDropdownComponent::Items, "Items", PropertyKind::StringList);
    info.Add(&UI::UIDropdownComponent::SelectedIndex, "Selected Index", PropertyKind::Int).SetSpeed(1.0f);
    info.Add(&UI::UIDropdownComponent::FontAsset, "Font Asset", PropertyKind::Asset).SetAssetType("Font");
    info.Add(&UI::UIDropdownComponent::FontSize, "Font Size", PropertyKind::Float)
        .SetRange(6.0f, 96.0f).SetSpeed(0.5f);
    info.Add(&UI::UIDropdownComponent::HeaderColor, "Header Color", PropertyKind::Color4);
    info.Add(&UI::UIDropdownComponent::HeaderHoverColor, "Header Hover", PropertyKind::Color4);
    info.Add(&UI::UIDropdownComponent::HeaderPressedColor, "Header Pressed", PropertyKind::Color4);
    info.Add(&UI::UIDropdownComponent::ListColor, "List Color", PropertyKind::Color4);
    info.Add(&UI::UIDropdownComponent::ItemHoverColor, "Item Hover", PropertyKind::Color4);
    info.Add(&UI::UIDropdownComponent::TextColor, "Text Color", PropertyKind::Color4);
    info.Add(&UI::UIDropdownComponent::BorderColor, "Border Color", PropertyKind::Color4);
    info.Add(&UI::UIDropdownComponent::HeaderTexture, "Header Texture", PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&UI::UIDropdownComponent::ListTexture, "List Texture", PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&UI::UIDropdownComponent::CornerRadius, "Corner Radius", PropertyKind::Float)
        .SetRange(0.0f, 64.0f).SetSpeed(0.5f);
    info.Add(&UI::UIDropdownComponent::BorderWidth, "Border Width", PropertyKind::Float)
        .SetRange(0.0f, 16.0f).SetSpeed(0.25f);
    info.Add(&UI::UIDropdownComponent::ItemHeight, "Item Height", PropertyKind::Float)
        .SetRange(8.0f, 160.0f).SetSpeed(0.5f);
    info.Add(&UI::UIDropdownComponent::ListSpacing, "List Spacing", PropertyKind::Float)
        .SetRange(0.0f, 32.0f).SetSpeed(0.25f);
}

BINAX_REFLECT(Binax::UI::UIImageComponent)
{
    info.Add(&UI::UIImageComponent::TexturePath, "Texture", PropertyKind::Asset).SetAssetType("Texture");
    info.Add(&UI::UIImageComponent::Tint, "Tint", PropertyKind::Color4);
    info.Add(&UI::UIImageComponent::UVRect, "UV Rect (u0,v0,u1,v1)", PropertyKind::Vec4).SetSpeed(0.01f);
    info.Add(&UI::UIImageComponent::PreserveAspect, "Preserve Aspect", PropertyKind::Bool);
    info.Add(&UI::UIImageComponent::CornerRadius, "Corner Radius", PropertyKind::Float)
        .SetRange(0.0f, 512.0f).SetSpeed(0.5f);
}

BINAX_REFLECT(Binax::UI::UITextComponent)
{
    info.Add(&UI::UITextComponent::Text, "Text", PropertyKind::String);
    info.Add(&UI::UITextComponent::FontAsset, "Font Asset", PropertyKind::Asset).SetAssetType("Font");
    info.Add(&UI::UITextComponent::FontSize, "Font Size", PropertyKind::Float)
        .SetRange(6.0f, 256.0f).SetSpeed(0.5f);
    info.Add(&UI::UITextComponent::Color, "Color", PropertyKind::Color4);
    info.Add(&UI::UITextComponent::HorizontalAlignment, "Horizontal Align", PropertyKind::Enum).SetEnums({
        { static_cast<int>(UI::UITextAlign::Left), "Left" },
        { static_cast<int>(UI::UITextAlign::Center), "Center" },
        { static_cast<int>(UI::UITextAlign::Right), "Right" }
    });
    info.Add(&UI::UITextComponent::VerticalAlignment, "Vertical Align", PropertyKind::Enum).SetEnums({
        { static_cast<int>(UI::UIVerticalAlign::Top), "Top" },
        { static_cast<int>(UI::UIVerticalAlign::Middle), "Middle" },
        { static_cast<int>(UI::UIVerticalAlign::Bottom), "Bottom" }
    });
    info.Add(&UI::UITextComponent::WordWrap, "Word Wrap", PropertyKind::Bool);
    info.Add(&UI::UITextComponent::Shadow, "Shadow", PropertyKind::Bool);
    info.Add(&UI::UITextComponent::ShadowOffset, "Shadow Offset", PropertyKind::Vec2).SetSpeed(0.25f);
    info.Add(&UI::UITextComponent::ShadowColor, "Shadow Color", PropertyKind::Color4);
    info.Add(&UI::UITextComponent::Outline, "Outline", PropertyKind::Bool);
    info.Add(&UI::UITextComponent::OutlineSize, "Outline Size", PropertyKind::Float)
        .SetRange(0.5f, 8.0f).SetSpeed(0.1f);
    info.Add(&UI::UITextComponent::OutlineColor, "Outline Color", PropertyKind::Color4);
}

BINAX_REFLECT(Binax::UI::UIScreenRefComponent)
{
    info.Add(&UI::UIScreenRefComponent::ConfigPath, "Config Path", PropertyKind::Asset).SetAssetType("UI");
    info.Add(&UI::UIScreenRefComponent::Active, "Active", PropertyKind::Bool);
    info.Add(&UI::UIScreenRefComponent::ActiveInPause, "Active In Pause", PropertyKind::Bool);
    info.Add(&UI::UIScreenRefComponent::SortOrder, "Sort Order", PropertyKind::Int).SetSpeed(1.0f);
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
    cr.Register<LensFlareComponent>("Lens Flare");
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
        cr.Register<ParticleSystemComponent>("Particle System");
        cr.Register<LodComponent>("LOD Component");
        cr.Register<DecalComponent>("Decal");
        cr.Register<UI::UIRectComponent>("UI Rect");
        cr.Register<UI::UICanvasGroupComponent>("UI Canvas Group");
        cr.Register<UI::UIAnimationComponent>("UI Animation");
        cr.Register<UI::UIButtonComponent>("UI Button");
        cr.Register<UI::UISliderComponent>("UI Slider");
        cr.Register<UI::UIDropdownComponent>("UI Dropdown");
        cr.Register<UI::UIImageComponent>("UI Image");
        cr.Register<UI::UITextComponent>("UI Text");
        cr.Register<UI::UIScreenRefComponent>("UI Screen Reference");
    }
}
