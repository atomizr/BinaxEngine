#pragma once

#include "Renderer/Vertex.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Binax
{

// One generated level (LOD 1..N). LOD 0 is always the source mesh referenced by
// the LodComponent. Stored quality is a target triangle ratio and MaxDistance
// is a snapshot of the authoring settings at generation time.
struct LodLevelData
{
    float Quality = 1.0f;
    float MaxDistance = 0.0f;
    std::vector<Vertex> Vertices;
    std::vector<uint32_t> Indices;
};

struct LodAssetData
{
    std::string Name;
    std::string SourceMeshName;
    std::vector<LodLevelData> Levels;
};

// Self-contained .bxlod (binary): header + level metadata + vertex/index data.
class LodAsset
{
public:
    static bool SaveToFile(const std::string& path, const LodAssetData& data,
                           std::string* error = nullptr);
    static bool LoadFromFile(const std::string& path, LodAssetData& out,
                             std::string* error = nullptr);
};

} // namespace Binax
