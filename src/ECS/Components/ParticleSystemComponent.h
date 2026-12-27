#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <string>

namespace Binax
{

enum class ParticleEmissionShape : int
{
    Point = 0,
    Sphere,
    Hemisphere,
    Cone,
    Box,
    Circle
};

enum class ParticleBlendMode : int
{
    Alpha = 0,
    Additive
};

// GPU particle emitter. All particle state (position, velocity, lifetime,
// rotation) lives in a renderer-owned SSBO; this component only owns the
// settings and the small CPU-side emission schedule.
struct ParticleSystemComponent
{
    bool Enabled = true;
    bool Emitting = true;
    bool Looping = true;
    float Duration = 5.0f;
    float StartDelay = 0.0f;
    float EmissionRate = 64.0f;
    float BurstTime = 0.5f;
    int BurstCount = 0;
    float BurstInterval = 0.0f;
    int BurstRepeatCount = 0;
    int MaxParticles = 512;
    int RandomSeed = 1337;

    ParticleEmissionShape Shape = ParticleEmissionShape::Sphere;
    float ShapeRadius = 0.25f;
    float ShapeRadiusInner = 0.0f;
    float ShapeHeight = 0.5f;
    glm::vec3 ShapeExtents{ 0.5f, 0.5f, 0.5f };
    bool EmitFromSurface = false;
    glm::vec3 Direction{ 0.0f, 1.0f, 0.0f };
    float SpreadDegrees = 25.0f;
    bool LocalSpace = true;

    float LifetimeMin = 1.0f;
    float LifetimeMax = 2.0f;
    float SpeedMin = 1.0f;
    float SpeedMax = 3.0f;
    glm::vec3 Gravity{ 0.0f, -9.81f, 0.0f };
    float Drag = 0.1f;
    float RadialAcceleration = 0.0f;
    float TurbulenceStrength = 0.0f;
    float TurbulenceFrequency = 1.0f;
    float TurbulenceSpeed = 0.5f;

    bool GroundCollision = false;
    float GroundHeight = 0.0f;
    float Restitution = 0.3f;
    float GroundFriction = 0.4f;

    float ColorMidPoint = 0.5f;
    glm::vec4 ColorStart{ 1.0f, 0.65f, 0.20f, 1.0f };
    glm::vec4 ColorMid{ 1.0f, 0.30f, 0.06f, 0.80f };
    glm::vec4 ColorEnd{ 0.25f, 0.03f, 0.01f, 0.0f };
    float SizeStart = 0.20f;
    float SizeMid = 0.30f;
    float SizeEnd = 0.0f;
    float RotationMinDegrees = 0.0f;
    float RotationMaxDegrees = 360.0f;
    float AngularVelocityMinDegrees = -90.0f;
    float AngularVelocityMaxDegrees = 90.0f;
    float EdgeSoftness = 0.70f;
    float Intensity = 1.0f;
    ParticleBlendMode BlendMode = ParticleBlendMode::Additive;
    bool SoftParticles = false;
    float SoftDistance = 0.5f;
    float MaxRenderDistance = 100.0f;
    std::string TexturePath;

    // Transient CPU emission state. Serialized scene/prefab data never stores
    // these fields; they restart from defaults after load or duplicate.
    bool RuntimeStarted = false;
    float DelayRemaining = 0.0f;
    float CycleTime = 0.0f;
    float EmissionAccumulator = 0.0f;
    int BurstsFired = 0;
    float SystemTime = 0.0f;
    std::uint32_t EmissionCursor = 0;
};

inline void ResetParticleRuntime(ParticleSystemComponent& component)
{
    component.RuntimeStarted = false;
    component.DelayRemaining = 0.0f;
    component.CycleTime = 0.0f;
    component.EmissionAccumulator = 0.0f;
    component.BurstsFired = 0;
    component.SystemTime = 0.0f;
}

}
