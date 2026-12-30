#pragma once

#include "Assets/AssetMeta.h"
#include "Assets/AssetProject.h"
#include "Renderer/MeshImporter.h"
#include "Renderer/MeshLibrary.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Binax {

class Texture;

enum class AssetState
{
    Unloaded = 0,
    Queued,
    Loading,
    WaitingDependencies,
    Ready,
    Failed
};

struct AssetError
{
    AssetGuid guid;
    std::string source;
    std::string code;
    std::string stage;
    std::string message;
    std::string hint;
    uint64_t revision = 0;

    bool IsValid() const { return !code.empty(); }
};

struct AssetStats
{
    uint32_t known = 0;
    uint32_t loaded = 0;
    uint32_t queued = 0;
    uint32_t failed = 0;
    uint32_t loading = 0;
    uint32_t waiting = 0;
    uint64_t cacheHits = 0;
    uint64_t cacheMisses = 0;
    uint64_t cacheBytesWritten = 0;
    uint64_t reimports = 0;
    uint64_t hotReloads = 0;
    uint64_t resourceReuses = 0;
    uint64_t activeJobs = 0;
};

struct IAssetResource
{
    virtual ~IAssetResource() = default;
    AssetType type = AssetType::Unknown;
    AssetGuid guid;
    uint64_t contentHash = 0;
    uint64_t revision = 0;
    bool fromCache = false;
    float importMilliseconds = 0.0f;
};

struct TextureAsset final : IAssetResource
{
    int width = 0;
    int height = 0;
    int channels = 0;
    int sourceWidth = 0;
    int sourceHeight = 0;
    bool sRGB = true;
    std::vector<uint8_t> pixels;
    // Owned here and kept in sync with the resource's shared lifetime.  It is
    // null in headless mode (no current OpenGL context).
    std::unique_ptr<Texture> gpuTexture;
};
using TextureAssetPtr = std::shared_ptr<const TextureAsset>;

struct MeshAsset final : IAssetResource
{
    ImportedModel model;
    std::vector<MeshHandle> meshHandles;
};
using MeshAssetPtr = std::shared_ptr<const MeshAsset>;

struct AudioAsset final : IAssetResource
{
    std::string format;
    int channels = 0;
    int sampleRate = 0;
    int64_t frameCount = 0;
    float durationSeconds = 0.0f;
    AudioImportSettings settings;
};
using AudioAssetPtr = std::shared_ptr<const AudioAsset>;

struct RawAsset final : IAssetResource
{
    std::vector<uint8_t> bytes;
};
using RawAssetPtr = std::shared_ptr<const RawAsset>;

struct AssetCompletion
{
    AssetGuid guid;
    AssetState state = AssetState::Unloaded;
    bool ok = false;
    bool reload = false;
    std::shared_ptr<const IAssetResource> resource;
    AssetError error;
};

struct AssetInfo
{
    ProjectAsset asset;
    AssetState state = AssetState::Unloaded;
    bool hasResource = false;
    bool fromCache = false;
    bool metaValid = true;
    uint64_t contentHash = 0;
    uint64_t revision = 0;
    float lastImportMilliseconds = 0.0f;
    uint32_t vertexCount = 0;
    uint32_t indexCount = 0;
    uint32_t meshCount = 0;
    int width = 0;
    int height = 0;
    std::vector<AssetGuid> dependencies;
    AssetError lastError;
};

// Central project asset service:
//  - owns GUID -> source resolution and the dependency graph;
//  - imports and decodes assets on worker threads;
//  - finalizes GPU/global-library resources on the main thread;
//  - deduplicates in-flight loads and shares ready resources via shared_ptr;
//  - validates disk import cache entries and falls back to re-importing;
//  - polls source/meta files and reimports changed assets and dependents.
//
// All public methods except static helpers are intended for the main thread.
// Tick() must be called once per frame (also in headless/selftest mode).
class AssetSystem
{
public:
    static AssetSystem& Get();
    ~AssetSystem();

    bool OpenProject(const std::filesystem::path& projectFile, std::string& error);
    static bool CreateProject(const std::filesystem::path& projectFile,
                              const std::string& name, std::string& error);
    bool RefreshProject(std::string& error);
    bool SaveProject(std::string& error);
    void CloseProject();
    void Shutdown();
    bool HasProject() const;
    const AssetProject& GetProject() const;

    void Tick(float deltaSeconds);

    // Requests an asynchronous load.  The callback runs from Tick() after the
    // worker and main-thread finalization complete.  If the asset is already
    // Ready, the callback receives the reused resource immediately.
    bool RequestLoad(const AssetGuid& guid,
                     std::function<void(const AssetCompletion&)> callback = {});
    // Blocking convenience path for legacy loaders.  It still goes through the
    // same worker/cache/finalize pipeline and pumps completions safely.
    std::shared_ptr<const IAssetResource> Load(const AssetGuid& guid,
                                               AssetError* error = nullptr);
    std::shared_ptr<const IAssetResource> Acquire(const AssetGuid& guid) const;
    std::shared_ptr<const TextureAsset> LoadTexture(const AssetGuid& guid,
                                                    AssetError* error = nullptr);
    std::shared_ptr<const MeshAsset> LoadMesh(const AssetGuid& guid,
                                              AssetError* error = nullptr);
    std::shared_ptr<const AudioAsset> LoadAudio(const AssetGuid& guid,
                                                AssetError* error = nullptr);

    // Explicit reimport bypasses the disk cache and also refreshes dependents.
    bool Reimport(const AssetGuid& guid, bool bypassCache = true);
    uint32_t ReimportAll(bool bypassCache = true);

    bool SetTextureSettings(const AssetGuid& guid, const TextureImportSettings& settings,
                            std::string& error);
    bool SetModelSettings(const AssetGuid& guid, const ModelImportSettings& settings,
                          std::string& error);
    bool SetAudioSettings(const AssetGuid& guid, const AudioImportSettings& settings,
                          std::string& error);
    bool SetDependencies(const AssetGuid& guid, const std::vector<AssetGuid>& dependencies,
                         std::string& error);

    AssetState GetState(const AssetGuid& guid) const;
    bool GetMeta(const AssetGuid& guid, AssetMeta& out) const;
    bool GetLastError(const AssetGuid& guid, AssetError& out) const;
    std::vector<AssetError> GetRecentErrors() const;
    std::vector<AssetInfo> GetAssetInfos() const;
    AssetStats GetStats() const;

    bool FindGuidBySource(const std::string& pathOrSource, AssetGuid& out) const;
    bool ResolveSourcePath(const AssetGuid& guid, std::filesystem::path& out) const;
    std::vector<AssetGuid> GetDependents(const AssetGuid& guid) const;

    // Called on the main thread after a resource was created or replaced.
    // Texture hot-reload uses this to invalidate cached bindless handles.
    void SetResourceChangedCallback(
        std::function<void(const AssetGuid&, AssetType)> callback);
    void SetLogCallback(std::function<void(const AssetError&, bool fatal)> callback);

private:
    AssetSystem();
    struct Impl;
    std::unique_ptr<Impl> m_Impl;
};

} // namespace Binax
