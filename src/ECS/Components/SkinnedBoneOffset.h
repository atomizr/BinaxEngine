#pragma once
#include <cstdint>

namespace Binax {

// Transient per-frame marker written by AnimationSystem.
// Not registered in ComponentRegistry -> invisible in Inspector, never serialized.
struct SkinnedBoneOffset
{
    uint32_t Offset = 0;
};

}