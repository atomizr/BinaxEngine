#pragma once

#include <glm/glm.hpp>

namespace Binax {

// Optional screen-space lens flare attached to an entity that also has a
// Transform + LightComponent.  The light's colour/intensity and world position
// (or the sun direction for a directional light) drive the flare; this
// component only describes the optical effect.
struct LensFlareComponent
{
    bool Enabled = true;
    float Intensity = 0.55f;        // overall HDR brightness multiplier
    float Size = 1.0f;              // scales the glow, halo and ghosts
    glm::vec3 Tint = glm::vec3(1.0f, 0.96f, 0.88f);

    float GhostIntensity = 0.55f;   // secondary aperture ghosts
    float HaloIntensity = 0.45f;    // ring around the source + anamorphic streak
    int GhostCount = 6;             // 0..8

    // 0 lets a flare show through geometry; 1 lets depth occlude it.
    float Occlusion = 1.0f;
};

}
