#pragma once

#include <cstdint>

namespace Binax
{

constexpr int kMaxLodLevels = 8;

// Per-mesh LOD chain. Level 0 is the original mesh; the last level's
// MaxDistance is also the maximum draw distance.
struct LodLevelGPU
{
    uint32_t MeshId = 0u;
    float    MaxDistance = 0.0f;
};

struct LodChainGPU
{
    uint32_t    LevelCount = 0u;
    LodLevelGPU Levels[kMaxLodLevels]{};
    uint32_t    _padding[3]{};
};
static_assert(sizeof(LodChainGPU) == 80, "LodChainGPU layout");

// Parallel to FrameRenderData::Instances. ChainIndex 0xFFFFFFFF means no LOD.
struct InstanceLodGPU
{
    uint32_t ChainIndex = 0xFFFFFFFFu;
    int32_t  ForcedLevel = -1;      // -1 = automatic GPU selection
    float    DistanceBias = 1.0f;   // > 1 keeps a higher-detail level for longer
    uint32_t _padding = 0u;
};
static_assert(sizeof(InstanceLodGPU) == 16, "InstanceLodGPU layout");

} // namespace Binax
