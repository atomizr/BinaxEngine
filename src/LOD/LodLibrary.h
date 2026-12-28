#pragma once

#include "Renderer/MeshLibrary.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Binax
{

struct LodAssetRuntime
{
    std::string Path;
    std::string Name;
    std::string SourceMeshName;
    std::vector<MeshHandle> MeshIds;      // generated levels LOD 1..N
    std::vector<float> Qualities;
    std::vector<float> MaxDistances;      // snapshot from generation time
};

// Loads generated .bxlod levels into MeshLibrary and caches the mesh handles.
class LodLibrary
{
public:
    static LodLibrary& Get();

    const LodAssetRuntime* Load(const std::string& path);
    const LodAssetRuntime* Find(const std::string& path) const;
    bool Reload(const std::string& path, std::string* error = nullptr);
    void Invalidate(const std::string& path);
    void Clear();

private:
    LodLibrary() = default;

    bool LoadAsset(const std::string& resolvedPath, LodAssetRuntime& out,
                   std::string* error);

    std::unordered_map<std::string, LodAssetRuntime> m_Loaded;
    std::unordered_set<std::string> m_Failed;
    uint32_t m_LoadCounter = 0;
};

} // namespace Binax
