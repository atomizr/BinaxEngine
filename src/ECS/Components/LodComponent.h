#pragma once

#include <string>

namespace Binax
{

// Authoring settings for a mesh's LOD chain. The generated geometry lives in
// the referenced .bxlod asset; distances and selection bias stay editable on
// the component and are applied by the GPU culler at runtime.
struct LodComponent
{
    bool        Enabled = true;
    std::string LodAssetPath;

    int   LevelCount = 4;            // includes the original mesh (LOD 0)
    float BaseDistance = 25.0f;      // LOD 0 is used up to this distance
    float DistanceScale = 1.8f;      // multiplier between intermediate distances
    float MaxDistance = 150.0f;      // last level's maximum draw distance

    float SimplifyRatio = 0.5f;      // target triangle ratio for LOD 1
    float SimplifyStep = 0.5f;       // ratio multiplier for each following level

    float LodBias = 1.0f;            // > 1 = keep higher detail for longer
    int   ForcedLevel = -1;          // -1 = automatic, otherwise 0..7
};

} // namespace Binax
