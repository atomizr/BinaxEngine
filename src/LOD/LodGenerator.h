#pragma once

#include "LOD/LodAsset.h"

#include <string>
#include <vector>

namespace Binax
{

class LodGenerator
{
public:
    // Generates generatedLevels simplified meshes (LOD 1..N) from one source
    // mesh. firstRatio/ratioStep are target triangle ratios; the output is
    // compacted and vertex-cache optimized for GPU drawing.
    static bool Generate(const std::vector<Vertex>& sourceVertices,
                         const std::vector<uint32_t>& sourceIndices,
                         int generatedLevels,
                         float firstRatio,
                         float ratioStep,
                         std::vector<LodLevelData>& out,
                         std::string* error = nullptr);
};

} // namespace Binax
