#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Binax
{

inline constexpr std::uint32_t kMaxParticlesPerEmitter = 8192u;
inline constexpr std::uint32_t kMaxTotalParticles = 131072u;
inline constexpr std::uint32_t kParticleWorkGroupSize = 64u;

// Matches ParticleEmitterGPU in particle_*.glsl. Keep this std430-compatible:
// every field is a vec4/uvec4, followed by one mat4, no implicit padding.
struct ParticleEmitterGPU
{
    glm::mat4 Model{ 1.0f };        // emitter local -> world
    glm::vec4 ShapeParams;          // x shape, y radius, z inner radius, w height
    glm::vec4 ShapeExtents;         // xyz extents, w emit from surface
    glm::vec4 Direction;            // xyz normalized direction, w spread radians
    glm::vec4 LifeSpeed;            // x life min, y life max, z speed min, w speed max
    glm::vec4 GravityDrag;          // xyz gravity, w drag
    glm::vec4 Turbulence;           // x strength, y frequency, z speed, w radial accel
    glm::vec4 ColorStart;           // rgba
    glm::vec4 ColorMid;             // rgba
    glm::vec4 ColorEnd;             // rgba
    glm::vec4 SizeCurve;            // x start, y mid, z end, w mid point
    glm::vec4 RotationParams;       // min, max, angular min, angular max (radians)
    glm::vec4 Collision;            // x enabled, y ground height, z restitution, w friction
    glm::vec4 Misc;                 // x intensity, y soft distance, z max distance, w edge softness
    glm::uvec4 Flags;               // x local space, y blend mode, z soft particles, w seed
    glm::uvec4 Range;               // x start index, y capacity, z spawn count, w spawn start
    glm::uvec4 Texture;             // xy bindless texture handle (lo, hi), zw unused
    glm::uvec4 Identity;            // x entity id, y emitter index, zw unused
};
static_assert(sizeof(ParticleEmitterGPU) == 336, "ParticleEmitterGPU layout");

struct ParticleGPU
{
    glm::vec4 PositionAge;          // xyz simulation-space position, w age (seconds)
    glm::vec4 VelocityLife;         // xyz simulation-space velocity, w lifetime (0 = dead)
    glm::vec4 Misc;                 // x rotation, y angular velocity, z random, w unused
    glm::uvec4 Meta;                // x emitter index, yzw unused
};
static_assert(sizeof(ParticleGPU) == 64, "ParticleGPU layout");

struct ParticleFrameData
{
    std::vector<ParticleEmitterGPU> Emitters;
    float DeltaTime = 0.0f;
    std::uint32_t SpawnedThisFrame = 0;
};

}
