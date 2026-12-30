#pragma once

#include "Assets/AssetMeta.h"

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace Binax {

struct ProjectAsset
{
    AssetGuid guid;
    std::string source;     // relative to the .bxproj directory, forward slashes
    AssetType type = AssetType::Unknown;
};

// The project manifest is the single ownership root.  Its "assets" object is
// keyed by GUID; .bxmeta sidecars hold importer settings and dependencies.
class AssetProject
{
public:
    bool Load(const std::filesystem::path& projectFile, std::string& error);
    bool Save(std::string& error) const;
    static bool Create(const std::filesystem::path& projectFile,
                       const std::string& name, std::string& error);

    bool IsOpen() const { return m_Open; }
    const std::filesystem::path& GetFilePath() const { return m_FilePath; }
    const std::filesystem::path& GetRootDir() const { return m_RootDir; }
    std::filesystem::path GetCacheDir() const;
    const std::string& GetName() const { return m_Name; }
    const AssetGuid& GetGuid() const { return m_Guid; }
    bool IsHotReloadEnabled() const { return m_HotReloadEnabled; }
    float GetHotReloadInterval() const { return m_HotReloadInterval; }
    void SetHotReload(bool enabled, float intervalSeconds = 1.0f);

    const std::unordered_map<AssetGuid, ProjectAsset>& GetAssets() const { return m_Assets; }
    std::vector<ProjectAsset> GetAssetsSortedBySource() const;
    const ProjectAsset* FindAsset(const AssetGuid& guid) const;
    const ProjectAsset* FindBySource(const std::string& pathOrSource) const;
    bool ResolveSourcePath(const AssetGuid& guid, std::filesystem::path& out) const;
    std::string MakeRelativeSource(const std::filesystem::path& sourcePath) const;

    // Ensures a .bxmeta sidecar exists (reusing an existing sidecar's GUID)
    // and records the asset in this project.  The caller saves the project.
    AssetGuid RegisterSource(const std::filesystem::path& sourcePath,
                             AssetType type, std::string& error,
                             bool* alreadyRegistered = nullptr);
    // Scans the conventional resources/ directory for new importable sources.
    bool Refresh(std::string& error, std::vector<AssetGuid>* added = nullptr);
    bool RemoveAsset(const AssetGuid& guid, std::string& error);

private:
    bool ParseAsset(const AssetGuid& guid, const nlohmann::json& json,
                    ProjectAsset& out, std::string& error) const;
    void RebuildSourceIndex();
    static std::string SourceKey(const std::string& source);

    bool m_Open = false;
    std::filesystem::path m_FilePath;
    std::filesystem::path m_RootDir;
    std::string m_Name;
    AssetGuid m_Guid;
    std::string m_ImportCacheRelative = ".binax/cache/import";
    bool m_HotReloadEnabled = true;
    float m_HotReloadInterval = 1.0f;
    std::unordered_map<AssetGuid, ProjectAsset> m_Assets;
    std::unordered_map<std::string, AssetGuid> m_BySource;
};

} // namespace Binax
