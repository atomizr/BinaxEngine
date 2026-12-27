#pragma once

#include <cstdint>
#include <string>

namespace Binax
{

// Runtime link between an entity and the .bxprefab it was instantiated from.
// It is deliberately not exposed to the generic reflection inspector: prefab
// ownership is serialized explicitly by SceneSerializer.
struct PrefabInstanceComponent
{
    // Project-relative, forward-slash path used as the asset identity.
    std::string PrefabPath;

    // Local entity id inside the prefab (the root is always 0).
    int PrefabEntityId = -1;

    // Shared by every entity created by one Instantiate call.
    std::uint64_t InstanceId = 0;
};

}
