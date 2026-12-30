#pragma once

#include <glm/glm.hpp>
#include <string>

namespace Binax {

// Box-projected deferred decal.
//
// The entity Transform defines the projection volume: its rotation orients the
// decal and its scale is the box size in world units (the local box spans
// [-0.5, 0.5] on every axis). Surfaces inside the box receive the projected
// texture, blended into the G-buffer before lighting.
struct DecalComponent
{
    bool Enabled = true;

    // Optional textures. When the albedo texture is empty the decal is a solid
    // tinted stamp using Color and Opacity.
    std::string AlbedoTexture;
    std::string NormalTexture;

    glm::vec3 Color{ 1.0f, 1.0f, 1.0f };
    float Opacity = 1.0f;

    // Replaces the surface material as the decal's alpha rises.
    float Roughness = 0.6f;
    float Metallic  = 0.0f;

    float NormalStrength = 1.0f;

    // Soft falloff width at the decal box borders, in local box units (0..0.5).
    float EdgeFade = 0.08f;
};

}
