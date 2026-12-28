#include "LOD/LodLibrary.h"

#include "LOD/LodAsset.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"

namespace Binax
{

LodLibrary& LodLibrary::Get()
{
    static LodLibrary instance;
    return instance;
}

bool LodLibrary::LoadAsset(const std::string& resolvedPath, LodAssetRuntime& out,
                           std::string* error)
{
    LodAssetData data;
    if (!LodAsset::LoadFromFile(resolvedPath, data, error))
        return false;

    LodAssetRuntime runtime;
    runtime.Path = resolvedPath;
    runtime.Name = data.Name;
    runtime.SourceMeshName = data.SourceMeshName;
    runtime.Qualities.reserve(data.Levels.size());
    runtime.MaxDistances.reserve(data.Levels.size());
    runtime.MeshIds.reserve(data.Levels.size());

    const uint32_t loadId = ++m_LoadCounter;
    for (std::size_t i = 0; i < data.Levels.size(); ++i)
    {
        const LodLevelData& level = data.Levels[i];
        const std::string meshName =
            "LOD::" + resolvedPath + "::" + std::to_string(loadId) + "::" +
            std::to_string(i + 1);
        const MeshHandle mesh = MeshLibrary::Get().Add(meshName, level.Vertices,
                                                       level.Indices);
        if (mesh == kInvalidMesh)
        {
            if (error)
                *error = "failed to register generated LOD " + std::to_string(i + 1);
            return false;
        }
        runtime.MeshIds.push_back(mesh);
        runtime.Qualities.push_back(level.Quality);
        runtime.MaxDistances.push_back(level.MaxDistance);
    }

    out = std::move(runtime);
    return true;
}

const LodAssetRuntime* LodLibrary::Load(const std::string& path)
{
    const std::string resolved = Paths::Resolve(path);
    if (m_Failed.count(resolved) != 0)
        return nullptr;
    const auto existing = m_Loaded.find(resolved);
    if (existing != m_Loaded.end())
        return &existing->second;

    LodAssetRuntime runtime;
    std::string error;
    if (!LoadAsset(resolved, runtime, &error))
    {
        m_Failed.insert(resolved);
        BINAX_LOG_ERROR("LodLibrary: failed to load '{}': {}", resolved, error);
        return nullptr;
    }
    BINAX_LOG_INFO("LodLibrary: loaded '{}' ({} generated levels)", resolved,
                   runtime.MeshIds.size());
    auto inserted = m_Loaded.emplace(resolved, std::move(runtime));
    return &inserted.first->second;
}

const LodAssetRuntime* LodLibrary::Find(const std::string& path) const
{
    const auto it = m_Loaded.find(Paths::Resolve(path));
    return it == m_Loaded.end() ? nullptr : &it->second;
}

bool LodLibrary::Reload(const std::string& path, std::string* error)
{
    const std::string resolved = Paths::Resolve(path);
    m_Loaded.erase(resolved);
    m_Failed.erase(resolved);

    LodAssetRuntime runtime;
    if (!LoadAsset(resolved, runtime, error))
    {
        m_Failed.insert(resolved);
        return false;
    }
    BINAX_LOG_INFO("LodLibrary: reloaded '{}' ({} generated levels)", resolved,
                   runtime.MeshIds.size());
    m_Loaded.emplace(resolved, std::move(runtime));
    return true;
}

void LodLibrary::Invalidate(const std::string& path)
{
    const std::string resolved = Paths::Resolve(path);
    m_Loaded.erase(resolved);
    m_Failed.erase(resolved);
}

void LodLibrary::Clear()
{
    m_Loaded.clear();
    m_Failed.clear();
}

} // namespace Binax
